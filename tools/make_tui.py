#!/usr/bin/env python3
"""Crate Digger's native MPC skin: skins/TUI.json + skins/Q-Links.json + the PNGs they use (the SDK method, docs/SDK-PORTING.md).
Three tabs (PLAY, FILTERS, FIND) in the "rack sampler" look of docs/skin-mockups: off-white faceplate, one main blue LCD per tab, silk-screened
sections, cream / dark grey / pale blue keys with indicator lamps, grey knobs, a horizontal main-volume fader and a stereo level meter.
The art is drawn with tools/mockup_skin.py's primitives; the live parts (LCD text, keys, knobs, results, keyboard) are TUI components bound to
the frozen parameter indices of vst/params.lock. The component shapes are the ones the 1.x skin proved on both devices.
    python3 tools/make_tui.py        # -> skins/   (build-sdk.sh copies it to Plugin Skins/)"""
import math, json, os, shutil, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from PIL import Image, ImageDraw, ImageFilter
import mockup_skin as M
import sources as SRC
from tui_lib import *

ROOT = os.path.dirname(HERE)
OUT = os.path.join(ROOT, "skins")
LOCK = [l.strip() for l in open(os.path.join(ROOT, "vst", "params.lock")) if l.strip()]
S = M.S
TUI_PX = 0.66   # a Label of TUI height h draws text about 0.66 * h pixels tall (measured on the Live III)


def th(px):
    return float(round(px / TUI_PX))


def P(key):
    return "Parameter %d" % LOCK.index(key)


def save(im, name):
    im.save(os.path.join(OUT, name))
    return name


# ---- sprites: small transparent canvases drawn with the mock-up primitives ---------------------------------------------------------------
class Sprite(M.C):
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.im = Image.new("RGBA", (w * S, h * S), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.im, "RGBA")

    def image(self):
        return self.im.resize((self.w, self.h), Image.LANCZOS)


PAD_X, PAD_TOP, PAD_BOT = 14, 26, 14


# ---- the Blender art (tools/blender/cd_panel.py renders build/blender/sample_bg.png and build/blender/parts/*.png; render.sh): used by the pages that have it
BL = {"on": False}
BLDIR = os.path.join(ROOT, "build", "blender")


