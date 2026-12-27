#!/usr/bin/env python3
"""Crate Digger LIBRARY source: index the music files on the MPC's drives.

    python3.11 -I cd_library.py [--list library.txt] <index file> <root folder>...

Walks the roots for music, reads each file's tags (only of files that are new or changed since the last scan) and puts what an iTunes library
file found on the way ("iTunes Music Library.xml") says over them. Writes the index, one track per line, tab separated:
    path  title  artist  album  year  genre  seconds
Tracks of drives that are not plugged in stay in the index.

library.txt is optional, a folder per line: with folders in it, only those are searched (and the folder names skipped otherwise are not); "- folder"
leaves one out; "#" starts a comment.
 Prints, on stdout:
    PROGRESS<TAB><files looked at>
    OK<TAB><tracks>
    BUSY              another scan is running
    ERROR<TAB><reason>
Standard library only."""

import fcntl
import os
import re
import struct
import sys
import time
import unicodedata
import xml.parsers.expat
from urllib.parse import unquote

HEAD = "CrateDigger library 1"
MUSIC = {".mp3", ".m4a", ".aac", ".flac", ".wav", ".aif", ".aiff", ".ogg", ".opus", ".wma"}
MIN_SECONDS = 45     # shorter files are samples, not records (the longest: MAX LENGTH on FIND, when the library is searched)
SYSTEM = {"system volume information", "$recycle.bin", "lost+found"}
SKIP = {"vst2 plugins", "synths", "expansions", "features", "launchers", "system volume information", "$recycle.bin", "cratedigger", "lost+found",
        "temporary files",
        # a producer's folders: sounds and sessions, not records
        "samples", "sample packs", "sample library", "loops", "loop packs", "one shots", "one-shots", "oneshots", "drums", "splice", "presets", "projects", "project",
        "templates", "template", "tutorials", "impulse responses", "irs"}
GENRES = ("Blues|Classic Rock|Country|Dance|Disco|Funk|Grunge|Hip-Hop|Jazz|Metal|New Age|Oldies|Other|Pop|R&B|Rap|Reggae|Rock|Techno|Industrial|"
          "Alternative|Ska|Death Metal|Pranks|Soundtrack|Euro-Techno|Ambient|Trip-Hop|Vocal|Jazz+Funk|Fusion|Trance|Classical|Instrumental|Acid|House|"
          "Game|Sound Clip|Gospel|Noise|Alternative Rock|Bass|Soul|Punk|Space|Meditative|Instrumental Pop|Instrumental Rock|Ethnic|Gothic|Darkwave|"
          "Techno-Industrial|Electronic|Pop-Folk|Eurodance|Dream|Southern Rock|Comedy|Cult|Gangsta|Top 40|Christian Rap|Pop/Funk|Jungle|"
          "Native American|Cabaret|New Wave|Psychedelic|Rave|Showtunes|Trailer|Lo-Fi|Tribal|Acid Punk|Acid Jazz|Polka|Retro|Musical|Rock & Roll|"
          "Hard Rock|Folk|Folk-Rock|National Folk|Swing|Fast Fusion|Bebop|Latin|Revival|Celtic|Bluegrass|Avantgarde|Gothic Rock|Progressive Rock|"
          "Psychedelic Rock|Symphonic Rock|Slow Rock|Big Band|Chorus|Easy Listening|Acoustic|Humour|Speech|Chanson|Opera|Chamber Music|Sonata|"
          "Symphony|Booty Bass|Primus|Porn Groove|Satire|Slow Jam|Club|Tango|Samba|Folklore|Ballad|Power Ballad|Rhythmic Soul|Freestyle|Duet|"
          "Punk Rock|Drum Solo|A capella|Euro-House|Dance Hall|Goa|Drum & Bass|Club-House|Hardcore|Terror|Indie|BritPop|Punk|Polsk Punk|Beat|"
          "Christian Gangsta Rap|Heavy Metal|Black Metal|Crossover|Contemporary Christian|Christian Rock|Merengue|Salsa|Thrash Metal|Anime|JPop|"
          "Synthpop").split("|")


