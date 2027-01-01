// SPDX-License-Identifier: GPL-3.0-or-later
#define NGB_TEST_NAME "platform_save"
#include "check.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include "../../src/platform/atomic_save.hpp"
#include "../../src/platform/sd_root.hpp"

using namespace ngb::platform;

namespace {
using Bytes = std::vector<uint8_t>;
Bytes B(const std::string& s) { return Bytes(s.begin(), s.end()); }

// In-memory FS modelling the SD card: rename fails if the destination exists (FAT devoptab), and a simulated power
// cut after N mutating operations: the op that hits the limit applies partially (writes only half) and everything
// after it is ignored.
struct FakeFs : IFileOps {
    std::map<std::string, Bytes> files;
    int ops = 0;
    int cut_at = -1;     // cut power when ops reaches this count (-1 = never)
    bool dead = false;
    int fail_op = -1;    // make this single op fail without a power cut
    int made_dirs = 0;

    bool gate(bool& partial) {
        partial = false;
        if (dead) return false;
        if (ops == fail_op) { ++ops; return false; }
        if (ops == cut_at) { dead = true; partial = true; ++ops; return false; }
        ++ops;
        return true;
    }
    bool make_dirs(const std::string&) override { ++made_dirs; return true; }
    bool write_file(const std::string& p, const uint8_t* d, size_t n) override {
        bool partial;
        if (!gate(partial)) {
            if (partial) files[p] = Bytes(d, d + n / 2);  // torn write
            return false;
        }
        files[p] = Bytes(d, d + n);
        return true;
    }
    bool read_file(const std::string& p, Bytes& out) override {
        if (dead) return false;
        auto it = files.find(p);
        if (it == files.end()) return false;
        out = it->second;
        return true;
    }
    bool exists(const std::string& p) override { return files.count(p) != 0; }
    bool rename_file(const std::string& a, const std::string& b) override {
        bool partial;
        if (!gate(partial)) return false;
        if (!files.count(a) || files.count(b)) return false;
        files[b] = files[a];
        files.erase(a);
        return true;
    }
    bool remove_file(const std::string& p) override {
        bool partial;
        if (!gate(partial)) return false;
        return files.erase(p) != 0;
    }
    // "reboot": power is back, state is whatever survived
    void reboot() { dead = false; cut_at = -1; fail_op = -1; }
};
const std::string P = "sdmc:/switch/ngb-switch/saves/UDATA/x/save.dat";
}  // namespace

TEST(first_save_creates_file_without_leftovers) {
    FakeFs fs;
    const Bytes d = B("hello");
    CHECK(save_atomic(fs, P, d.data(), d.size()) == SaveResult::Ok);
    CHECK(fs.files[P] == d);
    CHECK(!fs.exists(P + ".tmp") && !fs.exists(P + ".bak"));
    CHECK(fs.made_dirs == 1);
}

TEST(second_save_keeps_one_backup_of_previous) {
    FakeFs fs;
    save_atomic(fs, P, B("v1").data(), 2);
    save_atomic(fs, P, B("v2").data(), 2);
    CHECK(fs.files[P] == B("v2") && fs.files[P + ".bak"] == B("v1"));
    save_atomic(fs, P, B("v3").data(), 2);
    CHECK(fs.files[P] == B("v3") && fs.files[P + ".bak"] == B("v2"));  // only one generation kept
    CHECK(!fs.exists(P + ".tmp"));
}

TEST(empty_and_large_saves) {
    FakeFs fs;
    CHECK(save_atomic(fs, P, nullptr, 0) == SaveResult::Ok);
    CHECK(fs.files[P].empty());
    Bytes big(300000);
    for (size_t i = 0; i < big.size(); ++i) big[i] = static_cast<uint8_t>(i * 31);
    CHECK(save_atomic(fs, P, big.data(), big.size()) == SaveResult::Ok);
    CHECK(fs.files[P] == big);
}

