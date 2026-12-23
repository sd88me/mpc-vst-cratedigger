"""Crate Digger's SAMPLE tab in Blender (Cycles), the sampler look: a first look at the style, one scene (plate, LCD window, pad wells and keys,
knobs, legends, the SD88ME mark and the Crate Digger sigil). Positions are the ones tools/make_tui.py build_sample() uses (1280 x 628 px).
   docker run --rm -u $(id -u) -e SCALE=1 -v $PWD:/w -v ~/mpc-vst-mono101/tools/fonts:/fonts:ro -v ~/mpc-vst-profit5/skin/fonts:/fonts2:ro \
       analogspice-blender blender -b -P tools/blender/cd_panel.py -- /w/build/blender full 48"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib import *          # noqa: F401,F403
from lib import _inp

BRAND = "/w/tools/brand"
CREAM = (0.78, 0.74, 0.64)

M_PLATE = mat("plate", (0.78, 0.725, 0.60), 0.42, spec=0.45, noise_bump=0.10, noise_col=0.10)
M_WELL = mat("well", (0.010, 0.010, 0.010), 0.7, spec=0.2)
M_KEY = {"cream": mat("k_cream", (0.74, 0.70, 0.58), 0.34, spec=0.5),
         "blue": mat("k_blue", (0.09, 0.19, 0.58), 0.30, spec=0.55),
         "red": mat("k_red", (0.62, 0.05, 0.04), 0.30, spec=0.55),
         "dark": mat("k_dark", (0.05, 0.05, 0.055), 0.34, spec=0.5)}
M_PAD = {"blue": mat("p_blue", (0.05, 0.13, 0.55), 0.80, spec=0.15, emit=(0.05, 0.18, 0.9), emit_s=0.25, noise_bump=0.25),
         "red": mat("p_red", (0.55, 0.04, 0.03), 0.80, spec=0.15, emit=(0.9, 0.08, 0.05), emit_s=0.25, noise_bump=0.25),
         "dark": mat("p_dark", (0.045, 0.045, 0.05), 0.80, spec=0.15, noise_bump=0.25), "cream": M_KEY["cream"]}
M_PADGREY = mat("p_grey", (0.15, 0.15, 0.155), 0.85, spec=0.15, noise_bump=0.25)
M_RING = {"blue": mat("r_blue", (0.05, 0.2, 0.9), 0.4, emit=(0.02, 0.15, 1.0), emit_s=0.6), "red": mat("r_red", (0.9, 0.08, 0.05), 0.4, emit=(1.0, 0.05, 0.02), emit_s=0.6),
          "dark": mat("r_off", (0.03, 0.03, 0.035), 0.5),
          "sel": mat("r_sel", (0.9, 0.22, 0.0), 0.4, emit=(1.0, 0.16, 0.0), emit_s=0.9)}
M_RED = mat("crate_red", (0.55, 0.04, 0.03), 0.4, spec=0.4)
M_GREENLCD = mat("lcdglow", (0.12, 0.62, 0.10), 0.2, emit=(0.30, 0.95, 0.20), emit_s=0.9)
M_LEGEND = mat("legend", (0.035, 0.032, 0.03), 0.85, spec=0.1)
M_CREAMINK = mat("creamink", (0.90, 0.87, 0.80), 0.5, emit=(0.9, 0.87, 0.8), emit_s=0.35)
M_KNOBCAP = mat("knobcap", (0.04, 0.04, 0.045), 0.28, spec=0.55)
M_METAL = brushed((0.20, 0.20, 0.21))


def T(s, x, y, size, m=None, z=0.02, **kw):
    o = text(s, x, y, size, m=m, **kw); o.location.z = z; return o


def rbox(w, h, d, cx, cy, z0, m, bev=None):
    o = box("b", w / 100.0, h / 100.0, d, (X(cx), Y(cy), z0 + d / 2), m)
    if bev: bevel(o, bev, 4)
    return o


def well(cx, cy, w, h, depth=0.05):
    """A cut in the plate: a dark floor with the lit edge showing."""
    rbox(w, h, 0.004, cx, cy, -depth, M_WELL)
    t = 2.0
    for (sx, sy, ox, oy) in [(w + 2 * t, t, 0, -h / 2 - t / 2), (w + 2 * t, t, 0, h / 2 + t / 2), (t, h, -w / 2 - t / 2, 0), (t, h, w / 2 + t / 2, 0)]:
        rbox(sx, sy, depth, cx + ox, cy + oy, -depth, M_PLATE)


def plate_with_holes(holes):
    """The plate: a slab with `holes` (cx, cy, w, h) punched by boolean."""
    o = box("plate", PW / 100.0, PH / 100.0, 0.06, (0, 0, -0.03), M_PLATE); bevel(o, 0.02, 3)
    for hole in holes:
        cx, cy, w, h = hole[:4]; rr = hole[4] if len(hole) > 4 else 0
        c = bpy.data.objects.new("cut", bpy.data.meshes.new("cut")); bm = bmesh.new(); bmesh.ops.create_cube(bm, size=1.0); bm.to_mesh(c.data); bm.free()
        c.scale = (w / 100.0, h / 100.0, 1.0); c.location = (X(cx), Y(cy), 0); sc.collection.objects.link(c); c.hide_render = True
        if rr:
            bv = c.modifiers.new("r", "BEVEL"); bv.width = rr / w; bv.segments = 8; bv.limit_method = "NONE"; bv.affect = "EDGES"
        bo = o.modifiers.new("cut", "BOOLEAN"); bo.operation = "DIFFERENCE"; bo.object = c
    return o


def dished(o, cx, cy, w, h, top, depth=0.02):
    """A shallow dish pressed into the top of a pad or button: a flattened sphere cut out of it."""
    bm = bmesh.new(); bmesh.ops.create_uvsphere(bm, u_segments=48, v_segments=24, radius=1.0)
    c = mesh_obj("dish", bm, None); c.scale = (w / 200.0 * 0.92, h / 200.0 * 0.92, depth * 2.2)
    c.location = (X(cx), Y(cy), top + depth * 1.2); c.hide_render = True
    bo = o.modifiers.new("dish", "BOOLEAN"); bo.operation = "DIFFERENCE"; bo.object = c; bo.solver = "FAST"


M_LAMP = {"amber": mat("lamp_amber", (1.0, 0.55, 0.05), 0.3, emit=(1.0, 0.5, 0.04), emit_s=3.0), "red": mat("lamp_red", (1.0, 0.1, 0.05), 0.3, emit=(1.0, 0.06, 0.03), emit_s=3.0),
          "green": mat("lamp_green", (0.2, 1.0, 0.3), 0.3, emit=(0.1, 1.0, 0.25), emit_s=3.0)}
M_LAMPOFF = mat("lamp_off", (0.10, 0.07, 0.05), 0.4, spec=0.3)


def key_static(cx, cy, w, h):
    """A button's seat in the plate: a dark collar and the well under the cap."""
    rbox(w + 7, h + 7, 0.03, cx, cy, -0.03, M_KEY["dark"], bev=0.03)
    rbox(w + 3, h + 3, 0.002, cx, cy, -0.002, M_WELL)