def out(*fields):
    sys.stdout.write("\t".join(str(f) for f in fields) + "\n")
    sys.stdout.flush()


def clean(s):
    return " ".join("".join(c if ord(c) >= 32 and not 0xD800 <= ord(c) < 0xE000 else " " for c in str(s)).split())


def year_of(s):
    m = re.search(r"(?<!\d)(19|20)\d\d(?!\d)", str(s))
    return m.group(0) if m else ""


def genre_of(s):
    """ID3 genres: "House", "(35)", "35", "(35)Deep House"."""
    s = clean(s)
    m = re.match(r"^\((\d+)\)(.*)$", s)
    if m and m.group(2).strip():
        return m.group(2).strip()
    n = m.group(1) if m else s
    if n.isdigit():
        return GENRES[int(n)] if int(n) < len(GENRES) else ""
    return s


# ---- tags: each reader fills t (title, artist, album, year, genre, seconds) --------------------------------------------------------------
def syncsafe(b):
    return (b[0] & 127) << 21 | (b[1] & 127) << 14 | (b[2] & 127) << 7 | (b[3] & 127)


def id3_text(b):
    if not b:
        return ""
    enc, b = b[0], b[1:]
    codec = {0: "latin-1", 1: "utf-16", 2: "utf-16-be", 3: "utf-8"}.get(enc, "latin-1")
    try:
        s = b.decode(codec, "replace")
    except Exception:
        s = b.decode("latin-1")
    return s.split("\0")[0]


def id3v2(f, t):
    """At the file position: an ID3v2 tag. Returns the offset after it."""
    at = f.tell()
    h = f.read(10)
    if len(h) < 10 or h[:3] != b"ID3":
        f.seek(at)
        return at
    ver, size = h[3], syncsafe(h[6:10])
    end = at + 10 + size + (10 if h[5] & 0x10 else 0)
    names = {"TT2": "title", "TP1": "artist", "TAL": "album", "TYE": "year", "TCO": "genre", "TIT2": "title", "TPE1": "artist", "TALB": "album",
             "TYER": "year", "TDRC": "year", "TDOR": "orig", "TORY": "orig", "TCON": "genre", "TLEN": "ms"}
    pos = at + 10
    if h[5] & 0x40 and ver >= 3:      # an extended header
        x = f.read(4)
        pos += syncsafe(x) if ver == 4 else struct.unpack(">I", x)[0] + 4
    hl, il = (6, 3) if ver == 2 else (10, 4)
    while pos + hl <= at + 10 + size:
        f.seek(pos)
        fh = f.read(hl)
        if len(fh) < hl or not fh[:1].isalnum():
            break
        name = fh[:il].decode("latin-1")
        n = int.from_bytes(fh[3:6], "big") if ver == 2 else syncsafe(fh[4:8]) if ver == 4 else int.from_bytes(fh[4:8], "big")
        if name in names and 0 < n < 65536 and not t.get(names[name]):
            t[names[name]] = id3_text(f.read(n))
        pos += hl + n                 # a picture is skipped, not read
    if t.get("ms", "").isdigit() and not t.get("seconds"):
        t["seconds"] = int(t["ms"]) // 1000
    f.seek(end)
    return end


