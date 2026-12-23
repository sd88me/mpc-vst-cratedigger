#!/bin/sh
# Render the Blender art for the skin: each page's background (build/blender/<page>_bg.png) and every moving part (build/blender/parts/*.png).
#   tools/blender/render.sh [samples] [pages...]     pages: sample play filters find kb parts deck deckparts (default: the first six); "parts" = the sampler look's parts
cd "$(dirname "$0")/../.." || exit 1
S=${1:-48}; [ $# -gt 0 ] && shift
PAGES=${*:-sample play filters find kb parts}
R="docker run --rm -u $(id -u) -e SCALE=2 -v $PWD:/w -v $HOME/mpc-vst-mono101/tools/fonts:/fonts:ro -v $HOME/mpc-vst-profit5/skin/fonts:/fonts2:ro analogspice-blender"
for pg in $PAGES; do
  if [ "$pg" = deck ] || [ "$pg" = deckparts ]; then      # the deck look (cd_deck.py): its background and its parts (the arm's 32 frames, keys, caps)
    M=bg; [ "$pg" = deckparts ] && M=parts
    $R blender -b -P tools/blender/cd_deck.py -- /w/build/blender "$M" 32 2>&1 | grep -E "Error|Traceback|done"
  elif [ "$pg" = parts ]; then
    $R blender -b -P tools/blender/cd_panel.py -- /w/build/blender parts 24 2>&1 | grep -E "Error|Traceback|done"
  else
    docker run --rm -u "$(id -u)" -e SCALE=2 -e CD_PAGE="$pg" -v "$PWD:/w" -v "$HOME/mpc-vst-mono101/tools/fonts:/fonts:ro" -v "$HOME/mpc-vst-profit5/skin/fonts:/fonts2:ro" analogspice-blender \
      blender -b -P tools/blender/cd_panel.py -- /w/build/blender bg "$S" 2>&1 | grep -E "Error|Traceback|done"
  fi
done