def key_cap(cx, cy, w, h, col, state="up", lamp=None, label=None, lsize=12):
    """The cap: rounded, sloping side, dished top. state: up / down (pressed) / lit (a toggle on: its lamp bar glows)."""
    dz = -0.022 if state == "down" else 0.0
    k = rbox(w - 2, h - 2, 0.075, cx, cy, -0.002 + dz, M_KEY[col], bev=0.06); bevel(k, 0.02, 3)
    dished(k, cx, cy, w - 6, h - 6, 0.065 + dz, 0.012)
    if lamp:
        rbox(max(12, w * 0.30), 3.2, 0.012, cx, cy - h / 2 + 7, 0.070 + dz, M_LAMP[lamp] if state == "lit" else M_LAMPOFF, bev=0.004)
    if label:
        T(label, cx, cy + 2, lsize, m=(M_LEGEND if col == "cream" else M_CREAMINK), track=0.06, z=0.08 + dz)


def small_key(cx, cy, w, h, col, label, lsize=12, lamp=None, state="up"):
    key_static(cx, cy, w, h); key_cap(cx, cy, w, h, col, state, lamp, label, lsize)


def lamp_static(cx, cy):
    """The seat of a small round lamp: a dark ring in the plate."""
    c = cylinder("sock", 0.095, 0.02, 0.004, M_KEY["dark"]); bevel(c, 0.01, 2); c.location = (X(cx), Y(cy), 0)
    c = cylinder("sockwell", 0.080, 0.004, 0.024, M_WELL); c.location = (X(cx), Y(cy), 0)


def lamp_cap(cx, cy, on):
    c = cylinder("lamp", 0.062, 0.03, 0.020, M_LAMP["red"] if on else M_LAMPOFF, r_top=0.056); bevel(c, 0.012, 3); smooth(c); c.location = (X(cx), Y(cy), 0)


def pad_static(cx, cy, sq=106):
    """The seat of a pad: a dark well in the plate, and a raised bezel round it (a frame with a bevelled lip) so the pad sits down in the panel."""
    rbox(sq + 20, sq + 20, 0.03, cx, cy, -0.05, M_WELL, bev=0.10)
    fr = rbox(sq + 22, sq + 22, 0.07, cx, cy, 0.0, M_KEY["dark"], bev=0.05)
    cut = rbox(sq + 8, sq + 8, 0.3, cx, cy, -0.1, M_WELL, bev=0.07); cut.hide_render = True
    bo = fr.modifiers.new("hole", "BOOLEAN"); bo.operation = "DIFFERENCE"; bo.object = cut


M_PADTOP = mat("p_top", (0.19, 0.19, 0.195), 0.8, spec=0.2, noise_bump=0.3)


def pad_cap(cx, cy, ring=None, state="up", sq=106, ring_only=False, label=None, lsize=28):
    """A soft grey rubber pad: a thick rounded body, a slightly dished top with a fine grain, sitting down in its bezel. ring_only: the
    amber light ring round it (the selected pad), drawn alone."""
    if ring_only:
        r = rbox(sq + 8, sq + 8, 0.02, cx, cy, -0.01, M_RING["sel"], bev=0.15)
        cut = rbox(sq - 6, sq - 6, 0.2, cx, cy, -0.1, M_WELL, bev=0.14); cut.hide_render = True
        bo = r.modifiers.new("hole", "BOOLEAN"); bo.operation = "DIFFERENCE"; bo.object = cut
        return
    d = 0.02 if state == "down" else 0.0
    body = rbox(sq - 2, sq - 2, 0.085 - d, cx, cy, -0.02, M_PADGREY, bev=0.2); smooth(body)
    top = rbox(sq - 16, sq - 16, 0.012, cx, cy, 0.062 - d, M_PADTOP, bev=0.12); smooth(top)
    if label: T(label, cx, cy, lsize, m=M_CREAMINK, track=0.05, z=0.082 - d)


def pad_key(cx, cy, w, h, col, label, lsize=28, sq=106):
    pad_static(cx, cy, sq); pad_cap(cx, cy, col, "up", sq, False, label, lsize)


