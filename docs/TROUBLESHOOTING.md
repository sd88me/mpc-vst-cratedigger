# Troubleshooting

## Install / upgrade

Download the package for your device from [Releases](https://github.com/sd88me/mpc-vst-cratedigger/releases) and follow its `INSTALL.txt` (or the README).
On a Force run `install-force.sh` from the unzipped package as root; it stops the MPC (save your project first), installs the plugin, and restarts it.
An older Crate Digger is replaced and your `channels.txt` is kept.

## Status messages

The plugin shows its state on two lines of the LCD: **STATUS** (the engine and the track) and **SEARCH**.

### STATUS: starting the engine

The engine is the yt-dlp, Python and ffmpeg bundle in the plugin folder's `engine` folder. It starts when the plugin loads.

| STATUS says | Meaning | Fix |
|---|---|---|
| `PREPARING ENGINE` | The engine is starting. The first time after an install or upgrade, the plugin may copy the engine to internal storage, which can take a few seconds | Wait. If it stays for more than a minute, restart the MPC |
| `ENGINE MISSING` | The plugin folder has no `engine` folder, or `engine/bin/yt-dlp` isn't in it | The copy was incomplete. Replace the whole plugin folder with a fresh one from the release zip |
| `ENGINE NOT RUNNABLE` | The engine is there but can't be run, and the plugin couldn't make a runnable copy. Two causes: the installer left the engine's programs without their execute bit (the plugin now restores it by itself, and logs `is not executable (mode 0644)` if it can't), or the plugin's drive can't run programs (an exFAT SD card or USB drive) and the copy to `/sdcard/vst/.cd-sdk`, `/data/cratedigger` or `/tmp/cratedigger` failed | Restart the MPC. If it repeats, report it with `/tmp/cratedigger_vst.log` (see below), which says why each step failed. Meanwhile, over SSH: `chmod -R u+rx "<plugin folder>/Content/engine/bin"` |
| `ENGINE API MISSING` / `ENGINE FAILED TO START` | The engine was found but didn't start | Restart the MPC. If it repeats, report it with `/tmp/cratedigger_vst.log` |

### STATUS: playback

| STATUS says | Meaning |
|---|---|
| `STOPPED` | Nothing is playing |
| `LOADING` | Finding the track's audio on YouTube |
| `BUFFERING` | Audio is arriving, playback starts in a moment |
| `READY` | Loaded and waiting for the MPC transport (TRANSPORT SYNC is on) |
| `STREAMING` | Playing |
| `PAUSED` / `SEEKING` | Paused, or jumping to a new position |
| `TRACK ENDED` | The track played to the end |

When a track won't play, STATUS says why: `PRIVATE VIDEO`, `VIDEO REMOVED`, `COPYRIGHT`, `REGION BLOCKED`,
`AGE / LOGIN`, `UNAVAILABLE`, `RATE LIMITED`, `TIMED OUT`, `NO NETWORK`, `YT-DLP MISSING` or `RESOLVE FAILED`.
NOW PLAYING then shows the track and yt-dlp's own wording. Tap another row. `RATE LIMITED`, `TIMED OUT` and
`NO NETWORK` may work on a retry; `YT-DLP MISSING` means the engine bundle is damaged, so replace the plugin folder.

### SEARCH

| SEARCH says | Meaning |
|---|---|
| `SEARCHING DISCOGS...` (or another source) | A search is running |
| `DONE - N RESULTS IN X.XS` | The search finished. Results are on the rows below |
| `QUEUED - PREVIOUS SEARCH STILL RUNNING` | Your search starts when the one before it ends |
| `NO RESULTS` / `SEARCH ERROR` | The search ended with nothing to show and no reason given. Loosen the filters or search again |

Other SEARCH messages give the reason a search failed; they are in the next section.

### Log files

On the device, `/tmp/cratedigger_vst.log` is the plugin's log (engine start-up, button presses) and
`/tmp/webstream-runtime.log` is the engine's log (searches and streams). Both are cleared when the device restarts.

## Search shows an "error" status

The SEARCH line on the plugin screen says what went wrong, for example `DISCOGS REJECTED THE TOKEN (HTTP
401)` or `NO PLAYABLE VIDEO IN 12 RELEASES TRIED, SEARCH AGAIN`. The line holds about 45 characters, so
the full text is also written to a log file on the device (see below).