TEST(write_failure_leaves_old_save_untouched) {
    FakeFs fs;
    save_atomic(fs, P, B("old").data(), 3);
    fs.fail_op = fs.ops;  // the temp write fails
    CHECK(save_atomic(fs, P, B("new").data(), 3) == SaveResult::TmpWriteFailed);
    CHECK(fs.files[P] == B("old") && !fs.exists(P + ".tmp"));
}

TEST(backup_rename_failure_leaves_old_save_and_cleans_tmp) {
    FakeFs fs;
    save_atomic(fs, P, B("old").data(), 3);
    save_atomic(fs, P, B("mid").data(), 3);  // creates a .bak so the remove step runs too
    fs.fail_op = fs.ops + 1;                  // op0 = tmp write, op1 = remove old .bak
    CHECK(save_atomic(fs, P, B("new").data(), 3) == SaveResult::BackupFailed);
    CHECK(fs.files[P] == B("mid") && !fs.exists(P + ".tmp"));
}

TEST(commit_failure_restores_previous) {
    FakeFs fs;
    save_atomic(fs, P, B("old").data(), 3);
    fs.fail_op = fs.ops + 2;  // write tmp, rename P->bak, then rename tmp->P fails
    CHECK(save_atomic(fs, P, B("new").data(), 3) == SaveResult::CommitFailed);
    CHECK(fs.files[P] == B("old"));
    CHECK(!fs.exists(P + ".tmp"));
}

TEST(power_cut_at_every_step_overwrite_always_recovers_old_or_new) {
    for (int cut = 0; cut < 8; ++cut) {
        FakeFs fs;
        save_atomic(fs, P, B("OLD-DATA").data(), 8);
        save_atomic(fs, P, B("MID-DATA").data(), 8);  // now a .bak exists as in real use
        fs.ops = 0;
        fs.cut_at = cut;
        const SaveResult r = save_atomic(fs, P, B("NEW-DATA").data(), 8);
        fs.reboot();
        recover_save(fs, P);
        CHECK(fs.exists(P));
        const Bytes got = fs.files[P];
        const bool old_or_new = got == B("MID-DATA") || got == B("NEW-DATA");
        CHECK(old_or_new);
        if (r == SaveResult::Ok) CHECK(got == B("NEW-DATA"));  // no cut happened within the sequence
        CHECK(!fs.exists(P + ".tmp"));
    }
}

TEST(power_cut_at_every_step_first_save_leaves_nothing_or_new) {
    for (int cut = 0; cut < 4; ++cut) {
        FakeFs fs;
        fs.cut_at = cut;
        save_atomic(fs, P, B("FIRST").data(), 5);
        fs.reboot();
        recover_save(fs, P);
        CHECK(!fs.exists(P + ".tmp"));
        if (fs.exists(P)) CHECK(fs.files[P] == B("FIRST"));  // never a torn file
    }
}

TEST(recovery_cases) {
    FakeFs fs;
    CHECK(recover_save(fs, P) == RecoverAction::Nothing);
    fs.files[P] = B("cur");
    fs.files[P + ".tmp"] = B("stale");
    CHECK(recover_save(fs, P) == RecoverAction::RemovedTmp && fs.files[P] == B("cur") && !fs.exists(P + ".tmp"));
    // crash window between the two renames, tmp complete
    fs.files.clear();
    fs.files[P + ".bak"] = B("old");
    fs.files[P + ".tmp"] = B("new");
    CHECK(recover_save(fs, P) == RecoverAction::PromotedTmp && fs.files[P] == B("new") && fs.files[P + ".bak"] == B("old"));
    // target and tmp gone, backup remains
    fs.files.clear();
    fs.files[P + ".bak"] = B("old");
    CHECK(recover_save(fs, P) == RecoverAction::RestoredBackup && fs.files[P] == B("old"));
    // only a torn first-save tmp
    fs.files.clear();
    fs.files[P + ".tmp"] = B("tor");
    CHECK(recover_save(fs, P) == RecoverAction::RemovedTmp && fs.files.empty());
}