def knob_static(cx, cy, r):
    for i in range(11):   # the scale printed round it
        a = math.radians(-135 + 270 * i / 10)
        line(cx + (r + 5) * math.sin(a), cy - (r + 5) * math.cos(a), cx + (r + 11) * math.sin(a), cy - (r + 11) * math.cos(a), 1.6, m=M_LEGEND)


def knob_cap(cx, cy, r, ang=0.0):
    R = r / 100.0
    par = bpy.data.objects.new("kp", None); sc.collection.objects.link(par); par.location = (X(cx), Y(cy), 0); par.rotation_euler = (0, 0, -math.radians(ang))
    c = cylinder("knob", R, 0.12, 0.0, M_KNOBCAP, r_top=R * 0.93); bevel(c, 0.012, 3); smooth(c); c.parent = par
    c2 = cylinder("knobtop", R * 0.80, 0.02, 0.12, M_KNOBCAP); bevel(c2, 0.008, 3); c2.parent = par
    ptr = box("ptr", 0.025, R * 0.62, 0.02, (0, R * 0.34, 0.14), M_CREAMINK); ptr.parent = par


def knob(cx, cy, r):
    knob_static(cx, cy, r); knob_cap(cx, cy, r, 0.0)


ZS = -0.044   # the legends printed on the LCD, which sits behind the glass
M_SCREEN = mat("screen", (0.01, 0.08, 0.01), 0.3, emit=(0.18, 0.85, 0.12), emit_s=0.75)
M_CASE = mat("case", (0.045, 0.043, 0.042), 0.38, spec=0.5, noise_bump=0.08)
M_BLACK = mat("blackbezel", (0.012, 0.012, 0.013), 0.30, spec=0.6)
M_GLASS2 = mat("glass2", (1, 1, 1), 0.02, spec=0.25, transmission=1.0, ior=1.45)


def vignette(m):
    """Darken the display towards its edges (a backlight falling off): the emission strength follows the object's own coordinates."""
    nt = m.node_tree; L = nt.links.new; b = nt.nodes["Principled BSDF"]
    tc = nt.nodes.new("ShaderNodeTexCoord"); sp = nt.nodes.new("ShaderNodeSeparateXYZ"); L(tc.outputs["Generated"], sp.inputs[0])
    def sq(out):
        a = nt.nodes.new("ShaderNodeMath"); a.operation = "SUBTRACT"; L(out, a.inputs[0]); a.inputs[1].default_value = 0.5
        c = nt.nodes.new("ShaderNodeMath"); c.operation = "POWER"; L(a.outputs[0], c.inputs[0]); c.inputs[1].default_value = 2.0
        return c.outputs[0]
    fx, fy = sq(sp.outputs[0]), sq(sp.outputs[1])
    sm = nt.nodes.new("ShaderNodeMath"); sm.operation = "MULTIPLY_ADD"; L(fx, sm.inputs[0]); sm.inputs[1].default_value = 1.1; L(fy, sm.inputs[2])
    inv = nt.nodes.new("ShaderNodeMath"); inv.operation = "SUBTRACT"; inv.inputs[0].default_value = 1.0; L(sm.outputs[0], inv.inputs[1]); inv.use_clamp = True
    mul = nt.nodes.new("ShaderNodeMath"); mul.operation = "MULTIPLY"; L(inv.outputs[0], mul.inputs[0]); mul.inputs[1].default_value = 0.38
    off = nt.nodes.new("ShaderNodeMath"); off.operation = "ADD"; L(mul.outputs[0], off.inputs[0]); off.inputs[1].default_value = 0.26
    L(off.outputs[0], b.inputs["Emission Strength"])


def glass_streak(cx, cy, w, h, z):
    """A faint diagonal reflection across the glass: a transparent sheet with a soft bright band."""
    bm = bmesh.new(); bm.loops.layers.uv.new("UVMap"); bmesh.ops.create_grid(bm, x_segments=1, y_segments=1, size=0.5, calc_uvs=True)
    m = bpy.data.materials.new("streak"); m.use_nodes = True; nt = m.node_tree; L = nt.links.new
    for n in list(nt.nodes):
        if n.type != "OUTPUT_MATERIAL": nt.nodes.remove(n)
    out = nt.nodes["Material Output"]
    tr = nt.nodes.new("ShaderNodeBsdfTransparent"); em = nt.nodes.new("ShaderNodeEmission"); em.inputs[1].default_value = 1.0
    mx = nt.nodes.new("ShaderNodeMixShader"); tc = nt.nodes.new("ShaderNodeTexCoord"); sp = nt.nodes.new("ShaderNodeSeparateXYZ")
    L(tc.outputs["Generated"], sp.inputs[0])
    cm = nt.nodes.new("ShaderNodeMath"); cm.operation = "MULTIPLY_ADD"; L(sp.outputs[0], cm.inputs[0]); cm.inputs[1].default_value = 0.55; L(sp.outputs[1], cm.inputs[2])
    rp = nt.nodes.new("ShaderNodeValToRGB"); L(cm.outputs[0], rp.inputs[0])
    e = rp.color_ramp.elements; e[0].position = 0.22; e[0].color = (0, 0, 0, 1); e[1].position = 0.97; e[1].color = (0, 0, 0, 1)
    a = e.new(0.55); a.color = (0.055, 0.055, 0.055, 1); b2 = e.new(0.72); b2.color = (0.0, 0.0, 0.0, 1); c2 = e.new(0.80); c2.color = (0.028, 0.028, 0.028, 1)
    rp.color_ramp.interpolation = "LINEAR"
    L(rp.outputs[0], mx.inputs[0]); L(tr.outputs[0], mx.inputs[1]); L(em.outputs[0], mx.inputs[2]); L(mx.outputs[0], out.inputs[0])
    o = mesh_obj("streak", bm, m); o.scale = (w / 100.0, h / 100.0, 1); o.location = (X(cx), Y(cy), z); o.visible_shadow = False
    return o


