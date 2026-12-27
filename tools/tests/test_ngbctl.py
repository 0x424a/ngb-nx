"""tools/remote/ngbctl against a fake ngb-remote server (the protocol of src/remote/remote_server.cpp)."""
import contextlib
import importlib.machinery
import importlib.util
import io
import json
import os
import select
import socket
import tempfile
import threading
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(os.path.dirname(HERE), "remote", "ngbctl")
_loader = importlib.machinery.SourceFileLoader("ngbctl", SCRIPT)
_spec = importlib.util.spec_from_loader("ngbctl", _loader)
ngbctl = importlib.util.module_from_spec(_spec)
_loader.exec_module(ngbctl)

TOKEN = "s3cret-Tok3n-9f8e7d"
PNG = b"\x89PNG\r\n\x1a\n" + bytes(range(256)) + b"\n\nIEND\n"


class FakeServer:
    """One client at a time; others get "ERR busy". Records every line received after AUTH."""

    def __init__(self):
        self.lsock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.lsock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.lsock.bind(("127.0.0.1", 0))
        self.lsock.listen(4)
        self.port = self.lsock.getsockname()[1]
        self.lines = []
        self.statuses = ["build=1 renderer=deko3d scene=gameplay fps=30"]
        self.png = PNG            # bytes, b"" for a 0-length frame, None for ERR
        self.logs = "line one\nline two\n\nPNG 5\nERR not a reply\n"
        self.stop = False
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()

    def close(self):
        self.stop = True
        self.thread.join(5)
        self.lsock.close()

    def _run(self):
        while not self.stop:
            r, _, _ = select.select([self.lsock], [], [], 0.05)
            if r:
                c, _ = self.lsock.accept()
                try:
                    self._serve(c)
                finally:
                    c.close()

    def _serve(self, c):
        buf, authed, fails = b"", False, 0
        while not self.stop:
            r, _, _ = select.select([c, self.lsock], [], [], 0.05)
            if self.lsock in r:
                other, _ = self.lsock.accept()
                other.sendall(b"ERR busy\n")
                other.close()
            if c not in r:
                continue
            chunk = c.recv(4096)
            if not chunk:
                return
            buf += chunk
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                words = raw.decode().strip().split()
                if not words:
                    continue
                verb, a = words[0].upper(), words[1:]
                if not authed:
                    if verb == "AUTH" and a == [TOKEN]:
                        authed = True
                        c.sendall(b"OK auth\n")
                        continue
                    fails += 1
                    c.sendall(b"ERR auth\n")
                    if fails >= 3:
                        return
                    continue
                self.lines.append(raw.decode())
                out, close = self._reply(verb, a)
                c.sendall(out)
                if close:
                    return

    def _reply(self, verb, a):
        if verb == "PING":
            return b"PONG\n", False
        if verb == "STATUS":
            s = self.statuses.pop(0) if len(self.statuses) > 1 else self.statuses[0]
            return ("STATUS %s\n" % s).encode(), False
        if verb == "PAD" and len(a) == 2:
            return ("OK pad %s %s\n" % (a[0].upper(), a[1])).encode(), False
        if verb == "PAD_SEQ" and len(a) == 1:
            return ("OK pad_seq %d\n" % len([s for s in a[0].split(";") if s])).encode(), False
        if verb == "LOGS":
            data = self.logs.encode()
            return b"LOGS %d\n" % len(data) + data, False
        if verb == "SCREENSHOT":
            if self.png is None:
                return b"ERR screenshot unavailable\n", False
            return b"PNG %d\n" % len(self.png) + self.png, False
        if verb in ("QUIT", "BYE"):
            return ("OK %s\n" % verb.lower()).encode(), True
        if verb == "SETTING" and a[:1] == ["get"]:
            return ("SETTING %s=1\n" % a[1]).encode(), False
        return ("ERR unknown command %s\n" % verb).encode(), False


