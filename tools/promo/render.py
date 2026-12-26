#!/usr/bin/env python3
"""Turn takes (record.py + plates.py) into video, frame by frame: panel, screen, click marks, camera moves, captions, title cards, sound.
  render.py <film.json> <out.mp4> [--fps 60] [--from s] [--to s] [--still s out.png]
film.json: {"takes": "folder with the take folders", "bed": "loop.wav", "bed_gain": 0.5, "shots": [...]}. A shot is
  {"take": "A", "from": 1, "to": 5, "head": "FILTERS", "text": "one line", "view": "plugin", "cam": [{"t": 3, "view": "panel", "ease": 0.8}], "sound": true}
(t in the take's seconds; sound: the take's own, otherwise the bed) or a card, {"card": "TITLE", "text": "line", "small": "line", "dur": 3, "take": "A", "at": 20}
(that moment of the take, dimmed, behind the words). Views: panel, plugin, screen, {"zoom": [x, y, width]} in the MPC's pixels, or
[centre x, centre y, width] in panel units.
A page at a time: {"list": "SOURCES", "text": "line", "lead": s, "step": s, "tail": s, "take": .., "at": .., "items": [{"head": .., "text": .., "new": true, "pics": [..]}]}: the items come one by one
beside the page and stay. A picture is {"take", "at", "run": true (plays on from there), "for": s (then the next), "rect": [x0, y0, x1, y1] and "mark": the same, outlined, in the MPC's pixels}.
Read, then watch: a shot with a new caption first shows it large over the dimmed first picture, held still, for "read" seconds (its own, or by the number of words;
0: off), then the action runs. "live": true keeps the picture running under the title (the default when the take's own sound runs on). "tail": the last picture stays this long. ffmpeg: $FFMPEG or the PATH."""
import argparse, bisect, json, math, multiprocessing, os, shutil, subprocess, sys, wave
from PIL import Image, ImageDraw, ImageFont, ImageFilter
import numpy as np
a = argparse.ArgumentParser(); a.add_argument("film"); a.add_argument("out"); a.add_argument("--fps", type=int, default=60)
a.add_argument("--from", dest="t0", type=float, default=0); a.add_argument("--to", type=float); a.add_argument("--still", type=float); a.add_argument("--jobs", type=int, default=4)
A = a.parse_args(); W, H, BAR = 1920, 1080, 132; PH = H - BAR            # the picture is above the caption bar
F = json.load(open(A.film)); ROOT = F["takes"]; RATE = 44100
BG = (13, 12, 11); COL = {"screen": (47, 216, 255), "drag": (47, 216, 255), "hand": (125, 255, 106)}; LIFE = 0.45; LAG = 0.09   # the MPC answers a press about this much later
AMBER, CREAM, DIM = (255, 172, 62), (240, 230, 210), (168, 156, 136)
FONTS = [os.environ.get("PROMO_FONTS", "")] + [os.path.expanduser(p) for p in ("~/mpc-vst-dx7/fonts", "~/mpc-vst-airwin2rack/tools/art/fonts")]     # Titillium Web, the MPC's own
def font(size, w="Bold"):
    return ImageFont.truetype(next(p for p in ("%s/TitilliumWeb-%s.ttf" % (d, k) for k in (w, "SemiBold", "Bold") for d in FONTS) if os.path.exists(p)), size)
cache = {}
def img(path):
    if path not in cache:
        old = [k for k in cache if isinstance(k, str)]                       # pictures only (a plate is 15 MB); captions and cards stay
        if len(old) > 5: cache.pop(old[0])
        cache[path] = Image.open(path).convert("RGB")
    return cache[path]
def put(out, src, x0, y0, x1, y1):             # src over the box x0..y1 of the output, in fractions of a pixel
    X0, Y0, X1, Y1 = max(0, math.ceil(x0)), max(0, math.ceil(y0)), min(out.width, math.floor(x1)), min(out.height, math.floor(y1))
    if X1 <= X0 or Y1 <= Y0: return
    kx, ky = src.width / (x1 - x0), src.height / (y1 - y0)
    out.paste(src.resize((X1 - X0, Y1 - Y0), Image.LANCZOS if kx < 1.0 else Image.BICUBIC, box=((X0 - x0) * kx, (Y0 - y0) * ky, min(src.width, (X1 - x0) * kx), min(src.height, (Y1 - y0) * ky))), (X0, Y0))