def case_rim(t=14, h=0.11):
    """The case edge: a raised moulding round the panel in the plate's own cream, its edges well rounded so the light rolls over it (bright on
    the upper left, shadowed on the lower right), a fine dark groove where it meets the panel."""
    for (w, hh, cx, cy) in ((PW, t, PW / 2, t / 2), (PW, t, PW / 2, PH - t / 2), (t, PH, t / 2, PH / 2), (t, PH, PW - t / 2, PH / 2)):
        o = rbox(w, hh, h, cx, cy, -0.02, M_PLATE, bev=0.055); bevel(o, 0.02, 3); smooth(o)
    g = 2.0
    for (w, hh, cx, cy) in ((PW - 2 * t, g, PW / 2, t + g / 2), (PW - 2 * t, g, PW / 2, PH - t - g / 2), (g, PH - 2 * t, t + g / 2, PH / 2), (g, PH - 2 * t, PW - t - g / 2, PH / 2)):
        rbox(w, hh, 0.004, cx, cy, 0.0, M_CASE)


def screen(box=(40, 82, 1240, 236)):
    """The LCD sunk behind the panel: a black bezel ring round the aperture, the green display below it, a sheet of glass just under the
    plate surface (the plate's hole edge is chamfered). box: the visible display (x0, y0, x1, y1) in px."""
    aw, ah = box[2] - box[0], box[3] - box[1]
    ax, ay = (box[0] + box[2]) / 2, (box[1] + box[3]) / 2
    rbox(aw, ah, 0.004, ax, ay, -0.05, M_SCREEN)
    t = 8
    rbox(aw + 2 * t, t, 0.07, ax, ay - ah / 2 - t / 2, -0.095, M_BLACK, bev=0.012)
    rbox(aw + 2 * t, t, 0.07, ax, ay + ah / 2 + t / 2, -0.095, M_BLACK, bev=0.012)
    rbox(t, ah, 0.07, ax - aw / 2 - t / 2, ay, -0.095, M_BLACK, bev=0.012)
    rbox(t, ah, 0.07, ax + aw / 2 + t / 2, ay, -0.095, M_BLACK, bev=0.012)
    g = rbox(aw + 2 * t, ah + 2 * t, 0.008, ax, ay, -0.02, M_GLASS2, bev=0.01)
    vignette(M_SCREEN); glass_streak(ax, ay, aw, ah, -0.0115)


def label_box(x0, y0, x1, y1, title):
    """A bracket printed on the plate round a group, its title cut into the top line."""
    ytop = y0 + 18; w = 1.8; r = 12
    tw = len(title) * 8.2 + 22; cx = (x0 + x1) / 2
    line(x0 + r, ytop, cx - tw / 2, ytop, w, m=M_LEGEND); line(cx + tw / 2, ytop, x1 - r, ytop, w, m=M_LEGEND)
    line(x0, ytop + r, x0, y1, w, m=M_LEGEND); line(x1, ytop + r, x1, y1, w, m=M_LEGEND)
    line(x0, y1, x1, y1, w, m=M_LEGEND)
    for (ax, ay, sx, sy) in ((x0, ytop, 1, 1), (x1, ytop, -1, 1)):
        line(ax, ay + r, ax + sx * r, ay, w, m=M_LEGEND)
    T(title, cx, ytop, 12, m=M_LEGEND, z=0.001)


def svg(path, cx, cy, size_px, m, stroke=None):
    try:
        bpy.ops.preferences.addon_enable(module="io_curve_svg")
    except Exception:
        pass
    before = set(bpy.data.objects)
    bpy.ops.import_curve.svg(filepath=path)
    new = [o for o in bpy.data.objects if o not in before]
    for o in new:
        sc.collection.objects.link(o) if o.name not in sc.collection.objects else None
    # fit to size_px, centred on (cx, cy); the import is y-up in a 1-unit-per-svg-unit frame
    xs, ys = [], []
    for o in new:
        for v in o.bound_box:
            w = o.matrix_world @ Vector(v); xs.append(w.x); ys.append(w.y)
    sx, sy = (max(xs) - min(xs)), (max(ys) - min(ys)); k = (size_px / 100.0) / max(sx, sy)
    mx, my = (max(xs) + min(xs)) / 2, (max(ys) + min(ys)) / 2
    for o in new:
        o.location = ((o.location.x - mx) * k + X(cx), (o.location.y - my) * k + Y(cy), 0.001); o.scale = (o.scale.x * k, o.scale.y * k, 1)
        if o.type == "CURVE":
            if stroke:   # a drawn line (the sigil): round the path to a wire stroke px wide
                o.data.dimensions = "3D"; o.data.fill_mode = "FULL"; o.data.extrude = 0.0
                o.data.bevel_depth = stroke / 200.0 / o.scale.x; o.data.bevel_resolution = 3
            else:
                o.data.extrude = 0.0006; o.data.dimensions = "2D"; o.data.fill_mode = "BOTH"
            o.data.materials.clear(); o.data.materials.append(m)
    return new


