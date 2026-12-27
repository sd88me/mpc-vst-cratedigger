# Crate Digger 3.1.0

**AUTO CHOP now finds the part you're looking for.** It listens for the drums, the bass, the voice and the rest of the band, then puts one of each on
your pads.

## What's new

**Smarter chops**
- **Pad 1, BREAK:** drums on their own.
- **Pad 2, BREAKDOWN:** the drums or the bass drop out and the rest carries on.
- **Pad 3, BASSLINE:** the bass out front.
- **Pad 4, MELODIC:** keys, guitar, strings or horns. Picked for Pitch to MIDI in MPC OS 3.11.
- **Pad 5, VOCAL:** the voice out front.
- **Pad 6, FULL MIX:** drums, bass and melody together. Picked for Auto Sample Kit in MPC OS 3.11.
- **Pads 7 and 8, LOOP:** two more parts that loop well.
- If a record has no such part, that pad says LOOP instead of a wrong name.
- **RE-ROLL** finds another part of the same kind.

**Better tempo**
- Some funk and jazz records were read a third too fast. That's fixed for many of them, so their bars and loops line up.

**New manual**
- The [README](https://github.com/sd88me/mpc-vst-cratedigger#quick-start) has a quick start, and a manual that explains every control.

## Try it
1. Play a record and open **SAMPLE**. With AUTO CHOP on, the pads fill by themselves.
2. Tap the pads to hear them. Press **RE-ROLL** on one to hear another of its kind.
3. Press **EXPORT**, and load the kit from `MPC Documents/CrateDigger` in the MPC's browser.

Records in MY CRATE keep the chops you saved. Press **CHOP** to get the new ones. The WILD pad of 3.0 is gone; saved records that have one still play it.

## Updating
Replace the plugin folder, and keep your `channels.txt`, `library.txt`, `discogs_token.txt` and `cratedigger-skin.txt`. The full steps are in the
`INSTALL.txt` in each package.