class Take:
    def __init__(self, name):
        self.dir = os.path.join(ROOT, name); D = json.load(open(self.dir + "/take.json")); P = json.load(open(self.dir + "/plates.json"))
        self.D, self.P, self.S = D, P, P["scale"]; self.pw, self.ph = P["size"][0] / self.S, P["size"][1] / self.S; self.scr = P["screen"]
        self.ft = [f[0] for f in D["frames"]]; self.pt = [p[0] for p in P["index"]]; self.marks = []; self.last = None; last = {}
        SX, SY, SW, SH = self.scr
        for e in D["events"]:
            if "tap" in e or "move" in e:
                x, y = e.get("tap") or e["move"]; self.marks.append((e["t"] + LAG, SX + x / 1280 * SW, SY + y / 800 * SH, "screen" if "tap" in e else "drag")); continue
            if "btn" in e: n, t = e["btn"], e["t"] + LAG
            else:
                st, d1, d2 = e["input"]; kind, ch = st >> 4, (st & 15) + 1; t = e["t"]
                n = P["names"].get("%s:%d:%d" % ("note" if kind in (8, 9) else "cc", ch, d1)) if (kind == 9 and d2) or kind == 11 else None
            if n not in P["points"] or t - last.get(n, -9) < 0.06: continue       # our own press comes back as an input event: one mark
            last[n] = t; self.marks.append((t, *P["points"][n], "hand"))
    def view(self, v):
        SX, SY, SW, SH = self.scr; r = W / PH
        if v == "panel": return (self.pw / 2, self.ph / 2, max(self.pw, self.ph * r) * 1.015)
        if v == "screen": return (SX + SW / 2, SY + SH / 2, max(SW, SH * r) * 1.02)
        if v == "plugin": h = 628 / 800 * SH; return (SX + SW / 2, SY + (110 / 800) * SH + h / 2, max(SW, h * r))
        if isinstance(v, dict): x, y, w = v["zoom"]; return (SX + x / 1280 * SW, SY + y / 800 * SH, w / 1280 * SW)      # in the MPC's own pixels
        return tuple(v)
    def camera(self, shot, t):
        c = self.view(shot.get("view", "plugin"))
        for k in shot.get("cam", []):
            if t < k["t"]: break
            u = min(1, (t - k["t"]) / k.get("ease", 0.8)); u = u * u * u * (u * (6 * u - 15) + 10); v = self.view(k["view"])
            w = math.exp(math.log(c[2]) * (1 - u) + math.log(v[2]) * u)
            f = (c[2] - w) / (c[2] - v[2]) if abs(c[2] - v[2]) > 1e-6 else u          # the centre follows the zoom, so the target does not swing
            c = (c[0] + (v[0] - c[0]) * f, c[1] + (v[1] - c[1]) * f, w)
        return c
    def picture(self, shot, t):
        cx, cy, vw = self.camera(shot, t); k = W / vw; ox, oy = W / 2 - cx * k, PH / 2 - cy * k; SX, SY, SW, SH = self.scr
        key = (cx, cy, vw, max(0, bisect.bisect_right(self.ft, t) - 1), self.P["index"][max(0, bisect.bisect_right(self.pt, t) - 1)][1])
        if self.last is None or self.last[0] != key:
            o = Image.new("RGB", (W, PH), BG)
            if not (ox + SX * k <= 0 and ox + (SX + SW) * k >= W and oy + SY * k <= 0 and oy + (SY + SH) * k >= PH):
                put(o, img("%s/plates/%d.png" % (self.dir, key[4])), ox, oy, ox + self.pw * k, oy + self.ph * k)
            put(o, img("%s/frames/%06d.jpg" % (self.dir, self.D["frames"][key[3]][1])), ox + SX * k, oy + SY * k, ox + (SX + SW) * k, oy + (SY + SH) * k)
            self.last = (key, o)
        o = self.last[1]; live = [m for m in self.marks if 0 <= t - m[0] < LIFE]; drag = [m for m in live if m[3] == "drag"]; live = [m for m in live if m[3] != "drag"] + drag[-1:]     # a drag: one mark, at the finger
        if not live: return o
        o = o.copy(); q = 3; z = min(1.5, max(1.0, k / 1.75))
        for mt, mx, my, kind in live:
            e = 1 - (t - mt) / LIFE; r = (12 + 32 * e ** 1.25) * z; X, Y = ox + mx * k, oy + my * k; b = int(r + 8)
            l = Image.new("L", (2 * b * q, 2 * b * q), 0); d = ImageDraw.Draw(l); c = b * q; al = int(255 * min(1, 2.2 * e))
            d.ellipse((c - r * q, c - r * q, c + r * q, c + r * q), outline=al, width=int(4 * q * z)); rd = 7 * z * q * e; d.ellipse((c - rd, c - rd, c + rd, c + rd), fill=al)
            o.paste(COL[kind], (int(X) - b, int(Y) - b), l.resize((2 * b, 2 * b), Image.LANCZOS))
        return o
