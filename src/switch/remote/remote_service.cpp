#include "remote_service.hpp"

#include <switch.h>

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>

#include "../../remote/remote_server.hpp"

namespace ngb::sw {
namespace {

constexpr int kPort = 7000;
constexpr int kCore = 2;               // RC16 B1: the remote thread lives on core 2, below every game thread
constexpr int kPriority = 0x3B;        // lower than compile background (platform/thread_cores.hpp); 0x3F is the floor
constexpr std::size_t kStack = 256u << 10;
constexpr int kMainTaskTimeoutMs = 5000;

bool read_text(const std::string& path, std::string* out, std::size_t max_bytes) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out->clear();
    char buf[4096];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0 && out->size() < max_bytes) out->append(buf, n);
    std::fclose(f);
    return true;
}

// The last `lines` lines of `text`.
std::string tail(const std::string& text, int lines) {
    std::size_t at = text.size();
    int seen = 0;
    while (at > 0) {
        const std::size_t nl = text.rfind('\n', at - 1);
        if (nl == std::string::npos) return text;
        if (nl + 1 < text.size() && ++seen > lines) return text.substr(nl + 1);
        at = nl;
    }
    return text;
}

}  // namespace

struct RemoteService::Impl final : remote::IHost {
    RemoteHooks hooks;
    std::string token;
    std::unique_ptr<remote::TcpServer> server;
    Thread thread{};
    bool thread_started = false;
    bool sockets_up = false;
    std::atomic<bool> stop{false};

    // Pad state the pump merges in (remote::Button bits mapped to Switch bits; sticks in the pad's +-32767).
    std::atomic<std::uint64_t> buttons{0};
    std::atomic<std::int32_t> lx{0}, ly{0}, rx{0}, ry{0};
    std::atomic<bool> lstick{false}, rstick{false};

    // Main-thread work: queued here, run by run_main_tasks(), waited for with a timeout.
    std::mutex task_mu;
    std::condition_variable task_cv;
    std::deque<std::function<void()>> tasks;

    // `fn` refers to the caller's locals: it runs only while the caller still waits. A request the main loop did not
    // start within the timeout is cancelled (never runs); one it started is waited for to the end.
    struct TaskState {
        bool started = false, done = false, cancelled = false;
    };
    bool on_main(const std::function<void()>& fn, std::string* why) {
        auto st = std::make_shared<TaskState>();
        {
            std::lock_guard<std::mutex> g(task_mu);
            tasks.push_back([this, &fn, st] {
                {
                    std::lock_guard<std::mutex> g2(task_mu);
                    if (st->cancelled) return;
                    st->started = true;
                }
                fn();
                std::lock_guard<std::mutex> g2(task_mu);
                st->done = true;
                task_cv.notify_all();
            });
        }
        std::unique_lock<std::mutex> lk(task_mu);
        if (task_cv.wait_for(lk, std::chrono::milliseconds(kMainTaskTimeoutMs), [&] { return st->done; })) return true;
        if (!st->started) {
            st->cancelled = true;
            if (why) *why = "the game's main loop did not take the request within 5 s";
            return false;
        }
        task_cv.wait(lk, [&] { return st->done; });
        return true;
    }

