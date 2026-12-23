#!/usr/bin/env python3
"""Crate Digger SAMPLE tab: fetch one record's whole audio into the cache, compressed as it comes (usually Opus or AAC).

    python3.11 -I cd_fetch.py <yt-dlp zip> <url> <out base>

Writes <out base>.<ext> (via <out base>.part.<ext>) and prints progress and one result line on stdout:
    PROGRESS<TAB><percent>
    OK<TAB><path><TAB><seconds><TAB><title>
    ERROR<TAB><short reason>
Run by the plugin as its own process (posix_spawn), so a download never holds up the search daemon."""

import os
import sys
import time


def out(*fields):
    sys.stdout.write("\t".join(str(f).replace("\t", " ").replace("\n", " ") for f in fields) + "\n")
    sys.stdout.flush()


def main() -> int:
    if len(sys.argv) < 4:
        out("ERROR", "usage: cd_fetch.py <yt-dlp zip> <url> <out base>")
        return 2
    zip_path, url, base = sys.argv[1], sys.argv[2], sys.argv[3]
    if os.path.exists(zip_path):
        sys.path.insert(0, zip_path)
    try:
        import yt_dlp  # type: ignore
    except Exception as exc:
        out("ERROR", f"yt-dlp is unavailable: {exc}")
        return 1
    last = [-1.0]

    def hook(d):
        if d.get("status") != "downloading":
            return
        total = d.get("total_bytes") or d.get("total_bytes_estimate") or 0
        if total:
            pct = 100.0 * d.get("downloaded_bytes", 0) / total
            if pct - last[0] >= 2.0:
                last[0] = pct
                out("PROGRESS", f"{pct:.0f}")

    opts = {
        "quiet": True,
        "no_warnings": True,
        "noplaylist": True,
        "noprogress": True,
        "socket_timeout": 15,
        "retries": 3,
        "fragment_retries": 3,
        "http_chunk_size": 10485760,    # YouTube serves big single requests slowly; 10 MB ranges go at full speed
        "format": "bestaudio/best",     # Opus when there is one: a little cleaner than the AAC the stream plays
        "outtmpl": {"default": base + ".part.%(ext)s"},
        "progress_hooks": [hook],
        "cachedir": False,
    }
    t0 = time.time()
    try:
        with yt_dlp.YoutubeDL(opts) as ydl:
            info = ydl.extract_info(url, download=True)
            got = ydl.prepare_filename(info)
    except Exception as exc:
        msg = str(exc).replace("ERROR: ", "")
        out("ERROR", msg[:160])
        return 1
    if not os.path.exists(got):
        out("ERROR", "the download left no file")
        return 1
    ext = os.path.splitext(got)[1] or ".audio"
    final = base + ext
    os.replace(got, final)
    seconds = int(info.get("duration") or 0)
    title = info.get("title") or ""
    sys.stderr.write(f"fetched {os.path.getsize(final)} bytes in {time.time() - t0:.1f} s\n")
    out("OK", final, seconds, title)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