takes = {n: Take(n) for n in {s["take"] for s in F["shots"] if "take" in s} | {p["take"] for s in F["shots"] for i in s.get("items", []) for p in i["pics"]}}
FADE = F.get("fade", 0.45); t = 0                                       # shots overlap by this much: the picture and the sound cross over ("fade" in a shot: its own way in)
for i, s in enumerate(F["shots"]):
    q = F["shots"][i - 1]; s["full"] = "card" in s or "list" in s; on = i > 0 and not s["full"] and q.get("take") == s["take"] and q.get("to") == s["from"]      # the same take running on: no fade
    s["same"] = i > 0 and (s.get("head"), s.get("text")) == (q.get("head"), q.get("text"))     # the caption stays
    s["in"] = 0 if on or not i else s.get("fade", FADE); t -= s["in"]; s["start"] = t
    if "list" in s: s["dur"] = s["in"] + s["lead"] + s["step"] * len(s["items"]) + s.get("tail", 0)      # counted from the end of the fade, so that items can sit on the bars of the music
    if not s["full"]:
        s["read"] = 0 if s["same"] else s.get("read", min(4.0, max(2.4, 1.0 + 0.24 * len((s["head"] + " " + s["text"]).split())))); s["after"] = i > 0 and q["full"]; s["read"] += (s["in"] + 0.3 * s["after"]) if s["read"] else 0     # after a card the title waits until the card's own words are gone
        s["hold"] = 0 if s.get("live", bool(on and s.get("sound") and q.get("sound"))) else s["read"]
    t += s["dur"] if s["full"] else s["hold"] + s["to"] - s["from"] + s.get("tail", 0); s["end"] = t
LEN = t
def spaced(d, x, y, text, f, fill, gap):
    for ch in text: d.text((x, y), ch, font=f, fill=fill, anchor="ls"); x += d.textlength(ch, font=f) + gap
    return x - gap
def width(d, text, f, gap): return sum(d.textlength(c, font=f) + gap for c in text) - gap
def card(s, u):
    key = ("card", s["start"])
    if key not in cache:
        p = takes[s["take"]].picture({"view": "plugin"}, s["at"]).resize((W, H)).filter(ImageFilter.GaussianBlur(9)); cache[key] = Image.blend(p, Image.new("RGB", (W, H), BG), 0.74)
    o = cache[key].copy(); d = ImageDraw.Draw(o, "RGBA"); al = int(255 * min(1, u / 0.6)); f = font(150); w = width(d, s["card"], f, 14)
    x = spaced(d, (W - w) / 2, 560, s["card"], f, AMBER + (al,), 14); r = min(1, u / 0.9); r = 190 * (1 - (1 - r) ** 3); d.rectangle((W / 2 - r, 604, W / 2 + r, 608), fill=CREAM + (al,))
    d.text((W / 2, 690), s["text"], font=font(52, "SemiBold"), fill=CREAM + (al,), anchor="ms")
    if s.get("small"): d.text((W / 2, 760), s["small"], font=font(34, "SemiBold"), fill=DIM + (al,), anchor="ms")
    return o