def bl_part(name, w=None, h=None):
    """A rendered part (2x), as an RGBA image (w x h px, or at its own size / 2)."""
    im = Image.open(os.path.join(BLDIR, "parts", name + ".png")).convert("RGBA")
    return im.resize((w or im.width // 2, h or im.height // 2), Image.LANCZOS)


_FADE = {}


def fade_edge(im, margin=6):
    """A rendered round part with its shadow cut off square at the sprite's edge: fade the alpha to nothing over the last `margin` px, round."""
    k = (im.width, margin)
    if k not in _FADE:
        w = im.width
        m = Image.new("L", (w, w), 0)
        px = m.load()
        c = (w - 1) / 2.0
        for y in range(w):
            for x in range(w):
                d = ((x - c) ** 2 + (y - c) ** 2) ** 0.5
                px[x, y] = int(255 * max(0.0, min(1.0, (w / 2.0 - d) / margin)))
        _FADE[k] = m
    out = im.copy()
    from PIL import ImageChops
    out.putalpha(ImageChops.multiply(out.getchannel("A"), _FADE[k]))
    return out


def bl_key(name, label, color, w, h, size, lamp, toggle):
    """off / on images of a key from the Blender art: the rendered cap with its label drawn on it."""
    sw, sh = w + 2 * PAD_X, h + PAD_TOP + PAD_BOT
    outs = []
    for on in (True, False):
        state = ("lit" if on else "up") if toggle else ("down" if on else "up")
        if not lamp and state == "lit":
            state = "up"
        sp = Sprite(sw, sh)
        base = bl_part("key_%s_%dx%d_%s_%s" % (color, w, h, lamp or "none", state), sw * S, sh * S)
        sp.im.alpha_composite(base)
        sp.d = ImageDraw.Draw(sp.im, "RGBA")
        txt = label.split("/")[1 if (on and "/" in label) else 0]      # "DISABLED/ENABLED": the lit key reads ENABLED
        sp.t((sw / 2, PAD_TOP + h / 2 + (3 if state == "down" else 1)), txt, size, M.KEYCOL[color][3], "mm", "b")
        outs.append(save(sp.image(), "key_%s_%s.png" % (name, "on" if on else "off")))
    return outs[0], outs[1], sw, sh


def key_images(name, label, color, w, h, size=13, lamp=None, toggle=False):
    """off / on images of a key. A toggle's on image is the lit key (lamp glowing); a trigger's is the pressed key. Returns (on, off, sw, sh)."""
    if BL["on"]:
        return bl_key(name, label, color, w, h, size, lamp, toggle)
    sw, sh = w + 2 * PAD_X, h + PAD_TOP + PAD_BOT
    outs = []
    for on in (True, False):
        sp = Sprite(sw, sh)
        M.key(sp, sw / 2, PAD_TOP + h / 2, w, h, label, color, lit=(on and toggle), size=size, lamp=lamp)
        if on and not toggle:
            sp.r((sw / 2 - w / 2 + 1, PAD_TOP + 1, sw / 2 + w / 2 - 1, PAD_TOP + h - 3), 4, fill=(0, 0, 0, 52))
        outs.append(save(sp.image(), "key_%s_%s.png" % (name, "on" if on else "off")))
    return outs[0], outs[1], sw, sh


DEFS, DEFKEYS = [], set()


def add_def(key, value):
    if key not in DEFKEYS:
        DEFKEYS.add(key)
        DEFS.append({"key": key, "value": value})


def trig_def(key, on, off, sw, sh):
    """A key as the 1.x skin built it: Mouse Down selects the Q-Link, Enter toggles; a Button inside shows the state."""
    add_def(key, component([entry("Button", "Button", {"version": 1, "onImage": on, "offImage": off, "buttonId": 1, "numButtonsInGroup": 1, "handleName": "Data"},
                                  "0 0 %d %d" % (sw, sh))],
                           actions=[act("Mouse Down", "Q-Link"), act("Enter Pressed", "Toggle Switch")]))


def tap_def(key, img, w, h):
    add_def(key, component([entry("Button", "Button", {"version": 1, "onImage": img, "offImage": img, "buttonId": 1, "numButtonsInGroup": 1, "handleName": "Data"},
                                  "0 0 %d %d" % (w, h))], actions=[act("Enter Pressed", "Toggle Switch")]))


class Page:
    def __init__(self, name, fn):
        self.name, self.fn = name, fn
        self.kids, self.groups, self.qrows = [], [], []

    def key(self, param, label, color, cx, cy, w, h, size=13, lamp=None, toggle=False, ind=None, nm=None):
        nm = nm or "%s_%s" % (param, label.replace(" ", "").replace("◄", "L").replace("►", "R").replace("▶", "P").replace("❚", "").replace("■", "S"))
        nm = "".join(ch if ch.isalnum() or ch == "_" else "" for ch in nm) + "_%dx%d" % (w, h)
        on, off, sw, sh = key_images(nm, label, color, w, h, size=size, lamp=lamp, toggle=toggle)
        trig_def("cd_" + nm, on, off, sw, sh)
        self.kids.append(entry(label or param, "cd_" + nm, {"version": 1, "handleName": "Data"}, "%d %d %d %d" % (cx - sw / 2, cy - PAD_TOP - h / 2, sw, sh),
                               remap=P(param), focus="Yes", ind=ind))

    def pad(self, param, num, ring, cx, cy, sel_index=None, size=124, tag=""):
        """A drum pad from the Blender art: the pad and its light ring (up / pressed), the number on it; the selected pad's amber ring is an
        overlay shown while pad_sel is this pad."""
        nm = "pad_%s_bl%s" % (param, tag)
        outs = []
        for state in ("down", "up"):
            sp = Sprite(size, size)
            sp.im.alpha_composite(bl_part("pad_%s" % state, size * S, size * S))
            sp.d = ImageDraw.Draw(sp.im, "RGBA")
            sp.t((size / 2, size / 2 + (2 if state == "down" else 0)), num, 28, (236, 232, 222), "mm", "b")
            outs.append(save(sp.image(), nm + "_%s.png" % state))
        if sel_index is not None:
            # the selected pad's amber halo sits UNDER the pad: an image on top of it takes the touches (the selected pad could not be tapped again)
            hs = size
            img = save(bl_part("pad_sel", hs, hs), "pad_sel%s.png" % tag)
            self.kids.append(entry("sel_%s" % param, "Image", {"version": 2, "imageType": "Regular", "colour": "0", "image": img},
                                   "%d %d %d %d" % (cx - hs / 2, cy - hs / 2, hs, hs), ind=["IndexedEnabling/%d/8/%s" % (sel_index, P("pad_sel"))]))
        trig_def("cd_" + nm, outs[0], outs[1], size, size)
        self.kids.append(entry(nm, "cd_" + nm, {"version": 1, "handleName": "Data"}, "%d %d %d %d" % (cx - size / 2, cy - size / 2, size, size), remap=P(param), focus="Yes"))

    def lamp(self, param, cx, cy, strip=None):
        """A small round lamp bound to a toggle (not a touch target): two frames, off then on. strip: a saved 20 x 40 strip of another look."""
        st = Image.new("RGBA", (20, 40), (0, 0, 0, 0))
        st.alpha_composite(bl_part("lamp_off", 20, 20), (0, 0))
        st.alpha_composite(bl_part("lamp_on", 20, 20), (0, 20))
        img = strip or save(st, "lamp_strip.png")
        self.kids.append(entry("lamp_" + param, "Image", {"version": 2, "imageType": "FilmStrip", "colour": "0", "image": img, "numFrames": 2, "handleName": "Data"},
                               "%d %d 20 20" % (cx - 10, cy - 10), remap=P(param)))

    WAVE = (692, 93, 5, 130, 104)      # the waveform on the LCD: x, y, column width, height, columns (CrateDiggerPlugin.cpp, cd::ENV_COLS)

    def wave(self, ink=None, strip=34, tag=""):
        """The analysed record's waveform on the LCD's spare space: a column per wf_N param (frame = zone * 16 + height; zone 0 outside the pads,
        1 in a pad, 2 in the selected pad); a slider on the arm over it (touch to pick where in the record, the needle seeks once it rests) whose
        thumb is the playhead."""
        x0, y0, cw, ch, n = self.WAVE
        cols = Image.new("RGBA", (cw, ch * 48), (0, 0, 0, 0))
        ink = ink or [(32, 98, 38), (6, 40, 14), (150, 62, 0)]
        for f in range(48):
            zone, h = divmod(f, 16)
            fr = Image.new("RGBA", (cw * 4, ch * 4), (0, 0, 0, 0))
            d = ImageDraw.Draw(fr)
            half = max(2, int(round(h / 15.0 * (ch / 2 - 4) * 4)))
            d.rounded_rectangle([cw * 4 * 0.12, ch * 2 - half, cw * 4 * 0.88, ch * 2 + half], radius=cw * 4 * 0.3, fill=ink[zone] + (255,))
            cols.alpha_composite(fr.resize((cw, ch), Image.LANCZOS), (0, f * ch))
        img = save(cols, "wave_cols%s.png" % tag)
        for i in range(n):
            self.kids.append(entry("wave %d" % i, "Image", {"version": 2, "imageType": "FilmStrip", "colour": "0", "image": img, "numFrames": 48, "handleName": "Data"},
                                   "%d %d %d %d" % (x0 + i * cw, y0, cw, ch), remap=P("wf_%d" % i)))
        th = Image.new("RGBA", (12, ch * 2), (0, 0, 0, 0))
        dd = ImageDraw.Draw(th)
        dd.rectangle([2, 0, 9, ch * 2], fill=(255, 90, 30, 60))
        dd.rectangle([5, 0, 6, ch * 2], fill=(255, 245, 235, 255))
        th = th.resize((6, ch), Image.LANCZOS)
        thumb = save(th, "wave_playhead%s.png" % tag)
        add_def("cd_wavepick" + tag, component([entry("pick", "Slider", {"version": 3, "sliderType": "TrackAndThumb", "direction": "Horizontal", "thumbImage": thumb,
                                                                  "thumbTrackVisible": False, "revealedImage": "", "handleName": "Data"}, "0 0 %d %d" % (cw * n, ch))],
                                          actions=[act("Mouse Down", "Q-Link")], background=bg("00000000")))
        self.kids.append(entry("wave pick", "cd_wavepick" + tag, {"version": 1, "handleName": "Data"}, "%d %d %d %d" % (x0, y0, cw * n, ch), remap=P("arm"), focus="Yes"))
        # a tap anywhere on the upper part of the waveform picks that place (a slider only follows a drag); the strip along the bottom is left to
        # the slider, which scrubs. 52 slices, each a momentary key of its own.
        touch = save(Image.new("RGBA", (8, 8), (0, 0, 0, 4)), "touch.png")
        sw_ = cw * n // 52
        tap_def("cd_wavetap" + tag, touch, sw_, ch - strip)
        for k in range(52):
            self.kids.append(entry("wave tap %d" % k, "cd_wavetap" + tag, {"version": 1, "handleName": "Data"}, "%d %d %d %d" % (x0 + k * sw_, y0, sw_, ch - strip),
                                   remap=P("wp_%d" % k)))

    def lcd_text(self, key, x, y, w, size=16, h=None, just="left verticallyCentred", handle="Data", colour="ff0a2410"):
        h = h or int(size * 1.5)
        e = label("Value", "%d %d %d %d" % (x, y - h / 2, w, h), remap=[("Data", P(key)), ("Text", P(key))] if handle == "Text" else P(key),
                  just=just, colour=colour, style="SemiBold", case="Original", h=th(size))
        if handle == "Text":
            e["componentData"]["data"]["handleName"] = "Text"
        self.kids.append(e)

    def qgroup(self, rect, keys):
        self.groups.append("%d %d %d %d" % (rect[0], rect[1], rect[2] - rect[0], rect[3] - rect[1]))
        self.qrows.append(keys)

    def tab(self, bgfile):
        kids = [entry("bg", "Image", {"version": 2, "imageType": "Regular", "colour": "0", "image": bgfile}, "0 0 1280 628")] + self.kids
        return {"version": 1, "tabName": self.name, "fnKeyIndex": self.fn, "fnKeySubIndex": 0,
                "componentDefinition": component(kids, background=bg("ff1a1a1a")), "qlinkBoundsData": self.groups}


# ---- the master section: main volume (a horizontal fader) and the stereo level meter, on every tab ---------------------------------------
GAIN_X, GAIN_Y, GAIN_W, GAIN_H = 760, 22, 240, 44
LEV_X, LEV_Y, LEV_W, LEV_H = 1068, 24, 160, 16


def master_bg(c):
    c.r((700, 6, 1240, 78), 4, fill=M.PUTTY_PANEL)
    c.t((718, 42), "GAIN", 10, M.INK, "lm", "b")
    c.t((1016, 42), "LEVEL", 9, M.INK, "lm", "b")
    c.t((1062, 30), "L", 9, M.INK)
    c.t((1062, 52), "R", 9, M.INK)


def gain_strip(frames=64):
    strip = Image.new("RGBA", (GAIN_W, GAIN_H * frames), (0, 0, 0, 0))
    if BL["on"]:   # the slot and scale are in the background: the strip is the cap alone
        cap = bl_part("gaincap", 26, 44).crop((0, 2, 26, 44))      # the slot is 20 px down the strip, the cap's centre 22 down its sprite
        for f in range(frames):
            strip.alpha_composite(cap, (int(round(20 + f / (frames - 1) * 200 - 13)), f * GAIN_H))
        return save(strip, "gain_strip_b.png"), frames
    for f in range(frames):
        sp = Sprite(GAIN_W, GAIN_H)
        g = f / (frames - 1)
        sp.r((20, 16, 220, 24), 3, fill=(20, 20, 22), outline=(60, 60, 62), width=1)
        for i in range(21):
            sp.line([(22 + i * 9.5, 30), (22 + i * 9.5, 35 if i % 5 == 0 else 32)], M.INK, 1)
        cx = 20 + g * 200
        sp.shadow((cx - 8, 6, cx + 8, 34), 2, 2, 2, 140)
        M.vgrad(sp, (cx - 8, 6, cx + 8, 34), (236, 236, 232), (170, 170, 166), 2)
        sp.r((cx - 8, 6, cx + 8, 34), 2, outline=(60, 60, 58), width=1)
        sp.line([(cx, 8), (cx, 32)], (40, 40, 40), 2)
        strip.paste(sp.image(), (0, f * GAIN_H))
    return save(strip, "gain_strip.png"), frames


def level_strip():
    frames = 11
    strip = Image.new("RGBA", (LEV_W, LEV_H * frames), (0, 0, 0, 0))
    if BL["on"]:
        segs = {k: bl_part("seg_" + k, 16, 14) for k in ("off", "green", "amber", "red")}
        for f in range(frames):
            for i in range(10):
                k = "off" if i >= f else ("red" if i == 9 else ("amber" if i >= 7 else "green"))
                strip.alpha_composite(segs[k], (8 + i * 15 - 8, f * LEV_H + 8 - 7))
        return save(strip, "level_strip_b.png"), frames
    for f in range(frames):
        sp = Sprite(LEV_W, LEV_H)
        for i in range(10):
            col = (255, 60, 40) if i == 9 else ((255, 190, 40) if i >= 7 else (70, 230, 120))
            x, y = 8 + i * 15, 8
            if i < f:
                M.glow(sp, x, y, 7, col, 130)
            sp.r((x - 6, y - 5, x + 6, y + 5), 2, fill=col if i < f else tuple(v // 4 for v in col), outline=(40, 40, 40), width=1)
        strip.paste(sp.image(), (0, f * LEV_H))
    return save(strip, "level_strip.png"), frames


def add_master(p):
    gname, gframes = gain_strip()
    add_def("cd_gain_b" if BL["on"] else "cd_gain", component([entry("Slider", "Knob", {"version": 3, "knobType": "FilmStrip", "filmStrip": gname, "numFrames": gframes, "invert": False,
                                                          "dragOrientation": "Horizontal", "handleName": "Data"}, "0 0 %d %d" % (GAIN_W, GAIN_H))],
                                 actions=[act("Mouse Down", "Q-Link"), act("Double Click", "Show Overlay", "knob overlay"), act("Enter Pressed", "Show Overlay", "knob overlay")],
                                 background=bg("00000000")))
    p.kids.append(entry("gain", "cd_gain_b" if BL["on"] else "cd_gain", {"version": 1, "handleName": "Data"}, "%d %d %d %d" % (GAIN_X, GAIN_Y, GAIN_W, GAIN_H), remap=P("gain"), focus="Yes"))
    lname, lframes = level_strip()
    for key, y in (("level_l", LEV_Y + 0), ("level_r", LEV_Y + 22)):
        p.kids.append(entry(key, "Image", {"version": 2, "imageType": "FilmStrip", "colour": "0", "image": lname, "numFrames": lframes, "handleName": "Data"},
                            "%d %d %d %d" % (LEV_X, y, LEV_W, LEV_H), remap=P(key)))


def lamp_strip(name, frames_spec):
    """An 11-frame Image strip for a 0..10 parameter: frames_spec[state] = (r, g, b) lit colour or None (dark); 40 x 16 per frame."""
    strip = Image.new("RGBA", (40, 16 * 11), (0, 0, 0, 0))
    if BL["on"]:      # the Blender bars: lit in the state's colour, dark otherwise
        names = {(70, 230, 120): "green", (255, 176, 40): "amber", (255, 60, 40): "red"}
        for f in range(11):
            col = frames_spec.get(f)
            strip.alpha_composite(bl_part("bar_%s_%s" % (names[col or frames_spec["dark"]], "on" if col else "off"), 32, 12), (4, f * 16 + 2))
        return save(strip, name)
    for f in range(11):
        sp = Sprite(40, 16)
        col = frames_spec.get(f)
        base = frames_spec["dark"]
        if col:
            M.glow(sp, 20, 8, 10, col, 190)
        sp.d.rectangle([11 * S, 6.5 * S, 29 * S, 10 * S], fill=tuple(min(255, v + 30) for v in col) if col else tuple(v // 4 for v in base) + (200,))
        strip.paste(sp.image(), (0, f * 16))
    return save(strip, name)


def add_lamp(p, key, name, spec, cx, y):
    p.kids.append(entry(name, "Image", {"version": 2, "imageType": "FilmStrip", "colour": "0", "image": lamp_strip(name + ".png", spec), "numFrames": 11, "handleName": "Data"},
                        "%d %d 40 16" % (cx - 20, y), remap=P(key)))


# ---- knobs -------------------------------------------------------------------------------------------------------------------------------------
KNOBS = {}


def knob_def(r, big=True):
    size = int(round((r + 8) * 2))
    name = ("cdkb%d" if BL["on"] else "cdk%d") % r
    if name not in KNOBS:
        strip = Image.new("RGBA", (size, size * 64), (0, 0, 0, 0))
        for f in range(64):
            if BL["on"]:
                strip.paste(fade_edge(bl_part("knob%d_%02d" % (r, f), size, size)), (0, f * size))
                continue
            sp = Sprite(size, size)
            M.knob(sp, size / 2, size / 2, r, f / 63.0, None, big=big, ruler=False)
            strip.paste(sp.image(), (0, f * size))
        save(strip, name + ".png")
        KNOBS[name] = size
        add_def(name, component([entry("knob", "Knob", {"version": 3, "knobType": "FilmStrip", "filmStrip": name + ".png", "numFrames": 64, "invert": False,
                                                       "dragOrientation": "Vertical", "handleName": "Data"}, "0 0 %d %d" % (size, size))],
                                actions=[act("Mouse Down", "Q-Link"), act("Double Click", "Show Overlay", "knob overlay"), act("Enter Pressed", "Show Overlay", "knob overlay")],
                                background=bg("00000000")))
    return name, KNOBS[name]


def add_knob(p, param, cx, cy, r):
    name, size = knob_def(r)
    p.kids.append(entry(param, name, {"version": 1, "handleName": "Data"}, "%d %d %d %d" % (cx - size // 2, cy - size // 2, size, size), remap=P(param), focus="Yes"))


def arrow(p, param, ch, cx, cy, w=36, h=28, size=12, pad=8):
    """A ◄ / ► key; the touch area is the key plus a small pad, so neighbours never overlap."""
    nm = "arrow_%s" % param
    if BL["on"]:      # the Blender key, cropped to its own footprint (the touch areas of neighbours must not overlap)
        sw, sh = w + 2 * PAD_X, h + PAD_TOP + PAD_BOT
        imgs = []
        for state in ("down", "up"):
            sp = Sprite(sw, sh)
            sp.im.alpha_composite(bl_part("key_cream_%dx%d_none_%s" % (w, h, state), sw * S, sh * S))
            sp.d = ImageDraw.Draw(sp.im, "RGBA")
            sp.t((sw / 2, PAD_TOP + h / 2 + (3 if state == "down" else 1)), ch, size, M.KEYCOL["cream"][3], "mm", "b")
            imgs.append(save(sp.image().crop((PAD_X - 4, PAD_TOP - 4, PAD_X + w + 4, PAD_TOP + h + 10)), "%s_%s.png" % (nm, state)))
        cw, chh = w + 8, h + 14
        trig_def("cd_" + nm, imgs[0], imgs[1], cw, chh)
        p.kids.append(entry(nm, "cd_" + nm, {"version": 1, "handleName": "Data"}, "%d %d %d %d" % (cx - cw / 2, cy - h / 2 - 4, cw, chh), remap=P(param)))
        return
    sp = Sprite(w + 2 * pad, h + 2 * pad)
    M.key(sp, sp.w / 2, sp.h / 2, w, h, ch, "cream", size=size, lamp=None)
    img = save(sp.image(), nm + ".png")
    tap_def("cd_" + nm, img, sp.w, sp.h)
    p.kids.append(entry(nm, "cd_" + nm, {"version": 1, "handleName": "Data"}, "%d %d %d %d" % (cx - sp.w / 2, cy - sp.h / 2, sp.w, sp.h), remap=P(param)))


# ---- shared page art ---------------------------------------------------------------------------------------------------------------------------
def base_canvas(tabname):
    c = M.C()
    M.header(c, tabname)   # draws the wordmark, badge and (static) master; the master is repainted below without its moving parts
    c.r((700, 6, 1240, 78), 4, fill=M.PLATE)   # clear the mock-up's master, then draw the empty one
    master_bg(c)
    return c


def lcd_frame(c, box):
    M.lcd(c, box)


def lcd_header_static(c, x0, y0, x1):
    """The readouts every tab shows on its LCD: NOW (big) with TIME at the top right, then STATUS (roomy) and SEARCH."""
    M.lt(c, (x0, 116), "NOW", 13, dim=True)
    M.lt(c, (1010, 116), "TIME", 13, dim=True)
    M.lt(c, (x0, 156), "STATUS", 13, dim=True)
    M.lt(c, (676, 156), "SEARCH", 13, dim=True)
    c.d.rectangle([x0 * S, 176 * S, (x1 + 2) * S, 178 * S], fill=M.LCD_DIM)


def lcd_header_live(p, x0, y0, x1):
    p.lcd_text("now_playing", x0 + 66, 114, 780, size=30, h=44)
    p.lcd_text("time", 1066, 114, 146, size=26, h=40)
    p.lcd_text("status", x0 + 74, 156, 520, size=22, h=32)
    p.lcd_text("search_status", 676 + 84, 156, x1 - 676 - 84, size=22, h=32)


def row_def(w, h):
    """A result row: a touch area with the LCD text; the playing row (value 1) gets a lighter bar."""
    key = "cd_row%dx%d" % (w, h)
    if key not in DEFKEYS:
        on = Sprite(w, h)
        if BL["on"]:       # a light band with a dark edge, over the green display
            on.r((0, 0, w - 1, h - 1), 4, fill=(214, 255, 206, 110))
            on.r((0, 0, w - 1, h - 1), 4, outline=(18, 60, 26, 210), width=2)
        else:
            on.r((0, 0, w - 1, h - 1), 4, fill=(96, 176, 80))
            on.r((0, 0, w - 1, h - 1), 4, outline=(18, 60, 26), width=2)
        offs = Sprite(w, h)
        add_def(key, component([
            entry("Button", "Button", {"version": 1, "onImage": save(on.image(), "row_on.png"), "offImage": save(offs.image(), "row_off.png"),
                                       "buttonId": 1, "numButtonsInGroup": 1, "handleName": "Data"}, "0 0 %d %d" % (w, h)),
            entry("Value", "Label", {"version": 1, "textStyle": text_style(h=th(19), colour="ff0a2410", just="left verticallyCentred", case="Original"),
                                     "type": "Value", "handleName": "Data"}, "10 0 %d %d" % (w - 14, h)),
        ], actions=[act("Mouse Down", "Toggle Switch"), act("Enter Pressed", "Toggle Switch")]))
    return key


class NullCanvas:
    """On a Blender page the background is already drawn: the page functions keep their art calls, which land on a scratch canvas
    that is thrown away; .bg is the real background (main() takes it)."""
    def __init__(self, im):
        self.bg = im
        self._scratch = M.C()

    def __getattr__(self, n):
        return getattr(self._scratch, n)


def page_canvas(name):
    """The page's drawn canvas, or (BL on) the Blender background with a canvas that ignores drawing. BL stays on while the page is built."""
    f = os.path.join(BLDIR, "%s_bg.png" % name.lower())
    if os.path.exists(f) and os.path.isdir(os.path.join(BLDIR, "parts")) and "--no-blender" not in sys.argv:
        BL["on"] = True
        return NullCanvas(Image.open(f).convert("RGB"))
    BL["on"] = False
    return base_canvas(name)


# ---- PLAY ----------------------------------------------------------------------------------------------------------------------------------------
def build_play():
    c = page_canvas("PLAY")
    p = Page("PLAY", 0)
    M.lcd(c, (40, 82, 1240, 440))
    lcd_header_static(c, 66, 112, 1212)
    lcd_header_live(p, 66, 112, 1212)
    w, h = 570, 56
    rk = row_def(w, h)
    for i in range(8):
        col, row = i // 4, i % 4
        x0, y0 = 66 + col * 590, 190 + row * 61
        p.kids.append(entry("result %d" % (i + 1), rk, {"version": 1, "handleName": "Data"}, "%d %d %d %d" % (x0 - 6, y0, w, h), remap=P("result_%d" % (i + 1)),
                            focus="Yes" if i == 0 else "No"))
    GREEN, AMBER, RED = (70, 230, 120), (255, 176, 40), (255, 60, 40)
    M.brushed(c, (40, 456, 780, 614))
    M.bracket(c, 60, 760, 474, "TRANSPORT")
    keys = [("rewind_15", "◄◄", "BACK 15 S", 20, False), ("play_pause", "▶ ❚❚", "PLAY / PAUSE", 18, False), ("stop", "■", "STOP", 20, False),
            ("forward_15", "►►", "FORWARD 15 S", 20, False), ("transport_sync", "SYNC", "WAIT FOR MPC PLAY", 14, True)]
    for i, (param, lab, cap, size, tog) in enumerate(keys):
        cx = 120 + i * 140
        p.key(param, lab, "cream", cx, 540, 110, 62, size=size, lamp="amber" if tog else None, toggle=tog)
        c.t((cx, 584), cap, 9, M.INK)
    # status lamps from play_state: PLAY green while streaming, amber while paused / buffering; STOP red while stopped
    add_lamp(p, "play_state", "lamp_play", {"dark": GREEN, 1: GREEN, 2: AMBER, 3: AMBER}, 260, 497)
    add_lamp(p, "play_state", "lamp_stop", {"dark": RED, 0: RED}, 400, 497)
    M.brushed(c, (796, 456, 1240, 614))
    M.bracket(c, 816, 1220, 474, "RESULTS  /  SEARCH")
    p.key("page_prev", "◄ PAGE", "cream", 862, 540, 108, 62, size=14)
    p.key("page_next", "PAGE ►", "cream", 976, 540, 108, 62, size=14)
    p.key("star", "★", "cream", 1072, 540, 72, 62, size=24, toggle=True, lamp="amber")      # keep the record in the crate
    p.key("search", "SEARCH", "red", 1175, 540, 108, 62, size=14)
    add_master(p)
    skin_key(p)
    # the Q-Links are the tab's, so both looks share them: first the deck's pitch and gain, the results page and the tonearm (turn it to
    # seek), then the transport. The frames are drawn for this look only (the deck hides them).
    p.qgroup((700, 6, 1240, 614), ["pitch", "gain", "page", "arm"])
    p.qgroup((40, 456, 780, 614), ["rewind_15", "play_pause", "stop", "forward_15"])
    p.qgroup((40, 82, 1240, 440), ["transport_sync", "search"])
    return p, c


# ---- FILTERS ---------------------------------------------------------------------------------------------------------------------------------
FILTERS = [("genre", "GENRE"), ("style", "STYLE"), ("decade", "DECADE"), ("region", "REGION"), ("country", "COUNTRY")]


def build_filters():
    c = page_canvas("FILTERS")
    p = Page("FILTERS", 1)
    M.lcd(c, (40, 82, 1240, 400))
    lcd_header_static(c, 66, 112, 1212)
    lcd_header_live(p, 66, 112, 1212)
    GREY, INK = (146, 150, 146), M.INK   # the cool mid-grey of the MPC60 pad well
    CEN = "horizontallyCentred verticallyCentred"
    # the LCD in five columns, each directly above the knob of the same number and name
    for i, (key, cap) in enumerate(FILTERS):
        cx = 142 + i * 188
        if i:
            c.d.line([((cx - 94) * S, 192 * S), ((cx - 94) * S, 342 * S)], fill=M.LCD_DIM + (120,), width=S)
        M.lt(c, (cx, 208), "%02d  %s" % (i + 1, cap), 15, anchor="mm")
        p.lcd_text(key, cx - 88, 268, 176, size=26, h=44, just=CEN, handle="Text")
    M.lt(c, (640, 366), "STYLE LIST FOLLOWS GENRE   -   COUNTRY LIST FOLLOWS REGION", 13, dim=True, anchor="mm")
    M.plate(c, (40, 414, 1240, 614), "DISCOGS FILTERS", color=GREY, ink=INK)
    for i in range(1, len(FILTERS)):   # the same column lines as the LCD above
        c.line([(142 + i * 188 - 94, 438), (142 + i * 188 - 94, 604)], (70, 72, 70, 120), 1)
    for i, (key, cap) in enumerate(FILTERS):
        cx = 142 + i * 188
        c.t((cx, 450), "%02d  %s" % (i + 1, cap), 12, INK, "mm", "tb")
        M.knob(c, cx, 512, 34, 0.0, None, big=True, numbers=False, only_ruler=True, ruler_ink=INK)
        add_knob(p, key, cx, 512, 34)
        arrow(p, key + "_prev", "◄", cx - 44, 583, w=72, h=44, size=20)
        arrow(p, key + "_next", "►", cx + 44, 583, w=72, h=44, size=20)
    p.key("search", "SEARCH", "red", 1110, 494, 190, 62, size=16)
    c.t((1110, 548), "DIG PRESETS", 9, INK)
    M.lt(c, (1105, 208), "PRESET", 15, anchor="mm")
    p.lcd_text("preset", 1002, 268, 206, size=20, h=64, just=CEN, handle="Text")
    for cx, param, lab, size in ((1020, "preset_prev", "◄", 18), (1080, "preset_next", "►", 18), (1140, "preset_save", "SAVE", 11), (1200, "preset_del", "DEL", 11)):
        p.key(param, lab, "cream", cx, 583, 56, 44, size=size)
    add_master(p)
    skin_key(p)
    p.qgroup((40, 420, 830, 610), ["genre", "style", "decade", "region"])
    p.qgroup((806, 424, 1240, 610), ["country", "search"])
    return p, c


# ---- FIND --------------------------------------------------------------------------------------------------------------------------------------
def selector(c, p, cx, cy, key, name, gap=None, r=28):
    """A knob with its name above it and big ◄ ► keys below, like the FILTERS knobs."""
    M.knob(c, cx, cy, r, 0.0, None, big=True, numbers=False, only_ruler=True)
    c.t((cx, cy - r - 22), name, 10, M.INK, "mm", "tb")
    add_knob(p, key, cx, cy, r)
    arrow(p, key + "_prev", "◄", cx - 44, cy + 66, w=72, h=44, size=20)
    arrow(p, key + "_next", "►", cx + 44, cy + 66, w=72, h=44, size=20)


SOURCE_FILTERS = [(72, "GENRE", "genre"), (372, "STYLE", "style"), (672, "DECADE", "decade"), (972, "COUNTRY", "country")]
SOURCE_BOXES = [(40, 358, 430, 480, "ONLINE"), (40, 494, 430, 616, "YOURS"), (444, 358, 780, 616, "LENGTH"), (794, 358, 918, 616, "YOUTUBE"),
                (930, 358, 1104, 616, "CHANNEL"), (1116, 358, 1240, 616, "SEARCH")]        # tools/blender/cd_panel.py build_find draws the same
SOURCE_KEYS = [(113, 424), (235, 424), (357, 424), (174, 560), (296, 560)]
SOURCE_LAMPS = {"length": (571, 376), "youtube": (818, 376), "channel": (979, 376)}


def build_find():
    """SOURCES: where SEARCH digs (ONLINE | YOURS), the text, and the settings grouped by what they do, each group with a lamp that is lit while the
    picked source uses it (tools/sources.py)."""
    c = page_canvas("FIND")              # the art's file is still called find_bg.png
    p = Page("SOURCES", 2)
    M.lcd(c, (40, 82, 1240, 349))
    lcd_header_static(c, 66, 112, 1212)
    lcd_header_live(p, 66, 112, 1212)

    def show(name, img, x, y, w, h, src):
        p.kids.append(entry(name, "Image", {"version": 2, "imageType": "Regular", "colour": "0", "image": img}, "%d %d %d %d" % (x, y, w, h), ind=SRC.when(sys.modules[__name__], src)))

    for x, cap, key in SOURCE_FILTERS:
        M.lt(c, (x, 252), cap, 11, dim=True)
        p.lcd_text(key, x, 274, 270, size=18, h=26, handle="Text")
    c.d.rectangle([66 * S, 298 * S, 1214 * S, 299 * S], fill=M.LCD_DIM)
    M.lt(c, (72, 319), "TEXT", 12, dim=True)
    p.lcd_text("query", 130, 319, 1080, size=24, h=34)
    touch = save(Image.new("RGBA", (8, 8), (0, 0, 0, 4)), "touch.png")   # the text line is a key too: tap it to type (alpha 4: touches need some)
    tap_def("cd_type_line", touch, 1148, 34)
    p.kids.append(entry("type line", "cd_type_line", {"version": 1, "handleName": "Data"}, "66 302 1148 34", remap=P("keys")))
    for x0, y0, x1, y1, title in SOURCE_BOXES:
        M.brushed(c, (x0, y0, x1, y1))
        M.bracket(c, x0 + 16, x1 - 16, y0 + 16, title)
    veils = {}                                                       # the LCD's own green over what the source does not use, soft at the edges
    for w in (1148, 240):
        m = Image.new("L", (w, 50), 0)
        ImageDraw.Draw(m).rectangle((8, 7, w - 9, 42), fill=175)
        v = Image.new("RGBA", (w, 50), (110, 200, 104, 0))
        v.putalpha(m.filter(ImageFilter.GaussianBlur(4)))
        veils[w] = save(v, "src_veil_%d.png" % w)
    for src, (what, uses) in SRC.INFO.items():
        im = Image.new("RGBA", (1148 * S, 54 * S), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        d.text((6 * S, 15 * S), what, font=M.ImageFont.truetype(M.TIT, 21 * S), fill=(8, 38, 14, 255), anchor="lm")
        d.text((6 * S, 41 * S), uses, font=M.ImageFont.truetype(M.TIT, 14 * S), fill=(8, 38, 14, 190), anchor="lm")
        show("info %d" % src, save(im.resize((1148, 54), Image.LANCZOS), "src_info_%d.png" % src), 66, 184, 1148, 54, src)
        if src not in SRC.FILTERS:
            show("dim %d" % src, veils[1148], 66, 242, 1148, 50, src)
        elif src in SRC.NO_COUNTRY:
            show("dim %d" % src, veils[240], SOURCE_FILTERS[3][0] - 6, 242, 240, 50, src)
        if BL["on"]:
            for group, used in SRC.USED.items():
                if src in used:
                    x, y = SOURCE_LAMPS[group]
                    show("%s %d" % (group, src), save(bl_part("lamp_on", 20, 20), "src_lamp_s.png"), x - 10, y - 10, 20, 20, src)
    for (name, param), (cx, cy) in zip(SRC.KEYS, SOURCE_KEYS):
        p.key(param, name, "cream", cx, cy, 112, 48, size=13, toggle=True, lamp="amber")
    green = "ff9ef0a8"
    CEN = "horizontallyCentred verticallyCentred"
    for cx, key, name in ((528, "min_len", "MIN"), (696, "max_len", "MAX"), (1017, "channel", "FROM CHANNELS.TXT")):
        c.t((cx, 392), name, 10, M.INK, "mm", "tb")
        p.lcd_text(key, cx - 74, 414, 148, size=13, h=22, just=CEN, handle="Text", colour=green)
        M.knob(c, cx, 478, 28, 0.0, None, big=True, numbers=False, only_ruler=True)
        add_knob(p, key, cx, 478, 28)
        arrow(p, key + "_prev", "◄", cx - 44, 578, w=72, h=44, size=20)
        arrow(p, key + "_next", "►", cx + 44, 578, w=72, h=44, size=20)
    p.key("music_btn", "MUSIC ONLY", "cream", 856, 430, 112, 48, size=12, toggle=True, lamp="amber")
    c.t((856, 474), "SONGS, NOT VIDEOS", 8, M.INK)
    p.key("keys", "KEYBOARD", "dark", 1178, 440, 112, 84, size=13)
    p.key("find_search", "SEARCH", "red", 1178, 556, 112, 84, size=15)
    add_master(p)
    skin_key(p)
    p.qgroup((440, 356, 1108, 530), ["source", "channel", "min_len", "max_len"])
    p.qgroup((40, 540, 1240, 616), ["music", "keys", "find_search", "gain"])
    add_keyboard(p)
    return p, c


# ---- SAMPLE ------------------------------------------------------------------------------------------------------------------------------------
class BgImage:
    """A finished background standing in for a drawn canvas (main() takes .im)."""
    def __init__(self, im):
        self.im = im


def build_sample():
    if os.path.exists(os.path.join(BLDIR, "sample_bg.png")) and os.path.isdir(os.path.join(BLDIR, "parts")) and "--no-blender" not in sys.argv:
        BL["on"] = True
        try:
            return build_sample_blender()
        finally:
            BL["on"] = False
    return build_sample_pil()


def build_sample_blender():
    """The SAMPLE tab on the Blender art: the pads (big, grey, a light ring; EXP beside each caption) on the left, the selected pad's edits and
    settings on the right, the dig's progress and the selected pad's details on the LCD. Positions are the ones tools/blender/cd_panel.py draws."""
    c = BgImage(Image.open(os.path.join(BLDIR, "sample_bg.png")).convert("RGB"))
    p = Page("SAMPLE", 3)
    p.lcd_text("now_playing", 132, 112, 480, size=22, h=32)
    p.lcd_text("sample_status", 132, 152, 480, size=26, h=38)
    p.lcd_text("sel_info", 132, 204, 540, size=24, h=34)
    p.wave()
    imgs = []                                          # the star on the LCD: in the crate (filled) or not (an outline)
    for on in (True, False):
        st = Image.new("RGBA", (56 * 4, 56 * 4), (0, 0, 0, 4))
        dd = ImageDraw.Draw(st)
        pts = [(112 + r * math.cos(a), 116 + r * math.sin(a)) for a, r in ((-math.pi / 2 + i * math.pi / 5, 72 if i % 2 == 0 else 31) for i in range(10))]
        if on: dd.polygon(pts, fill=(10, 36, 16, 255))
        dd.line(pts + pts[:2], fill=(10, 36, 16, 255 if on else 150), width=9, joint="curve")
        imgs.append(save(st.resize((56, 56), Image.LANCZOS), "lcd_star_%s.png" % ("on" if on else "off")))
    trig_def("cd_lcd_star", imgs[0], imgs[1], 56, 56)
    p.kids.append(entry("star", "cd_lcd_star", {"version": 1, "handleName": "Data"}, "622 100 56 56", remap=P("star"), focus="Yes"))
    for i in range(8):
        cx, cy = 120 + (i % 4) * 160, 349 + (i // 4) * 160
        p.pad("pad_%d" % (i + 1), str(i + 1), "blue" if i < 6 else ("red" if i == 6 else "dark"), cx, cy, sel_index=i)
        sy = cy + 78
        p.lcd_text("pad_info_%d" % (i + 1), cx - 72, sy, 128, size=10, h=22, just="horizontallyCentred verticallyCentred", colour="ff9ef0a8")
        p.lamp("exp_%d" % (i + 1), cx + 60, sy)   # lit while the pad is in the export; ENABLE (below) switches the selected pad
    xs = [780, 908, 1036, 1164]
    # SELECTED PAD: move its cut, its settings, its note with LEARN under it; WHOLE RECORD: the chop, the sync, the export
    for cx, (param, lab) in zip([776, 877, 978, 1079, 1180], [("nudge_bar_back", "<< BAR"), ("nudge_beat_back", "< BEAT"), ("set_here", "SET HERE"),
                                                              ("nudge_beat_fwd", "BEAT >"), ("nudge_bar_fwd", "BAR >")]):
        p.key(param, lab, "cream" if param == "set_here" else "dark", cx, 296, 96, 44, size=12)
    for cx, param in zip(xs[:3], ["pad_len", "quantize", "pad_mode"]):
        add_knob(p, param, cx, 377, 24)
        p.lcd_text(param, cx - 56, 420, 112, size=12, h=22, just="horizontallyCentred verticallyCentred", handle="Text", colour="ff9ef0a8")
    p.lcd_text("base_note", xs[3] - 56, 353, 112, size=14, h=30, just="horizontallyCentred verticallyCentred", handle="Text", colour="ff9ef0a8")   # the selected pad and its note
    p.key("learn", "LEARN", "cream", xs[3], 405, 112, 44, size=12)
    p.key("reroll", "RE-ROLL", "cream", 844, 464, 240, 44, size=12)
    p.key("exp_pad", "DISABLED/ENABLED", "cream", 1100, 464, 240, 44, size=12, toggle=True, lamp="amber")
    for cx, (param, lab, col, tog) in zip([776, 877, 978, 1079, 1180], [("dig", "CHOP", "red", False), ("auto_dig", "AUTO CHOP", "cream", True),
                                              ("tempo_lock", "BPM SYNC", "cream", True), ("choke", "CHOKE", "cream", True), ("export", "EXPORT", "red", False)]):
        p.key(param, lab, col, cx, 568, 96, 44, size=12, toggle=tog, lamp="amber" if tog else None)
    add_master(p)
    skin_key(p)
    p.qgroup((716, 324, 1240, 436), ["pad_len", "quantize", "pad_mode", "base_note"])
    p.qgroup((40, 248, 700, 614), ["pad_sel", "gain"])
    return p, c


def build_sample_pil():
    """The record cut into eight pads: the pads (tap to play and select; EXP ticks what EXPORT writes) on the left, the selected pad's
    edits and the pad settings on the right, the dig's progress and the selected pad's details on the LCD."""
    c = base_canvas("SAMPLE")
    p = Page("SAMPLE", 3)
    M.lcd(c, (40, 82, 1240, 236))
    M.lt(c, (66, 112), "NOW", 13, dim=True)
    p.lcd_text("now_playing", 132, 112, 1080, size=22, h=32)
    M.lt(c, (66, 152), "PADS", 13, dim=True)
    p.lcd_text("sample_status", 132, 152, 1080, size=26, h=38)
    c.d.rectangle([66 * S, 174 * S, 1214 * S, 176 * S], fill=M.LCD_DIM)
    M.lt(c, (66, 204), "EDIT", 13, dim=True)
    p.lcd_text("sel_info", 132, 204, 1080, size=24, h=34)
    # the pads: 2 x 4, each a key with its caption under it and an export tick
    M.brushed(c, (40, 248, 700, 614))
    M.bracket(c, 60, 680, 266, "PADS  -  PLAY ON THE MPC PADS OR TAP")
    for i in range(8):
        cx, cy = 120 + (i % 4) * 160, 326 + (i // 4) * 158
        p.key("pad_%d" % (i + 1), str(i + 1), "blue" if i < 6 else ("red" if i == 6 else "dark"), cx, cy, 136, 70, size=24)
        c.r((cx - 74, cy + 40, cx + 74, cy + 64), 3, fill=(24, 40, 30))
        p.lcd_text("pad_info_%d" % (i + 1), cx - 72, cy + 52, 144, size=12, h=22, just="horizontallyCentred verticallyCentred", colour="ff9ef0a8")
        p.key("exp_%d" % (i + 1), "EXP", "cream", cx, cy + 92, 64, 24, size=9, toggle=True, lamp="red")
    # edits and settings
    M.brushed(c, (716, 248, 1240, 614))
    M.bracket(c, 732, 1224, 266, "SELECTED PAD  /  SETTINGS")
    xs = [780, 908, 1036, 1164]
    for cx, (param, lab, col, tog) in zip(xs, [("dig", "CHOP", "red", False), ("auto_dig", "AUTO CHOP", "cream", True),
                                              ("reroll", "RE-ROLL", "cream", False), ("set_here", "SET HERE", "cream", False)]):
        p.key(param, lab, col, cx, 310, 112, 48, size=12, toggle=tog, lamp="amber" if tog else None)
    for cx, (param, lab) in zip(xs, [("nudge_bar_back", "◄◄ BAR"), ("nudge_beat_back", "◄ BEAT"), ("nudge_beat_fwd", "BEAT ►"), ("nudge_bar_fwd", "BAR ►")]):
        p.key(param, lab, "dark", cx, 382, 112, 44, size=12)
    for cx, (param, cap) in zip(xs, [("pad_len", "LENGTH"), ("quantize", "START ON"), ("pad_mode", "MODE"), ("base_note", "PAD NOTE")]):
        c.t((cx, 432), cap, 9, M.INK, "mm", "tb")
        M.knob(c, cx, 474, 24, 0.0, None, big=True, numbers=False, only_ruler=True)
        add_knob(p, param, cx, 474, 24)
        c.r((cx - 58, 504, cx + 58, 526), 3, fill=(24, 40, 30))
        p.lcd_text(param, cx - 56, 515, 112, size=12, h=22, just="horizontallyCentred verticallyCentred", handle="Text", colour="ff9ef0a8")
    for cx, (param, lab, col, tog) in zip(xs, [("tempo_lock", "BPM SYNC", "cream", True), ("learn", "LEARN", "cream", False),
                                              ("bits24", "24-BIT", "cream", True), ("export", "EXPORT", "red", False)]):
        p.key(param, lab, col, cx, 578, 112, 44, size=12, toggle=tog, lamp="amber" if tog else None)
    add_master(p)
    skin_key(p)
    p.qgroup((716, 420, 1240, 530), ["pad_len", "quantize", "pad_mode", "base_note"])
    p.qgroup((40, 248, 700, 614), ["pad_sel", "gain"])
    return p, c


def add_keyboard(p):
    # the popup keyboard, shown while `kb` is on: the whole page, the text being typed in a field at its top, the keys below
    ind = ["IndexedEnabling/1/2/%s" % P("kb")]
    fx0, fy0, fx1, fy1 = KB_FIELD
    kbbg = os.path.join(BLDIR, "kb_bg.png")
    if BL["on"] and os.path.exists(kbbg):
        pimg = save(Image.open(kbbg).convert("RGB").resize((1280, 628), Image.LANCZOS).convert("RGBA"), "kb_plate.png")
    else:
        plate_img = Sprite(1280, 628)
        plate_img.d.rectangle([0, 0, 1280 * S, 628 * S], fill=M.SILK)
        M.title_rule(plate_img, 44, 1236, 18, "KEYBOARD")
        plate_img.shadow((fx0, fy0, fx1, fy1), 6, 2, 3, 150)
        plate_img.r((fx0, fy0, fx1, fy1), 6, fill=(26, 22, 20), outline=(60, 60, 58), width=2)
        plate_img.r((fx0 + 6, fy0 + 6, fx1 - 6, fy1 - 6), 4, fill=(14, 10, 9))
        plate_img.t((fx0 + 22, (fy0 + fy1) / 2), "TEXT", 11, (128, 70, 26), "lm", "b")
        plate_img.im.putalpha(255)   # solid: nothing of the page under it shows through
        pimg = save(plate_img.image(), "kb_plate.png")
    add_def("cd_kbplate", component([entry("Button", "Button", {"version": 1, "onImage": pimg, "offImage": pimg, "buttonId": 1, "numButtonsInGroup": 1, "handleName": "Data"}, "0 0 1280 628")],
                                    actions=[act("Mouse Down", "Q-Link")]))
    p.kids.append(entry("noop", "cd_kbplate", {"version": 1, "handleName": "Data"}, "0 0 1280 628", remap=P("noop"), focus="Yes", ind=ind))
    e = label("Value", "%d %d %d %d" % (fx0 + 90, fy0, fx1 - fx0 - 110, fy1 - fy0), remap=P("query"), just="left verticallyCentred",
              colour="ff0a2410" if BL["on"] else "ffffb042", style="SemiBold", case="Original", h=th(34))
    e["bounds"]["additionalInvalidatingHandles"] = list(ind)
    e["bounds"]["version"] = 2
    p.kids.append(e)
    rows = ["1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"]
    for ri, row in enumerate(rows):
        x0 = 118 + [0, 0, 58, 174][ri]
        for k, ch in enumerate(row):
            p.key("k_" + ch, ch, "blue" if ri == 0 else "cream", x0 + k * 116, 176 + ri * 84, 104, 70, size=24, ind=ind, nm="kb_" + ch)
    for param, lab, cx, cy, w, col in [("k_hide", "HIDE", 140, 548, 200, "dark"), ("k_space", "SPACE", 520, 548, 500, "cream"), ("k_clear", "CLEAR", 880, 548, 180, "dark"),
                                       ("k_send", "SEARCH", 1130, 548, 220, "red"), ("k_back", "BACK", 1172, 428, 136, "dark")]:
        p.key(param, lab, col, cx, cy, w, 70, size=18, ind=ind, nm="kb_" + param)


KB_FIELD = (40, 38, 1240, 120)


def skin_key(p):
    """The SKIN key: switches every Crate Digger on the MPC to the deck look (the deck's own SKIN key switches back)."""
    p.key("skin", "DECK LOOK", "dark", 616, 42, 104, 40, size=11, toggle=True, lamp="amber")


# ---- Q-Links -----------------------------------------------------------------------------------------------------------------------------------
def qlinks_for(pages):
    maps = []
    for p in pages:
        q = {"Q-Link %d" % n: -1 for n in range(1, 17)}
        for gi, keys in enumerate(p.qrows[:4]):
            first = 13 - 4 * gi
            for i, key in enumerate(keys):
                q["Q-Link %d" % (first + i)] = LOCK.index(key)
        maps.append({"Tab": p.fn + 1, "SubTab": 1, "Bank Direction": "RowTopDown", "Q-Links": q})
    prog = {"Q-Link %d" % n: -1 for n in range(1, 17)}
    return {"version": 4, "info": {"version": 1, "type": "CompleteDescription"},
            "Screen Mode Q-Links": {"version": 4, "map": maps}, "Program Mode Q-Links": prog}


def overlay_defs():
    knob_overlay = component([entry("overlay", "KnobOverlay", Obj(
        ("version", 2), ("version", 1),
        ("actions", [{"version": 1, "onAction": "Focus Lost", "handler": "Focus Lost", "handleName": "Focus Lost", "additionalData": ""}]),
        ("overlayType", "Knob With Header"), ("scaleType", "Linear"), ("polarityType", "Unipolar"),
        ("showMinusSign", True), ("handleName", "Data")), "0 0 1280 800", focus="Yes")], ignore=True)
    return [{"key": "knob overlay", "value": knob_overlay}]


SAMPLE = {"now_playing": "OPEN SESAME - TREVOR NOVA", "status": "STREAMING", "time": "0:42", "search_status": "DONE - 12 RESULTS IN 3.1S", "query": "AMEN BREAK_",
          "genre": "ELECTRONIC", "style": "ACID HOUSE", "decade": "1990s", "region": "EUROPE", "country": "GERMANY", "source": "YOUTUBE", "channel": "NONE - SEE CHANNELS.TXT",
          "min_len": "ANY", "max_len": "15 MIN", "music": "OFF", "sample_status": "94.0 BPM  Am  READY", "sel_info": "PAD 3  1:02.0 - 1:12.2  94.0 BPM  Am",
          "pad_len": "4 BARS", "quantize": "BAR", "pad_mode": "ONE SHOT", "base_note": "C1", "preset": "ACID HOUSE 1990S GERMANY",
          **{"pad_info_%d" % i: t for i, t in enumerate(["LOOP 4 BARS Am", "FULL MIX 4 BARS Am", "MELODIC 4 BARS Am", "LOOP 4 BARS C",
                                                        "LOOP 4 BARS Am", "LOOP 4 BARS F", "BREAK 2 BARS", "WILD SLOW 1 BAR E"], 1)}}
ROWS = ["01  OPEN SESAME - TREVOR NOVA  1996  4:12", "02  AMEN BREAK - THE WINSTONS  1969  2:05", "03  ACID TRACKS - PHUTURE  1987  6:55", "04  DEEP SPACE - NOVA  1994  5:40",
        "05  MOVE YOUR BODY - MARSHALL  1986  3:30", "06  STRINGS OF LIFE - RHYTHIM  1987  5:12", "07  NO WAY BACK - ADONIS  1986  4:49", "08  (UNTITLED)  1991  7:03"]


def hidden(e):
    """Offline previews: is this one of a set that shows one at a time, and not its turn? (LIBRARY picked, pad 1 selected)"""
    state = {"source": SRC.LIBRARY, "pad_sel": 0}
    for i in e["bounds"].get("additionalInvalidatingHandles", []):
        v = i.split("/")
        if v[0] == "IndexedEnabling" and LOCK[int(v[3].split()[1])] in state and int(v[1]) != state[LOCK[int(v[3].split()[1])]]:
            return True
    return False


def preview(pages, tabs):
    """Compose each tab offline the way the MPC would (art, then the components' images, sample text) to check positions. build/preview/*.png"""
    defs = {d["key"]: d["value"] for d in DEFS}
    for p, tab in zip(pages, tabs):
        im = Image.open(os.path.join(OUT, tab["componentDefinition"]["componentsData"][0]["componentData"]["data"]["image"])).convert("RGBA")
        d = ImageDraw.Draw(im)
        for e in p.kids:
            cd = e["componentData"]
            x, y, w, h = [float(v) for v in e["bounds"]["bounds"].split()]
            if "--nokb" in sys.argv and (cd["name"] == "noop" or cd["type"].startswith("cd_kb_") or cd["type"] == "cd_kbplate"
                                         or "IndexedEnabling/1/2/%s" % P("kb") in e["bounds"].get("additionalInvalidatingHandles", [])):
                continue
            if hidden(e):
                continue
            if cd["type"] == "Image" and cd["data"].get("imageType") == "Regular":
                im.alpha_composite(Image.open(os.path.join(OUT, cd["data"]["image"])).convert("RGBA").resize((int(w), int(h))), (int(x), int(y)))
            elif cd["type"] == "Image" and cd["data"].get("imageType") == "FilmStrip":
                st = Image.open(os.path.join(OUT, cd["data"]["image"])).convert("RGBA")
                n = cd["data"]["numFrames"]
                fr = st.crop((0, st.height // n * 6, st.width, st.height // n * 7))
                im.alpha_composite(fr, (int(x), int(y)))
            elif cd["type"] == "Label":
                rp = e["handle remapping"]["map"][0]["value"] if e["handle remapping"]["map"] else None
                key = LOCK[int(rp.split()[1])] if rp else ""
                txt = SAMPLE.get(key, ROWS[int(key.split("_")[1]) - 1] if key.startswith("result_") else key)
                cen = "horizontallyCentred" in cd["data"]["textStyle"]["justification"]
                d.text((x + w / 2 if cen else x + 2, y + h / 2), txt, font=M.ImageFont.truetype(M.TIT, int(float(cd["data"]["textStyle"]["font"]["height"]) * TUI_PX)), fill=(8, 38, 14), anchor="mm" if cen else "lm")
            elif cd["type"] in defs:
                comp = defs[cd["type"]]
                for sub in comp["componentsData"]:
                    sd = sub["componentData"]
                    sx, sy, sw, sh = [float(v) for v in sub["bounds"]["bounds"].split()]
                    if sd["type"] == "Button":
                        img = sd["data"]["offImage"]
                        if "key_" in img or "arrow" in img or "kb_" in img or "row_" in img or "pad_" in img or "star_" in img:
                            im.alpha_composite(Image.open(os.path.join(OUT, img)).convert("RGBA"), (int(x + sx), int(y + sy)))
                        elif "kb_plate" in img:
                            im.alpha_composite(Image.open(os.path.join(OUT, img)).convert("RGBA"), (int(x), int(y)))
                    elif sd["type"] == "Knob":
                        st = Image.open(os.path.join(OUT, sd["data"]["filmStrip"])).convert("RGBA")
                        n = sd["data"]["numFrames"]
                        fh = st.height // n
                        k = 30 if "gain" in sd["data"]["filmStrip"] else 20
                        im.alpha_composite(st.crop((0, fh * k, st.width, fh * (k + 1))), (int(x + sx), int(y + sy)))
                    elif sd["type"] == "Label":
                        d.text((x + sx + 10, y + sy + sh / 2), ROWS[int(cd["name"].split()[-1]) - 1] if "row" in cd["type"] else "", font=M.ImageFont.truetype(M.TIT, int(float(sd["data"]["textStyle"]["font"]["height"]) * TUI_PX)), fill=(8, 38, 14), anchor="lm")
        os.makedirs(os.path.join(ROOT, "build", "preview"), exist_ok=True)
        im.convert("RGB").save(os.path.join(ROOT, "build", "preview", "%s.png" % p.name.lower()))


def main():
    if os.path.isdir(OUT):
        shutil.rmtree(OUT)
    os.makedirs(OUT)
    pages, tabs = [], []
    for fn, build in enumerate((build_play, build_filters, build_find, build_sample)):
        p, c = build()
        BL["on"] = False
        pages.append(p)
        src = c.bg if isinstance(c, NullCanvas) else c.im
        tabs.append(p.tab(save(src.resize((1280, 628), Image.LANCZOS).convert("RGB"), "bg_%s.png" % p.name.lower())))
    if "--preview" in sys.argv:
        preview(pages, tabs)          # the sampler look, before the deck look joins it
    # the deck look (tools/skin_deck.py): every tab twice, the `skin` parameter shows one set (one TUI.json, no files to swap; as Xenia)
    import skin_deck
    skin = LOCK.index("skin")
    deck = skin_deck.build(sys.modules[__name__], pages)
    for t, (dp, dbg) in zip(tabs, deck):
        merged = []
        for which, tab in ((0, t), (1, dp.tab(dbg))):
            for e in tab["componentDefinition"]["componentsData"]:
                b = e["bounds"]
                b["version"] = 2
                b.setdefault("additionalInvalidatingHandles", []).append("IndexedEnabling/%d/2/Parameter %d" % (which, skin))
                merged.append(e)
        t["componentDefinition"]["componentsData"] = merged
    tui = {"pageData": {"version": 1, "componentDefinitions": {"version": 2, "importFiles": [], "localComponentDefinitions": overlay_defs() + DEFS},
                        "replacementStrings": [], "info": {"version": 1, "type": "CompleteDescription"}, "tabs": tabs}}
    open(os.path.join(OUT, "TUI.json"), "w").write(dump(tui) + "\n")
    open(os.path.join(OUT, "Q-Links.json"), "w").write(dump(qlinks_for(pages)) + "\n")
    if "--preview" in sys.argv:
        skin_deck.preview(sys.modules[__name__], deck)
    print("wrote", OUT, "-", len(tabs), "tabs,", len(os.listdir(OUT)), "files,", len(DEFS), "components")


if __name__ == "__main__":
    main()
