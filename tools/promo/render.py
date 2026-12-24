#!/usr/bin/env python3
"""Turn a take (record.py + plates.py) into video, frame by frame: panel, screen, click marks, camera moves.
  render.py <take folder> <out.mp4> [--fps 60] [--size 1920x1080] [--cam cam.json] [--from s] [--to s] [--still s out.png]
cam.json: [{"t": 0, "view": "panel"}, {"t": 4, "view": "screen", "ease": 0.8}, {"t": 9, "view": [x, y, w]}]; a view is the panel, the screen, or a box
in panel units (centre x, centre y, width). ffmpeg: $FFMPEG or the PATH."""
import argparse, bisect, json, math, os, shutil, subprocess, sys
import multiprocessing
from PIL import Image, ImageDraw
a = argparse.ArgumentParser(); a.add_argument("take"); a.add_argument("out"); a.add_argument("--fps", type=int, default=60); a.add_argument("--size", default="1920x1080")
a.add_argument("--cam"); a.add_argument("--from", dest="t0", type=float, default=0); a.add_argument("--to", type=float); a.add_argument("--still", type=float); a.add_argument("--jobs", type=int, default=5)
A = a.parse_args(); W, H = map(int, A.size.split("x"))
D = json.load(open(A.take + "/take.json")); P = json.load(open(A.take + "/plates.json")); S = P["scale"]; PW, PH = P["size"]; SX, SY, SW, SH = P["screen"]
BG = (14, 14, 14); COL = {"screen": (47, 216, 255), "hand": (125, 255, 106)}; LIFE = 0.45
cam = json.load(open(A.cam)) if A.cam else [{"t": 0, "view": "panel"}]
def view(v):
    pw, ph = PW / S, PH / S
    if v == "panel": return (pw / 2, ph / 2, max(pw, ph * W / H) * 1.02)
    if v == "screen": return (SX + SW / 2, SY + SH / 2, max(SW, SH * W / H) * 1.04)
    return tuple(v)
def camera(t):
    c = view(cam[0]["view"])
    for k in cam[1:]:
        if t < k["t"]: break
        u = min(1, (t - k["t"]) / k.get("ease", 0.8)); u = u * u * (3 - 2 * u); v = view(k["view"])
        w = math.exp(math.log(c[2]) * (1 - u) + math.log(v[2]) * u)
        f = (c[2] - w) / (c[2] - v[2]) if abs(c[2] - v[2]) > 1e-6 else u          # the centre follows the zoom, so the target does not swing
        c = (c[0] + (v[0] - c[0]) * f, c[1] + (v[1] - c[1]) * f, w)
    return c
marks = []; last = {}
for e in D["events"]:
    if "tap" in e or "move" in e:
        x, y = e.get("tap") or e["move"]; marks.append((e["t"], SX + x / 1280 * SW, SY + y / 800 * SH, "screen"))
    else:
        if "btn" in e: n = e["btn"]
        else:
            st, d1, d2 = e["input"]; kind, ch = st >> 4, (st & 15) + 1
            n = P["names"].get("%s:%d:%d" % ("note" if kind in (8, 9) else "cc", ch, d1)) if (kind == 9 and d2) or kind == 11 else None
        if n not in P["points"] or e["t"] - last.get(n, -9) < 0.06: continue       # our own press comes back as an input event: one mark
        last[n] = e["t"]; marks.append((e["t"], *P["points"][n], "hand"))
ft = [f[0] for f in D["frames"]]; pt = [p[0] for p in P["index"]]
cache = {}
def img(path, size=None):
    if path not in cache:
        if len(cache) > 6: cache.pop(next(iter(cache)))
        cache[path] = Image.open(path).convert("RGB")
    return cache[path]
