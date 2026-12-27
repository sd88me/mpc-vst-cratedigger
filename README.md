# Crate Digger for MPC

💬 Questions or feedback? Join the [Open MPC Discord](https://discord.gg/sRRysZSgu3).

**Crate Digger** is a plugin instrument for Akai MPC standalone devices. It digs for records, chops them into eight pads, and exports the chops
as a drum kit. Pick a genre, style, decade, region and country and it finds random releases on Discogs, then streams a playable version (usually
from YouTube). It can also search YouTube, dig through YouTube channels, play your own music files, and keep the records you star.

![PLAY](docs/screenshots/deck-play.png)

## What it does
1. **Dig:** search Discogs, YouTube, your favourite channels or your own music files.
2. **Play:** tap a record in the crate and it plays on the turntable.
3. **Chop:** AUTO CHOP finds the drum break, the bassline, the vocal and more, and puts them on eight pads.
4. **Export:** save the chops as WAV files and a drum kit, ready for the MPC.

New here? [Install it](#install), then follow the [quick start](#quick-start). The [manual](#manual) explains every control.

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

## Quick start
The four tabs at the bottom of the screen are **PLAY**, **FILTERS**, **SOURCES** and **SAMPLE**.

1. Add **Crate Digger** to a track.
2. **SOURCES:** press **DISCOGS** or **YOUTUBE**. Discogs needs a [free token](#discogs-token-needed-for-discogs-search) first; YouTube works right away.
3. **For Discogs:** go to **FILTERS** and pick a preset with the arrows under DIG PRESETS. **For YouTube:** tap the SEARCH TEXT line and type what you want.
4. Press **SEARCH**. The results appear on **PLAY**.
5. Tap a record. It starts playing after a few seconds.
6. Go to **SAMPLE**. When the bottom line says READY, the chops are on the pads. Tap them, or play them on the MPC's pads.
7. Press **EXPORT**. The kit is saved in `MPC Documents/CrateDigger`.

## Manual

### 1. SOURCES: choose where to dig

![SOURCES](docs/screenshots/deck-sources.png)

| Key | What it searches | What it uses |
|---|---|---|
| **DISCOGS** | Random releases listed on Discogs, played from YouTube | FILTERS, and text if you type any |
| **YOUTUBE** | YouTube | The text you type, LENGTH and MUSIC ONLY |
| **CHANNEL** | One YouTube channel or playlist | Your list in [`channels.txt`](#channels) |
| **LIBRARY** | Your own music files on the MPC's internal storage, SD card or USB drives | FILTERS, except country |
| **MY CRATE** | The records you starred, with their pads | Shared by all your projects |

- **SEARCH TEXT:** tap the line to open the keyboard, type, and press SEARCH on it.
- **LENGTH:** MIN and MAX leave out records that are too short or too long. MAX starts at 15 minutes.
- **MUSIC ONLY:** songs, not videos.
- **CHANNEL:** the knob or the arrows step through your channels.
- **DECK LOOK:** switches between the [two looks](#two-looks).

### 2. FILTERS: say what you're after

![FILTERS](docs/screenshots/deck-filters.png)

- Set **GENRE, STYLE, DECADE, REGION and COUNTRY** with the faders, or one step at a time with the up and down keys. ANY leaves a filter open.
- **DIG PRESETS:** the arrows step through 54 ready-made digs, from US funk to Belgian new beat. They're also in the MPC's PRESET menu.
- **SAVE** keeps the current filters as your own preset. **DELETE** removes one of yours (tap it twice). The 54 built-in ones can't be deleted.
- Press **SEARCH** again with the same filters to get other records.

### 3. PLAY: the crate and the turntable

![PLAY](docs/screenshots/deck-play.png)

- **Tap a sleeve** to play it. A search brings up to 16; PAGE shows the rest. If one can't play, the status says why: tap another.
- **The star** keeps the record in MY CRATE, together with its pads.
- **START / STOP**, **-15 S** and **+15 S** work the record. Drag the **tonearm** to move anywhere in it.
- **33 / 45** and the **PITCH** fader (+-8 %) change the speed and the pitch together, as on a real deck. RESET puts PITCH back to 0.
- **SYNC** is for resampling: a record you tap loads and waits, silent, until you press Play on the MPC.
- **GAIN** sets the plugin's level.

### 4. SAMPLE: the chops

![SAMPLE](docs/screenshots/deck-sample.png)

Play a record and wait for READY. The bottom line shows the progress, then the tempo and the key. **READY, NEXT TOO** means the next record in the
crate is prepared as well.

**What's on the pads.** AUTO CHOP listens to the whole record and looks for one of each:

| Pad | Name | What it is | Good for |
|---|---|---|---|
| 1 | **BREAK** | Drums on their own, 2 bars | Drum loops |
| 2 | **BREAKDOWN** | The drums or the bass drop out and the rest carries on | Intros, a base for your own drums |
| 3 | **BASSLINE** | The bass out front, with little or no singing | Bass parts |
| 4 | **MELODIC** | Keys, guitar, strings or horns, with little drum or voice | Pitch to MIDI (MPC OS 3.11) |
| 5 | **VOCAL** | The voice out front | Hooks and phrases |
| 6 | **FULL MIX** | Drums, bass and melody together | Auto Sample Kit (MPC OS 3.11) |
| 7, 8 | **LOOP** | Two more parts of the record that loop well | Anything |

**If the record has no such part, that pad says LOOP** and holds another good loop. An instrumental gets no VOCAL, for example. Under each pad you see its
name, length and key.

**Playing them**
- Tap the pads on the screen, or use the MPC's own pads.
- **LEARN:** select a chop, press LEARN, then hit the pad or key you want it on.

**Changing one chop.** Tap its pad to select it, then:

| Control | What it does |
|---|---|
| **RE-ROLL** | Finds another part of the same kind. If there's no other, you get a LOOP |
| **<< BAR, < BEAT, BEAT >, BAR >** | Move the chop earlier or later |
| **SET HERE** | Starts the chop where the record is playing now |
| **LENGTH** | Half a bar to 8 bars |
| **START ON** | OFF plays at once. BEAT or BAR waits for the next beat or bar while the MPC is playing. This one is for all the pads |
| **MODE** | ONE SHOT plays to the end. HOLD plays while you hold the pad. LOOP repeats while you hold it. On the screen, tap to start and tap again to stop |
| **ENABLED / DISABLED** | Whether EXPORT includes this chop |

**For the whole record**

| Control | What it does |
|---|---|
| **AUTO CHOP** | On: every record you play is chopped by itself. Off: only when you press CHOP |
| **CHOP** | Chops the record now. On a record from MY CRATE, it replaces the chops you saved with it |
| **BPM SYNC** | Plays the pads at your project's tempo. The pitch changes with it, as on a turntable |
| **CHOKE** | Each pad cuts off the last one. On from the start |

### 5. EXPORT: use the chops in the MPC
1. Turn off any chop you don't want: select it and press ENABLED.
2. Press **EXPORT**. You get a folder in `MPC Documents/CrateDigger` with a WAV file per chop, a drum kit, and a note of where each one came from.
   The WAVs carry their tempo and key.
3. In the MPC's browser, open that folder and load the kit.

### 6. Go further with MPC OS 3.11
AUTO CHOP is designed to work with two features of MPC OS 3.11. Load the exported kit first, then open **Sample Edit**:

- **Make a drum kit from a record:** choose the FULL MIX sample, then **Process > Auto Sample Kit > Do It**. The MPC makes a new kit of single hits.
- **Turn a melody into notes:** choose the MELODIC sample, then **Process > Pitch to MIDI**. Play the notes with any instrument. The BASSLINE sample is
  worth a try too.

### Two looks
The **deck** (above) is the standard look. The **sampler** look has a green LCD and big keys. The DECK LOOK key on SOURCES switches between them, for
every Crate Digger on the MPC. On 32-bit MPCs the record on the deck stays still, to save CPU.

![Sampler look](docs/screenshots/play.png)

## Setting up your sources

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
- On 32-bit MPCs the pads take longer to appear.
- AUTO CHOP can pick the wrong part, or miss one. Press RE-ROLL, or move the chop by hand.

## Credits and licence
Free software under the GNU General Public License, version 3 or later: see [LICENSE](LICENSE). It was MIT before 2026-11-24; code contributed under MIT keeps that notice ([LICENSE-MIT](LICENSE-MIT)). The streaming core is MIT licensed by Charles Vestal (`UPSTREAM_LICENSE.txt`, `UPSTREAM_THIRD_PARTY_NOTICES.md`) and stays under that licence. The channel
source was started by PotentialBreakfast (PR #21).

AUTO CHOP's listening network was trained on commercial recordings separated with [Demucs](https://github.com/adefossez/demucs) (MIT); no audio is included. See [tools/listen](tools/listen/README.md).
