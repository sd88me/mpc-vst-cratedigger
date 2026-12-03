# Crate Digger 2.2.2

A fix for `ENGINE NOT RUNNABLE`. Nothing else changes.

- **The plugin repairs its own engine.** If an install leaves the engine's programs (`yt-dlp`, `ffmpeg`, `ffprobe`, Python) without their execute bit, Crate Digger now puts the bit back, in the plugin folder if it can and otherwise on the copy it makes on internal storage. Before, every copy kept the missing bits, failed the same check and was deleted, so the screen said `ENGINE NOT RUNNABLE` and a restart did not help (issue #36, MPC One Gen 1, MPC OS 3.10.1).
- **The log says why.** `/tmp/cratedigger_vst.log` now names the step that failed (the folder could not be made, the copy failed, or which program is not executable and its mode), so a report explains itself.
- The troubleshooting page lists both causes of `ENGINE NOT RUNNABLE`, with a one-line `chmod` for anyone who is stuck on an earlier version.

Tested on an Akai Force (32-bit, MPC OS 3.10.1): YouTube search and playback, an engine with its execute bits removed (2.2.1 shows `ENGINE NOT RUNNABLE`, 2.2.2 repairs it), and the copy to internal storage (forced with a `noexec` mount). Not tested: Discogs search, an MPC One, a 64-bit MPC.