def mp3(f, t, size):
    start = id3v2(f, t)
    if size > 128:
        f.seek(size - 128)
        v1 = f.read(128)
        if v1[:3] == b"TAG":
            g = v1[127]
            for k, v in (("title", v1[3:33]), ("artist", v1[33:63]), ("album", v1[63:93]), ("year", v1[93:97])):
                if not t.get(k):
                    t[k] = v.split(b"\0")[0].decode("latin-1").strip()
            if not t.get("genre") and g < len(GENRES):
                t["genre"] = GENRES[g]
    f.seek(start)
    b = f.read(65536)
    for i in range(len(b) - 4):
        if b[i] != 0xFF or b[i + 1] & 0xE0 != 0xE0:
            continue
        v, layer, br, sr = b[i + 1] >> 3 & 3, b[i + 1] >> 1 & 3, b[i + 2] >> 4, b[i + 2] >> 2 & 3
        if v == 1 or layer != 1 or br in (0, 15) or sr == 3:
            continue
        rate = (44100, 48000, 32000)[sr] >> {3: 0, 2: 1, 0: 2}[v]
        kbps = ((0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320) if v == 3 else (0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160))[br]
        spf = 1152 if v == 3 else 576
        x = b[i:i + 200]
        k = max(x.find(b"Xing"), x.find(b"Info"))
        if k > 0 and len(x) >= k + 12 and x[k + 7] & 1:
            t["seconds"] = int.from_bytes(x[k + 8:k + 12], "big") * spf // rate
        elif not t.get("seconds"):
            t["seconds"] = (size - start - i) * 8 // (kbps * 1000)
        break


def vorbis_comment(b, t):
    names = {"title": "title", "artist": "artist", "album": "album", "date": "year", "year": "year", "genre": "genre"}
    try:
        p = 4 + struct.unpack_from("<I", b, 0)[0]
        n = struct.unpack_from("<I", b, p)[0]
        p += 4
        for _ in range(min(n, 200)):
            k = struct.unpack_from("<I", b, p)[0]
            s = b[p + 4:p + 4 + min(k, 4096)].decode("utf-8", "replace")
            p += 4 + k
            key, _, val = s.partition("=")
            key = names.get(key.lower())
            if key and not t.get(key):
                t[key] = val
    except struct.error:
        pass


def flac(f, t, size):
    id3v2(f, t)
    if f.read(4) != b"fLaC":
        return
    while True:
        h = f.read(4)
        if len(h) < 4:
            return
        n = int.from_bytes(h[1:4], "big")
        kind = h[0] & 127
        if kind == 0:
            b = f.read(n)
            rate = int.from_bytes(b[10:13], "big") >> 4
            total = int.from_bytes(b[13:18], "big") & 0xFFFFFFFFF
            if rate:
                t["seconds"] = total // rate
        elif kind == 4:
            vorbis_comment(f.read(n), t)
        else:
            f.seek(n, 1)
        if h[0] & 128:
            return


def ogg(f, t, size):
    b = f.read(65536)
    opus = b.find(b"OpusTags")
    vor = b.find(b"\x03vorbis")
    if opus >= 0:
        vorbis_comment(b[opus + 8:], t)
    elif vor >= 0:
        vorbis_comment(b[vor + 7:], t)
    rate = 48000
    i = b.find(b"\x01vorbis")
    if i >= 0 and len(b) >= i + 16:
        rate = struct.unpack_from("<I", b, i + 12)[0] or 48000
    f.seek(max(0, size - 65536))
    e = f.read(65536)
    k = e.rfind(b"OggS")
    if k >= 0 and len(e) >= k + 14:
        t["seconds"] = max(0, struct.unpack_from("<q", e, k + 6)[0]) // rate


def mp4(f, t, size):
    names = {b"\xa9nam": "title", b"\xa9ART": "artist", b"\xa9alb": "album", b"\xa9day": "year", b"\xa9gen": "genre", b"gnre": "gnre"}

    def walk(at, end, depth):
        while at + 8 <= end and depth < 9:
            f.seek(at)
            h = f.read(8)
            if len(h) < 8:
                return
            n, kind, hl = int.from_bytes(h[:4], "big"), h[4:], 8
            if n == 1:
                n, hl = int.from_bytes(f.read(8), "big"), 16
            if n == 0:
                n = end - at
            if n < hl or at + n > end + 8:
                return
            if kind in (b"moov", b"udta", b"ilst", b"trak", b"mdia", b"minf", b"stbl"):
                walk(at + hl, at + n, depth + 1)
            elif kind == b"meta":
                walk(at + hl + 4, at + n, depth + 1)
            elif kind == b"mvhd":
                b = f.read(32)
                if b and b[0] == 1:
                    scale, dur = struct.unpack_from(">IQ", b, 20)
                elif len(b) >= 20:
                    scale, dur = struct.unpack_from(">II", b, 12)
                else:
                    scale, dur = 0, 0
                if scale:
                    t["seconds"] = dur // scale
            elif kind == b"stsd":
                if f.read(16)[12:16] == b"drms":
                    t["protected"] = True
            elif kind in names and n < 65536:
                b = f.read(n - hl)
                if b[4:8] == b"data":
                    v = b[16:int.from_bytes(b[:4], "big")]
                    if kind == b"gnre":
                        g = int.from_bytes(v[:2], "big") - 1
                        if not t.get("genre") and 0 <= g < len(GENRES):
                            t["genre"] = GENRES[g]
                    else:
                        t[names[kind]] = v.decode("utf-8", "replace")
            at += n
    walk(0, size, 0)