def bar(s):                                     # the caption bar of a shot, drawn once
    key = ("bar", s["head"], s["text"])
    if key not in cache:
        o = Image.new("RGB", (W, BAR), BG); d = ImageDraw.Draw(o); d.rectangle((0, 0, W, 3), fill=(58, 44, 30)); x = spaced(d, 64, 84, s["head"], font(58), AMBER, 4)
        d.rectangle((x + 34, 40, x + 37, 92), fill=(110, 84, 52)); tx = x + 72; size = 40
        while d.textlength(s["text"], font=font(size, "SemiBold")) > W - 56 - tx: size -= 1
        d.text((tx, 79), s["text"], font=font(size, "SemiBold"), fill=CREAM, anchor="ls"); cache[key] = o
    return cache[key]
def words(s, n, e):                              # the left side: heading and the first n items, the last of them e (0..1) in
    key = ("words", s["start"], n)
    if e < 1 or key not in cache:
        o = Image.new("RGB", (LX, H), BG); d = ImageDraw.Draw(o, "RGBA"); size = 84
        while width(d, s["list"], font(size), 6) > LX - 110: size -= 2
        x = spaced(d, 64, 122, s["list"], font(size), AMBER, 6)
        if s.get("new"): d.rounded_rectangle((x + 28, 70, x + 124, 116), 10, fill=AMBER); d.text((x + 76, 105), "NEW", font=font(34), fill=BG, anchor="ms")
        d.text((64, 176), s["text"], font=font(36, "SemiBold"), fill=DIM, anchor="ls"); d.rectangle((64, 202, 264, 205), fill=(110, 84, 52))
        N = len(s["items"]); row = min(150, 830 / N); one = row < 110; col = 64 + max(d.textlength(i["head"], font=font(38)) for i in s["items"]) + 34
        for k, i in enumerate(s["items"][:n]):
            a = e if k == n - 1 else 1; now = k == n - 1; y = 232 + row * k; dx = 26 * (1 - a); al = int(255 * a)
            if now: d.rounded_rectangle((40, y + 4, LX - 24, y + row - 6), 12, fill=(255, 172, 62, int(34 * a)))
            hf = font(38 if one else 50); hy = y + row / 2 + 13 if one else y + 62; d.text((64 + dx, hy), i["head"], font=hf, fill=AMBER + (al,), anchor="ls")
            if i.get("new") and not one:
                bx = 64 + dx + d.textlength(i["head"], font=hf) + 24; d.rounded_rectangle((bx, hy - 34, bx + 78, hy + 2), 8, fill=AMBER + (al,)); d.text((bx + 39, hy - 6), "NEW", font=font(27), fill=BG + (al,), anchor="ms")
            tx, ty, size = (col if one else 64) + dx, hy if one else y + 112, 34 if one else 36
            while d.textlength(i["text"], font=font(size, "SemiBold")) > LX - 44 - tx + dx: size -= 1
            d.text((tx, ty), i["text"], font=font(size, "SemiBold"), fill=CREAM + (al,), anchor="ls")
        if e < 1: return o
        cache[key] = o
    return cache[key]
LX = 850; BX = (LX + 10, 24, W - 30, H - 24)      # the words' width; the box of the page
def page(p, u):                                  # one picture of a list, in its box
    T = takes[p["take"]]; f = T.D["frames"][max(0, bisect.bisect_right(T.ft, p["at"] + (u if p.get("run") else 0)) - 1)][1]; x0, y0, x1, y1 = p.get("rect", (632, 108, 1280, 738)); key = ("page", p["take"], f, x0, y0, x1, str(p.get("mark")))
    if key not in cache:
        for k in [k for k in cache if k[0] == "page"][:-4]: cache.pop(k)
        o = Image.new("RGB", (W - LX, H), BG); k = min((BX[2] - BX[0]) / (x1 - x0), (BX[3] - BX[1]) / (y1 - y0)); w, h = round((x1 - x0) * k), round((y1 - y0) * k); X, Y = BX[0] - LX + (BX[2] - BX[0] - w) // 2, (H - h) // 2
        o.paste(img("%s/frames/%06d.jpg" % (T.dir, f)).resize((w, h), Image.LANCZOS, box=(x0, y0, x1, y1)), (X, Y)); d = ImageDraw.Draw(o); d.rectangle((X - 2, Y - 2, X + w + 1, Y + h + 1), outline=(70, 54, 36), width=2)
        if p.get("mark"):                        # the rest a little darker, a bright outline round the control
            a, b, c, e = p["mark"]; z = [int(v) for v in (X + (a - x0) * k - 6, Y + (b - y0) * k - 6, X + (c - x0) * k + 6, Y + (e - y0) * k + 6)]; m = Image.new("L", o.size, 105); ImageDraw.Draw(m).rounded_rectangle(z, 14, fill=0); m = m.filter(ImageFilter.GaussianBlur(3))
            o.paste(BG, (0, 0), m); ImageDraw.Draw(o).rounded_rectangle(z, 14, outline=COL["screen"], width=5)
        cache[key] = o
    return cache[key]
