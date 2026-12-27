# Roadmap

User feedback triage, from real device reports. Ordered by what's actionable now vs. what
needs more investigation or design first.

## 1. Results page always "1/1", only 5 tracks shown — DONE

`yt_stream_plugin.c:1355` requests `SEARCH_MAX_RESULTS` (20) results from the daemon, but
`src/bin/yt_dlp_daemon.py`'s `cratedig_search()` hardcoded `if count > 5: count = 5` — capping
every search at 5 releases regardless of what was asked for. With the skin's results list at
8 rows/page (`SLOTS=8` in `vst/cratedigger_vst.cpp`), that meant the page stepper never had
more than one page to show.

Fixed: raised the cap to 16 (2 full pages). Kept the per-search Discogs API cost bounded
independently of `count` (`max_release_lookups = min(count * 4, 20)` in
`get_random_releases()`), since each candidate release needs its own `/releases/{id}` call and
the unauthenticated rate limit is only 25/min (see `docs/TROUBLESHOOTING.md`) — raising the
results count shouldn't multiply the rate-limit risk by the same factor.

## 2. Scroll wheel feels "funky" moving through filters — DONE

`vst/cratedigger_vst.cpp`'s stepper `setParameter` mixed two behaviors: a Q-Link/scroll-wheel
value that landed within 0.001 of an exact step boundary jumped straight there (possibly by
more than one step), while everything else nudged by exactly ±1 regardless of how far the
value had moved — same physical motion, inconsistent step size.

Fixed: replaced both branches with one deterministic rule — land on `round(pos)`, clamped to
the stepper's range. A bigger turn now reliably moves further; a small one reliably moves one
step.

## 3. Long queue time → error → SEARCH again does nothing → stuck until new instance —
INVESTIGATING (logging in place)

`yt_stream_plugin.c`'s queued-search protocol (`start_search_async`/`search_thread_main`,
`queued_search_pending`) looks correct on read-through — a queued request should auto-fire when
the in-flight one finishes, even on error. Either there's a race not yet found, or the
persistent `yt_dlp_daemon.py` subprocess itself wedges after a timeout/error and every
subsequent request blocks forever (would better explain "never searches again" than the
thread-queue logic alone).

`start_search_async()` now logs its thread_valid/thread_running/queued state and which path it
took (run now / queue / restart) to `/tmp/webstream-runtime.log`, and every log line in both
that file and `vst/cratedigger_vst.cpp`'s `/tmp/cratedigger_vst.log` is timestamped so the two
can be read as one timeline. Next: a user (or us) reproduces it and attaches both logs — see
`docs/TROUBLESHOOTING.md`'s "Helping us debug" section.

## 4. Playing a track, then searching again "breaks" selection until a new instance —
INVESTIGATING (logging in place)

Needs tracing through what state `play_result`/`stream_url` is in when a new `cratedig_filter`
search lands mid-playback, and whether the stream needs an explicit stop first. The reporting
user's own hunch ("stop before searching?") is a plausible workaround to confirm — if true,
either enforce it automatically (stop stream on new search) or fix the underlying conflict.

The `stream_url` setter now logs the previous stream's state (pipe/eof/paused) before it's
replaced, and the wrapper logs every SEARCH press and result tap with the engine's
search_status/stream_status at that moment — same repro process as #3, and may share a root
cause with it (search/stream state left dirty across actions).

## 5. Buffer-time countdown before playback starts — SKIPPED for now

New feature: give the user a window to switch to the sampler and arm record before audio
starts, up to 5s. `search_elapsed_ms` is precedent for this kind of timing instrumentation;
would need an equivalent for the resolve+buffer phase (`resolve_stream_url` /
`start_stream_resolved`), exposed as a new readout param.

Needs a design decision: an on-screen countdown, or just a fixed delay before playback starts.

## 6. Transport-sync button — DONE (v1.1)