def wav(f, t, size):
    h = f.read(12)
    big = h[:4] == b"FORM"
    if h[:4] not in (b"RIFF", b"RF64", b"FORM"):
        return
    end, at, rate, data = ">" if big else "<", 12, 0, 0
    while at + 8 <= size:
        f.seek(at)
        h = f.read(8)
        if len(h) < 8:
            break
        kind, n = h[:4], struct.unpack(end + "I", h[4:])[0]
        if kind == b"fmt ":
            b = f.read(16)
            if len(b) == 16:
                rate = struct.unpack_from("<I", b, 8)[0]
        elif kind == b"data":
            data = min(n, size - at - 8)
        elif kind == b"COMM":
            b = f.read(18)
            if len(b) == 18:
                e = int.from_bytes(b[8:10], "big") & 0x7FFF
                hz = int.from_bytes(b[10:18], "big") / 2.0 ** 63 * 2.0 ** (e - 16383)
                if hz > 0:
                    t["seconds"] = int(struct.unpack_from(">I", b, 2)[0] / hz)
        elif kind in (b"id3 ", b"ID3 "):
            id3v2(f, t)
        elif kind == b"LIST" and f.read(4) == b"INFO":
            p, stop = at + 12, at + 8 + n
            while p + 8 <= stop:
                f.seek(p)
                h = f.read(8)
                if len(h) < 8:
                    break
                k = struct.unpack("<I", h[4:])[0]
                key = {b"INAM": "title", b"IART": "artist", b"IPRD": "album", b"ICRD": "year", b"IGNR": "genre"}.get(h[:4])
                if key and k < 4096 and not t.get(key):
                    t[key] = f.read(k).split(b"\0")[0].decode("utf-8", "replace")
                p += 8 + k + (k & 1)
        at += 8 + n + (n & 1)
    if rate and data:
        t["seconds"] = data // rate


READERS = {".mp3": mp3, ".m4a": mp4, ".flac": flac, ".ogg": ogg, ".opus": ogg, ".wav": wav, ".aif": wav, ".aiff": wav}


def tags(path, size):
    """(title, artist, album, year, genre, seconds), or None for a file that is not for the library (protected, or a short sample)."""
    t = {}
    ext = os.path.splitext(path)[1].lower()
    try:
        with open(path, "rb") as f:
            if ext in READERS:
                READERS[ext](f, t, size)
    except OSError:
        return None
    except Exception:
        pass                          # a damaged tag: what was read so far, and the file's name
    if t.get("protected"):
        return None
    sec = t.get("seconds")            # None: not known (kept, but for a WAV or AIFF, which always says)
    if sec is None and READERS.get(ext) is wav:
        return None
    sec = int(sec or 0)
    if ("seconds" in t and sec < MIN_SECONDS):
        return None
    title, artist = clean(t.get("title", "")), clean(t.get("artist", ""))
    if not title:
        name = clean(re.sub(r"^\d{1,3}[\s._-]+", "", os.path.splitext(os.path.basename(path))[0]).replace("_", " "))
        a, dash, b = name.partition(" - ")
        title = b if dash and not artist else name
        artist = artist or (a if dash else "")
    return title, artist, clean(t.get("album", "")), year_of(t.get("orig") or t.get("year", "")), genre_of(t.get("genre", "")), sec