def listing(s, u):
    v = u - s["in"] - s["lead"]; n = 0 if v < 0 else min(len(s["items"]), int(v / s["step"]) + 1); L = [(-9.0, {k: s[k] for k in ("take", "at", "mark", "rect") if k in s})]
    for k, i in enumerate(s["items"]):
        t = k * s["step"]
        for p in i["pics"]: L.append((t, p)); t += p.get("for", 0)
    j = max(j for j, (t, p) in enumerate(L) if t <= v); o = Image.new("RGB", (W, H), BG); w = v - L[j][0]; p = page(L[j][1], w)
    if j and w < 0.35: p = Image.blend(page(L[j - 1][1], v - L[j - 1][0]), p, soft(w / 0.35))
    o.paste(p, (LX, 0)); o.paste(words(s, n, soft((v - (n - 1) * s["step"]) / 0.4) if n else 1), (0, 0)); return o
def soft(v): v = min(1, max(0, v)); return v * v * (3 - 2 * v)
OUT = 0.5                                        # the large title goes in this time, and the caption bar takes over
def empty():
    if "empty" not in cache: cache["empty"] = Image.new("RGB", (W, BAR), BG); ImageDraw.Draw(cache["empty"]).rectangle((0, 0, W, 3), fill=(58, 44, 30))
    return cache["empty"]
def title(s):                                    # the large title of a shot, drawn once: colours and mask
    key = ("title", s["head"], s["text"])
    if key not in cache:
        l = Image.new("RGB", (W, PH), BG); m = Image.new("L", (W, PH), 0); f = font(128); d, e = ImageDraw.Draw(l), ImageDraw.Draw(m); w = width(d, s["head"], f, 10); y = PH // 2 - 10
        for c, a1, a2 in ((d, AMBER, CREAM), (e, 255, 255)):
            spaced(c, (W - w) / 2, y, s["head"], f, a1, 10); lines, g = [""], font(60, "SemiBold")
            for word in s["text"].split():
                if d.textlength(lines[-1] + " " + word, font=g) > 1560: lines.append("")
                lines[-1] = (lines[-1] + " " + word).strip()
            for n, line in enumerate(lines): c.text((W / 2, y + 100 + 76 * n), line, font=g, fill=a2, anchor="ms")
        cache[key] = (l, m)
    return cache[key]
def shot(s, T):
    u = T - s["start"]
    if "card" in s: return card(s, u)
    if "list" in s: return listing(s, u)
    p = takes[s["take"]].picture(s, s["from"] + min(max(0, u - s["hold"]), s["to"] - s["from"])); o = Image.new("RGB", (W, H), BG); k = soft((s["read"] - u) / OUT) if s["read"] else 0
    if k > 0:
        k *= soft((u - s["in"]) / 0.4) if s["after"] or not s["in"] else 1; l, m = title(s); p = Image.blend(p, Image.new("RGB", p.size, BG), 0.76 * k); p.paste(l, (0, 0), m.point(lambda v: int(v * k)))
    o.paste(p, (0, 0)); o.paste(Image.blend(empty(), bar(s), soft((u - s["read"] + OUT) / OUT)) if s["read"] else bar(s), (0, PH)); return o
def frame(T):
    i = max(j for j, s in enumerate(F["shots"]) if s["start"] <= T or j == 0); s = F["shots"][i]; q = F["shots"][i - 1] if i else None; o = shot(s, T); u = T - s["start"]
    if q and u < s["in"]: o = Image.blend(shot(q, T), o, soft(u / s["in"]))
    if q and not s["full"] and not q["full"] and u < FADE:       # the old caption goes, then the new one comes: never two on top of each other
        v = u / FADE; e = empty()
        o.paste(bar(s) if s["same"] else Image.blend(bar(q), e, soft(2 * v)) if v < 0.5 else e if s["read"] else Image.blend(e, bar(s), soft(2 * v - 1)), (0, PH))
    k = min(1, T / 0.5, max(0, LEN - T) / 0.7)     # up from black, down to black
    return o if k >= 1 else Image.blend(Image.new("RGB", (W, H), (0, 0, 0)), o, k)
