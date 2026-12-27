"""Draw the panel for each light state of a take, with the controller's own drawing code. Windows Python.
  plates.py <checkout> <installed app folder> <take folder>     -> take/plates/N.png, take/plates.json"""
import json, os, shutil, sys, tkinter as tk
src, inst, take = sys.argv[1:4]
sys.path.insert(0, src)
import mpc_virtual_controller as m
d = json.load(open(os.path.join(take, "take.json"))); cfg = json.load(open(os.path.join(inst, "config.json"), encoding="utf-8"))
cfg.update(audio=False, trail=False, layout="square")
m.load_config = lambda: dict(cfg); m.save_config = lambda c: None
class Conn:                                    # nothing here talks to the MPC
    host = cfg["host"]; direct = True
    def alive(self): return True
    def close(self): pass
    def get(self, *a, **k): raise RuntimeError("404")
    def __getattr__(self, n): raise AttributeError(n)
root = tk.Tk(); root.withdraw(); m.App._keepalive = lambda s: None; m.App._screen_loop = lambda s: None; m.App._check_profile = lambda s: None
m.App._save_pad_colors = lambda s: None; m.App._qlink_worker = lambda s: None; m.App._device_led_loop = lambda s: None; m.App.PAD_MIN_SHOW = 0
app = m.App(root, Conn(), {}, d["buttons"], d["knobs"], m._load_meta(), model="live3", screen_source="addin")
from PIL import Image, ImageDraw

class PilCanvas:
    """The few canvas calls the panel uses, drawn into a picture."""
    def __init__(self): self.items = {}; self.n = 0
    def _add(self, kind, xy, o): self.n += 1; self.items[self.n] = [kind, list(xy), o]; return self.n
    def create_image(self, *xy, **o): return self._add("image", xy, o)
    def create_oval(self, *xy, **o): return self._add("oval", xy, o)
    def create_line(self, *xy, **o): return self._add("line", xy, o)
    def create_rectangle(self, *xy, **o): return self._add("rect", xy, o)
    def create_text(self, *xy, **o): return self._add("text", xy, o)
    def coords(self, i, *xy): self.items[i][1] = list(xy)
    def itemconfigure(self, i, **o):
        if i in self.items: self.items[i][2].update(o)
    def delete(self, tag): self.items = {i: v for i, v in self.items.items() if i != tag and tag not in (v[2].get("tags") or ())}
    def __getattr__(self, n): return lambda *a, **k: None
    def paint(self, base):
        im = base.copy(); dr = ImageDraw.Draw(im)
        for kind, xy, o in sorted(self.items.values(), key=lambda v: {"pads": 0, "btleds": 2}.get((v[2].get("tags") or ("",))[0], 1)):
            f, l, w = o.get("fill") or None, o.get("outline") or None, max(1, int(round(float(o.get("width", 1)))))
            if kind == "image":
                p = o["image"].convert("RGBA"); x, y = xy
                if o.get("anchor") == "center": x, y = x - p.width / 2, y - p.height / 2
                im.alpha_composite(p, (max(0, round(x)), max(0, round(y))))
            elif kind == "oval": dr.ellipse(xy, fill=f, outline=l, width=w)
            elif kind == "rect": dr.rectangle(xy, fill=f, outline=l, width=w)
            elif kind == "line": dr.line(xy, fill=f, width=w)
        return im
base = app._panel_base_img; s = base.width / app.design_w
bg = Image.new("RGBA", base.size, (14, 14, 14, 255)); bg.alpha_composite(base)
app.canvas = c = PilCanvas(); app._scale, app._ox, app._oy = s, 0, 0
class Photo: PhotoImage = staticmethod(lambda im, *a, **k: im)
m.ImageTk = Photo; m._PAD_TILE_CACHE.clear()
app._layout_dynamic()
shutil.rmtree(os.path.join(take, "plates"), ignore_errors=True); os.makedirs(os.path.join(take, "plates"))
seen = {}; index = []
for t, js in d["leds"]:
    key = json.dumps([js.get("cc"), js.get("rgb")], sort_keys=True)
    if key not in seen:
        app._apply_device_leds(js); seen[key] = len(seen); c.paint(bg).convert("RGB").save(os.path.join(take, "plates", "%d.png" % seen[key]), compress_level=1)
    index.append([t, seen[key]])
rects = {n: [r[0] + r[2] / 2, r[1] + r[3] / 2] for n, r in app.button_rects.items()}
rects.update({"PAD%d" % p["num"]: [p["rect"][0] + p["rect"][2] / 2, p["rect"][1] + p["rect"][3] / 2] for p in app.pads})
rects.update({n: list(app.knob_centers[i]) for i, n in app.knob_names.items()}); rects.update({n: list(app.knob_centers[i]) for i, n in app.touch_names.items()}); rects["WHEEL"] = list(app.dial_center)
names = {"%s:%d:%d" % k: v for k, v in app.input_names.items()}
json.dump(dict(size=base.size, scale=s, index=index, screen=list(app.screen_rect), points=rects, names=names), open(os.path.join(take, "plates.json"), "w"))
print("plates", len(seen), base.size, "scale", s, flush=True); os._exit(0)