# ---- iTunes ------------------------------------------------------------------------------------------------------------------------------
def itunes_tracks(path):
    """The tracks of an iTunes library file, one dict at a time (a big one is 100 MB: it is never held whole)."""
    done, stack, state = [], [], {"key": None, "text": [], "track": None, "tracks": 0}

    def start(name, _):
        stack.append(name)
        state["text"] = []
        if name == "dict":
            if state["tracks"] == 0 and state["key"] == "Tracks" and len(stack) == 3:
                state["tracks"] = 3
            elif state["tracks"] and len(stack) == 4:
                state["track"] = {}

    def text(s):
        state["text"].append(s)

    def end(name):
        depth = len(stack)
        stack.pop()
        val = "".join(state["text"])
        state["text"] = []
        tr = state["track"]
        if name == "key":
            state["key"] = val
        elif name == "dict":
            if tr is not None and depth == 4:
                done.append(tr)
                state["track"] = None
            elif state["tracks"] and depth == 3:
                state["tracks"] = 0
        elif tr is not None and depth == 5:
            tr[state["key"]] = name == "true" if name in ("true", "false") else val

    p = xml.parsers.expat.ParserCreate()
    p.StartElementHandler, p.EndElementHandler, p.CharacterDataHandler = start, end, text
    p.buffer_text = True
    with open(path, "rb") as f:
        while True:
            b = f.read(262144)
            p.Parse(b, not b)
            yield from done
            done.clear()
            if not b:
                return


def tail(path, n):
    """The last n parts of a path, for comparing one written on another computer: case and accents (composed or not) do not count."""
    return "/".join(unicodedata.normalize("NFC", path).casefold().replace("\\", "/").rstrip("/").split("/")[-n:])


def apply_itunes(xmlpath, found):
    """found: path -> tags. Changes them in place. Returns the number of tracks matched."""
    by3, by2 = {}, {}
    for p in found:
        by3.setdefault(tail(p, 3), []).append(p)
        by2.setdefault(tail(p, 2), []).append(p)
    hits = 0
    for tr in itunes_tracks(xmlpath):
        loc = tr.get("Location", "")
        if not loc.startswith("file:"):
            continue
        loc = unquote(re.sub(r"^file:/+(localhost/)?", "/", loc))
        same = by3.get(tail(loc, 3)) or []
        if not same:
            same = by2.get(tail(loc, 2)) or []
            if len(same) != 1:        # "Greatest Hits/01 Intro.mp3" can be anyone's
                continue
        hits += 1
        for p in same:
            if tr.get("Protected") or tr.get("Podcast") or tr.get("Has Video") or tr.get("Audiobooks"):
                found.pop(p, None)
                continue
            t = found.get(p)
            if t is None:
                continue
            ms = tr.get("Total Time", "")
            found[p] = (clean(tr.get("Name", "")) or t[0], clean(tr.get("Artist", "")) or t[1], clean(tr.get("Album", "")) or t[2],
                        year_of(tr.get("Year", "")) or t[3], clean(tr.get("Genre", "")) or t[4], int(ms) // 1000 if ms.isdigit() and int(ms) >= 1000 else t[5])
    return hits


# ---- the scan ----------------------------------------------------------------------------------------------------------------------------
def read_table(path, head):
    try:
        with open(path, encoding="utf-8", errors="strict") as f:
            if f.readline().rstrip("\n") != head:
                return
            for line in f:
                yield line.rstrip("\n").split("\t")
    except (OSError, UnicodeDecodeError):
        return


def write_table(path, head, rows):
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        f.write(head + "\n")
        for r in rows:
            f.write("\t".join(str(x) for x in r) + "\n")
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, path)


def read_list(path):
    """library.txt: (folders to search, folders to leave out)."""
    take, leave = [], []
    try:
        with open(path, encoding="utf-8-sig", errors="replace") as f:
            for line in f:
                line = line.strip()
                if not line or line.startswith("#"):
                    continue
                out_ = line.startswith("-")
                p = line.lstrip("-").strip().strip('"').rstrip("/")
                if p.startswith("/"):
                    (leave if out_ else take).append(p)
    except OSError:
        pass
    return take, leave