TEST(posix_file_ops_roundtrip_on_real_disk) {
    char tmpl[] = "/tmp/ngb-save-test-XXXXXX";
    const char* dir = mkdtemp(tmpl);
    CHECK(dir != nullptr);
    if (!dir) return;
    PosixFileOps fs;
    const std::string path = std::string(dir) + "/a/b/save.dat";
    CHECK(save_atomic(fs, path, B("one").data(), 3) == SaveResult::Ok);
    CHECK(save_atomic(fs, path, B("two!").data(), 4) == SaveResult::Ok);
    Bytes out;
    CHECK(fs.read_file(path, out) && out == B("two!"));
    CHECK(fs.read_file(path + ".bak", out) && out == B("one"));
    CHECK(!fs.exists(path + ".tmp"));
    CHECK(recover_save(fs, path) == RecoverAction::Nothing);
    CHECK(!fs.read_file(path + ".missing", out));
    // a file where a directory is needed
    CHECK(!fs.make_dirs(path + "/x"));
    // cleanup
    fs.remove_file(path); fs.remove_file(path + ".bak");
    std::string cmd = std::string("rm -rf '") + dir + "'";
    CHECK(std::system(cmd.c_str()) == 0);
}

// RC16.1 (founder: sdmc:/switch/ngb-switch deleted, the dbg NSP stayed at launch 1): the app folder is made at every level
// from an empty SD root, with saves/ logs/ cache/ and a write probe that leaves nothing behind; an unwritable root says
// which path and why.
TEST(prepare_root_makes_every_level_from_an_empty_card) {
    char tmpl[] = "/tmp/ngb-sdroot-XXXXXX";
    const char* sd = mkdtemp(tmpl);
    CHECK(sd != nullptr);
    if (!sd) return;
    const std::string root = std::string(sd) + "/switch/ngb-switch";   // no switch/ folder yet
    std::string err;
    CHECK(prepare_root(root, &err) && err.empty());
    PosixFileOps fs;
    for (const char* d : {"", "/saves", "/logs", "/cache"}) {
        struct stat st;
        CHECK(stat((root + d).c_str(), &st) == 0 && S_ISDIR(st.st_mode));
    }
    CHECK(!fs.exists(root + "/.ngb-write-probe"));
    CHECK(prepare_root(root, &err));   // again: already there
    // A file where the folder should be: refused, the path named.
    const std::string blocked = std::string(sd) + "/blocked";
    const uint8_t x = 1;
    CHECK(fs.write_file(blocked, &x, 1));
    CHECK(!prepare_root(blocked + "/ngb-switch", &err) && err.find(blocked) != std::string::npos && err.find('(') != std::string::npos);
    for (const char* d : {"/saves", "/logs", "/cache"}) rmdir((root + d).c_str());
    rmdir(root.c_str());
    rmdir((std::string(sd) + "/switch").c_str());
    std::remove(blocked.c_str());
    rmdir(sd);
}

// RC16.1: the SD data folder moves from switch/ngb-switch to switch/ngb-nx (platform/sd_root.hpp), once, by rename.
namespace {
struct SdCard {
    std::string sd, old_root, new_root;
    SdCard() {
        char tmpl[] = "/tmp/ngb-migrate-XXXXXX";
        const char* d = mkdtemp(tmpl);
        sd = d ? d : "";
        mkdir((sd + "/switch").c_str(), 0777);
        old_root = sd + "/switch/ngb-switch";
        new_root = sd + "/switch/" + kSdRootName;
    }
    ~SdCard() { std::system(("rm -rf '" + sd + "'").c_str()); }
    static bool is_dir(const std::string& p) {
        struct stat st;
        return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
    }
};
}  // namespace

TEST(migrate_old_folder_only_is_renamed_and_a_save_keeps_its_key) {
    SdCard c;
    PosixFileOps fs;
    std::string err;
    CHECK(prepare_root(c.old_root, &err));   // an RC16 card: the old folder with a save in it
    const std::string rel = "/saves/UDATA/4d530004/000000000000/savedata.dat";
    const Bytes save = B("NGB SAVE BYTES 1234");
    CHECK(save_atomic(fs, c.old_root + rel, save.data(), save.size()) == SaveResult::Ok);
    std::string line;
    CHECK(migrate_sd_root(c.old_root, c.new_root, &line) == Migrate::Renamed);
    CHECK(line == "MIGRATE ngb-switch -> ngb-nx");
    CHECK(!SdCard::is_dir(c.old_root) && SdCard::is_dir(c.new_root));
    Bytes back;
    CHECK(recover_save(fs, c.new_root + rel) == RecoverAction::Nothing && fs.read_file(c.new_root + rel, back) && back == save);
    CHECK(migrate_sd_root(c.old_root, c.new_root, &line) == Migrate::NotNeeded && line.empty());   // the next start: nothing
}

