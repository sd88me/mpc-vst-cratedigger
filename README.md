# Crate Digger for MPC

💬 Questions or feedback? Join the [Open MPC Discord](https://discord.gg/sRRysZSgu3).

**Crate Digger** is a plugin instrument for Akai MPC standalone devices that digs for records and plays them into an MPC track. Pick a genre,
style, decade, region and country, and it finds random releases on Discogs, then streams a playable version (usually from YouTube) so you can
audition and resample them. It can also search YouTube for text you type, or pick uploads from your own YouTube channels and playlists.

It has two looks, switched with one key: a **vintage sampler** (a green LCD that shows what is playing, the status, the time and your filters,
big knobs and keys, a GAIN fader and a stereo level meter) and a **deck** (a turntable, a record crate and an amp; see [Deck look](#deck-look)).
Everything is reachable from the Q-Links.

![PLAY](docs/screenshots/play.png)

## Features
- **Three pages.** PLAY (transport and the results), FILTERS (five knobs: genre, style, decade, region, country, each over its own column on the LCD) and FIND
  (source, text search, YouTube length filters, channels, popup keyboard).
- **Results:** up to 16 per search in a paged 2 x 4 list; tap a row to play it. Discogs links to videos YouTube has removed are left out of the
  results. A result that still cannot play says why in STATUS (private video, copyright, region blocked, ...); tap another row.
- **Transport:** play / pause, stop, 15 s back and forward, and a **SYNC** key for resampling: with it on a tapped result loads and waits, silent,
  until you press Play on the MPC; the MPC's Stop pauses it.
- **Sources (FIND):** DISCOGS (the filters, plus optional text), YOUTUBE (search for the text; set a minimum and maximum length; MUSIC ONLY), and
  CHANNEL (random uploads from a channel or playlist you list in `channels.txt`).
- **GAIN and LEVEL:** a horizontal gain fader and a stereo level meter on every page.
- **Saved with your project:** the filters, source, lengths, gain and the typed text come back when you reopen it. Projects saved with Crate Digger
  1.x still load.

![FILTERS](docs/screenshots/filters.png)
![FIND](docs/screenshots/find.png)

## Deck look
A second look, switched with **DECK LOOK** (top of every sampler page; on the deck it is on FIND). It applies to every Crate Digger on the MPC
and stays until you switch back.

![Deck: PLAY](docs/screenshots/deck-play.png)

- **A turntable.** The record's label is a display (status, what is playing, the time) with the cover shown as dots behind its glass.
  The record turns while it plays (64-bit MPCs; on 32-bit ones it stays still to save CPU), and the strobe lamp lights the platter's dots.
- **The tonearm follows the track; drag it to move.** Drag it up towards the label to go forward, down to go back: the needle drops where you let go.
- **A real pitch fader** (+-8 %, RESET, a centre click and a green light at 0) and **33 / 45**: the track plays faster or slower, pitch and tempo together, as a turntable does.
- **The crate** holds the results as an assortment of sleeves (text coloured to stay readable on each), with PAGE tabs; an amp in front of it has the VU meters, GAIN, the search status and SEARCH.
- **FILTERS and FIND** are consoles that match the amp: a fader with up / down keys for each filter, the source keys and the length faders.
- **Q-Links on PLAY:** pitch, gain, the results page and the tonearm (turn it to move through the track), then the transport. The deck draws no
  Q-Link frame.

![Deck: FILTERS](docs/screenshots/deck-filters.png)
![Deck: FIND](docs/screenshots/deck-find.png)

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
replace the whole plugin folder.

## Using it
1. **FILTERS:** turn a knob (or tap its arrows) to pick a genre, style, decade, region and country; each choice shows on the LCD above its knob.
   STYLE follows GENRE and COUNTRY follows REGION. Press **SEARCH**.
2. **PLAY:** results appear as rows on the LCD. Tap a row to play it. Use PAGE to see the next eight.
3. **FIND:** choose a source. For text, press **KEYBOARD** or tap the TEXT line: a full-screen keyboard opens with the text at its top. Type, and
   press SEARCH on the keyboard (HIDE closes it without searching).

### Channels
List your channels in `channels.txt` in the plugin folder (next to `plugin.json`), one per line: a channel link, an `@handle`, a `UC...` ID or a
playlist link, and optionally a name after a `|`. See `channels.example.txt`. The CHANNEL selector steps through them. A channel's newest 500
uploads load in the background on the first search (it may say "Still loading the channel": press SEARCH again).

### Discogs token (needed for Discogs search)
Discogs refuses requests without authentication, so Discogs search needs your own token (YouTube and channel search don't).
1. Sign in at [discogs.com/settings/developers](https://www.discogs.com/settings/developers) and generate a personal access token (free).
2. Save it in a text file named `discogs_token.txt` in the plugin folder (next to `plugin.json`), the token alone on one line.
3. Press **SEARCH** again. No restart is needed.

The file is kept when the installer upgrades the plugin. Keep the token private: leave the file out of anything you share. A token set
earlier in `/data/UserData/schwung/config/webstream_providers.json` still works:
```json
{ "providers": { "cratedig": { "token": "YOUR_DISCOGS_PERSONAL_TOKEN" } } }
```

## Troubleshooting
The SEARCH and STATUS lines say what went wrong. Every message is listed in
[docs/TROUBLESHOOTING.md#status-messages](docs/TROUBLESHOOTING.md#status-messages). The plugin writes
`/tmp/cratedigger_vst.log` on the device.

## How it works
The engine is the [schwung-webstream](https://github.com/charlesvestal/schwung-webstream) core (Charles Vestal, MIT), built here without `fork()`.
It resolves and streams Discogs results through yt-dlp and ffmpeg on a worker thread into a ring buffer; the MPC's audio thread only copies from the
ring. `src/sdk/CrateDiggerPlugin.cpp` is the plugin and `tools/make_tui.py` draws the skin.

## Build
Needs Docker and the MPC Plugin SDK (`MPC_SDK`). `./build-sdk.sh` builds both CPUs into `build/sdk/`; `tools/package.sh` makes the two
plugin-folder zips in `dist/` and `tools/package_catalog.sh` the two catalog zips; `tests/run.sh` runs the offline test and `tests/daemon_test.py`
the search daemon's. `tools/make_tui.py --preview` draws both looks offline into `build/preview/`. The engine bundles (yt-dlp, Python, ffmpeg) are taken from the previous release the first time.

## Known limitations
- A browser and player, not a synth: it makes no MIDI notes and ignores MIDI input.
- Playback depends on yt-dlp resolving the linked sources live on the device; those paths break upstream from time to time, and a result can be
  unavailable in your region.
- 2.2 is tested on an MPC Live III. Earlier versions also ran on a Force; 2.1 and 2.2 are not yet tested on one (32-bit).

## Credits and licence
Free software under the GNU General Public License, version 3 or later: see [LICENSE](LICENSE). It was MIT before 2026-11-24; code contributed under MIT keeps that notice ([LICENSE-MIT](LICENSE-MIT)). The streaming core is MIT licensed by Charles Vestal (`UPSTREAM_LICENSE.txt`, `UPSTREAM_THIRD_PARTY_NOTICES.md`) and stays under that licence. The channel
source was started by PotentialBreakfast (PR #21).