def scan(index, roots, take=(), leave=()):
    listed = tuple(p + "/" for p in take)
    left = tuple(p.casefold() + "/" for p in leave)
    if take:
        roots = [p for p in take if os.path.isdir(p)]
    under = tuple(r.rstrip("/") + "/" for r in roots)

    def wanted(p):          # a track of a drive that is not here now: still one the list asks for?
        return not p.startswith(under) and (not listed or p.startswith(listed)) and not (p.casefold() + "/").startswith(left)

    cache = {}
    for r in read_table(index + ".cache", HEAD):
        if len(r) == 9:
            cache[r[0]] = r[1:]
    found, stamps, xmls, short = {}, {}, [], {}
    looked = 0
    last = time.monotonic()
    for root in roots:
        for d, dirs, files in os.walk(root):
            dirs[:] = sorted(x for x in dirs if not x.startswith(".") and x.lower() not in SYSTEM
                             and (take or (x.lower() not in SKIP and "backup" not in x.lower()))
                             and not (os.path.join(d, x).casefold() + "/").startswith(left))
            for name in sorted(files):
                low = name.lower()
                if name.startswith("."):          # macOS leaves a "._name" next to each file
                    continue
                path = os.path.join(d, name)
                if low.endswith(".xml") and "itunes" in low and "library" in low:
                    xmls.append(path)
                    continue
                if os.path.splitext(low)[1] not in MUSIC:
                    continue
                try:
                    path.encode("utf-8")
                    st = os.stat(path)
                except (OSError, UnicodeEncodeError):
                    continue
                if "\t" in path or "\n" in path or path in found:
                    continue
                looked += 1
                if time.monotonic() - last > 0.5:
                    last = time.monotonic()
                    out("PROGRESS", looked)
                stamp = (str(st.st_size), str(int(st.st_mtime)))
                old = cache.get(path)
                if old and (old[0], old[1]) == stamp:
                    t = None if old[7] == "-1" else (*old[2:7], int(old[7] or 0))
                else:
                    t = tags(path, st.st_size)
                stamps[path] = stamp
                if t is None:
                    short[path] = True
                else:
                    found[path] = t
    rows = [(p, *stamps[p], *found[p]) for p in found] + [(p, *stamps[p], "", "", "", "", "", -1) for p in short]
    rows += [(p, *v) for p, v in cache.items() if wanted(p)]
    write_table(index + ".cache", HEAD, rows)
    for x in sorted(xmls, key=lambda p: os.stat(p).st_mtime if os.path.exists(p) else 0):   # the newest has the last word
        try:
            out("ITUNES", apply_itunes(x, found), x)
        except (OSError, xml.parsers.expat.ExpatError) as e:
            out("ITUNES", 0, f"{x}: {e}")
    lines = [(p, *t) for p, t in found.items()]
    lines += [r for r in read_table(index, HEAD) if len(r) == 7 and wanted(r[0])]   # drives that are not here now
    write_table(index, HEAD, lines)
    return len(found)


def main():
    take, leave = [], []
    if len(sys.argv) > 2 and sys.argv[1] == "--list":
        take, leave = read_list(sys.argv[2])
        del sys.argv[1:3]
    if len(sys.argv) < 2 or (len(sys.argv) < 3 and not take):
        out("ERROR", "usage: cd_library.py <index> <root>...")
        return 2
    index = sys.argv[1]
    try:
        os.nice(15)
    except OSError:
        pass
    try:
        os.makedirs(os.path.dirname(index) or ".", exist_ok=True)
        with open(index + ".lock", "w") as lock:
            try:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except OSError:
                out("BUSY")
                return 0
            out("OK", scan(index, [r for r in sys.argv[2:] if os.path.isdir(r)], take, leave))
    except OSError as e:
        out("ERROR", e)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