KEYS = [("cream", 160, 52, "red"), ("cream", 72, 62, "amber"), ("cream", 56, 44, None), ("red", 96, 44, None), ("cream", 96, 44, "amber"), ("dark", 96, 44, None), ("cream", 96, 44, None), ("cream", 240, 44, None), ("cream", 240, 44, "amber"),
           # (colour, w, h, lamp): every key of every page and the look switch (make_tui.py looks the sprites up by this)
    # SAMPLE
    ("cream", 112, 48, None), ("cream", 112, 48, "amber"), ("red", 112, 48, None), ("dark", 112, 44, None), ("cream", 112, 44, None),
    ("cream", 112, 44, "amber"), ("red", 112, 44, None), ("dark", 104, 40, "amber"),
    # PLAY
    ("cream", 110, 62, None), ("cream", 110, 62, "amber"), ("cream", 108, 62, None), ("red", 108, 62, None),
    # FILTERS (the arrows are the 72 x 44 cream)
    ("cream", 72, 44, None), ("red", 190, 62, None),
    # FIND
    ("cream", 160, 64, "red"), ("cream", 150, 64, "red"), ("cream", 170, 64, "red"), ("dark", 112, 84, None), ("red", 112, 84, None),
    # the popup keyboard
    ("blue", 104, 70, None), ("cream", 104, 70, None), ("dark", 200, 70, None), ("cream", 500, 70, None), ("dark", 180, 70, None), ("red", 220, 70, None),
    ("dark", 136, 70, None)]
KNOB_R = (24, 28, 34)                       # the knobs' radii: SAMPLE, FIND, FILTERS
BAR_COLS = ("green", "amber", "red")        # the status bars above PLAY's keys
PADS = [("blue", "up"), ("blue", "down"), ("red", "up"), ("red", "down"), ("dark", "up"), ("dark", "down")]
PAD_X, PAD_TOP, PAD_BOT = 14, 26, 14        # make_tui.py's key sprite margins
XS = [780, 908, 1036, 1164]
NUDGE_XS = [776, 877, 978, 1079, 1180]     # SAMPLE: the nudge row, SET HERE in its middle
CAPTIONS = ["FULL MIX  4 BARS  GM", "LOOP  4 BARS  GM", "LOOP  4 BARS  GM", "LOOP  4 BARS  GM", "MELODIC  4 BARS  GM", "LOOP  4 BARS  GM", "BREAK  2 BARS", "WILD SLOW  1 BAR  CM"]


def brand(with_parts, topright=True):
    """The logo group (the SD88ME mark, a rule, the sigil, the title) and the master section on every page: the look switch, the gain
    fader (its slot and scale) and the level meter's wells; with_parts adds the moving parts of the demo."""
    svg(BRAND + "/mark-large-cream.svg", 56, 40, 40, M_LEGEND)
    line(90, 22, 90, 58, 1.4, m=M_LEGEND)
    svg(BRAND + "/sigil-crate-digger-cream.svg", 124, 40, 33, M_LEGEND, stroke=1.7)
    T("CRATE DIGGER", 164, 36, 26, m=M_RED, font="/w/tools/blender/fonts/DejaVuSerif-Bold.ttf", align="LEFT")   # the wordmark of the earlier skin
    T("digital record sampler", 165, 58, 11, m=M_LEGEND, align="LEFT")
    if not topright: return
    # the top right: the look switch, the gain fader (its slot and scale) and the level meter's wells (positions are make_tui.py's)
    key_static(616, 42, 104, 40)
    T("GAIN", 742, 42, 11, m=M_LEGEND, align="RIGHT")
    rbox(222, 8, 0.01, 880, 42, 0.0, M_WELL, bev=0.03)
    for k in range(9): line(770 + k * 27.5, 54, 770 + k * 27.5, 60, 1.4, m=M_LEGEND)
    T("LEVEL", 1048, 44, 11, m=M_LEGEND, align="RIGHT")
    for y in (32, 54): rbox(164, 14, 0.01, 1148, y, 0.0, M_WELL)
    if not with_parts: return
    small_key(616, 42, 104, 40, "dark", "DECK LOOK", 11, lamp="amber")
    rbox(18, 34, 0.09, 850, 42, 0.0, M_KEY["dark"], bev=0.04); rbox(2, 28, 0.095, 850, 42, 0.0, M_CREAMINK)
    for row, y in enumerate((32, 54)):
        for seg in range(10):
            on = seg < (7 if row == 0 else 6)
            col = M_RING["red"] if seg == 9 else (M_GREENLCD if on else M_RING["dark"])
            rbox(12, 10, 0.014, 1076 + seg * 15, y, 0.0, col)


