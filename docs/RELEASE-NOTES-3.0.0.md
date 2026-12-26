# Crate Digger 3.0.0

**Crate Digger is now a sampler.** Dig a record, let it find the beat, and get eight chops on your pads. Play them, change them, and export
them as a drum kit. There are also two new places to dig: your own music files, and the records you starred.

## What's new

**Sample page**
- **BPM and key** of the record are detected automatically.
- **AUTO CHOP** cuts eight pads by itself: loops, a melodic part, a full mix, a drum break and a wild card. Turn it off and use CHOP to
  cut a record when you want to.
- **Play the chops** from the screen or the MPC's own pads. LEARN puts a chop on any pad or key.
- **Shape each chop:** nudge it by a beat or a bar, SET HERE from the play position, RE-ROLL for another part of the record, LENGTH from
  half a bar to 8 bars, START ON the beat or the bar, and MODE (one shot, hold or loop).
- **CHOKE** (on from the start) makes each pad cut off the last one. **BPM SYNC** plays the pads at your project's tempo.
- **EXPORT** saves the enabled pads as WAV files and a drum kit in `MPC Documents/CrateDigger`. Load the kit from the MPC's browser.
- **Made for MPC OS 3.11:** the FULL MIX chop is picked for Auto Sample Kit, and the MELODIC chop for Pitch to MIDI. (Both are MPC
  features: load the exported kit, then use Sample Edit > Process.)

**Sources** (was FIND)
- **LIBRARY:** your own music files, from the MPC's internal storage, SD card or USB drives. The filters work on it too. To search only
  certain folders, list them in `library.txt` in the plugin folder.
- **MY CRATE:** tap the star to keep a record and its pads. Your crate is shared by all your projects.

**Presets**
- **54 dig presets**, from US funk to Belgian new beat. Save your own on FILTERS. They're all in the MPC's PRESET menu too.

**Look**
- **The deck is now the standard look.** If you've picked a look with the DECK LOOK key before, your choice is kept. If you never touched
  it, you'll see the deck after this update; the same key, now on SOURCES, brings the sampler look back.
- The sampler look is redrawn, and there's a new tile and icon.

**Fixes**
- SYNC and MUSIC ONLY no longer switch over by themselves when you open a project.
- On MPCs where the plugin's drive can't run programs, an update now replaces the plugin's helper programs too, and clears the old copy.
- If YouTube refuses a download, the SAMPLE page asks for a new link and tries again, up to four times.
- MAX LENGTH starts at 15 minutes.

## Good to know
- BPM SYNC changes pitch along with tempo, like a turntable does.
- On the screen, a pad in HOLD or LOOP mode starts with one tap and stops with the next. The MPC's own pads hold as usual.
- An exported kit doesn't include CHOKE.
- Your projects, token, channel list and `library.txt` are kept on upgrade.
- On 32-bit MPCs the pads take longer to appear, and the record doesn't turn.
- You need the rights to use what you sample.

## Tested
- **MPC Live III:** install over an earlier build, Discogs search, playing from YouTube, BPM and key, AUTO CHOP, export and the new tile.
- **Akai Force (32-bit, MPC OS 3.10.1):** update from 2.2.5, Discogs search, playing from YouTube, BPM and key, AUTO CHOP and export. The pads take
  longer there: about 45 seconds after you pick a record.