def put(out, src, x0, y0, x1, y1):             # src over the box x0..y1 of the output, in fractions of a pixel
    X0, Y0, X1, Y1 = max(0, math.ceil(x0)), max(0, math.ceil(y0)), min(W, math.floor(x1)), min(H, math.floor(y1))
    if X1 <= X0 or Y1 <= Y0: return
    kx, ky = src.width / (x1 - x0), src.height / (y1 - y0)
    out.paste(src.resize((X1 - X0, Y1 - Y0), Image.LANCZOS if kx < 1.0 else Image.BICUBIC, box=((X0 - x0) * kx, (Y0 - y0) * ky, min(src.width, (X1 - x0) * kx), min(src.height, (Y1 - y0) * ky))), (X0, Y0))
def frame(t):
    cx, cy, vw = camera(t); k = W / vw; ox, oy = W / 2 - cx * k, H / 2 - cy * k
    key = (round(cx, 4), round(cy, 4), round(vw, 4), max(0, bisect.bisect_right(ft, t) - 1), P["index"][max(0, bisect.bisect_right(pt, t) - 1)][1])
    if cache.get("key") != key:
        o = Image.new("RGB", (W, H), BG)
        put(o, img("%s/plates/%d.png" % (A.take, key[4])), ox, oy, ox + PW / S * k, oy + PH / S * k)
        put(o, img("%s/frames/%06d.jpg" % (A.take, D["frames"][key[3]][1])), ox + SX * k, oy + SY * k, ox + (SX + SW) * k, oy + (SY + SH) * k)
        cache.pop("key", None); cache.pop("base", None); cache["key"], cache["base"] = key, o
    o = cache["base"]; live = [m for m in marks if 0 <= t - m[0] < LIFE]
    if not live: return o
    o = o.copy(); q = 3
    for mt, mx, my, kind in live:
        u = (t - mt) / LIFE; e = 1 - u; r = (10 + 24 * e ** 1.25) * k / 1.75; X, Y = ox + mx * k, oy + my * k; b = int(r + 8)
        l = Image.new("L", (2 * b * q, 2 * b * q), 0); d = ImageDraw.Draw(l); c = b * q; al = int(255 * min(1, 2.2 * e))
        d.ellipse((c - r * q, c - r * q, c + r * q, c + r * q), outline=al, width=max(3, int(3.2 * q * k / 1.75))); rd = 5 * k / 1.75 * q * e; d.ellipse((c - rd, c - rd, c + rd, c + rd), fill=al)
        o.paste(COL[kind], (int(X) - b, int(Y) - b), l.resize((2 * b, 2 * b), Image.LANCZOS))
    return o
def raw(i): return frame(A.t0 + i / A.fps).tobytes()
if A.still is not None: frame(A.still).save(A.out); sys.exit()
end = min(A.to or D["length"], D["length"]); n = int((end - A.t0) * A.fps); ff = os.environ.get("FFMPEG") or shutil.which("ffmpeg")
win = lambda p: subprocess.check_output(["wslpath", "-w", p], text=True).strip() if ff.endswith(".exe") else p
open(A.out, "ab").close(); cmd = [ff, "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "%dx%d" % (W, H), "-r", str(A.fps), "-i", "-"]
if D["audio_start"] is not None: cmd += ["-ss", "%.4f" % max(0, A.t0 - D["audio_start"]), "-itsoffset", "%.4f" % max(0, D["audio_start"] - A.t0), "-i", win(A.take + "/audio.wav"), "-c:a", "aac", "-b:a", "256k"]
cmd += ["-c:v", "libx264", "-preset", "fast", "-crf", "17", "-pix_fmt", "yuv420p", "-movflags", "+faststart", "-t", "%.3f" % (n / A.fps), win(A.out)]
p = subprocess.Popen(cmd, stdin=subprocess.PIPE)
with multiprocessing.get_context("fork").Pool(A.jobs) as pool:
    for b in pool.imap(raw, range(n), chunksize=20): p.stdin.write(b)
p.stdin.close(); sys.exit(p.wait())
