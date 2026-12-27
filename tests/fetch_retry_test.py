#!/usr/bin/env python3
"""Offline test of src/bin/cd_fetch.py against a stand-in yt_dlp: a refused download is tried again with a fresh link, a hopeless one is not."""
import os, subprocess, sys, tempfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
FAKE = '''
import os
class YoutubeDL:
    def __init__(self, o): self.o = o
    def __enter__(self): return self
    def __exit__(self, *a): return False
    def prepare_filename(self, i): return self.o["outtmpl"]["default"].replace("%(ext)s", "m4a")
    def extract_info(self, url, download):
        n = int(open(os.environ["COUNT"]).read()) + 1
        open(os.environ["COUNT"], "w").write(str(n))
        f = self.prepare_filename(None)
        assert not os.path.exists(f), "a broken part file was left for the next try"
        fails, msg = os.environ["FAIL"].split("|")
        if n <= int(fails):
            open(f, "w").write("half")
            raise Exception("ERROR: " + msg)
        open(f, "w").write("whole")
        return {"duration": 60, "title": "T"}
'''
REFUSED = "unable to download video data: HTTP Error 403: Forbidden"
fails = 0
for name, fail, tries, ok in (("first try works", "0|x", 1, True), ("refused twice", "2|" + REFUSED, 3, True), ("always refused", "99|" + REFUSED, 4, False),
                              ("private", "99|[youtube] x: Private video. Sign in", 1, False), ("removed", "99|[youtube] x: Video unavailable", 1, False)):
    with tempfile.TemporaryDirectory() as d:
        os.mkdir(d + "/lib"); open(d + "/lib/yt_dlp.py", "w").write(FAKE); open(d + "/n", "w").write("0")
        # no waiting between the tries here
        run = "import sys, time, runpy; time.sleep = lambda s: None; sys.argv = sys.argv[1:]; runpy.run_path(sys.argv[0], run_name='__main__')"
        p = subprocess.run([sys.executable, "-c", run, ROOT + "/src/bin/cd_fetch.py", d + "/lib", "u", d + "/rec[1]"], capture_output=True, text=True,
                           env=dict(os.environ, COUNT=d + "/n", FAIL=fail))
        n, last = int(open(d + "/n").read()), (p.stdout.strip().splitlines() or [""])[-1]
        files = sorted(f for f in os.listdir(d) if f.startswith("rec"))
        good = n == tries and last.startswith("OK\t" if ok else "ERROR\t") and files == (["rec[1].m4a"] if ok else []) and p.returncode == (0 if ok else 1)
        if good and ok:
            good = open(d + "/rec[1].m4a").read() == "whole"
        if not good:
            fails += 1
            print("FAIL", name, n, repr(last), files, p.stderr[-300:])
print("FAILED" if fails else "OK    fetch: a refused download is tried again")
sys.exit(1 if fails else 0)
