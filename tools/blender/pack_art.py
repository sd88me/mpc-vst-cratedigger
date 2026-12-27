#!/usr/bin/env python3
"""Pack the rendered art (build/blender, made by render.sh) into tools/blender/art/*.webp (lossless), which the skin is built from: the renders are not in
git and take hours, so a clean checkout (the release workflow) needs these. Only the pictures already there are refreshed; name new ones on the command line.
  tools/blender/pack_art.py [new_part ...]"""
import glob, os, sys
from PIL import Image
HERE = os.path.dirname(os.path.abspath(__file__)); SRC = os.path.join(HERE, "..", "..", "build", "blender"); ART = os.path.join(HERE, "art")
for n in sorted({os.path.basename(p)[:-5] for p in glob.glob(ART + "/*.webp")} | set(sys.argv[1:])):
    p = next((q for q in (os.path.join(SRC, n + ".png"), os.path.join(SRC, "parts", n + ".png")) if os.path.exists(q)), None)
    if not p: print("no render of", n); continue
    im = Image.open(p); out = os.path.join(ART, n + ".webp")
    if os.path.exists(out) and Image.open(out).convert("RGBA").tobytes() == im.convert("RGBA").tobytes(): continue
    im.save(out, lossless=True, quality=80, method=4, exact=True); print("packed", n)
