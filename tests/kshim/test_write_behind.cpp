// SPDX-License-Identifier: GPL-3.0-or-later
// WriteBehindVfs (src/kshim/write_behind_vfs.hpp): ordering, read-after-write, close and exit flush, the crash case by
// simulated abort, delete/rename of a pending path, the memory bound, write failure -> write-through, listings.
#include <string>
#include <vector>

#include "../platform/check.hpp"
#include "write_behind_vfs.hpp"

using namespace ngb::kshim;

namespace {
struct Rig {
    MemVfs mem;
    std::vector<std::string> events;
    Rig() { mem.put_dir("sd"), mem.put_dir("sd/cache"), mem.put_dir("sd/cache/Z"), mem.put_dir("sd/saves"); }
    std::unique_ptr<WriteBehindVfs> make(size_t max = 1u << 20) {
        WriteBehindVfs::Options o;
        o.prefix = "sd/cache";
        o.max_bytes = max;
        o.on_event = [this](const std::string& s) { events.push_back(s); };
        return std::make_unique<WriteBehindVfs>(mem, o);
    }
};
std::string rd(IVfs& v, IVfs::Fd fd, uint64_t off, uint32_t n) {
    std::string s(n, '\0');
    uint32_t got = 0;
    v.read(fd, off, &s[0], n, got);
    s.resize(got);
    return s;
}
bool wr(IVfs& v, IVfs::Fd fd, uint64_t off, const std::string& s) {
    uint32_t put = 0;
    return v.write(fd, off, s.data(), static_cast<uint32_t>(s.size()), put) == VfsError::Ok && put == s.size();
}
}  // namespace

