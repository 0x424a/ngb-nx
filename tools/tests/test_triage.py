"""tools/triage/ngb-triage on synthetic log snippets (formats of diag_log, boot-ui.log, boot.log and the harness report).

Every value below is made up; nothing here comes from a real run."""
import importlib.machinery
import importlib.util
import os
import stat
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(os.path.dirname(HERE), "triage", "ngb-triage")
_loader = importlib.machinery.SourceFileLoader("ngb_triage", SCRIPT)
_spec = importlib.util.spec_from_loader("ngb_triage", _loader)
nt = importlib.util.module_from_spec(_spec)
_loader.exec_module(nt)


def rules(text, name="x.log"):
    return {f.rule: f for f in nt.merge_for_report(nt.scan_text(text, name))}


def block(t, body=""):
    return "== periodic t=%ds dock=handheld preset=quality overclock=off ==\n%s" % (t, body)


class RuleTests(unittest.TestCase):
    def test_clean_log_has_no_findings(self):
        r = rules(block(60, "ICALL misses=0 not_code=0\nUNSUPPORTED none\nAUDIO underruns=0 clipped=0\n"))
        self.assertEqual(r, {})

    def test_icall_miss_not_code_and_stray_lines(self):
        txt = ("[speed] wall_s=100.0 guest_s=90.0 frames=5000\n"
               "[ngb-rt] icall-miss: no translated function at 0x00001234 (esp 0x00000001); call skipped, eax = 0.\n"
               "[ngb-rt] icall-not-code: indirect call to 0x00000000 outside the title's code range; skipped\n")
        r = rules(txt)
        self.assertEqual(r["icall-miss"].severity, "critical")
        self.assertEqual((r["icall-miss"].t_first, r["icall-miss"].lines), (100.0, [2]))
        self.assertEqual(r["icall-not-code"].lines, [3])

    def test_icall_counters_in_periodic_blocks(self):
        txt = block(60, "ICALL misses=0 not_code=0\n") + block(120, "ICALL misses=4 not_code=2\n") + block(180, "ICALL misses=4 not_code=2\n")
        r = rules(txt)
        self.assertEqual((r["icall-miss"].count, r["icall-miss"].t_first, r["icall-miss"].t_last), (4, 120.0, 120.0))
        self.assertEqual(r["icall-not-code"].count, 2)

    def test_unresolved_stub_lines_and_icall_field(self):
        r = rules("[ngb-rt] RECOMP_STUB: unresolved stub 0x00401000 called; returned 0\n")
        self.assertEqual(r["unresolved-stub"].severity, "critical")
        r = rules("[STUB] unresolved 0x00ABCDEF reached, return 0x00000001 esp 0x00020000\n[STUB] unresolved 0x00ABCDF0 reached, return 0x00000001 esp 0x00020000\n")
        self.assertEqual((r["unresolved-stub"].severity, r["unresolved-stub"].count), ("critical", 2))
        r = rules(block(60, "ICALL misses=0 not_code=0 stubs=3 top=0x1000:2\n"))
        self.assertEqual((r["unresolved-stub"].count, r["unresolved-stub"].severity), (3, "critical"))
        self.assertEqual(rules(block(60, "ICALL misses=0 not_code=0 stubs=0\n")), {})

    def test_harness_report_icall_and_stray(self):
        txt = ("stage=GuestStart end=ok first_unimplemented=- guest_space=1 icall_misses=3 untranslated=0 "
               "console_alias=0 console_stray=7\n")
        r = rules(txt)
        self.assertEqual(r["icall-miss"].count, 3)
        self.assertEqual(r["icall-stray"].count, 7)
        self.assertEqual(r["icall-stray"].severity, "critical")

    def test_window_storm_vs_isolated(self):
        line = "[ngb-rt] console-mem: guest access at 0x%08X is outside the window and the RAM alias; served from a scratch page\n"
        storm = "[speed] wall_s=50.0 guest_s=1.0 frames=1\n" + "".join(line % (i * 4096) for i in range(30))
        self.assertEqual(rules(storm)["window-storm"].severity, "critical")
        self.assertEqual(rules(storm)["window-storm"].count, 30)
        few = "[speed] wall_s=50.0 guest_s=1.0 frames=1\n" + "".join(line % i for i in range(3))
        r = rules(few)
        self.assertNotIn("window-storm", r)
        self.assertEqual(r["window-access"].severity, "medium")

    def test_freeze_from_tick_gap_overlay_and_load(self):
        gap = "TICK t=1000 guest flips 10\nTICK t=2000 guest flips 40\nTICK t=15000 guest flips 50\n"
        f = rules(gap)["freeze"]
        self.assertEqual((f.severity, f.count), ("critical", 1))
        self.assertEqual((f.t_first, f.t_last), (2.0, 15.0))
        paused = "TICK t=1000 guest flips 10\nNGB_HELLO OVERLAY_OPEN\nNGB_HELLO GAME_PAUSE requested=1 parked=0\nTICK t=2000 guest flips 12\nTICK t=30000 guest flips 12\n"
        pr = rules(paused)
        self.assertNotIn("freeze", pr)
        self.assertEqual(pr["freeze-during-overlay"].severity, "medium")
        loading = "TICK t=1000 files opened 10\nTICK t=14000 guest flips 1\n"
        r = rules(loading)
        self.assertNotIn("freeze", r)
        self.assertEqual(r["load-stall"].severity, "high")

    def test_freeze_at_the_tail_when_another_clock_runs_on(self):
        txt = "TICK t=1000 guest flips 10\nNGB_HELLO OC_SAMPLE t_s=1\n" + "TICK t=1500 guest flips 20\n" + "NGB_HELLO OC_SAMPLE t_s=40\n"
        # OC_SAMPLE only carries clock evidence in diag blocks and boot-ui; here it is a block header that does
        txt += block(60)
        self.assertIn("freeze", rules(txt))

    def test_freeze_from_speed_and_guest_clock(self):
        sp = ("[speed] wall_s=10.0 guest_s=9.0 frames=100\n[speed] wall_s=20.0 guest_s=9.0 frames=100\n"
              "[speed] wall_s=30.0 guest_s=9.0 frames=100\n")
        self.assertIn("freeze", rules(sp))
        gc = block(60, "GUEST_CLOCK guest_ms=5000 guest_cpu_ms=1\n") + block(120, "GUEST_CLOCK guest_ms=5000 guest_cpu_ms=1\n")
        self.assertIn("freeze", rules(gc))
        ok = block(60, "GUEST_CLOCK guest_ms=5000 guest_cpu_ms=1\n") + block(120, "GUEST_CLOCK guest_ms=65000 guest_cpu_ms=1\n")
        self.assertNotIn("freeze", rules(ok))

    def test_black_frames_dk_check_and_fallbacks(self):
        txt = ("RENDERER vulkan backend=nwindow-fb\n"
               "NGB_HELLO DK_PRESENT_CHECK result=FAIL size=8x8 reason=\"framebuffer presenter\"\n"
               "NGB_HELLO GFX_BACKEND requested=deko3d fallback=vulkan reason=\"x\" source=settings\n"
               "NGB_HELLO RENDERER kind=deko3d(default) (fallback)\n"
               + block(60, "FRAMES none yet\nRENDER_PHASES none\n"))
        r = rules(txt)
        self.assertEqual(r["dk-present-fail"].severity, "critical")
        self.assertEqual(r["black-screen"].severity, "critical")
        self.assertEqual(r["renderer-fallback"].severity, "critical")
        self.assertEqual(r["renderer-fallback"].count, 3)
        self.assertEqual(rules("RENDERER vulkan backend=nxvk\nDK_PRESENT_CHECK result=PASS size=8x8\n"), {})

    def test_harness_pgraph_counters_and_empty_frames(self):
        txt = ("pgraph: frames=10 written=10 non_empty=0/10 draws=5 triangles=1 clears=0 unimplemented=2 distinct_unimplemented=1 "
               "unsupported_features=3 texture_failures=4 vertex_fetch_failures=5 ring_pushed=1\n")
        r = rules(txt)
        self.assertEqual(r["black-screen"].severity, "critical")
        self.assertEqual(r["texture-failure"].count, 4)
        self.assertEqual(r["vertex-fetch-failure"].count, 5)
        self.assertEqual(r["unsupported-draw"].count, 3)
        self.assertEqual(r["unimplemented-method"].severity, "high")

    def test_kshim_and_unsupported_and_texture_lines(self):
        txt = ("[kshim error] SomeExport: nothing here\n[kshim warn] other: ignored\n"
               + block(60, "UNSUPPORTED mode:2*40 bump*2\n") + block(120, "UNSUPPORTED mode:2*90 bump*2\n")
               + "texture convert failed: format 0x99 unsupported\n")
        r = rules(txt)
        self.assertEqual((r["kshim-error"].severity, r["kshim-error"].count), ("high", 1))
        self.assertEqual(r["unsupported-draw"].count, 92)   # the last cumulative list
        self.assertEqual(r["texture-failure"].severity, "high")

    def test_shader_miss_stall_and_hitch_clusters(self):
        sm = "".join("SHADER_MISS key=%d t=%d.0\n" % (i, 5) for i in range(12))
        self.assertEqual(rules(sm)["shader-miss-burst"].severity, "high")
        one = rules("SHADER_MISS key=1\n")["shader-miss-burst"]
        self.assertEqual(one.severity, "low")
        st = "".join("STALL_EVENT n=%d host_monotonic_ns=1 t_s=%d.5 dur_ms=200 trigger=guest cause=x\n" % (i, 10 + i) for i in range(4))
        self.assertEqual(rules(st)["stall-cluster"].severity, "high")
        hc = "".join("HITCH ms=90.0 t=%d.2 sync_compiles=0\n" % (30 + (i % 3)) for i in range(7))
        self.assertEqual(rules(hc)["hitch-cluster"].severity, "high")
        spread = "".join("HITCH ms=90.0 t=%d.0 sync_compiles=0\n" % (i * 60) for i in range(7))
        self.assertEqual(rules(spread)["hitch-cluster"].severity, "low")

    def test_game_speed_and_under30(self):
        txt = block(60, "GAME_SPEED windows=11 mean_fps=58.0 b<10=0 b<20=0 b<30=1 b<45=2 b<55=0 b>=55=8 idle=0 worst=t1:20.0\n"
                        "UNDER30 cls=all frames=100 m1_pct=90.0 win_under=2 win=11 p99_ms=40.0\n")
        f = rules(txt)["speed-low"]
        self.assertEqual((f.severity, f.t_first), ("high", 60.0))
        self.assertEqual(f.count, 5)
        good = block(60, "GAME_SPEED windows=11 mean_fps=60.0 b<10=0 b<20=0 b<30=0 b<45=0 b<55=0 b>=55=11 idle=0 worst=t1:59.0\n"
                         "UNDER30 cls=all frames=100 m1_pct=99.0 win_under=0 win=11 p99_ms=17.0\n")
        self.assertEqual(rules(good), {})

    def test_audio_rules(self):
        txt = block(60, "AUDIO vp_pace=wall secs=59.0 underruns=3 clipped=2 clipped_blocks=1\n"
                        "APU_VOICES holds=3 holds_given_up=4 trap_lost_ms=12\n")
        r = rules(txt)
        for rule in ("audio-underrun", "audio-clipping", "audio-holds-given-up", "audio-trap-lost"):
            self.assertEqual(r[rule].severity, "medium", rule)
        self.assertEqual(r["audio-holds-given-up"].count, 4)
        self.assertEqual(rules("NGB_HELLO AUDIO_STATS underruns=2 clipped=0\n")["audio-underrun"].count, 2)

    def test_dyn_res_oscillation(self):
        osc = "".join("NGB_HELLO DYN_RES scale=%s ceiling=2.250\nTICK t=%d guest flips %d\n" % (s, 1000 * (i + 1), i)
                      for i, s in enumerate([1.0, 1.5, 1.0, 1.5, 1.0, 1.5, 1.0, 1.5, 1.0, 1.5]))
        f = rules(osc)["dyn-res-oscillation"]
        self.assertEqual(f.severity, "medium")
        steady = "".join("NGB_HELLO DYN_RES scale=%s ceiling=2.250\n" % s for s in (1.0, 1.25, 1.5, 1.75, 2.0))
        self.assertNotIn("dyn-res-oscillation", rules(steady))

    def test_pusher_fallback(self):
        txt = block(60, "PUSHER mode=sync fallbacks=1 fallback_reason=stall runaways=0\n")
        f = rules(txt)["pusher-fallback"]
        self.assertEqual((f.severity, f.count), ("medium", 1))
        self.assertEqual(rules(block(60, "PUSHER mode=async fallbacks=0 fallback_reason=none\n")), {})

    def test_crash_line(self):
        self.assertEqual(rules("CRASH SIGSEGV at host pc 0x1234 after 12.5s\n")["crash"].severity, "critical")

    def test_bundle_sections_keep_separate_clocks(self):
        txt = ("title\n\n===== logs/diag-001.txt =====\n" + block(60, "ICALL misses=1 not_code=0\n") +
               "\n===== boot.log =====\n[speed] wall_s=5.0 guest_s=1.0 frames=1\n[kshim error] X: y\n\n===== end =====\n")
        r = rules(txt, "ngb-logs-1.txt")
        self.assertEqual(r["icall-miss"].source, "ngb-logs-1.txt#logs/diag-001.txt")
        self.assertEqual(r["kshim-error"].source, "ngb-logs-1.txt#boot.log")