    // remote::IHost
    std::string status() override {
        std::string s = "unavailable";
        std::string why;
        if (hooks.status && on_main([&] { s = hooks.status(); }, &why)) return s;
        return "main_loop=busy " + why;
    }
    void pad(std::uint32_t mask, int ms) override {
        buttons.store(remote_to_switch_buttons(mask), std::memory_order_release);
        if (ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        buttons.store(0, std::memory_order_release);
    }
    void stick(const remote::Stick& st) override {
        const auto v = [](float f) { return static_cast<std::int32_t>(f * 32767.0f); };
        if (st.right) {
            rx.store(v(st.x)), ry.store(v(st.y)), rstick.store(true, std::memory_order_release);
        } else {
            lx.store(v(st.x)), ly.store(v(st.y)), lstick.store(true, std::memory_order_release);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(st.ms));
        (st.right ? rstick : lstick).store(false, std::memory_order_release);
    }
    bool menu(bool open, std::string* why) override {
        bool ok = false;
        return hooks.menu && on_main([&] { ok = hooks.menu(open, why); }, why) && ok;
    }
    bool lab(const std::string& row, const std::string& value, std::string* why) override {
        bool ok = false;
        return hooks.lab && on_main([&] { ok = hooks.lab(row, value, why); }, why) && ok;
    }
    bool setting_get(const std::string& k, std::string* v, std::string* why) override {
        bool ok = false;
        return hooks.setting_get && on_main([&] { ok = hooks.setting_get(k, v, why); }, why) && ok;
    }
    bool setting_set(const std::string& k, const std::string& v, std::string* why) override {
        bool ok = false;
        return hooks.setting_set && on_main([&] { ok = hooks.setting_set(k, v, why); }, why) && ok;
    }
    std::string logs(int lines) override {
        std::string out;
        for (const std::string& p : hooks.log_files) {
            std::string text;
            if (!read_text(p, &text, 8u << 20)) {
                out += "== " + p + " (not readable)\n";
                continue;
            }
            out += "== " + p + "\n" + tail(text, lines);
            if (!out.empty() && out.back() != '\n') out += '\n';
        }
        return out;
    }
    bool export_logs(std::string* where, std::string* why) override {
        bool ok = false;
        return hooks.export_logs && on_main([&] { ok = hooks.export_logs(where, why); }, why) && ok;
    }
    bool screenshot(std::vector<std::uint8_t>* png, std::string* why) override {
        if (!hooks.screenshot) return *why = "no screenshot source in this build", false;
        return hooks.screenshot(png, why);
    }
    void quit() override {
        if (hooks.quit) on_main([&] { hooks.quit(); }, nullptr);
    }
    std::string restart() override {
        std::string r = "restart unavailable";
        if (hooks.restart) on_main([&] { r = hooks.restart(); }, nullptr);
        return r;
    }

    static void thread_main(void* arg) {
        Impl* self = static_cast<Impl*>(arg);
        self->server->run(self->stop);
    }
};

RemoteService::RemoteService(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

std::unique_ptr<RemoteService> RemoteService::start_if_enabled(const std::string& root, RemoteHooks hooks, std::string* why) {
    why->clear();
    std::string text;
    if (!read_text(root + "/remote.txt", &text, 4096)) return nullptr;   // the normal case: not enabled, nothing starts
    const std::string token = remote::token_from_file_text(text);
    if (token.empty()) return *why = "remote.txt has no token on its first line", nullptr;
    auto impl = std::make_unique<Impl>();
    impl->hooks = std::move(hooks);
    impl->token = token;
    if (R_FAILED(socketInitializeDefault())) return *why = "socketInitializeDefault failed", nullptr;
    impl->sockets_up = true;
    remote::ServerOptions opt;
    opt.port = kPort;
    impl->server = std::make_unique<remote::TcpServer>(*impl, token, opt);
    if (!impl->server->listen(why)) {
        socketExit();
        return nullptr;
    }
    if (R_FAILED(threadCreate(&impl->thread, &Impl::thread_main, impl.get(), nullptr, kStack, kPriority, kCore))) {
        socketExit();
        return *why = "threadCreate failed", nullptr;
    }
    if (R_FAILED(threadStart(&impl->thread))) {
        threadClose(&impl->thread);
        socketExit();
        return *why = "threadStart failed", nullptr;
    }
    impl->thread_started = true;
    return std::unique_ptr<RemoteService>(new RemoteService(std::move(impl)));
}

RemoteService::~RemoteService() {
    if (!impl_) return;
    impl_->stop.store(true, std::memory_order_release);
    // Release a remote request waiting on the main loop, so the thread can see `stop`.
    run_main_tasks();
    if (impl_->thread_started) {
        threadWaitForExit(&impl_->thread);
        threadClose(&impl_->thread);
    }
    impl_->server.reset();
    if (impl_->sockets_up) socketExit();
}

void RemoteService::merge_pad(platform::SwitchPadState& s) const {
    s.buttons |= impl_->buttons.load(std::memory_order_acquire);
    if (impl_->lstick.load(std::memory_order_acquire)) s.lx = impl_->lx.load(), s.ly = impl_->ly.load();
    if (impl_->rstick.load(std::memory_order_acquire)) s.rx = impl_->rx.load(), s.ry = impl_->ry.load();
}

void RemoteService::run_main_tasks() {
    std::deque<std::function<void()>> run;
    {
        std::lock_guard<std::mutex> g(impl_->task_mu);
        run.swap(impl_->tasks);
    }
    for (auto& t : run) t();
}

int RemoteService::port() const { return impl_->server ? impl_->server->port() : 0; }

}  // namespace ngb::sw
