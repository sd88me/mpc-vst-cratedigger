# Crate Digger 2.2.4

**Playback fixes.**

- **Tracks start much faster on the MPC Live III.** The bundled ffmpeg can't look up host names there, so every track went
  through a slower second method. On the Live III we measured about 3.7 seconds to the first sound that way, and about 0.1 seconds
  directly (both after the link had been found).
- **No more break near the end of a track.** Where the direct method worked, as on the Akai Force, the plugin took the end of the
  download for a failure about 45 seconds before the track ended, and fetched the rest again, with a gap of a few seconds.
- **Fewer refused Discogs searches.** Replies that arrived out of order could make the plugin ask when its minute was used up.
- **The installer checks for free space first** and doesn't leave a half-copied folder behind (from the shared Open MPC installer).

Your token, channel list and look setting are kept on upgrade.

Tested on an MPC Live III (MPC OS 3.10.1), on a test build with this code: Discogs search, a track played directly to its natural
end with no fallback, and skipping back and forward. This version has not been played on an Akai Force.