New feature: play a buffered track in time with MPC's own transport (press Play on the device
to start it), to assist with resampling. Would use `audioMasterGetTime` (already used
elsewhere per `mpc-vst-plugins`' docs/NOTES.md) to detect MPC's own Play and gate playback
start on it instead of the SEARCH/tap trigger.

Biggest, most design-y item on this list — lowest urgency, scope properly (ideally with the
user who suggested it) before building.

## 7. Saved MPC preset errors when used to search — HARDENED (v1.1)

Report: saving a filter setup as an MPC preset, then searching from that preset, errors.
The preset is our `effGetChunk`/`effSetChunk` string (`g=;s=;d=;r=;c=;gain=`, dimension
*indexes* only) in `vst/cratedigger_vst.cpp`. Leads: `effSetChunk` calls `set_dim` for genre,
style, decade, region and country in one go, but style and country depend on genre and region,
so a stored style/country index may be applied against the wrong (or not yet loaded) option
list; and nothing checks that the restored indexes are in range for the current lists. Next:
reproduce with `/tmp/cratedigger_vst.log`, and compare the filter values the search actually
sends after a chunk restore with what the UI shows.

## 8. Jog wheel: one click takes 1-2 s to register — DONE (v1.1)

Report: a single detent in either direction is slow, but fast spinning is fine, so an
accidental landing costs a wait to scroll away. Not fixed by #2, which only changed the step
size. Leads: `setParameter` holds `p->lock` while `stepper_set` runs, and the worker holds
the same lock during `render_block`; the display refresh only runs every 200 ms in
`worker_main`. Next: time `stepper_set`, check whether a dependent-list refresh
(genre → style, region → country) blocks, and consider refreshing the display straight after
a step instead of waiting for the tick.

## 9. Feedback from the same report that is already tracked

Scroll-wheel feel (#2), the results page stuck at 1/1 (#1), search errors and being stuck
after an error (#3), selection breaking after playback (#4) and the buffer countdown (#5) are
already listed above.

## 10. 3.0: sample digging for MPC OS 3.11 — IN PROGRESS

Status, 2026-12-22 (beta on the Live III, not released):
- Working on the device: the SAMPLE tab, its eight pads from the screen and the MPC's pads, modes per pad (one-shot / hold / loop).
- Confirmed on the Live III, 2026-12-23: tapping the waveform to seek, a note per pad (LEARN, from the MPC's pads), pads saved with the
  project (the record's link and each pad's place; about 4 s to come back from the cache).
- Built, not confirmed on a device: the break pick on real records, a reopened project whose record has left the cache.
- CHOKE (one switch, on by default: a pad that starts cuts the others off, on the beat when START ON is set) works on the Live III. An
  exported kit does not choke yet. Fixed: SYNC and MUSIC ONLY flipped every time a project was opened (2.2.4 has the same code).
- Working on the Live III since 2026-12-23: the crate (a star keeps a record and its pads in MPC Documents/CrateDigger/crate.txt; MY CRATE is a
  fourth source) and dig presets on FILTERS (filters, source and SAMPLE switches; presets.txt next to it). Both are shared by every project.
- Working on the Live III since 2026-12-23: the presets saved on FILTERS in the MPC's own PRESET menu (64 slots, fixed when the plugin loads; the MPC
  sets the preset before the project's state, so the project's settings win), and FIND regrouped as SOURCES in both looks (tools/sources.py).
- Working on the Live III since 2026-12-24 (installed as "Crate Digger", in place of 2.2.4 and the beta; all 54 presets find records, 15-16 a
  search when Discogs is not throttling; pads of a prepared record in 0.9 s instead of 14 s): 54 factory dig presets (30 of them electronic) (src/sample/factory_presets.h), after the user's own on FILTERS and in the PRESET
  menu; background chopping (with AUTO CHOP on, the next row is fetched and analysed while this one plays; SAMPLE says "READY, NEXT TOO").
- Seen 2026-12-24, to look into: one record ended at 0:00 because its stream closed at once (the fallback played it the second time); the NOW title on
  SAMPLE was empty once the deck is stopped (fixed the same day: it stays the record the pads came from; checked on the Live III).
- Next: keep-pitch sync, platter scratching.
- H: the sampler look is Blender art on every tab. The deck look is the drawn art (the user chose it over the Blender turntable); only its SAMPLE pads are Blender. Before that its crate and consoles stayed as
  they were by choice. The SD88ME mark and sigil are on both looks.
- Limit: the MPC tells a plugin when a screen button is pressed but not when it is let go, so HOLD and LOOP on a screen pad are tap to
  start, tap to stop. The MPC's own pads hold.

Goal: turn a found record into ready-made samples for MPC OS 3.11's Pitch to MIDI and Auto Sample Kit. Both run from
Sample Edit > Process on a sample already in the project. A plugin cannot add samples to the project's sample pool (no
host call for it), so CrateDigger writes WAVs plus a drum program (`.xpm`) to a folder; one Browser load puts them all on
pads. To confirm on a device: the `.xpm` format the MPC accepts, and which notes the MPC's pads send on a plugin track
(stock chromatic layout vs. mpc-vst-plugins' 16-pad drum layout patch).

Say so wherever AUTO CHOP is described (README, catalog text, video): its FULL MIX pad is picked for 3.11's Auto Sample Kit (a sample with drums, bass and
melody becomes a drum kit) and its MELODIC pad for Pitch to MIDI; the export is a drum program of all 8. Tried on the Live III 2026-12-24 with one
record: the exported .xpm loads (LOAD TO NEW TRACK) with its tempo; Auto Sample Kit made 12 pads of kicks, snares, hats, bass and notes from the FULL MIX in
about a minute; Pitch to MIDI (Polyphonic) wrote bass and melody notes from the MELODIC in about 10 s.

Build order: A, C, B, D, E, then F and G alongside.

### A. SAMPLE tab (core)
- Fetch the whole track at full speed into a cache on the drive and keep it compressed (prefer `bestaudio`, usually Opus,
  over the m4a the stream uses). Fall back to recording the track while it plays if a download is refused. Pads are cut
  from the cache with ffmpeg, so the decoded track never has to sit in RAM (matters on the 32-bit Force).
- Analysis on the device (mono, low rate): tempo, a beat and bar grid, section energy, percussive vs. tonal content, and
  **musical key** (chroma + key profiles; shown on the pads and in file names).
- 8 automatic pads (3.1): BREAK, BREAKDOWN, BASSLINE, MELODIC (for Pitch to MIDI), VOCAL, FULL MIX (for Auto Sample Kit) and two LOOPs, picked
  from the level of the drums, bass, voice and the rest that a small network hears (`src/sample/listen.cpp`; how it is trained and measured:
  `tools/listen/`). What a record does not have becomes a LOOP. RE-ROLL on every pad finds another of the same kind. (3.0 had 6 loops, a break and a
  wild card, picked from loudness and spectrum.)
- Playable from the screen and from the MPC's pads (MIDI in on the CrateDigger track; it ignores MIDI today).
- Export the ticked pads: 16-bit WAV (24-bit option), zero-crossing edges with short fades, names like
  `CD_Loop3_94bpm_Am.wav`, a `.xpm` drum program, and a source note (artist, title, Discogs release, link, pad times).

### B. Editing pads
- Bar length per pad (1/2, 1, 2, 4, 8), nudge start by bar / beat / fine, SET PAD HERE from the play position.
- A coarse waveform under the pad, drawn as a row of level bars (the skin has no free drawing).

### C. Tempo
- Lock to project tempo: VARISPEED (pitch follows, like the deck) or STRETCH (keeps pitch).
- Pads come in on the beat: off / next beat / next bar, from the MPC transport.

### D. LIBRARY source (own drives)
- Scan internal storage, SD and USB for MP3, M4A/AAC, ALAC, FLAC, WAV, AIFF; keep an index; rescan in the background.
- Genre, year and artist from `iTunes Music Library.xml` when present, otherwise from the files' tags; GENRE, DECADE and
  text search work on the library. Copy-protected `.m4p` files cannot play.

### E. Platter
- Jog to cue: drag the platter to move the play point, then SET PAD with a bar length.
- Scratch-style scrub audio: prototype on the Live III first; depends on how often the MPC reports a drag.

### F. Presets
- Factory dig presets (filter and source setups) shipped as MPC preset files (`Presets/*.xpl`, SDK 1.2 `presets.json`),
  so they show in the MPC's own preset browser; the player's own presets through the MPC's Save Preset. Presets cover
  the dig and SAMPLE settings, not a record's pads (that is the crate). Check what the state chunk
  (`saveExtraState`) carries into a preset, since presets made by the SDK carry parameter values.

### H. Skin: both looks rendered in Blender
- Every tab (PLAY, FILTERS, FIND, SAMPLE) of both looks (sampler and deck) redrawn in the realistic 3D Blender style of the
  other SD88ME skins (Cycles, orthographic top-down, studio lights; the `analogspice-blender` image and the tools/blender/lib.py
  pattern of Jupe-6 / Weasel-208): a background render plus film strips for the moving parts.
- The SD88ME brand row on every tab of both looks: the four-ring mark and Crate Digger's Lissajous sigil (2:3, green accent
  (70, 200, 60), as in ~/sd88me-tiles/plugins.py).
- Keep the component bounds and parameter bindings of the current skin, so only the art changes; check each tab in the offline
  preview before the device.

### G. Extras
- Crate: star a record to keep its link and pad points; pads also saved with the project.
- Dig mode: the next result downloads and is chopped in the background while you listen.
- Pad modes: one-shot / hold / loop, choke group, velocity to volume.
- Vintage colour on export (bit depth and rate reduction), optional.
- Not planned: stem separation (too heavy for the device).