TEST(migrate_new_only_neither_and_both) {
    SdCard c;
    std::string line, err;
    CHECK(migrate_sd_root(c.old_root, c.new_root, &line) == Migrate::NotNeeded && line.empty());   // neither (empty card)
    CHECK(prepare_root(c.new_root, &err));
    CHECK(migrate_sd_root(c.old_root, c.new_root, &line) == Migrate::NotNeeded && line.empty());   // new only
    CHECK(prepare_root(c.old_root, &err));   // both, the new one in use (its settings): nothing touched
    PosixFileOps fs;
    const uint8_t t = 't';
    CHECK(fs.write_file(c.new_root + "/settings.toml", &t, 1));
    CHECK(migrate_sd_root(c.old_root, c.new_root, &line) == Migrate::BothExist);
    CHECK(line.find("MIGRATE skipped: both exist") == 0 && SdCard::is_dir(c.old_root) && SdCard::is_dir(c.new_root + "/saves"));
}

TEST(migrate_removes_an_empty_new_folder_first) {
    SdCard c;
    std::string line, err;
    CHECK(prepare_root(c.old_root, &err));
    CHECK(mkdir(c.new_root.c_str(), 0777) == 0);   // left empty by an earlier failed start
    CHECK(migrate_sd_root(c.old_root, c.new_root, &line) == Migrate::Renamed);
    CHECK(line == "MIGRATE ngb-switch -> ngb-nx (removed empty ngb-nx)" && SdCard::is_dir(c.new_root + "/saves") && !SdCard::is_dir(c.old_root));
}

TEST(migrate_only_calls_a_readable_folder_with_no_entries_empty) {
    SdCard c;
    PosixFileOps fs;
    std::string line, err;
    CHECK(!sd_dir_is_empty(c.new_root));   // missing: the read fails
    CHECK(mkdir(c.new_root.c_str(), 0777) == 0 && sd_dir_is_empty(c.new_root));
    CHECK(fs.make_dirs(c.new_root + "/game"));
    CHECK(!sd_dir_is_empty(c.new_root));   // a subfolder is an entry too
    const uint8_t g = 'g';
    CHECK(fs.write_file(c.new_root + "/game/file.bin", &g, 1));
    CHECK(prepare_root(c.old_root, &err));
    CHECK(migrate_sd_root(c.old_root, c.new_root, &line) == Migrate::Renamed);   // game/ only: set aside, not removed
    CHECK(line == "MIGRATE ngb-switch -> ngb-nx (set aside skeleton ngb-nx.pre-migrate)");
    CHECK(fs.exists(c.new_root + ".pre-migrate/game/file.bin"));
}

TEST(migrate_leaves_an_unreadable_new_folder_alone) {
    if (getuid() == 0) return;   // root reads anything
    SdCard c;
    std::string line, err;
    CHECK(prepare_root(c.old_root, &err));
    CHECK(mkdir(c.new_root.c_str(), 0777) == 0 && chmod(c.new_root.c_str(), 0) == 0);
    CHECK(!sd_dir_is_empty(c.new_root));
    CHECK(migrate_sd_root(c.old_root, c.new_root, &line) == Migrate::BothExist);   // neither removed nor renamed
    CHECK(SdCard::is_dir(c.new_root) && SdCard::is_dir(c.old_root));
    chmod(c.new_root.c_str(), 0755);
}

