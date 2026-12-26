# Crate Digger for MPC

💬 Questions or feedback? Join the [Open MPC Discord](https://discord.gg/sRRysZSgu3).

**Crate Digger** is a plugin instrument for Akai MPC standalone devices. It digs for records, chops them into eight pads, and exports the chops
as a drum kit. Pick a genre, style, decade, region and country and it finds random releases on Discogs, then streams a playable version (usually
from YouTube). It can also search YouTube, dig through YouTube channels, play your own music files, and keep the records you star.

![PLAY](docs/screenshots/deck-play.png)

## Features

### Sources
- **DISCOGS:** the filters, plus optional text.
- **YOUTUBE:** search for the text you type; set a minimum and maximum length; MUSIC ONLY.
- **CHANNEL:** uploads from a channel or playlist you list in `channels.txt`.
- **LIBRARY:** your own music files on the MPC's internal storage, SD card or USB drives. The filters work on it, except country.
- **MY CRATE:** the records you starred, with their pads. Your crate is shared by all your projects.

![SOURCES](docs/screenshots/deck-sources.png)

### Filters and presets
- A fader with up / down keys for genre, style, decade, region and country.
- **54 dig presets**, and you can save your own. They're also in the MPC's PRESET menu.

![FILTERS](docs/screenshots/deck-filters.png)

### Play
- Up to 16 results a search, as sleeves in a crate: tap one to play it. If a result can't play, the status says why; tap another.
- **The turntable:** drag the tonearm to move through the track; pitch fader (+-8 %) and 33 / 45. The record turns while it plays on 64-bit
  MPCs; on 32-bit ones it stays still to save CPU.
- **SYNC**, for resampling: a tapped result loads and waits, silent, until you press Play on the MPC.

### Sample
- **BPM and key** are detected automatically, and **AUTO CHOP** cuts eight pads: loops, a melodic part, a full mix, a drum break and a wild card.
- Play them from the screen or the MPC's pads. **LEARN** puts a chop on any pad or key.
- For each pad: nudge by beat or bar, SET HERE, RE-ROLL, LENGTH (half a bar to 8 bars), START ON (off, beat or bar), MODE (one shot, hold or loop),
  ENABLED.
- For the whole record: CHOKE (each pad cuts off the last) and BPM SYNC (pads follow the project's tempo; pitch follows too).
- **EXPORT** writes WAV files and a drum kit to `MPC Documents/CrateDigger`.

![SAMPLE](docs/screenshots/deck-sample.png)

### From a record to a drum kit (MPC OS 3.11)
AUTO CHOP is designed to work with two features of MPC OS 3.11. Its FULL MIX chop is picked for **Auto Sample Kit** and its MELODIC chop for
**Pitch to MIDI**.
1. Dig a record and let AUTO CHOP cut it, then press **EXPORT**.
2. In the MPC's browser, open `MPC Documents/CrateDigger`, pick the record's folder and load the kit.
3. In Sample Edit, choose the FULL MIX sample, then **Process > Auto Sample Kit > Do It**. The MPC makes a new kit of single drum hits.
4. For a melody, do the same with the MELODIC sample and **Pitch to MIDI**.

### Two looks
The **deck** (above) is the standard look. The **sampler** look has a green LCD and big keys. The DECK LOOK key on SOURCES switches between them, for
every Crate Digger on the MPC.

![Sampler look](docs/screenshots/play.png)

## Requirements
- An MPC standalone device with a network connection (search and streaming happen on the device).
  - **64-bit MPCs (MPC Live III and other aarch64 units):** use the `aarch64` package.
  - **32-bit MPCs (Force, MPC Live, Live II, One, X, Key):** use the `armv7` package.
- Plugin folders are copied to the device; on a Force and other MPC OS that lists plugins in `MPC.settings` the installer needs **root shell access
  (SSH)**, which stock MPC OS does not offer. Installing plugins this way is unofficial: back up first and use it at your own risk.

## Install
Download the package for your device from [Releases](https://github.com/sd88me/mpc-vst-cratedigger/releases) and unzip it. Each package has an
`INSTALL.txt` with the same steps.

**MPC OS that loads plugin folders from `VST2 Plugins`** (aarch64 package, and the armv7 package on devices whose MPC OS supports it): copy the folder
`VST2 Plugins/sd88me - VST - Crate Digger` into a folder named exactly `VST2 Plugins` at the root of a drive the MPC can see (internal storage, an SD
card or a USB drive). Turn on **Preferences > Enhancements > Enable Enhancements** and **VST2 Support**, restart the MPC, and add **Crate Digger** from
External VST Plugins.

**Force and other MPC OS that lists plugins in `MPC.settings`** (armv7 package):
```sh
scp -r <the unzipped folder> root@<device-ip>:/tmp/crate-digger
ssh root@<device-ip> sh /tmp/crate-digger/install-force.sh
```
This stops the MPC (save your project first), copies the plugin to `/sdcard/Synths`, backs up and edits `MPC.settings`, and restarts the MPC. An
older Crate Digger (1.x) is replaced and your `channels.txt` is kept. Add `-y` to skip the confirmation.

The plugin folder is about 125 MB (armv7) or 180 MB (aarch64): it carries its own yt-dlp, Python and ffmpeg and needs no other setup. To upgrade,
replace the whole plugin folder, but keep your `channels.txt`, `library.txt`, `discogs_token.txt` and `cratedigger-skin.txt`.

## Using it
1. **SOURCES:** choose where to dig. To type a search, tap the text line: a full-screen keyboard opens. Type, and press SEARCH on it.
2. **FILTERS:** pick a preset, or set the genre, style, decade, region and country yourself. Press **SEARCH**.
3. **PLAY:** tap a record to play it. Tap the star to keep it.
4. **SAMPLE:** wait for the pads, then play them, change them and press **EXPORT**.

### Channels
List your channels in `channels.txt` in the plugin folder (next to `plugin.json`), one per line: a channel link, an `@handle`, a `UC...` ID or a
playlist link, and optionally a name after a `|`. See `channels.example.txt`. The CHANNEL selector steps through them. A channel's newest 500
uploads load in the background on the first search (it may say "Still loading the channel": press SEARCH again).

### Library folders
LIBRARY looks for music on all the MPC's drives. To choose the folders yourself, make a text file named `library.txt` in the plugin folder (next to
`plugin.json`) with one folder per line. Start a line with `- ` to leave a folder out. Copy-protected files can't play.

### Discogs token (needed for Discogs search)
Discogs refuses requests without authentication, so Discogs search needs your own token (YouTube and channel search don't).
1. Sign in at [discogs.com/settings/developers](https://www.discogs.com/settings/developers) and generate a personal access token (free).
2. Save it in a text file named `discogs_token.txt` in the plugin folder (next to `plugin.json`), the token alone on one line.
3. Press **SEARCH** again. No restart is needed.

The file is kept when the installer upgrades the plugin. Keep the token private: leave the file out of anything you share. If you
set up a token for version 2.2.2 or earlier, there is nothing to do: the first Discogs search copies it into `discogs_token.txt`.

## Troubleshooting
The SEARCH and STATUS lines say what went wrong. Every message is listed in
[docs/TROUBLESHOOTING.md#status-messages](docs/TROUBLESHOOTING.md#status-messages). The plugin writes
`/tmp/cratedigger_vst.log` on the device.

## How it works
The engine is the [schwung-webstream](https://github.com/charlesvestal/schwung-webstream) core (Charles Vestal, MIT), built here without `fork()`.
It resolves and streams Discogs results through yt-dlp and ffmpeg on a worker thread into a ring buffer; the MPC's audio thread only copies from the
ring. `src/sdk/CrateDiggerPlugin.cpp` is the plugin and `tools/make_tui.py` draws the skin, from the rendered art in `tools/blender/art`.

## Build
Needs Docker and the MPC Plugin SDK (`MPC_SDK`). `./build-sdk.sh` builds both CPUs into `build/sdk/`; `tools/package.sh` makes the two
plugin-folder zips in `dist/` and `tools/package_catalog.sh` the two catalog zips; `tests/run.sh` runs the offline test and `tests/daemon_test.py`
the search daemon's. `tools/make_tui.py --preview` draws both looks offline into `build/preview/`. The engine bundles (yt-dlp, Python, ffmpeg) are taken from the previous release the first time.

## Known limitations
- BPM SYNC changes pitch along with tempo.
- An exported kit doesn't include CHOKE.
- On the screen, a pad in HOLD or LOOP mode starts with one tap and stops with the next.
- Playback depends on yt-dlp resolving the linked sources live on the device; those paths break upstream from time to time, and a result can be
  unavailable in your region.
- 3.0 is tested on an MPC Live III and an Akai Force (32-bit). On 32-bit MPCs the pads take longer to appear.

## Credits and licence
Free software under the GNU General Public License, version 3 or later: see [LICENSE](LICENSE). It was MIT before 2026-11-24; code contributed under MIT keeps that notice ([LICENSE-MIT](LICENSE-MIT)). The streaming core is MIT licensed by Charles Vestal (`UPSTREAM_LICENSE.txt`, `UPSTREAM_THIRD_PARTY_NOTICES.md`) and stays under that licence. The channel
source was started by PotentialBreakfast (PR #21).