def build_sample(with_parts=True):
    """with_parts: the full demo (a picture of the tab); not with_parts: the background alone (the plate, its cuts, the legends, the seats the
    moving parts sit in); the parts themselves are rendered one by one by render_parts()."""
    plate_with_holes([(640, 159, 1216, 170, 9)] + [(120 + (i % 4) * 160, 349 + (i // 4) * 160, 118, 118, 19) for i in range(8)])   # the LCD window, the pad cuts
    screen((40, 82, 1240, 236)); case_rim()
    T("NOW", 66, 112, 13, m=M_LEGEND, z=ZS); T("PADS", 66, 152, 13, m=M_LEGEND, z=ZS); T("EDIT", 66, 204, 13, m=M_LEGEND, z=ZS)
    if with_parts:
        T("Bukowski - Modest Mouse", 132, 112, 22, m=M_LEGEND, align="LEFT", z=ZS)
        T("EXPORTED 8 PADS", 132, 152, 26, m=M_LEGEND, align="LEFT", z=ZS)
        T("PAD 1  0:02.0 - 0:09.3  131.2 BPM  GM", 132, 204, 24, m=M_LEGEND, align="LEFT", z=ZS)
    brand(with_parts)
    label_box(40, 248, 700, 614, "PADS  -  PLAY ON THE MPC PADS OR TAP")
    for i in range(8):
        cx, cy = 120 + (i % 4) * 160, 349 + (i // 4) * 160
        pad_static(cx, cy); sy = cy + 78
        rbox(148, 22, 0.006, cx, sy, 0.0, M_WELL)
        lamp_static(cx + 60, sy)
    label_box(716, 248, 1240, 498, "SELECTED PAD")
    for cx in NUDGE_XS: key_static(cx, 296, 96, 44)
    for cx, cap in zip(XS[:3], ["LENGTH", "START ON", "MODE"]):
        T(cap, cx, 335, 9, m=M_LEGEND); knob_static(cx, 377, 24); rbox(116, 22, 0.01, cx, 420, 0.0, M_WELL)
    rbox(116, 34, 0.01, XS[3], 353, 0.0, M_WELL); key_static(XS[3], 405, 112, 44)   # the pad's note, LEARN under it
    for cx in (844, 1100): key_static(cx, 464, 240, 44)
    label_box(716, 512, 1240, 614, "WHOLE RECORD")
    for cx in NUDGE_XS: key_static(cx, 568, 96, 44)
    if not with_parts:
        return
    # the demo's moving parts
    for i in range(8):
        cx, cy = 120 + (i % 4) * 160, 349 + (i // 4) * 160; sy = cy + 78
        pad_cap(cx, cy, None, "up", 106, False, str(i + 1))
        if i == 0: pad_cap(cx, cy, None, "up", 106, True)
        T(CAPTIONS[i], cx - 8, sy, 8, m=M_GREENLCD)
        lamp_cap(cx + 60, sy, i != 3)
    for cx, lab in zip(NUDGE_XS, ["<< BAR", "< BEAT", "SET HERE", "BEAT >", "BAR >"]): key_cap(cx, 296, 96, 44, "cream" if lab == "SET HERE" else "dark", "up", None, lab)
    for cx, val in zip(XS[:3], ["4 BARS", "OFF", "ONE SHOT"]):
        knob_cap(cx, 377, 24, 0.0); T(val, cx, 420, 10, m=M_GREENLCD)
    T("PAD 1  C1", XS[3], 353, 13, m=M_GREENLCD); key_cap(XS[3], 405, 112, 44, "cream", "up", None, "LEARN")
    for cx, lab, lamp in ((844, "RE-ROLL", None), (1100, "ENABLED", "amber")): key_cap(cx, 464, 240, 44, "cream", "up", lamp, lab)
    for cx, (lab, col, lamp) in zip(NUDGE_XS, [("CHOP", "red", None), ("AUTO CHOP", "cream", "amber"), ("BPM SYNC", "cream", "amber"), ("CHOKE", "cream", "amber"), ("EXPORT", "red", None)]): key_cap(cx, 568, 96, 44, col, "up", lamp, lab)


def seats(items, with_parts):
    """items: (cx, cy, w, h, colour, label, lamp): the seats of the keys, and with_parts the caps."""
    for (cx, cy, w, h, col, lab, lamp) in items: key_static(cx, cy, w, h)
    if with_parts:
        for (cx, cy, w, h, col, lab, lamp) in items: key_cap(cx, cy, w, h, col, "up", lamp, lab)


def lcd_legends(items):
    """Printed on the LCD (behind the glass): (text, x, y, size, align)."""
    for (t, x, y, size, al) in items: T(t, x, y, size, m=M_LEGEND, align=al, z=ZS)


def lcd_header(with_parts):
    """The readouts every tab shows: NOW (big) with TIME at the top right, then STATUS and SEARCH (make_tui.py lcd_header_static)."""
    lcd_legends([("NOW", 66, 116, 13, "LEFT"), ("TIME", 1010, 116, 13, "LEFT"), ("STATUS", 66, 156, 13, "LEFT"), ("SEARCH", 676, 156, 13, "LEFT")])
    line(66, 177, 1214, 177, 1.8, m=M_LEGEND, z=ZS)
    if with_parts:
        lcd_legends([("OPEN SESAME - TREVOR NOVA", 132, 114, 30, "LEFT"), ("0:42", 1066, 114, 26, "LEFT"), ("STREAMING", 140, 156, 22, "LEFT"),
                     ("DONE - 12 RESULTS IN 3.1S", 760, 156, 22, "LEFT")])


def build_play(with_parts=True):
    plate_with_holes([(640, 261, 1216, 374, 9)])
    screen((40, 82, 1240, 440)); case_rim(); brand(with_parts)
    lcd_header(with_parts)
    if with_parts:
        for i, t in enumerate(["01  OPEN SESAME - TREVOR NOVA  1996  4:12", "02  AMEN BREAK - THE WINSTONS  1969  2:05", "03  ACID TRACKS - PHUTURE  1987  6:55", "04  DEEP SPACE - NOVA  1994  5:40"]):
            lcd_legends([(t, 80, 218 + i * 61, 20, "LEFT")])
    label_box(40, 456, 780, 614, "TRANSPORT"); label_box(796, 456, 1240, 614, "RESULTS  /  SEARCH")
    items = []
    for i, (lab, cap, lamp) in enumerate([("<<", "BACK 15 S", None), ("> ||", "PLAY / PAUSE", None), ("[]", "STOP", None), (">>", "FORWARD 15 S", None), ("SYNC", "WAIT FOR MPC PLAY", "amber")]):
        cx = 120 + i * 140
        items.append((cx, 540, 110, 62, "cream", lab, lamp)); T(cap, cx, 584, 9, m=M_LEGEND)
    items += [(862, 540, 108, 62, "cream", "< PAGE", None), (976, 540, 108, 62, "cream", "PAGE >", None), (1072, 540, 72, 62, "cream", "*", "amber"), (1175, 540, 108, 62, "red", "SEARCH", None)]; T("KEEP IN MY CRATE", 1072, 584, 8, m=M_LEGEND)
    seats(items, with_parts)
    for cx in (260, 400):   # the play / stop lamps
        rbox(34, 12, 0.02, cx, 505, -0.02, M_KEY["dark"], bev=0.03); rbox(28, 8, 0.002, cx, 505, 0.0, M_WELL)
    if with_parts: rbox(22, 4, 0.012, 260, 505, 0.0, M_LAMP["green"], bev=0.004); rbox(22, 4, 0.012, 400, 505, 0.0, M_LAMPOFF, bev=0.004)


def build_filters(with_parts=True):
    plate_with_holes([(640, 241, 1216, 334, 9)])
    screen((40, 82, 1240, 400)); case_rim(); brand(with_parts)
    lcd_header(with_parts)
    caps = ["GENRE", "STYLE", "DECADE", "REGION", "COUNTRY"]
    for i, cap in enumerate(caps):
        cx = 142 + i * 188
        T("%02d  %s" % (i + 1, cap), cx, 208, 15, m=M_LEGEND, z=ZS)
        if i: line(cx - 94, 192, cx - 94, 342, 1.0, m=M_LEGEND, z=ZS)
    T("STYLE LIST FOLLOWS GENRE   -   COUNTRY LIST FOLLOWS REGION", 640, 366, 13, m=M_LEGEND, z=ZS)
    if with_parts:
        for i, t in enumerate(["ELECTRONIC", "ACID HOUSE", "1990s", "EUROPE", "GERMANY"]): T(t, 142 + i * 188, 268, 26, m=M_LEGEND, z=ZS)
    label_box(40, 414, 1240, 614, "DISCOGS FILTERS")
    items = [(1110, 494, 190, 62, "red", "SEARCH", None)] + [(cx, 583, 56, 44, "cream", lab, None) for cx, lab in ((1020, "<"), (1080, ">"), (1140, "SAVE"), (1200, "DEL"))]
    T("DIG PRESETS", 1110, 548, 9, m=M_LEGEND); T("PRESET", 1105, 208, 15, m=M_LEGEND, z=ZS); line(988, 192, 988, 342, 1.0, m=M_LEGEND, z=ZS)
    for i, cap in enumerate(caps):
        cx = 142 + i * 188
        if i: line(cx - 94, 438, cx - 94, 604, 1.0, m=M_LEGEND)
        T("%02d  %s" % (i + 1, cap), cx, 450, 12, m=M_LEGEND)
        knob_static(cx, 512, 34)
        items += [(cx - 44, 583, 72, 44, "cream", "<", None), (cx + 44, 583, 72, 44, "cream", ">", None)]
        if with_parts: knob_cap(cx, 512, 34, 0.0)
    seats(items, with_parts)


def build_find(with_parts=True):
    plate_with_holes([(640, 215.5, 1216, 283, 9)])
    screen((40, 82, 1240, 349)); case_rim(); brand(with_parts)
    lcd_header(with_parts)
    lcd_legends([("DISCOGS", 72, 196, 15, "LEFT"), ("YOUTUBE", 336, 196, 15, "LEFT"), ("CHANNEL", 750, 196, 15, "LEFT"),
                 ("LENGTH", 336, 226, 11, "LEFT"), ("-", 514, 228, 20, "LEFT"), ("MUSIC ONLY", 336, 260, 11, "LEFT"), ("NAME", 750, 226, 11, "LEFT"), ("TEXT", 72, 319, 12, "LEFT")]
                + [(c, 72, 224 + j * 20, 11, "LEFT") for j, c in enumerate(["GENRE", "STYLE", "DECADE", "COUNTRY"])])
    for x in (316, 730): line(x, 186, x, 292, 1.0, m=M_LEGEND, z=ZS)
    line(66, 298.5, 1214, 298.5, 1.8, m=M_LEGEND, z=ZS)
    label_box(40, 358, 290, 616, "DISCOGS  /  YOURS"); label_box(304, 358, 716, 616, "YOUTUBE   (LENGTHS: LIBRARY TOO)"); label_box(732, 358, 1090, 616, "YOUTUBE CHANNEL"); label_box(1104, 358, 1240, 616, "SEARCH")
    T("THE FIRST TWO USE THE FILTERS TAB", 165, 598, 8, m=M_LEGEND)
    items = [(165, 418, 160, 52, "cream", "DISCOGS", "red"), (165, 486, 160, 52, "cream", "LIBRARY", "red"), (165, 554, 160, 52, "cream", "MY CRATE", "red"), (400, 424, 150, 64, "cream", "YOUTUBE", "red"), (616, 424, 150, 64, "cream", "MUSIC ONLY", "red"),
             (905, 424, 170, 64, "cream", "CHANNEL", "red"), (1172, 440, 112, 84, "dark", "KEYBOARD", None), (1172, 556, 112, 84, "red", "SEARCH", None)]
    for cx, name in ((400, "MIN LENGTH"), (616, "MAX LENGTH"), (905, "CHANNEL  (CHANNELS.TXT)")):
        T(name, cx, 466, 10, m=M_LEGEND); knob_static(cx, 516, 28)
        items += [(cx - 44, 582, 72, 44, "cream", "<", None), (cx + 44, 582, 72, 44, "cream", ">", None)]
        if with_parts: knob_cap(cx, 516, 28, 0.0)
    seats(items, with_parts)


KB_ROWS = ["1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"]
KB_FIELD = (40, 38, 1240, 120)


def build_kb(with_parts=True):
    """The popup keyboard's page: the text field (an LCD) at the top, the keys below (make_tui.py add_keyboard)."""
    plate_with_holes([(640, 79, 1216, 98, 9)])
    screen(KB_FIELD); case_rim()
    T("KEYBOARD", 640, 25, 10, m=M_LEGEND); T("TEXT", 66, 79, 12, m=M_LEGEND, z=ZS)
    items = []
    for ri, row in enumerate(KB_ROWS):
        x0 = 118 + [0, 0, 58, 174][ri]
        for k, ch in enumerate(row): items.append((x0 + k * 116, 176 + ri * 84, 104, 70, "blue" if ri == 0 else "cream", ch, None))
    for lab, cx, cy, w, col in [("HIDE", 140, 548, 200, "dark"), ("SPACE", 520, 548, 500, "cream"), ("CLEAR", 880, 548, 180, "dark"), ("SEARCH", 1130, 548, 220, "red"), ("BACK", 1172, 428, 136, "dark")]:
        items.append((cx, cy, w, 70, col, lab, None))
    seats(items, with_parts)
    if with_parts: T("AMEN BREAK_", 130, 79, 30, m=M_LEGEND, align="LEFT", z=ZS)


PAGES = {"sample": build_sample, "play": build_play, "filters": build_filters, "find": build_find, "kb": build_kb}
PAGE = os.environ.get("CD_PAGE", "sample")


def build(with_parts=True):
    PAGES[PAGE](with_parts)


def render_parts(only=None):
    """Each moving part on its own over a shadow catcher: PNGs in OUT/parts/ named as make_tui.py looks them up."""
    pdir = os.path.join(OUT, "parts"); os.makedirs(pdir, exist_ok=True)
    sc.render.film_transparent = True
    try: sc.cycles.film_transparent_glass = True
    except Exception: pass
    jobs = []   # (file, sprite w, sprite h, centre offset y px, builder, catcher)
    CX, CY = 640, 330
    for (col, w, h, lamp) in KEYS:
        sw, sh = w + 2 * PAD_X, h + PAD_TOP + PAD_BOT
        for state in (("up", "down", "lit") if lamp else ("up", "down")):
            jobs.append(("key_%s_%dx%d_%s_%s" % (col, w, h, lamp or "none", state), sw, sh, sh / 2 - PAD_TOP - h / 2,
                         (lambda col=col, w=w, h=h, lamp=lamp, state=state: key_cap(CX, CY, w, h, col, state, lamp)), True))
    for state in ("up", "down"):
        jobs.append(("pad_%s" % state, 124, 124, 0, (lambda state=state: pad_cap(CX, CY, None, state)), True))
    jobs.append(("pad_sel", 124, 124, 0, (lambda: pad_cap(CX, CY, None, "up", 106, True)), False))
    for r in KNOB_R:
        for f in range(64):
            jobs.append(("knob%d_%02d" % (r, f), 2 * (r + 8), 2 * (r + 8), 0, (lambda f=f, r=r: knob_cap(CX, CY, r, -135 + 270 * f / 63.0)), True))
    for col in BAR_COLS:
        for on in (True, False):
            jobs.append(("bar_%s_%s" % (col, "on" if on else "off"), 32, 12, 0, (lambda col=col, on=on: rbox(22, 4, 0.012, CX, CY, 0.0, M_LAMP[col] if on else M_LAMPOFF, bev=0.004)), True))
    for on in (False, True):
        jobs.append(("lamp_%s" % ("on" if on else "off"), 20, 20, 0, (lambda on=on: lamp_cap(CX, CY, on)), True))
    jobs.append(("gaincap", 26, 44, 0, (lambda: (rbox(18, 34, 0.09, CX, CY, 0.0, M_KEY["dark"], bev=0.04), rbox(2, 28, 0.095, CX, CY, 0.0, M_CREAMINK))), True))
    for nm, mt in (("seg_off", M_RING["dark"]), ("seg_green", M_GREENLCD), ("seg_amber", M_LAMP["amber"]), ("seg_red", M_RING["red"])):
        jobs.append((nm, 16, 14, 0, (lambda mt=mt: rbox(12, 10, 0.014, CX, CY, 0.0, mt)), True))
    for (name, sw, sh, dy, make, catch) in jobs:
        if only and not any(name.startswith(o) for o in only): continue
        before = set(bpy.data.objects)
        cat = catcher() if catch else None
        make()
        set_view(CX, CY + dy, sw, sh); cam_d.ortho_scale = max(sw, sh) / 100.0
        sc.render.filepath = os.path.join(pdir, name + ".png"); bpy.ops.render.render(write_still=True)
        for ob in set(bpy.data.objects) - before: bpy.data.objects.remove(ob, do_unlink=True)
    print("done parts", len(jobs))


sc.view_settings.exposure = -0.1
area_light("top", (-2.0, 1.5, 12.0), (0, 0, 0), 22.0, 800)   # one broad light straight down
for _n, _k in (("key", 0.55), ("fill", 0.9), ("rim", 0.25)): bpy.data.objects[_n].data.energy *= _k
M_GREENLCD.node_tree.nodes["Principled BSDF"].inputs["Emission Strength"].default_value = 0.35
M_GREENLCD.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (0.03, 0.20, 0.03, 1)
if MODE == "parts":
    render_parts(argv[3:] or None)
else:
    run(PAGE, build, [])