TEST(migrate_sets_a_skeleton_aside_after_a_failed_start_and_a_logs_only_folder) {
    SdCard c;
    std::string line, err;
    PosixFileOps fs;
    CHECK(prepare_root(c.old_root, &err));
    const Bytes save = B("OLD SAVE");
    CHECK(save_atomic(fs, c.old_root + "/saves/UDATA/x/save.dat", save.data(), save.size()) == SaveResult::Ok);
    // A failed migration's start made the skeleton (saves/ logs/ cache/, no files), then a test build wrote a log.
    CHECK(prepare_root(c.new_root, &err));
    const uint8_t l = 'x';
    CHECK(fs.write_file(c.new_root + "/logs/boot-ui.log", &l, 1));
    CHECK(!sd_root_has_user_data(c.new_root) && sd_root_has_user_data(c.old_root));
    CHECK(migrate_sd_root(c.old_root, c.new_root, &line) == Migrate::Renamed);
    CHECK(line == "MIGRATE ngb-switch -> ngb-nx (set aside skeleton ngb-nx.pre-migrate)");
    Bytes back;
    CHECK(fs.read_file(c.new_root + "/saves/UDATA/x/save.dat", back) && back == save);
    CHECK(fs.exists(c.new_root + ".pre-migrate/logs/boot-ui.log"));   // set aside, never deleted
}

TEST(migrate_picks_a_free_aside_name) {
    SdCard c;
    std::string line, err;
    PosixFileOps fs;
    CHECK(prepare_root(c.old_root, &err) && prepare_root(c.new_root, &err));   // old (empty saves), new a skeleton
    CHECK(fs.make_dirs(c.new_root + ".pre-migrate"));                         // an earlier aside: never overwritten
    const uint8_t k = 'k';
    CHECK(fs.write_file(c.new_root + ".pre-migrate/keep.txt", &k, 1));
    CHECK(migrate_sd_root(c.old_root, c.new_root, &line) == Migrate::Renamed);
    CHECK(line == "MIGRATE ngb-switch -> ngb-nx (set aside skeleton ngb-nx.pre-migrate-2)");
    CHECK(fs.exists(c.new_root + ".pre-migrate/keep.txt") && SdCard::is_dir(c.new_root + ".pre-migrate-2/logs"));
}

TEST(migrate_keeps_a_new_folder_with_settings_or_saves) {
    SdCard c;
    std::string line, err;
    PosixFileOps fs;
    CHECK(prepare_root(c.old_root, &err) && prepare_root(c.new_root, &err));
    const uint8_t s = 's';
    CHECK(fs.write_file(c.new_root + "/settings.toml", &s, 1));
    CHECK(migrate_sd_root(c.old_root, c.new_root, &line) == Migrate::BothExist && fs.exists(c.new_root + "/settings.toml"));
    std::remove((c.new_root + "/settings.toml").c_str());
    CHECK(fs.write_file(c.new_root + "/saves/UDATA/y/s.dat", &s, 1) || (fs.make_dirs(c.new_root + "/saves/UDATA/y") &&
                                                                         fs.write_file(c.new_root + "/saves/UDATA/y/s.dat", &s, 1)));
    CHECK(migrate_sd_root(c.old_root, c.new_root, &line) == Migrate::BothExist);   // a save in the new one: kept
}

TEST(sd_root_is_one_name) {
    CHECK(std::string(kSdRoot) == std::string("sdmc:/switch/") + kSdRootName && std::string(kSdRootName) == "ngb-nx");
    CHECK(std::string(kLegacySdRoot) == "sdmc:/switch/ngb-switch");
}

#include "../../src/platform/slot_restore.hpp"
// RC16.1 (dec28): a console screen must give stdout/stderr back (devoptab_list slots on the console; here plain pointers).
TEST(slot_restore_puts_the_streams_back) {
    static const int null_dev = 0, console_dev = 1;
    const int* out = &null_dev;
    const int* err = &null_dev;
    {
        const int** slots[2] = {&out, &err};
        SlotRestore<const int*, 2> keep(slots);
        out = err = &console_dev;   // consoleInit
        CHECK(out == &console_dev);
    }   // consoleExit freed it: the slots are back
    CHECK(out == &null_dev && err == &null_dev);
}
