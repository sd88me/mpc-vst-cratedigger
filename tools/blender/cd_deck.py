"""Crate Digger's DECK look in Blender (Cycles): the turntable half of the page (x 0..612 of the 1280 x 628 skin): a satin silver plinth, the platter with
its strobe dots, the grooved record and label, the tonearm's base, the pitch fader's slot, and the seats of the keys. Positions are the ones
tools/mockup_skin_deck.py draws (platter centre (190, 180), pivot (578, 118) ...); the moving parts (arm frames, keys, fader cap) are rendered by render_parts().
   docker run --rm -u $(id -u) -e SCALE=1 -e CD_PAGE=deck -v $PWD:/w -v ~/mpc-vst-mono101/tools/fonts:/fonts:ro -v ~/mpc-vst-profit5/skin/fonts:/fonts2:ro \
       analogspice-blender blender -b -P tools/blender/cd_deck.py -- /w/build/blender full 32"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib import *          # noqa: F401,F403
from lib import _inp

CX, CY = 190, 180                                         # platter centre
R_PLATTER, R_VINYL, R_LABEL, R_DISP = 350, 328, 172, 148
PIVOT = (578, 118)
PLINTH_X = 612
STROBE_ROWS = [(R_VINYL + 5.0, 600), (R_VINYL + 9.2, 610), (R_VINYL + 13.4, 622), (R_VINYL + 17.4, 632)]

M_LEGEND = mat("legend", (0.035, 0.032, 0.03), 0.85, spec=0.1)
M_SILVER = brushed((0.50, 0.50, 0.49))
M_WELL = mat("well", (0.008, 0.008, 0.009), 0.7, spec=0.2)
M_ALU = mat("alu", (0.52, 0.52, 0.50), 0.30, metal=0.95, spec=0.5)
M_CHROME = mat("chrome", (0.9, 0.9, 0.88), 0.12, metal=1.0, spec=0.6)
M_DOT = mat("dot", (0.10, 0.10, 0.10), 0.45, metal=0.6)
M_PAPER = mat("paper", (0.52, 0.45, 0.33), 0.8, spec=0.1, noise_bump=0.12, noise_col=0.08)
M_DISPLAY = mat("display", (0.004, 0.004, 0.004), 0.12, spec=0.7)
M_KEYS = {"silver": mat("k_silver", (0.46, 0.46, 0.44), 0.30, spec=0.5), "black": mat("k_black", (0.035, 0.035, 0.04), 0.32, spec=0.55)}
M_LAMPS = {"red": mat("lamp_red", (1.0, 0.1, 0.05), 0.3, emit=(1.0, 0.06, 0.03), emit_s=3.0), "amber": mat("lamp_amber", (1.0, 0.55, 0.05), 0.3, emit=(1.0, 0.5, 0.04), emit_s=3.0)}
M_LAMPOFF = mat("lamp_off", (0.10, 0.05, 0.04), 0.4, spec=0.3)
M_WOOD = mat("wood", (0.22, 0.12, 0.06), 0.55, spec=0.3, noise_bump=0.1)


def T(s, x, y, size, m=None, z=0.003, **kw):
    o = text(s, x, y, size, m=m or M_LEGEND, **kw); o.location.z = z; return o


def rbox(w, h, d, cx, cy, z0, m, bev=None):
    o = box("b", w / 100.0, h / 100.0, d, (X(cx), Y(cy), z0 + d / 2), m)
    if bev: bevel(o, bev, 4)
    return o


def disc(r_px, z0, h, m, cx, cy, segs=128, r_top=None, bev=None):
    c = cylinder("disc", r_px / 100.0, h, z0, m, segs=segs, r_top=(r_top / 100.0 if r_top else None))
    c.location = (X(cx), Y(cy), 0)
    if bev: bevel(c, bev, 3)
    smooth(c)
    return c


def add_rings(m, scale, strength, distortion=0.15):
    """Fine concentric grooves (a bump from a ring texture round the object's own origin)."""
    nt = m.node_tree; b = nt.nodes["Principled BSDF"]; L = nt.links.new
    tc = nt.nodes.new("ShaderNodeTexCoord"); w = nt.nodes.new("ShaderNodeTexWave")
    w.wave_type = "RINGS"; w.rings_direction = "Z"; w.wave_profile = "SIN"
    w.inputs["Scale"].default_value = scale; w.inputs["Distortion"].default_value = distortion; w.inputs["Detail"].default_value = 1.0
    bp = nt.nodes.new("ShaderNodeBump"); bp.inputs["Strength"].default_value = strength; bp.inputs["Distance"].default_value = 0.002
    L(tc.outputs["Object"], w.inputs["Vector"]); L(w.outputs["Fac"], bp.inputs["Height"]); L(bp.outputs["Normal"], b.inputs["Normal"])


def vinyl_mat():
    """Black vinyl: radial anisotropy (the sheen), fine grooves modulating the roughness and the bump, and a few smoother bands between tracks."""
    m = mat("vinyl", (0.006, 0.006, 0.007), 0.30, spec=0.45)
    nt = m.node_tree; b = nt.nodes["Principled BSDF"]; L = nt.links.new
    an = _inp(b, "Anisotropic")
    if an: an.default_value = 0.85
    tg = nt.nodes.new("ShaderNodeTangent"); tg.direction_type = "RADIAL"; tg.axis = "Z"
    tin = _inp(b, "Tangent")
    if tin: L(tg.outputs[0], tin)
    tc = nt.nodes.new("ShaderNodeTexCoord")
    g = nt.nodes.new("ShaderNodeTexWave"); g.wave_type = "RINGS"; g.rings_direction = "Z"; g.wave_profile = "SIN"
    g.inputs["Scale"].default_value = 520.0; g.inputs["Distortion"].default_value = 0.6; g.inputs["Detail"].default_value = 2.0
    L(tc.outputs["Object"], g.inputs["Vector"])
    rr = nt.nodes.new("ShaderNodeMapRange"); rr.inputs["To Min"].default_value = 0.20; rr.inputs["To Max"].default_value = 0.46
    L(g.outputs["Fac"], rr.inputs["Value"]); L(rr.outputs["Result"], b.inputs["Roughness"])
    bp = nt.nodes.new("ShaderNodeBump"); bp.inputs["Strength"].default_value = 0.35; bp.inputs["Distance"].default_value = 0.002
    L(g.outputs["Fac"], bp.inputs["Height"]); L(bp.outputs["Normal"], b.inputs["Normal"])
    # the lead-in, the gaps between tracks and the run-out groove: smoother, so they catch the light differently
    t = nt.nodes.new("ShaderNodeTexWave"); t.wave_type = "RINGS"; t.rings_direction = "Z"; t.wave_profile = "SAW"
    t.inputs["Scale"].default_value = 5.5; t.inputs["Distortion"].default_value = 0.0
    L(tc.outputs["Object"], t.inputs["Vector"])
    cr = nt.nodes.new("ShaderNodeValToRGB"); cr.color_ramp.elements[0].position = 0.93; cr.color_ramp.elements[0].color = (0, 0, 0, 1)
    cr.color_ramp.elements[1].position = 0.97; cr.color_ramp.elements[1].color = (1, 1, 1, 1)
    L(t.outputs["Fac"], cr.inputs["Fac"])
    mx = nt.nodes.new("ShaderNodeMath"); mx.operation = "MULTIPLY_ADD"; mx.inputs[1].default_value = -0.16
    L(cr.outputs["Color"], mx.inputs[0]); L(rr.outputs["Result"], mx.inputs[2]); L(mx.outputs[0], b.inputs["Roughness"])
    return m


M_VINYL = vinyl_mat()
M_PLATTER = mat("platter", (0.46, 0.46, 0.45), 0.32, metal=0.95, spec=0.5)
add_rings(M_PLATTER, 90.0, 0.10)



WEAR = 0.4   # how much of the wear shows (1 was too much)


def patina(m, stain=0.20, grit=0.30, scratch=0.18, dust=0.0, seed=0.0):
    """Wear for a material: soft stains and tarnish (multiplied into the colour), grit (dark specks and pits), fine scratches in random
    directions (a bump on top of whatever bump it has) and, if dust > 0, pale specks. Textures use world position so the size doesn't depend on the object."""
    stain, grit, scratch, dust = [v * WEAR for v in (stain, grit, scratch, dust)]
    nt = m.node_tree; b = nt.nodes["Principled BSDF"]; L = nt.links.new
    geo = nt.nodes.new("ShaderNodeNewGeometry")
    def mapped(scale, sx=1.0, sy=1.0, rot=0.0, off=0.0):
        mp = nt.nodes.new("ShaderNodeMapping"); mp.inputs["Scale"].default_value = (scale * sx, scale * sy, scale)
        mp.inputs["Rotation"].default_value = (0, 0, rot); mp.inputs["Location"].default_value = (seed + off, seed * 0.7, 0)
        L(geo.outputs["Position"], mp.inputs["Vector"]); return mp
    base = tuple(b.inputs["Base Color"].default_value)[:3]
    # stains: low-frequency noise darkens / tints the base colour
    n1 = nt.nodes.new("ShaderNodeTexNoise"); n1.inputs["Scale"].default_value = 1.6; n1.inputs["Detail"].default_value = 7; n1.inputs["Roughness"].default_value = 0.62
    L(mapped(1.0).outputs["Vector"], n1.inputs["Vector"])
    r1 = nt.nodes.new("ShaderNodeMapRange"); r1.inputs["From Min"].default_value = 0.35; r1.inputs["From Max"].default_value = 0.70
    r1.inputs["To Min"].default_value = 1.0 - stain; r1.inputs["To Max"].default_value = 1.0
    L(n1.outputs["Fac"], r1.inputs["Value"])
    # grit: dark specks and pits
    v = nt.nodes.new("ShaderNodeTexVoronoi"); v.feature = "DISTANCE_TO_EDGE" if False else "F1"; v.inputs["Scale"].default_value = 60.0
    L(mapped(1.0, off=3.1).outputs["Vector"], v.inputs["Vector"])
    r2 = nt.nodes.new("ShaderNodeMapRange"); r2.inputs["From Min"].default_value = 0.0; r2.inputs["From Max"].default_value = 0.10
    r2.inputs["To Min"].default_value = 1.0 - grit; r2.inputs["To Max"].default_value = 1.0
    L(v.outputs["Distance"], r2.inputs["Value"])
    # a second, finer layer of mottling so large areas are not clean
    n3 = nt.nodes.new("ShaderNodeTexNoise"); n3.inputs["Scale"].default_value = 24.0; n3.inputs["Detail"].default_value = 5
    L(mapped(1.0, off=7.7).outputs["Vector"], n3.inputs["Vector"])
    r3 = nt.nodes.new("ShaderNodeMapRange"); r3.inputs["From Min"].default_value = 0.3; r3.inputs["From Max"].default_value = 0.7
    r3.inputs["To Min"].default_value = 1.0 - stain * 0.5; r3.inputs["To Max"].default_value = 1.0
    L(n3.outputs["Fac"], r3.inputs["Value"])
    col = nt.nodes.new("ShaderNodeMixRGB"); col.blend_type = "MULTIPLY"; col.inputs["Fac"].default_value = 1.0; col.inputs["Color1"].default_value = base + (1.0,)
    L(r1.outputs["Result"], col.inputs["Color2"])
    c2 = nt.nodes.new("ShaderNodeMixRGB"); c2.blend_type = "MULTIPLY"; c2.inputs["Fac"].default_value = 1.0
    L(col.outputs["Color"], c2.inputs["Color1"]); L(r2.outputs["Result"], c2.inputs["Color2"])
    c3 = nt.nodes.new("ShaderNodeMixRGB"); c3.blend_type = "MULTIPLY"; c3.inputs["Fac"].default_value = 1.0
    L(c2.outputs["Color"], c3.inputs["Color1"]); L(r3.outputs["Result"], c3.inputs["Color2"])
    last = c3
    if dust:      # pale specks
        dv = nt.nodes.new("ShaderNodeTexVoronoi"); dv.inputs["Scale"].default_value = 48.0
        L(mapped(1.0, off=11.3).outputs["Vector"], dv.inputs["Vector"])
        rd = nt.nodes.new("ShaderNodeMapRange"); rd.inputs["From Min"].default_value = 0.0; rd.inputs["From Max"].default_value = 0.05
        rd.inputs["To Min"].default_value = dust; rd.inputs["To Max"].default_value = 0.0
        L(dv.outputs["Distance"], rd.inputs["Value"])
        c4 = nt.nodes.new("ShaderNodeMixRGB"); c4.blend_type = "ADD"; c4.inputs["Fac"].default_value = 1.0
        L(c3.outputs["Color"], c4.inputs["Color1"]); L(rd.outputs["Result"], c4.inputs["Color2"]); last = c4
    L(last.outputs["Color"], b.inputs["Base Color"])
    # scratches: thin stretched noise in two directions, as a bump on top of the existing normal
    sh = None
    for k, (rot, sx, sy) in enumerate(((0.35, 1.0, 22.0), (-1.1, 1.0, 30.0))):
        nz = nt.nodes.new("ShaderNodeTexNoise"); nz.inputs["Scale"].default_value = 3.2; nz.inputs["Detail"].default_value = 2
        L(mapped(1.0, sx, sy, rot, off=1.7 * k).outputs["Vector"], nz.inputs["Vector"])
        rr = nt.nodes.new("ShaderNodeMapRange"); rr.inputs["From Min"].default_value = 0.64; rr.inputs["From Max"].default_value = 0.68
        rr.inputs["To Min"].default_value = 0.0; rr.inputs["To Max"].default_value = 1.0
        L(nz.outputs["Fac"], rr.inputs["Value"])
        if sh is None: sh = rr
        else:
            ad = nt.nodes.new("ShaderNodeMath"); ad.operation = "ADD"; L(sh.outputs["Result"], ad.inputs[0]); L(rr.outputs["Result"], ad.inputs[1]); sh = ad
    bp = nt.nodes.new("ShaderNodeBump"); bp.inputs["Strength"].default_value = scratch; bp.inputs["Distance"].default_value = 0.004
    L(sh.outputs[0] if sh.bl_idname == "ShaderNodeMath" else sh.outputs["Result"], bp.inputs["Height"])
    if b.inputs["Normal"].is_linked:
        L(b.inputs["Normal"].links[0].from_socket, bp.inputs["Normal"])
    L(bp.outputs["Normal"], b.inputs["Normal"])
    return m


patina(M_SILVER, stain=0.28, grit=0.45, scratch=0.45, dust=0.08, seed=1.0)
patina(M_PLATTER, stain=0.18, grit=0.40, scratch=0.35, dust=0.05, seed=2.0)
patina(M_ALU, stain=0.22, grit=0.40, scratch=0.3, seed=3.0)
patina(M_VINYL, stain=0.0, grit=0.0, scratch=0.10, dust=0.07, seed=4.0)
patina(M_KEYS["silver"], stain=0.26, grit=0.45, scratch=0.25, dust=0.06, seed=5.0)
patina(M_KEYS["black"], stain=0.12, grit=0.30, scratch=0.2, dust=0.06, seed=6.0)
patina(M_PAPER, stain=0.30, grit=0.30, scratch=0.15, seed=7.0)


def plinth():
    """A satin silver slab, square cornered, with a small chamfer (one flat facet, not a roll) round its top edge and round the platter's hole."""
    x0, x1 = -20, PLINTH_X
    o = box("plinth", (x1 - x0) / 100.0, PH / 100.0 + 1.0, 0.30, (X((x0 + x1) / 2), 0, -0.15), M_SILVER); bevel(o, 0.011, 1)
    c = bpy.data.objects.new("cut", None)
    cut = cylinder("cutter", (R_PLATTER + 7) / 100.0, 1.0, -0.6, None, segs=160); cut.location = (X(CX), Y(CY), 0); cut.hide_render = True
    bo = o.modifiers.new("hole", "BOOLEAN"); bo.operation = "DIFFERENCE"; bo.object = cut
    bevel(o, 0.007, 1)
    disc(R_PLATTER + 6, -0.55, 0.5, M_WELL, CX, CY)                       # the dark recess under it
    return o


def strobe_dots():
    """Four rows of small dots round the platter's rim (only those that fall on the page)."""
    bm = bmesh.new()
    for rr, n in STROBE_ROWS:
        for i in range(n):
            t = 2 * math.pi * i / n
            x, y = CX + rr * math.cos(t), CY + rr * math.sin(t)
            if x < -4 or x > PLINTH_X + 4 or y < -4 or y > PH + 4: continue
            bmesh.ops.create_cone(bm, cap_ends=True, segments=6, radius1=0.0115, radius2=0.0115, depth=0.006,
                                  matrix=__import__("mathutils").Matrix.Translation((X(x), Y(y), 0.0205)))
    return mesh_obj("strobe", bm, M_DOT)


def platter_and_record():
    disc(R_PLATTER, -0.10, 0.12, M_PLATTER, CX, CY, segs=192, bev=0.012)               # the platter, proud of the plinth
    disc(R_VINYL + 2, 0.019, 0.004, M_ALU, CX, CY, segs=192)                              # the bevel's inner ring
    strobe_dots()
    disc(R_VINYL, 0.022, 0.026, M_VINYL, CX, CY, segs=192, bev=0.008)                     # the record
    disc(R_LABEL, 0.048, 0.006, M_PAPER, CX, CY, segs=128)                                # the label
    disc(R_DISP, 0.0545, 0.004, M_DISPLAY, CX, CY, segs=128, bev=0.002)                   # the display's glass
    disc(5, 0.056, 0.05, M_CHROME, CX, CY, segs=32, r_top=4)                              # the spindle
    # the strobe lamp at the rim (bottom left): the housing and its dark lens
    a = math.radians(113)
    hx, hy = CX + (R_PLATTER + 16) * math.cos(a), CY + (R_PLATTER + 16) * math.sin(a)
    disc(11, -0.02, 0.05, M_KEYS["black"], hx, hy, segs=48, bev=0.008)
    disc(8, 0.030, 0.018, M_LAMPOFF, hx, hy, segs=48, r_top=7, bev=0.006)


def tonearm_base():
    px, py = PIVOT
    disc(45, -0.01, 0.05, M_WELL, px, py, segs=96)
    disc(43, 0.0, 0.06, M_ALU, px, py, segs=96, r_top=41, bev=0.012)
    add_rings(M_ALU, 60.0, 0.08)
    disc(29, 0.06, 0.012, M_KEYS["black"], px, py, segs=96)
    for i in range(36):                                                                   # the height scale printed round the collar
        a = math.radians(i * 10)
        r0 = 25.5 if i % 3 else 23.5
        line(px + r0 * math.cos(a), py + r0 * math.sin(a), px + 28 * math.cos(a), py + 28 * math.sin(a), 1.0, m=None, z=0.0725)
    disc(19, 0.072, 0.035, M_ALU, px, py, segs=64, bev=0.008)                             # the gimbal
    disc(7, 0.107, 0.02, M_KEYS["black"], px, py, segs=32)
    # anti-skate dial, arm rest, the 45 adapter
    disc(8, 0.0, 0.04, M_KEYS["black"], 603, 150, segs=32, bev=0.006)
    disc(7.5, 0.0, 0.03, M_KEYS["black"], 586, 254, segs=32); disc(5, 0.03, 0.01, M_ALU, 586, 254, segs=32)
    disc(14, 0.0, 0.025, M_CHROME, 528, 36, segs=64, r_top=13, bev=0.006); disc(3.5, 0.025, 0.012, M_ALU, 528, 36, segs=24)


def pitch_fader():
    rbox(18, 238, 0.04, 588, 409, -0.04, M_KEYS["black"], bev=0.02)                       # the slot's shoulders
    rbox(8, 230, 0.004, 588, 409, 0.0, M_WELL)
    for i, lab in enumerate(("8", "6", "4", "2", "0", "2", "4", "6", "8")):
        y = 302 + i * 26.5
        line(570, y, 576, y, 1.2)
        if lab != "0": T(lab, 562, y, 6.5)
        if i in (0, 8): T("+" if i == 0 else "-", 552, y, 8)
    disc(3.6, 0.0, 0.01, M_KEYS["black"], 563, 408, segs=24); disc(2.6, 0.01, 0.006, mat("led_off", (0.05, 0.2, 0.08), 0.3), 563, 408, segs=24)
    T("PITCH", 588, 538, 8, track=0.12)
    disc(11, 0.0, 0.03, M_KEYS["black"], 537, 537, segs=32, bev=0.006); T("RESET", 537, 553, 6.5)


DECK_KEYS = [  # (param, cx, cy, w, h, colour, lamp)
    ("play_pause", 68, 586, 116, 64, "silver", None), ("speed_33", 168, 600, 56, 32, "silver", "red"), ("speed_45", 232, 600, 56, 32, "silver", "red"),
    ("rewind_15", 313, 591, 74, 50, "black", None), ("stop", 397, 591, 74, 50, "black", None), ("forward_15", 481, 591, 74, 50, "black", None),
    ("transport_sync", 568, 591, 76, 50, "silver", "amber")]
LIT = ("speed_33", "speed_45", "transport_sync")        # the toggles: their on image is the lit key; the others' is pressed


def key_static(cx, cy, w, h):
    rbox(w + 6, h + 6, 0.03, cx, cy, -0.03, M_KEYS["black"], bev=0.025)
    rbox(w + 2, h + 2, 0.002, cx, cy, -0.002, M_WELL)


def key_cap(cx, cy, w, h, col, state="up", lamp=None):
    dz = -0.02 if state == "down" else 0.0
    k = rbox(w - 2, h - 2, 0.07, cx, cy, -0.002 + dz, M_KEYS[col], bev=0.05); bevel(k, 0.018, 3)
    if lamp:
        rbox(max(10, w * 0.3), 3.2, 0.012, cx, cy - h / 2 + 7, 0.066 + dz, M_LAMPS[lamp] if state == "lit" else M_LAMPOFF, bev=0.004)


def build(with_parts=True):
    build_scene(with_parts)
    tilt_world()


def build_scene(with_parts=True):
    # beyond the plinth, a placeholder for the crate (wood) so the plinth's edge and shadow read
    rbox(PW - PLINTH_X + 40, PH + 40, 0.02, (PLINTH_X + PW) / 2 + 20, PH / 2, -0.32, M_WOOD)
    plinth(); platter_and_record(); tonearm_base(); pitch_fader()
    for (nm, cx, cy, w, h, col, lamp) in DECK_KEYS: key_static(cx, cy, w, h)
    T("SPEED", 200, 574, 8.5, track=0.15)
    for x, lab in ((313, "-15 S"), (397, "STOP"), (481, "+15 S")): T(lab, x, 556, 8.5, track=0.1)
    if with_parts:
        for (nm, cx, cy, w, h, col, lamp) in DECK_KEYS: key_cap(cx, cy, w, h, col, "up", lamp)


# ---- the slight tilt back: the camera leans over the page's near edge, the scene is stretched by 1/cos so every flat surface at z = 0 keeps its page
# position (the live parts and the other layers of the skin still line up), and raised things show their near sides (platter, record, plinth, keys)
TILT = math.radians(float(os.environ.get("TILT", "0")))      # 0: the user dropped the tilt (a flat plan view); the code stays for a later try
import lib as _lib
_orig_view = _lib.set_view


def _tilted_view(cx_px, cy_px, w_px, h_px):
    _orig_view(cx_px, cy_px, w_px, h_px)
    d = 20.0
    cam.rotation_euler = (TILT, 0, 0)
    cam.location = (X(cx_px), Y(cy_px) * 1.0 - d * math.sin(TILT) + 0.0, d * math.cos(TILT))


_lib.set_view = _tilted_view
set_view = _tilted_view


def tilt_world(keep=()):
    """Parent everything but the lights and camera to one empty stretched in y by 1/cos(tilt)."""
    root = bpy.data.objects.new("world", None); sc.collection.objects.link(root); root.scale = (1.0, 1.0 / math.cos(TILT), 1.0)
    for o in list(bpy.data.objects):
        if o is root or o.parent is not None or o.type in ("LIGHT", "CAMERA") or o in keep: continue
        o.parent = root
    return root


sc.view_settings.exposure = -0.1
area_light("top", (-2.0, 1.5, 12.0), (0, 0, 0), 22.0, 800)
for _n, _k in (("key", 0.55), ("fill", 0.9), ("rim", 0.25)): bpy.data.objects[_n].data.energy *= _k
# two small bright sources, seen only in reflections: the light that rakes across the record's grooves (the X-shaped sheen) and the bevels
softbox((-3.0, 2.6, 5.0), 2.2, 9.0); softbox((3.5, -2.8, 5.0), 1.6, 4.0)

# ---- the tonearm: built flat at rot = 0 as the PIL art draws it (tools/mockup_skin_deck.py arm_parts), turned about the pivot per frame -----------------
STYLUS_HEAD = (414, 344)
ARM_S = ((0.036, 0.0), (0.40, 0.045), (0.72, -0.115), (1.0, 0.0))
ARM_FRAMES = 32
ARM_REGION = (300, 40, 360, 430)        # x, y, w, h of the frames on the page (skin_deck.py crops them to what they draw)
ZA = 0.15                                # the arm's height above the plinth


def _local(origin, ux, uy):
    qx, qy = -uy, ux
    return lambda a, b: (origin[0] + ux * a + qx * b, origin[1] + uy * a + qy * b)


def _bez(p0, p1, p2, p3, n=40):
    out = []
    for i in range(n + 1):
        t = i / n; u = 1 - t
        out.append((u**3 * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t**3 * p3[0], u**3 * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t**3 * p3[1]))
    return out


def arm_frame(rot=0.0):
    """(A, Q, head, n): A(a, b) along / across the pivot-to-head line, Q(a, b) the headshell's frame (as the PIL art), the arm turned by rot."""
    px, py = PIVOT
    c, sn = math.cos(rot), math.sin(rot)
    hx, hy = STYLUS_HEAD
    hx, hy = px + (hx - px) * c - (hy - py) * sn, py + (hx - px) * sn + (hy - py) * c
    n = math.hypot(hx - px, hy - py)
    A = _local(PIVOT, (hx - px) / n, (hy - py) / n)
    (a2, b2), (a3, b3) = ARM_S[2], ARM_S[3]
    tx, ty = A((a3 - a2) * n, (b3 - b2) * n); tx -= px; ty -= py
    m = math.hypot(tx, ty); vx, vy = tx / m, ty / m
    return A, _local(_local((hx, hy), vx, vy)(5, 0), vx, vy), (hx, hy), n


def arm_rots():
    """The rotation that puts the stylus on each of the 32 radii, from the lead-in to the run-out."""
    out = []
    radii = [R_VINYL - 9 - (R_VINYL - 9 - (R_LABEL + 18)) * i / (ARM_FRAMES - 1) for i in range(ARM_FRAMES)]
    for radius in radii:
        f = lambda rot: math.hypot(*(q - w for q, w in zip(arm_frame(rot)[1](56, 0), (CX, CY)))) - radius
        lo, hi = -0.7, 0.7; flo = f(lo)
        for _ in range(40):
            mid = (lo + hi) / 2
            if (f(mid) > 0) == (flo > 0): lo, flo = mid, f(mid)
            else: hi = mid
        out.append((lo + hi) / 2)
    return out


def _bl(pt, z):
    """A page point to the arm root's local frame (x right, y up, pixels / 100)."""
    return ((pt[0] - PIVOT[0]) / 100.0, -(pt[1] - PIVOT[1]) / 100.0, z)


def curve_tube(pts, r_px, z, m, root):
    cu = bpy.data.curves.new("tube", "CURVE"); cu.dimensions = "3D"; cu.bevel_depth = r_px / 100.0; cu.bevel_resolution = 6; cu.resolution_u = 4
    sp = cu.splines.new("POLY"); sp.points.add(len(pts) - 1)
    for i, q in enumerate(pts):
        x, y, zz = _bl(q, z); sp.points[i].co = (x, y, zz, 1.0)
    o = bpy.data.objects.new("tube", cu); link(o, m); o.parent = root
    for e in (o,): pass
    return o


def prism(pts_px, z0, h, m, root, bev=0.01):
    """A flat polygon (page points) extruded up from z0 by h."""
    bm = bmesh.new()
    vs = [bm.verts.new(_bl(q, z0)) for q in pts_px]
    f = bm.faces.new(vs)
    r = bmesh.ops.extrude_face_region(bm, geom=[f]); top = [v for v in r["geom"] if isinstance(v, bmesh.types.BMVert)]
    bmesh.ops.translate(bm, verts=top, vec=(0, 0, h))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    o = mesh_obj("prism", bm, m); o.parent = root
    if bev: bevel(o, bev, 2)
    return o


def axis_cyl(A, a0, a1, r_px, m, root, z=ZA, segs=48, r_end=None):
    """A cylinder lying along the arm's axis from a0 to a1 (pixels along it), r_px wide."""
    p0, p1 = A(a0, 0), A(a1, 0)
    ang = math.atan2(-(p1[1] - p0[1]), p1[0] - p0[0])
    L = math.hypot(p1[0] - p0[0], p1[1] - p0[1])
    c = cylinder("acyl", r_px / 100.0, L / 100.0, -L / 200.0, m, segs=segs, r_top=(r_end / 100.0 if r_end else None))
    c.rotation_euler = (0, math.pi / 2, ang)
    x, y, _ = _bl(((p0[0] + p1[0]) / 2, (p0[1] + p1[1]) / 2), z); c.location = (x, y, z); c.parent = root
    smooth(c); return c


def disc_at(pt, r_px, z0, h, m, root, segs=48):
    c = cylinder("d", r_px / 100.0, h, 0.0, m, segs=segs); x, y, _ = _bl(pt, 0); c.location = (x, y, z0); c.parent = root; smooth(c); return c


def build_arm(rot):
    """The tonearm turned by rot about the pivot; returns the root empty."""
    root = bpy.data.objects.new("armroot", None); sc.collection.objects.link(root)
    root.location = (X(PIVOT[0]), Y(PIVOT[1]), 0); root.rotation_euler = (0, 0, -rot)
    # built unturned: the arm's frame at rot 0, the root turns it
    A, Q, head, n = arm_frame(0.0)
    P = lambda a, b: Q(a - 5, b)
    pts = [A(a * n, b * n) for a, b in ARM_S]
    curve_tube(_bez(*pts), 4.25, ZA, M_CHROME, root)
    curve_tube([A(-6, 0), A(-38, 0)], 3.5, ZA, M_CHROME, root)
    axis_cyl(A, -20, -34, 13, M_KEYS["black"], root)                                   # the counterweight's knurled body
    axis_cyl(A, -34, -39, 11, M_CHROME, root, r_end=10)                                # its chromed end cap
    axis_cyl(A, -15, -20, 13.5, M_ALU, root)                                           # the scale ring nearest the pivot
    for i in range(9):
        b = -12 + i * 3
        p0, p1 = A(-16, b), A(-19 if i % 2 == 0 else -17.5, b)
        disc_at(((p0[0] + p1[0]) / 2, (p0[1] + p1[1]) / 2), 0.7, ZA + 0.125, 0.01, M_KEYS["black"], root, segs=8)
    for a in (12, 15): axis_cyl(A, a - 1.5, a + 1.5, 6.5, M_KEYS["black"], root)       # the collar at the gimbal
    axis_cyl(A, 12, 15, 4.2, M_ALU, root, z=ZA + 0.075)
    disc_at(PIVOT, 8, ZA - 0.03, 0.09, M_ALU, root)                                    # the bearing cap
    shell = [(0, -7), (10, -12), (50, -12), (54, -9), (54, 9), (50, 12), (10, 12), (0, 7)]
    prism([Q(a, b) for a, b in shell], ZA - 0.035, 0.06, M_KEYS["black"], root, bev=0.012)                     # the headshell
    prism([P(a, b) for a, b in ((-4, -6.5), (5, -6.5), (5, 6.5), (-4, 6.5))], ZA - 0.03, 0.075, M_KEYS["black"], root)    # the locking nut
    prism([P(a, b) for a, b in ((-2, -6.5), (0, -6.5), (0, 6.5), (-2, 6.5))], ZA - 0.03, 0.08, M_ALU, root, bev=0)
    prism([Q(a, b) for a, b in ((26, -8.5), (49, -8.5), (52, -6), (52, 6), (49, 8.5), (26, 8.5))], ZA - 0.075, 0.06, M_KEYS["black"], root, bev=0.01)   # the cartridge
    prism([Q(a, b) for a, b in ((28, -8.5), (47, -8.5), (47, -5), (28, -5))], ZA - 0.012, 0.02, M_CART_RED, root, bev=0.004)
    prism([Q(a, b) for a, b in ((52, -4.5), (58, -4.5), (58, 4.5), (52, 4.5))], ZA - 0.09, 0.05, M_DOT, root, bev=0.006)                          # the stylus guard
    curve_tube(_bez(Q(16, -12), Q(17, -21), Q(21, -28), Q(29, -32), 16), 1.5, ZA - 0.01, M_CHROME, root)                                        # the finger lift
    for a in (16, 22):
        for b in (-4, 4): disc_at(Q(a, b), 1.5, ZA + 0.027, 0.01, M_ALU, root, segs=12)
    return root


M_CART_RED = mat("cart_red", (0.55, 0.06, 0.04), 0.4, spec=0.4)


# ---- the moving parts, one by one over a shadow catcher ------------------------------------------------------------------------------------------------
def render_parts(only=None):
    pdir = os.path.join(OUT, "parts"); os.makedirs(pdir, exist_ok=True)
    sc.render.film_transparent = True
    try: sc.cycles.film_transparent_glass = True
    except Exception: pass
    jobs = []    # (name, region (cx, cy, w, h) in page px, make(), catcher z)
    for (nm, cx, cy, w, h, col, lamp) in DECK_KEYS:
        for state in (("up", "down", "lit") if (lamp or nm in LIT) else ("up", "down")):
            jobs.append(("dkey_%s_%s" % (nm, state), (cx, cy, w + 16, h + 16), (lambda cx=cx, cy=cy, w=w, h=h, col=col, lamp=lamp, state=state: key_cap(cx, cy, w, h, col, state, lamp)), 0.0))
    for state in ("up", "down"):
        jobs.append(("dreset_%s" % state, (537, 537, 30, 30), (lambda state=state: disc(9, 0.0 - (0.012 if state == "down" else 0), 0.04, M_RESET, 537, 537, segs=48, bev=0.008)), 0.0))
    jobs.append(("dpitchcap", (588, 400, 58, 40), (lambda: pitch_cap(588, 400)), 0.0))
    rots = arm_rots()
    for i, rot in enumerate(rots):
        jobs.append(("darm_%02d" % i, (ARM_REGION[0] + ARM_REGION[2] / 2, ARM_REGION[1] + ARM_REGION[3] / 2, ARM_REGION[2], ARM_REGION[3]), (lambda rot=rot: build_arm(rot)), 0.048))
    for (name, (cx, cy, w, h), make, cz) in jobs:
        if only and not any(name.startswith(o) for o in only): continue
        before = set(bpy.data.objects)
        cat = catcher(); cat.location.z = cz
        make()
        tilt_world(keep=())
        set_view(cx, cy, w, h); cam_d.ortho_scale = max(w, h) / 100.0
        sc.render.filepath = os.path.join(pdir, name + ".png"); bpy.ops.render.render(write_still=True)
        for ob in set(bpy.data.objects) - before: bpy.data.objects.remove(ob, do_unlink=True)
    print("done parts", len(jobs))


M_RESET = mat("reset", (0.50, 0.50, 0.48), 0.30, metal=0.8, spec=0.5)


def pitch_cap(cx, cy):
    """The pitch fader's cap: silver, ribbed across with a black centre line."""
    k = rbox(42, 24, 0.07, cx, cy, 0.0, M_KEYS["silver"], bev=0.04); bevel(k, 0.012, 2)
    for kk in (-8, -5, -2, 2, 5, 8): rbox(36, 0.9, 0.004, cx, cy + kk, 0.07, M_KEYS["black"])
    rbox(36, 1.4, 0.006, cx, cy, 0.071, M_WELL)

if MODE == "parts":
    render_parts(argv[3:] or None)
else:
    run("deck", build, [])