def wav(p):
    w = wave.open(p); x = np.frombuffer(w.readframes(w.getnframes()), np.int16).reshape(-1, w.getnchannels()).astype(np.float32) / 32768; assert w.getframerate() == RATE; return x[:, :2]
def sound():
    n = int(LEN * RATE) + 1; own = np.zeros((n, 2), np.float32); cover = np.zeros(n, np.float32)       # cover: how much a take's own sound has taken over from the bed
    for i, s in enumerate(F["shots"]):
        if not s.get("sound"): continue
        a0, T = int((s["start"] + s["hold"]) * RATE), takes[s["take"]]; m = int((s["end"] - s["start"] - s["hold"]) * RATE); b = int((s["from"] - T.D["audio_start"]) * RATE)
        x = wav(T.dir + "/audio.wav"); x = x[max(0, b):max(0, b) + m].copy(); m = min(len(x), n - a0); x = x[:m]; e = np.ones(m, np.float32)
        after = F["shots"][i + 1]["in"] if i + 1 < len(F["shots"]) else 0
        for q, end in ((int(max(0.03, s.get("sound_in", 0.35 if s["hold"] else s["in"] or 0.25)) * RATE), 0), (int(max(0.03, after) * RATE), 1)):
            r = np.sin(np.linspace(0, np.pi / 2, q)); e[:q] *= 1 if end else r
            if end: e[-q:] *= r[::-1]
        own[a0:a0 + m] += x * e[:, None] * s.get("gain", 1.0); cover[a0:a0 + m] = np.maximum(cover[a0:a0 + m], e)
    bed = wav(F["bed"]); bed = np.tile(bed, (n // len(bed) + 1, 1))[:n] * np.sqrt(np.maximum(0, 1 - cover ** 2))[:, None] * F.get("bed_gain", 0.5); m = own + bed
    e = int(1.2 * RATE); m[-e:] *= np.linspace(1, 0, e)[:, None]; m = m[int(A.t0 * RATE):]; m *= min(1, 0.84 / max(1e-6, np.abs(m).max()))
    w = wave.open(A.out + ".wav", "wb"); w.setnchannels(2); w.setsampwidth(2); w.setframerate(RATE); w.writeframes((m * 32767).astype(np.int16).tobytes()); w.close()
def raw(i): return frame(A.t0 + i / A.fps).tobytes()
if os.environ.get("LIST"): print("\n".join("%6.1f %5.1f  %s" % (s["start"], s["end"] - s["start"], s.get("head", s.get("card", s.get("list")))) for s in F["shots"]), "\n%.1f s" % LEN); sys.exit()
if A.still is not None: frame(A.still).save(A.out); sys.exit()
sound(); end = min(A.to or LEN, LEN); n = int((end - A.t0) * A.fps); ff = os.environ.get("FFMPEG") or shutil.which("ffmpeg")
win = lambda p: subprocess.check_output(["wslpath", "-w", p], text=True).strip() if ff.endswith(".exe") else p
open(A.out, "ab").close()
p = subprocess.Popen([ff, "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "%dx%d" % (W, H), "-r", str(A.fps), "-i", "-", "-i", win(A.out + ".wav"), "-c:a", "aac", "-b:a", "256k",
                      "-c:v", "libx264", "-preset", "fast", "-crf", "17", "-pix_fmt", "yuv420p", "-movflags", "+faststart", "-t", "%.3f" % (n / A.fps), win(A.out)], stdin=subprocess.PIPE)
with multiprocessing.get_context("fork").Pool(A.jobs) as pool:
    todo, i = [], 0                                       # at most this many frames (6 MB each) wait for the encoder at once
    while todo or i < n:
        while i < n and len(todo) < A.jobs * 8: todo.append(pool.apply_async(raw, (i,))); i += 1
        p.stdin.write(todo.pop(0).get())
p.stdin.close(); r = p.wait(); os.remove(A.out + ".wav"); print("%.1f s, %d frames" % (LEN, n)); sys.exit(r)