| SEARCH line says | Meaning | Fix |
|---|---|---|
| `DISCOGS NEEDS A TOKEN, SEE THE README` | No token was found; Discogs refuses requests without one | Set a token (below) |
| `DISCOGS RATE LIMIT HIT, RETRY IN ~Ns` | Discogs said too many requests | Wait N seconds |
| `DISCOGS REJECTED THE TOKEN (HTTP 401/403)` | The token is wrong or revoked | Re-check `discogs_token.txt` (below) |
| `NO NETWORK: DNS LOOKUP FAILED` / `NO NETWORK: ...` | The device can't reach the internet | Check the device's network connection |
| `NO ANSWER FROM DISCOGS (TIMED OUT)` | Discogs or the connection is too slow | Try again |
| `DISCOGS SERVER ERROR (HTTP 5xx), TRY AGAIN` | Discogs is having a bad moment | Try again later |
| `NO DISCOGS RELEASES MATCH THESE FILTERS` | The filter combination has no releases | Set a filter back to ANY |
| `NO PLAYABLE VIDEO IN N RELEASES TRIED, ...` | Releases were found, none had a YouTube video | Search again, or loosen the filters |
| `SEARCH HELPER ...` | The background helper didn't start or stopped answering | Restart MPC; report it if it repeats |

The STATUS line names why a track would not play: `PRIVATE VIDEO`, `VIDEO REMOVED`, `COPYRIGHT`,
`REGION BLOCKED`, `AGE / LOGIN`, `UNAVAILABLE`, `RATE LIMITED`, `TIMED OUT`, `NO NETWORK`,
`YT-DLP MISSING` or `RESOLVE FAILED`; NOW PLAYING then shows the track and yt-dlp's own wording. A
track that simply played to the end shows `TRACK ENDED`.

### 1. Set a Discogs token

Discogs search needs one. Generate a free personal access token at <https://www.discogs.com/settings/developers> and save it,
alone on one line, as `discogs_token.txt` in the plugin folder (next to `plugin.json`). Then press SEARCH again.

On 2.2.2 and earlier, which say `DISCOGS REJECTED THE TOKEN (HTTP 401)` when there is no token at all, put it in
`/data/UserData/schwung/config/webstream_providers.json` instead (create the folder if needed) and restart the MPC:

```json
{ "providers": { "cratedig": { "token": "YOUR_DISCOGS_PERSONAL_TOKEN" } } }
```

### 2. Check the runtime log

```sh
ssh root@<device-ip>
cat /tmp/webstream-runtime.log
```

Look for lines starting with `search error:` — the most recent one is the actual cause, in the
same words the SEARCH line used (untruncated). Anything that isn't in the table above is a cause
we haven't seen: report it (see below) with the exact line.

If the log file doesn't exist yet, no search has failed since the last MPC restart — try
reproducing the issue, then check again.

## Reporting a search failure

Open an issue at <https://github.com/sd88me/mpc-vst-cratedigger/issues> with:
- The exact `search error:` line from `/tmp/webstream-runtime.log`.
- Whether a Discogs token is configured.
- The genre/style/decade/region/country filters in use at the time.

## Helping us debug "search stops responding" or "playback breaks after a new search"

These two are still open (see [ROADMAP.md](ROADMAP.md)) and haven't been reproduced yet off a
device, so the fastest way to move them forward is a log capture while reproducing one. As of
this version, every log line in both files below is timestamped (`[seconds.milliseconds]`), so
the two logs can be read together as one timeline of what happened and in what order.

1. Reproduce the issue:
   - **Search gets stuck**: trigger a slow/failing search (e.g. searching right after another
     one, or with a filter combo that returns nothing quickly), wait for the `error` status,
     then press SEARCH again and confirm it doesn't restart.
   - **Playback breaks after a new search**: start a track playing from one search's results,
     then run a new search (with the track still playing) and try to select a track from the
     new results.
2. Immediately after, grab both log files:
   ```sh
   ssh root@<device-ip> cat /tmp/webstream-runtime.log
   ssh root@<device-ip> cat /tmp/cratedigger_vst.log
   ```
3. Attach both (full, not just the tail) to an issue at
   <https://github.com/sd88me/mpc-vst-cratedigger/issues>, along with:
   - What you did, step by step, and roughly when (so it can be matched to the timestamps).
   - Whether a Discogs token is configured.

`/tmp/webstream-runtime.log` now also logs, for every search dispatch, whether it ran
immediately, queued behind one already running, or restarted a stuck daemon — and for every new
track selection, what the previous stream's state was (still resolving, still playing, etc.).
`/tmp/cratedigger_vst.log` logs every SEARCH press and every result tap from the plugin's own
side, with the same timestamp clock.