class CliTests(unittest.TestCase):
    def run_cli(self, *args):
        return subprocess.run([sys.executable, "-I", SCRIPT] + list(args), capture_output=True, text=True)

    def test_report_files_are_private_and_sorted_by_severity(self):
        with tempfile.TemporaryDirectory() as d:
            log = os.path.join(d, "boot.log")
            with open(log, "w") as fh:
                fh.write("[kshim error] a: b\n[ngb-rt] icall-miss: no translated function at 0x1 (esp 0x2); call skipped, eax = 0.\n")
            out = os.path.join(d, "out")
            p = self.run_cli("--out-dir", out, "--name", "t", log)
            self.assertEqual(p.returncode, 0, p.stderr)
            lines = p.stdout.splitlines()
            self.assertTrue(lines[1].startswith("CRITICAL"), p.stdout)
            self.assertIn("boot.log:2", lines[1])
            for ext in (".md", ".txt"):
                path = os.path.join(out, "triage-t" + ext)
                self.assertEqual(stat.S_IMODE(os.stat(path).st_mode), 0o600)
            with open(os.path.join(out, "triage-t.md")) as fh:
                md = fh.read()
            self.assertIn("**Verdict: CRITICAL.**", md)
            self.assertIn("| critical | icall-miss | 1 |", md)

    def test_fail_on_and_unreadable(self):
        with tempfile.TemporaryDirectory() as d:
            log = os.path.join(d, "a.log")
            with open(log, "w") as fh:
                fh.write("[kshim error] a: b\n")
            self.assertEqual(self.run_cli("--fail-on", "high", log).returncode, 1)
            self.assertEqual(self.run_cli("--fail-on", "critical", log).returncode, 0)
            self.assertEqual(self.run_cli(os.path.join(d, "missing")).returncode, 2)


if __name__ == "__main__":
    unittest.main()