class NgbctlTest(unittest.TestCase):
    printed = []   # every stdout/stderr text, checked for the token

    def setUp(self):
        self.srv = FakeServer()
        self.tmp = tempfile.TemporaryDirectory()

    def tearDown(self):
        self.srv.close()
        self.tmp.cleanup()

    def run_cli(self, *argv, token=TOKEN):
        out, err = io.StringIO(), io.StringIO()
        base = ["--host", "127.0.0.1", "--port", str(self.srv.port), "--token", token, "--timeout", "5"]
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = ngbctl.main(base + list(argv))
        NgbctlTest.printed.append(out.getvalue() + err.getvalue())
        self.assertNotIn(TOKEN, out.getvalue() + err.getvalue())
        self.assertNotIn(token, out.getvalue() + err.getvalue())
        return code, out.getvalue(), err.getvalue()

    def test_auth_ok_and_fail(self):
        code, out, _ = self.run_cli("ping")
        self.assertEqual((code, out.strip()), (0, "PONG"))
        code, out, err = self.run_cli("ping", token="wrong-token-123")
        self.assertEqual(code, 1)
        self.assertIn("ERR auth", err)

    def test_token_from_file_and_env(self):
        path = os.path.join(self.tmp.name, "token.txt")
        with open(path, "w") as f:
            f.write("  %s  \nsecond line\n" % TOKEN)
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = ngbctl.main(["--host", "127.0.0.1", "--port", str(self.srv.port), "--token-file", path, "status"])
        self.assertEqual(code, 0)
        self.assertIn("renderer=deko3d", out.getvalue())
        self.assertNotIn(TOKEN, out.getvalue() + err.getvalue())

    def test_pad_and_pad_seq_lines(self):
        code, out, _ = self.run_cli("pad", "A+B", "100")
        self.assertEqual((code, out.strip()), (0, "OK pad A+B 100"))
        code, out, _ = self.run_cli("pad-seq", "A:100;wait:200;B:50")
        self.assertEqual((code, out.strip()), (0, "OK pad_seq 3"))
        self.assertEqual(self.srv.lines, ["PAD A+B 100", "PAD_SEQ A:100;wait:200;B:50"])
        code, _, err = self.run_cli("pad", "A B", "100")   # a space would split the argument
        self.assertEqual(code, 2)
        self.assertIn("without spaces", err)

    def test_logs_framing(self):
        code, out, _ = self.run_cli("logs", "50")
        self.assertEqual(code, 0)
        self.assertEqual(out, self.srv.logs)
        self.assertEqual(self.srv.lines, ["LOGS 50"])

    def test_triage_pulls_logs_saves_them_private_and_runs_ngb_triage(self):
        self.srv.logs = "[kshim error] X: synthetic\nCRASH SIGSEGV at host pc 0x1 after 1.0s\n"
        out_dir = os.path.join(self.tmp.name, "pulled")
        rep = os.path.join(self.tmp.name, "reports")
        code, out, err = self.run_cli("triage", "--out-dir", out_dir, "--report-dir", rep)
        self.assertEqual(code, 0, err)
        self.assertEqual(self.srv.lines, ["LOGS"])
        saved = [n for n in os.listdir(out_dir) if n.startswith("ngb-logs-")]
        self.assertEqual(len(saved), 1)
        self.assertEqual(os.stat(os.path.join(out_dir, saved[0])).st_mode & 0o777, 0o600)
        self.assertEqual(sorted(os.path.splitext(n)[1] for n in os.listdir(rep)), [".md", ".txt"])

    def test_triage_of_local_files_does_not_connect(self):
        path = os.path.join(self.tmp.name, "boot.log")
        with open(path, "w") as fh:
            fh.write("[kshim error] X: synthetic\n")
        code, _, _ = self.run_cli("triage", "--fail-on", "high", path)
        self.assertEqual(code, 1)
        self.assertEqual(self.srv.lines, [])

    def test_logs_frame_then_next_command(self):
        with ngbctl.Conn("127.0.0.1", self.srv.port, TOKEN, 5) as c:
            reply, payload = c.request("LOGS")
            self.assertEqual(reply, "LOGS %d" % len(self.srv.logs))
            self.assertEqual(payload.decode(), self.srv.logs)
            self.assertEqual(c.request("PING"), ("PONG", None))

    def test_screenshot(self):
        path = os.path.join(self.tmp.name, "shot.png")
        code, out, _ = self.run_cli("screenshot", "-o", path)
        self.assertEqual(code, 0)
        with open(path, "rb") as f:
            self.assertEqual(f.read(), PNG)
        self.assertIn("%d bytes" % len(PNG), out)
        self.srv.png = b""
        os.remove(path)
        code, _, err = self.run_cli("screenshot", "-o", path)
        self.assertEqual(code, 1)
        self.assertIn("empty", err)
        self.assertFalse(os.path.exists(path))
        self.srv.png = None
        code, _, err = self.run_cli("screenshot", "-o", path)
        self.assertEqual(code, 1)
        self.assertIn("ERR screenshot unavailable", err)
        self.assertFalse(os.path.exists(path))

    def test_busy(self):
        holder = ngbctl.Conn("127.0.0.1", self.srv.port, TOKEN, 5)
        try:
            code, _, err = self.run_cli("ping")
        finally:
            holder.close()
        self.assertIn(code, (1, 2))
        self.assertIn("busy", err)
        self.assertIn("another client", err)

    def test_connection_refused(self):
        s = socket.socket()
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
        s.close()
        err = io.StringIO()
        with contextlib.redirect_stderr(err), contextlib.redirect_stdout(io.StringIO()):
            code = ngbctl.main(["--host", "127.0.0.1", "--port", str(port), "--token", TOKEN, "ping"])
        self.assertEqual(code, 2)
        self.assertIn("cannot connect", err.getvalue())

    def test_parse_status(self):
        st = ngbctl.parse_status("STATUS a=1 b=x=y junk scene=gameplay")
        self.assertEqual(st, {"a": "1", "b": "x=y", "junk": "", "scene": "gameplay"})

    def write_script(self, steps):
        path = os.path.join(self.tmp.name, "s.json")
        with open(path, "w") as f:
            json.dump({"steps": steps}, f)
        return path

    def test_script(self):
        self.srv.statuses = ["scene=boot fps=0", "scene=boot fps=0",
                             "scene=gameplay fps=30 renderer=deko3d"]
        steps = [
            {"wait_status": {"key": "scene", "equals": "gameplay"}, "timeout_s": 5, "poll_s": 0.05},
            {"press": "A+B", "ms": 100},
            {"screenshot": "title.png"},
            {"assert": {"key": "renderer", "equals": "deko3d"}},
            {"assert": {"key": "fps", "min": 25}},
            {"assert": {"key": "renderer", "equals": "vulkan"}},
            {"raw": "PING"},
        ]
        report = os.path.join(self.tmp.name, "r.json")
        shots = os.path.join(self.tmp.name, "shots")
        code, out, _ = self.run_cli("script", self.write_script(steps), "--report", report, "--out-dir", shots)
        self.assertEqual(code, 1)
        with open(report) as f:
            rep = json.load(f)
        self.assertFalse(rep["ok"])
        self.assertEqual((rep["total"], rep["run"], rep["passed"], rep["failed"], rep["skipped"]), (7, 6, 5, 1, 1))
        self.assertEqual([s["type"] for s in rep["steps"]],
                         ["wait_status", "press", "screenshot", "assert", "assert", "assert"])
        self.assertEqual([s["ok"] for s in rep["steps"]], [True, True, True, True, True, False])
        self.assertEqual([s["index"] for s in rep["steps"]], list(range(6)))
        for s in rep["steps"]:
            self.assertIsInstance(s["elapsed_s"], float)
            self.assertLessEqual(len(s["reply"]), 500)
        self.assertIn("renderer=deko3d != vulkan", rep["steps"][5]["reply"])
        # status changed only after two polls: three STATUS lines before the PAD
        self.assertEqual(self.srv.lines[:4], ["STATUS", "STATUS", "STATUS", "PAD A+B 100"])
        with open(os.path.join(shots, "title.png"), "rb") as f:
            self.assertEqual(f.read(), PNG)
        self.assertNotIn("PING", self.srv.lines)   # stopped at the failed assert
        self.assertIn("FAIL: 5/7", out)

        # --keep-going runs the rest; all-pass script exits 0
        self.srv.lines.clear()
        code, _, _ = self.run_cli("script", self.write_script(steps), "--report", report,
                                  "--out-dir", shots, "--keep-going")
        self.assertEqual(code, 1)
        self.assertIn("PING", self.srv.lines)
        code, out, _ = self.run_cli("script", self.write_script(steps[:5] + [{"logs": 20, "save": "boot.txt"}]),
                                    "--report", report, "--out-dir", shots)
        self.assertEqual(code, 0)
        with open(report) as f:
            self.assertTrue(json.load(f)["ok"])
        with open(os.path.join(shots, "boot.txt")) as f:
            self.assertEqual(f.read(), self.srv.logs)

    def test_script_wait_timeout(self):
        self.srv.statuses = ["scene=boot"]
        steps = [{"wait_status": {"key": "scene", "equals": "gameplay"}, "timeout_s": 0.3, "poll_s": 0.05}]
        code, out, _ = self.run_cli("script", self.write_script(steps), "--out-dir", self.tmp.name)
        self.assertEqual(code, 1)
        self.assertIn("timeout", out)

    def test_token_never_printed(self):
        self.run_cli("raw", "PING")
        self.run_cli("raw", "AUTH " + TOKEN)
        for text in NgbctlTest.printed:
            self.assertNotIn(TOKEN, text)


if __name__ == "__main__":
    unittest.main()
