"""Offline test of src/bin/cd_library.py: it writes small files of each kind and an iTunes library, scans them and reads the index. Prints OK."""
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SCAN = os.path.join(HERE, "..", "src", "bin", "cd_library.py")
fails = 0


def check(c, what):
    global fails
    if not c:
        fails += 1
        print("FAIL", what)


def ss(n):
    return bytes([n >> 21 & 127, n >> 14 & 127, n >> 7 & 127, n & 127])


def id3(ver, frames):
    b = b""
    for k, enc, s in frames:
        d = bytes([enc]) + s.encode({0: "latin-1", 1: "utf-16", 3: "utf-8"}[enc])
        b += k.encode() + (ss(len(d)) if ver == 4 else struct.pack(">I", len(d))) + b"\0\0" + d
    return b"ID3" + bytes([ver, 0, 0]) + ss(len(b)) + b


def mp3(sec, tag=b"", xing=False):
    fr = bytearray(417)
    fr[0:4] = b"\xff\xfb\x90\x00"
    if xing:
        fr[36:48] = b"Xing" + struct.pack(">II", 1, sec * 44100 // 1152)
        return tag + bytes(fr) * 20
    return tag + bytes(fr) + b"\0" * (sec * 16000 - 417)


def wav(sec, extra=b""):
    body = b"WAVE" + b"fmt " + struct.pack("<IHHIIHH", 16, 1, 1, 8000, 8000, 1, 8) + extra + b"data" + struct.pack("<I", sec * 8000) + b"\0" * (sec * 8000)
    return b"RIFF" + struct.pack("<I", len(body)) + body


def aiff(sec):
    comm = struct.pack(">hIh", 1, sec * 8000, 8) + struct.pack(">HQ", 16383 + 12, int(8000 / 4096 * 2 ** 63))
    body = b"AIFF" + b"COMM" + struct.pack(">I", 18) + comm + b"SSND" + struct.pack(">I", 8) + b"\0" * 8
    return b"FORM" + struct.pack(">I", len(body)) + body


def comments(d):
    b = struct.pack("<I", 3) + b"enc" + struct.pack("<I", len(d))
    for k, v in d.items():
        s = f"{k}={v}".encode()
        b += struct.pack("<I", len(s)) + s
    return b


def flac(sec, d):
    info = b"\0" * 10 + ((44100 << 44 | 1 << 41 | 15 << 36 | sec * 44100).to_bytes(8, "big")) + b"\0" * 16
    c = comments(d)
    return b"fLaC" + b"\0" + len(info).to_bytes(3, "big") + info + b"\x84" + len(c).to_bytes(3, "big") + c


def atom(k, b):
    return struct.pack(">I", len(b) + 8) + k + b


def m4a(sec, d, codec=b"mp4a"):
    il = b"".join(atom(k, atom(b"data", struct.pack(">II", 1, 0) + v.encode())) for k, v in d.items())
    stsd = atom(b"stsd", struct.pack(">II", 0, 1) + atom(codec, b"\0" * 28))
    trak = atom(b"trak", atom(b"mdia", atom(b"minf", atom(b"stbl", stsd))))
    moov = atom(b"mvhd", b"\0" * 12 + struct.pack(">II", 600, sec * 600) + b"\0" * 80) + trak + atom(b"udta", atom(b"meta", b"\0" * 4 + atom(b"ilst", il)))
    return atom(b"ftyp", b"M4A \0\0\0\0") + atom(b"mdat", b"\0" * 5000) + atom(b"moov", moov)


def opus(sec, d):
    return b"OggS\0\2" + b"\0" * 20 + b"OpusHead" + b"\0" * 11 + b"OggS\0\0" + b"\0" * 20 + b"OpusTags" + comments(d) + b"OggS\0\4" + struct.pack("<q", sec * 48000) + b"\0" * 14


def itunes(tracks):
    s = '<?xml version="1.0" encoding="UTF-8"?>\n<!DOCTYPE plist PUBLIC "-//Apple Computer//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">\n'
    s += '<plist version="1.0"><dict><key>Major Version</key><integer>1</integer><key>Features</key><integer>5</integer><key>Tracks</key><dict>\n'
    for i, t in enumerate(tracks):
        s += f"<key>{i}</key><dict><key>Track ID</key><integer>{i}</integer>"
        for k, v in t.items():
            s += f"<key>{k}</key>" + ("<true/>" if v is True else f"<integer>{v}</integer>" if isinstance(v, int) else f"<string>{v}</string>")
        s += "</dict>\n"
    return s + '</dict><key>Playlists</key><array><dict><key>Name</key><string>Library</string><key>Playlist Items</key><array><dict><key>Track ID</key><integer>0</integer></dict></array></dict></array></dict></plist>'


def put(root, rel, data):
    p = os.path.join(root, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "wb") as f:
        f.write(data if isinstance(data, bytes) else data.encode())
    return p


def scan(index, *roots, txt=None):
    r = subprocess.run([sys.executable, "-I", SCAN, *(["--list", txt] if txt else []), index, *roots], capture_output=True, text=True)
    check(r.returncode == 0 and not r.stderr, f"scan failed: {r.stdout} {r.stderr}")
    rows = {}
    with open(index, encoding="utf-8") as f:
        check(f.readline().strip() == "CrateDigger library 1", "the index's first line")
        for line in f:
            v = line.rstrip("\n").split("\t")
            check(len(v) == 7, f"a row of {len(v)}")
            rows[v[0]] = v[1:]
    return rows, r.stdout


top = tempfile.mkdtemp(prefix="cdlib-")
try:
    usb, sd, idx = os.path.join(top, "USB"), os.path.join(top, "SD"), os.path.join(top, "docs", "library.idx")
    a = put(usb, "Music/Ann/One/01 Song.mp3", mp3(200, id3(3, [("TIT2", 1, "Sång"), ("TPE1", 0, "Ann"), ("TALB", 0, "One"), ("TYER", 0, "1974"), ("TCON", 0, "(5)")])))
    b = put(usb, "Music/Ben/Two/Tune.mp3", mp3(300, id3(4, [("TIT2", 3, "Tune"), ("TPE1", 3, "Ben"), ("TDRC", 3, "1999-05-01"), ("TCON", 3, "Deep House")]), xing=True))
    c = put(usb, "Music/loose/03 - Cee Band - Some_Thing.wav", wav(60))
    d = put(usb, "Music/x/d.flac", flac(180, {"TITLE": "Dee", "Artist": "D", "DATE": "1988", "GENRE": "Jazz"}))
    e = put(usb, "Music/x/e.m4a", m4a(240, {b"\xa9nam": "Eee", b"\xa9ART": "E", b"\xa9day": "2001-01-01T00:00:00Z", b"\xa9gen": "Soul"}))
    g = put(usb, "Music/x/g.opus", opus(120, {"title": "Gee", "artist": "G"}))
    h = put(usb, "Music/x/h.aiff", aiff(90))
    put(usb, "Music/x/kick.wav", wav(2))
    put(usb, "Music/x/hat.wav", wav(1)[:200].replace(struct.pack("<I", 8000), struct.pack("<I", 100), 1))
    put(usb, "PRODUCTION/Samples/pack/long loop.wav", wav(80))
    put(usb, "Music/x/locked.m4a", m4a(200, {b"\xa9nam": "Locked"}, b"drms"))
    put(usb, "Music/x/._d.flac", b"junk")
    put(usb, "Expansions/kit/loop.wav", wav(60))
    bad = put(usb, "Music/x/broken.mp3", b"ID3\x04\0\0\x7f\x7f\x7f\x7fTIT2")
    decomposed = put(usb, "iTunes/iTunes Media/Music/Bjo\u0308rk/Debut/05 Venus.m4a", m4a(280, {b"\xa9nam": "tag title"}))
    pod = put(usb, "iTunes/iTunes Media/Podcasts/P/ep.mp3", mp3(600))
    put(usb, "iTunes/iTunes Music Library.xml", itunes([
        {"Name": "Venus &amp; Boy", "Artist": "Bj\u00f6rk", "Album": "Debut", "Genre": "Electronic", "Year": 1993, "Total Time": 281500,
         "Location": "file://localhost/Volumes/Old%20Disk/Music/Bj%C3%B6rk/Debut/05%20Venus.m4a"},
        {"Name": "Episode", "Podcast": True, "Location": "file:///C:/Users/x/Podcasts/P/ep.mp3"},
        {"Name": "Elsewhere", "Location": "file://localhost/Volumes/Old%20Disk/Music/No/Such/File.mp3"},
        {"Name": "Stream", "Location": "http://radio/x"}]))
    s = put(sd, "Vinyl/s.wav", wav(50, b"LIST" + struct.pack("<I", 4 + 8 + 6 + 8 + 4) + b"INFO" + b"INAM" + struct.pack("<I", 6) + b"Ess 1\0" + b"ICRD" + struct.pack("<I", 4) + b"1969"))
    rows, log = scan(idx, usb, sd)
    check(rows.get(a) == ["Sång", "Ann", "One", "1974", "Funk", "200"], f"ID3v2.3: {rows.get(a)}")
    check(rows.get(b) and rows[b][:5] == ["Tune", "Ben", "", "1999", "Deep House"] and rows[b][5] in ("299", "300"), f"ID3v2.4 and Xing: {rows.get(b)}")
    check(rows.get(c) == ["Some Thing", "Cee Band", "", "", "", "60"], f"a name from the file: {rows.get(c)}")
    check(rows.get(d) == ["Dee", "D", "", "1988", "Jazz", "180"], f"FLAC: {rows.get(d)}")
    check(rows.get(e) == ["Eee", "E", "", "2001", "Soul", "240"], f"M4A: {rows.get(e)}")
    check(rows.get(g) == ["Gee", "G", "", "", "", "120"], f"Opus: {rows.get(g)}")
    check(rows.get(h) == ["h", "", "", "", "", "90"], f"AIFF: {rows.get(h)}")
    check(rows.get(s) == ["Ess 1", "", "", "1969", "", "50"], f"WAV INFO: {rows.get(s)}")
    check(bad in rows and rows[bad][0] == "broken", f"a damaged tag: {rows.get(bad)}")
    check(rows.get(decomposed) == ["Venus & Boy", "Björk", "Debut", "1993", "Electronic", "281"], f"iTunes: {rows.get(decomposed)}")
    check(pod not in rows, "a podcast is in the library")
    check(len(rows) == 10, f"{len(rows)} tracks: {sorted(rows)}")
    # again: nothing is read twice (a file whose tag changed but not its size and date keeps the old one), a new one is found, one is gone
    st = os.stat(d)
    put(usb, "Music/x/d.flac", flac(180, {"TITLE": "Dxx", "Artist": "D", "DATE": "1988", "GENRE": "Jazz"}))
    os.utime(d, (st.st_atime, st.st_mtime))
    os.remove(e)
    n = put(usb, "Music/x/new.wav", wav(70))
    rows, log = scan(idx, usb, sd)
    check(rows[d][0] == "Dee" and e not in rows and n in rows and rows[decomposed][0] == "Venus & Boy", "the second scan")
    # a drive that is unplugged keeps its tracks in the index
    rows, log = scan(idx, usb)
    check(s in rows and rows[s][3] == "1969" and n in rows, "an unplugged drive's tracks")
    rows, log = scan(idx, usb, sd)
    check(len([1 for r in rows if r == s]) == 1 and len(rows) == 10, f"plugged in again: {len(rows)}")
    # library.txt: a folder that is skipped otherwise, one left out, a drive that is not here; then without it, all as before
    txt = put(top, "library.txt", f"\ufeff# my music\n{usb}/PRODUCTION/\n{usb}/Music\n- {usb}/music/X\n\nnot a path\n{top}/GONE\n")
    rows, log = scan(idx, usb, sd, txt=txt)
    loop = os.path.join(usb, "PRODUCTION/Samples/pack/long loop.wav")
    check(sorted(rows) == sorted([a, b, c, loop]), f"library.txt: {sorted(rows)}")
    put(top, "library.txt", f"- {usb}/Music/x\n")
    rows, log = scan(idx, usb, sd, txt=txt)
    check(d not in rows and a in rows and s in rows and loop not in rows, "library.txt with only a folder left out")
    rows, log = scan(idx, usb, sd, txt=os.path.join(top, "no such.txt"))
    check(len(rows) == 10 and d in rows, f"no library.txt: {len(rows)}")
    r = subprocess.run([sys.executable, "-I", SCAN, idx, os.path.join(top, "nowhere")], capture_output=True, text=True)
    check(r.returncode == 0 and "OK\t0" in r.stdout and len(open(idx).readlines()) == 11, "no drives at all keeps the index")
finally:
    shutil.rmtree(top)
print("%d failures" % fails if fails else "OK")
sys.exit(1 if fails else 0)