TEST(write_behind) {
    {   // ordering, read-after-write, size, logical stat; the real name appears only at the commit
        Rig r;
        auto w = r.make();
        IVfs::Fd fd = 0;
        CHECK(w->open("sd/cache/Z/a.afs", true, true, true, fd) == VfsError::Ok);
        CHECK(wr(*w, fd, 0, "aaaa") && wr(*w, fd, 4, "bbbb") && wr(*w, fd, 2, "XX"));   // overlap: the later write wins
        CHECK(rd(*w, fd, 0, 8) == "aaXXbbbb");
        uint64_t sz = 0;
        CHECK(w->size(fd, sz) == VfsError::Ok && sz == 8);
        VfsStat st;
        CHECK(w->stat("sd/cache/Z/a.afs", st) == VfsError::Ok && st.size == 8);
        std::string b;
        CHECK(!r.mem.get_file("sd/cache/Z/a.afs", b));   // not visible under the real name yet
        CHECK(w->close(fd) == VfsError::Ok);
        w->flush_all();
        CHECK(r.mem.get_file("sd/cache/Z/a.afs", b) && b == "aaXXbbbb");
        CHECK(!r.mem.get_file("sd/cache/Z/a.afs.ngbwb", b));
        CHECK(w->stats().commits == 1);
    }
    {   // exit flush commits a file whose handle is still open
        Rig r;
        auto w = r.make();
        IVfs::Fd fd = 0;
        w->open("sd/cache/Z/open.ins", true, true, true, fd);
        wr(*w, fd, 0, "keep");
        w->flush_all();
        std::string b;
        CHECK(r.mem.get_file("sd/cache/Z/open.ins", b) && b == "keep");
    }
    {   // overwrite is atomic: the old file stays until the new one is complete
        Rig r;
        r.mem.put_file("sd/cache/Z/o.afs", "old-old");
        auto w = r.make();
        IVfs::Fd fd = 0;
        CHECK(w->open("sd/cache/Z/o.afs", true, true, true, fd) == VfsError::Ok);
        wr(*w, fd, 0, "new");
        std::string b;
        CHECK(r.mem.get_file("sd/cache/Z/o.afs", b) && b == "old-old");
        w->close(fd);
        w->flush_all();
        CHECK(r.mem.get_file("sd/cache/Z/o.afs", b) && b == "new");
    }
    {   // crash: a simulated abort leaves temp files, never a partial real file; the next start sweeps them
        Rig r;
        {
            auto w = r.make();
            IVfs::Fd fd = 0;
            w->open("sd/cache/Z/c.afs", true, true, true, fd);
            wr(*w, fd, 0, "partial");
            w->abort_for_test();
            std::string b;
            CHECK(!r.mem.get_file("sd/cache/Z/c.afs", b));
        }
        std::string b;
        CHECK(!r.mem.get_file("sd/cache/Z/c.afs", b));
        auto w2 = r.make();
        CHECK(!r.mem.get_file("sd/cache/Z/c.afs.ngbwb", b));
        CHECK(!r.events.empty() && r.events.back().find("swept") != std::string::npos);
    }
    {   // delete of a pending path: drained, applied, nothing left behind
        Rig r;
        r.mem.put_file("sd/cache/Z/d.afs", "old");
        auto w = r.make();
        IVfs::Fd fd = 0;
        w->open("sd/cache/Z/d.afs", true, true, true, fd);
        wr(*w, fd, 0, "data");
        CHECK(w->remove("sd/cache/Z/d.afs") == VfsError::Ok);
        VfsStat st;
        CHECK(w->stat("sd/cache/Z/d.afs", st) == VfsError::NotFound);
        w->close(fd);
        w->flush_all();
        std::string b;
        CHECK(!r.mem.get_file("sd/cache/Z/d.afs", b) && !r.mem.get_file("sd/cache/Z/d.afs.ngbwb", b));
    }
    {   // rename of a pending path (closed, then open writer): data arrives under the new name only
        Rig r;
        auto w = r.make();
        IVfs::Fd fd = 0;
        w->open("sd/cache/Z/r1", true, true, true, fd);
        wr(*w, fd, 0, "one");
        w->close(fd);
        CHECK(w->rename("sd/cache/Z/r1", "sd/cache/Z/r2") == VfsError::Ok);
        std::string b;
        CHECK(r.mem.get_file("sd/cache/Z/r2", b) && b == "one" && !r.mem.get_file("sd/cache/Z/r1", b));
        w->open("sd/cache/Z/r3", true, true, true, fd);
        wr(*w, fd, 0, "three");
        CHECK(w->rename("sd/cache/Z/r3", "sd/cache/Z/r4") == VfsError::Ok);
        w->close(fd);
        w->flush_all();
        CHECK(r.mem.get_file("sd/cache/Z/r4", b) && b == "three" && !r.mem.get_file("sd/cache/Z/r3", b));
        CHECK(!r.mem.get_file("sd/cache/Z/r3.ngbwb", b) && !r.mem.get_file("sd/cache/Z/r4.ngbwb", b));
    }
    {   // memory bound
        Rig r;
        auto w = r.make(1024);
        IVfs::Fd fd = 0;
        w->open("sd/cache/Z/big", true, true, true, fd);
        for (int i = 0; i < 200; ++i) CHECK(wr(*w, fd, static_cast<uint64_t>(i) * 512, std::string(512, 'x')));
        w->close(fd);
        w->flush_all();
        CHECK(w->stats().max_queued_bytes <= 1024);
        std::string b;
        CHECK(r.mem.get_file("sd/cache/Z/big", b) && b.size() == 200u * 512);
    }
    {   // a failed queued write: the file never appears, the layer goes write-through, one event
        Rig r;
        r.mem.capacity = 64;
        auto w = r.make();
        IVfs::Fd fd = 0;
        w->open("sd/cache/Z/full", true, true, true, fd);
        wr(*w, fd, 0, std::string(200, 'z'));
        w->close(fd);
        w->flush_all();
        std::string b;
        CHECK(!r.mem.get_file("sd/cache/Z/full", b) && !r.mem.get_file("sd/cache/Z/full.ngbwb", b));
        CHECK(w->stats().write_through && w->stats().failures == 1);
        r.mem.capacity = 1u << 20;
        w->open("sd/cache/Z/after", true, true, true, fd);
        CHECK(fd < 0x40000000u);   // an inner handle: written through
        wr(*w, fd, 0, "ok");
        CHECK(r.mem.get_file("sd/cache/Z/after", b) && b == "ok");   // visible at once
        w->close(fd);
        size_t n = 0;
        for (const std::string& e : r.events) n += e.find("write-through") != std::string::npos;
        CHECK(n == 1);
    }
    {   // listings: the pending file shows under its real name, temp names are hidden; other paths pass through
        Rig r;
        auto w = r.make();
        IVfs::Fd fd = 0;
        w->open("sd/cache/Z/l.afs", true, true, true, fd);
        wr(*w, fd, 0, "12345");
        std::vector<VfsEntry> es;
        CHECK(w->list_dir("sd/cache/Z", es) == VfsError::Ok && es.size() == 1 && es[0].name == "l.afs" && es[0].st.size == 5);
        std::vector<std::string> ns;
        CHECK(w->list_names("sd/cache/Z", ns) == VfsError::Ok && ns.size() == 1 && ns[0] == "l.afs");
        w->close(fd);
        w->flush_all();
        CHECK(w->list_names("sd/cache/Z", ns) == VfsError::Ok && ns.size() == 1);
        IVfs::Fd sfd = 0;   // not under the prefix: synchronous
        CHECK(w->open("sd/saves/s.bin", true, true, true, sfd) == VfsError::Ok && sfd < 0x40000000u);
        wr(*w, sfd, 0, "sv");
        std::string b;
        CHECK(r.mem.get_file("sd/saves/s.bin", b) && b == "sv");
        w->close(sfd);
        // OPEN_IF of an existing file without truncate: synchronous, in place
        r.mem.put_file("sd/cache/Z/ins", "1234");
        CHECK(w->open("sd/cache/Z/ins", true, true, false, sfd) == VfsError::Ok && sfd < 0x40000000u);
        wr(*w, sfd, 0, "99");
        CHECK(r.mem.get_file("sd/cache/Z/ins", b) && b == "9934");
        w->close(sfd);
    }
}
