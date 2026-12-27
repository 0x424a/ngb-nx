#!/usr/bin/env python3 -I
# SPDX-License-Identifier: GPL-3.0-or-later
"""Break a load down from LOAD_TL lines (src/platform/load_timeline.hpp): the harness's --load-tl file, or a console
diag log (any line containing LOAD_TL / LOAD_TL_SUM; the console's own prefix is ignored).

Per load: wall time, guest speed, and where the wall time went (guest CPU, device hold, opens, directory queries, reads,
writes, flip and vblank waits, and the unexplained rest), as ms and as a share. With --slice S the load is also cut into
S-second slices, so a load that starts with a copy burst and ends in CPU shows where the time moves.
The slow-storage model's slept time (mdl=) is listed when present.
usage: load-tl-report.py <file> [--slice S] [--min-ms N]     (--min-ms: skip loads shorter than N wall ms, default 1000)
The input names no game files; keep it under ~/ngb-local anyway.
"""
import os
import re
import sys
import tempfile

_ROOTS = tuple(os.path.realpath(r) for r in (os.path.expanduser("~"), tempfile.gettempdir(), "/tmp", "/Volumes"))  # NOSONAR read-only allow-list

COLS = ("cpu", "hold", "open", "qry", "rd", "wr", "fw", "vw")


def checked_path(p):
    if not isinstance(p, str) or not p.strip() or "\0" in p:
        raise SystemExit("load-tl-report: empty or invalid path")
    rp = os.path.realpath(os.path.expanduser(p))
    if not any(rp == r or rp.startswith(r + os.sep) for r in _ROOTS):
        raise SystemExit("load-tl-report: %s is outside the home, temp and volume folders" % rp)
    return rp


def num(s):
    return float(s) if s else 0.0


def parse_window(line):
    """LOAD_TL load=1 t=.. w=.. g=.. cpu=.. hold=.. gpu=.. fw=.. vw=.. fl=.. op=n/ms q=.. rd=n/ms/KiB bk=.. wr=ms/KiB dec=.. oth=.. [mdl=..]"""
    kv = dict(tok.split("=", 1) for tok in line.split() if "=" in tok)
    try:
        op = kv["op"].split("/")
        rd = kv["rd"].split("/")
        wr = kv["wr"].split("/")
        return {
            "load": int(kv["load"]), "t": num(kv["t"]), "w": num(kv["w"]), "g": num(kv["g"]),
            "cpu": max(0.0, num(kv["cpu"])), "hold": num(kv["hold"]), "fw": num(kv["fw"]), "vw": num(kv["vw"]),
            "opens": num(op[0]), "open": num(op[1]), "qry": num(kv["q"]),
            "reads": num(rd[0]), "rd": num(rd[1]), "rd_kib": num(rd[2]), "bk": num(kv["bk"]),
            "wr": num(wr[0]), "wr_kib": num(wr[1]), "dec": num(kv["dec"]), "oth": num(kv["oth"]),
            "mdl": num(kv["mdl"]) if "mdl" in kv else None,
        }
    except (KeyError, IndexError, ValueError):
        return None


def parse_sum(line):
    m = re.search(r"LOAD_TL_SUM load=(\d+) stage=(\S+) trig=(\S+) t=(\d+) w=(\d+) windows=(\d+)", line)
    return {"load": int(m.group(1)), "stage": m.group(2), "trig": m.group(3), "t": float(m.group(4)),
            "w": float(m.group(5)), "windows": int(m.group(6))} if m else None


def load_file(path):
    wins, sums = [], {}
    with open(checked_path(path), encoding="utf-8", errors="replace") as f:  # NOSONAR validated by checked_path
        for line in f:
            i = line.find("LOAD_TL")
            if i < 0:
                continue
            line = line[i:]
            if line.startswith("LOAD_TL_SUM"):
                s = parse_sum(line)
                if s:
                    sums[s["load"]] = s
            elif line.startswith("LOAD_TL "):
                w = parse_window(line)
                if w:
                    wins.append(w)
    return wins, sums


def breakdown(ws):
    tot = {k: sum(w[k] for w in ws) for k in ("w", "g", "cpu", "hold", "open", "qry", "rd", "wr", "fw", "vw", "oth", "dec", "bk",
                                              "opens", "reads", "rd_kib", "wr_kib")}
    tot["mdl"] = sum(w["mdl"] for w in ws if w["mdl"] is not None) if any(w["mdl"] is not None for w in ws) else None
    return tot


def fmt(tot):
    w = tot["w"] or 1.0
    parts = ["wall %.1fs" % (tot["w"] / 1000), "speed %.0f%%" % (100 * tot["g"] / w)]
    for name in ("cpu", "hold", "open", "qry", "rd", "wr", "fw", "vw", "oth"):
        parts.append("%s %.1fs (%.0f%%)" % (name, tot[name] / 1000, 100 * tot[name] / w))
    return " | ".join(parts)


def main(argv):
    if len(argv) < 2:
        raise SystemExit(__doc__)
    slice_s = 0.0
    min_ms = 1000.0
    path = argv[1]
    i = 2
    while i < len(argv):
        if argv[i] == "--slice" and i + 1 < len(argv):
            slice_s = float(argv[i + 1]); i += 2
        elif argv[i] == "--min-ms" and i + 1 < len(argv):
            min_ms = float(argv[i + 1]); i += 2
        else:
            raise SystemExit("load-tl-report: unknown argument " + argv[i])
    wins, sums = load_file(path)
    loads = {}
    for w in wins:
        loads.setdefault(w["load"], []).append(w)
    if not loads:
        print("no LOAD_TL lines in", path)
        return 1
    grand = []
    for n in sorted(loads):
        ws = loads[n]
        # the window lines of a load include its quiet tail; the SUM line (when present) is the exact total
        tot = breakdown(ws)
        s = sums.get(n)
        if tot["w"] < min_ms:
            continue
        grand.extend(ws)
        head = "load %d%s: " % (n, " stage=%s trig=%s" % (s["stage"], s["trig"]) if s else "")
        print(head + fmt(tot))
        print("    opens %.0f, reads %.0f (%.1f MiB), writes %.1f MiB, decode %.1fs, backend read %.1fs%s" % (
            tot["opens"], tot["reads"], tot["rd_kib"] / 1024, tot["wr_kib"] / 1024, tot["dec"] / 1000, tot["bk"] / 1000,
            "" if tot["mdl"] is None else ", storage model slept %.1fs" % (tot["mdl"] / 1000)))
        if slice_s > 0:
            t0 = ws[0]["t"]
            cur, acc = 0, []
            for w in ws:
                k = int((w["t"] - t0) // (slice_s * 1000))
                if k != cur and acc:
                    print("    +%3.0fs %s" % (cur * slice_s, fmt(breakdown(acc))))
                    acc = []
                cur = k
                acc.append(w)
            if acc:
                print("    +%3.0fs %s" % (cur * slice_s, fmt(breakdown(acc))))
    if grand:
        print("all loads shown: " + fmt(breakdown(grand)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
