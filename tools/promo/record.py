"""Record an MPC take as raw parts: the screen (every update, with its time), the sound (lossless), the panel lights and every press.
Windows Python (the controller's venv). render.py turns the parts into video.
  record.py <mpc-virtual-controller checkout> <installed app folder> <out folder> <scenario.json> [seconds]
The scenario: [{"t": 1.0, "tap": [x, y]}, {"t": 2.0, "btn": "PAD1", "hold": 0.1}, {"t": 3, "drag": [x0, y0, x1, y1], "dur": 0.5}]; t in seconds, screen
coordinates 1280 x 800. An empty list with a length records what the player does by hand. The Remote Screen password is read from the app's own config.json and
is not written anywhere. The MPC takes one screen-sharing client at a time: close the controller first."""
import json, os, queue, sys, threading, time, wave
src, inst, out, scen = sys.argv[1:5]
sys.path.insert(0, src)
import mpc_virtual_controller as m, rscreen
steps = json.load(open(scen, encoding="utf-8"))
length = float(sys.argv[5]) if len(sys.argv) > 5 else max([s["t"] + s.get("dur", 0) for s in steps] or [10]) + 3
cfg = json.load(open(os.path.join(inst, "config.json"), encoding="utf-8")); host = cfg["host"]
os.makedirs(os.path.join(out, "frames"), exist_ok=True)
def link():
    c = m.MPCConnection(host, "root", direct=True); c.connect(); return c
conn = link(); buttons, knobs = conn.list_buttons(), conn.list_knobs()
T0 = None; frames = []; leds = []; events = []; audio = []; q = queue.Queue(); status = []; stop = threading.Event()
now = lambda: time.perf_counter() - T0

def on_frame(im):
    if T0 is not None: q.put((now(), im))
def on_audio(rate, ch, pos, pcm):
    if T0 is not None: audio.append((now(), rate, ch, pos, bytes(pcm)))
def writer():
    while True:
        it = q.get()
        if it is None: return
        t, im = it; n = len(frames); frames.append([t, n]); im.save(os.path.join(out, "frames", "%06d.jpg" % n), quality=96, subsampling=0)
def poll(route, period, got):
    c = link(); st = {"pos": None}
    while not stop.is_set():
        t = time.perf_counter()
        try: got(json.loads(c.get(route(st), timeout=3.0)), st)
        except Exception as e: status.append("%s: %s" % (route(st), e)); time.sleep(0.5)
        time.sleep(max(0, period - (time.perf_counter() - t)))
def got_leds(js, st):
    if js.get("serial") != st.get("s"): st["s"] = js.get("serial"); leds.append([now(), js])
def got_input(js, st):
    st["pos"] = js.get("pos", st["pos"])
    for e in js.get("events", []): events.append({"t": now(), "input": e})

rs = rscreen.RemoteScreen(host, cfg["rscreen_passwords"].get(host, ""), on_frame=on_frame, on_audio=on_audio, on_status=status.append)
rs.start()
t = time.time()
while not rs.connected() and time.time() - t < 10 and rs.running(): time.sleep(0.05)
if not rs.connected(): print("no screen sharing:", status, rs.error); os._exit(2)
time.sleep(1.5)
T0 = time.perf_counter(); on_frame(rs.frame.copy())
ths = [threading.Thread(target=writer), threading.Thread(target=poll, args=(lambda s: "/leds", 0.03, got_leds), daemon=True),
       threading.Thread(target=poll, args=(lambda s: "/input" if s["pos"] is None else "/input?since=%d" % s["pos"], 0.03, got_input), daemon=True)]
for th in ths: th.start()
def do(s):
    if "tap" in s:
        x, y = s["tap"]; events.append({"t": now(), "tap": [x, y]}); rs.touch(0, x, y); time.sleep(s.get("hold", 0.08)); rs.touch_up(0, x, y)
    elif "drag" in s:
        x0, y0, x1, y1 = s["drag"]; n = max(2, int(s["dur"] / 0.02)); rs.touch(0, x0, y0)
        for i in range(n + 1):
            x, y = x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n; events.append({"t": now(), "move": [x, y]}); rs.touch_move(0, x, y); time.sleep(0.02)
        rs.touch_up(0, x1, y1)
    else:
        events.append({"t": now(), "btn": s["btn"]}); conn.button(s["btn"], action="down"); time.sleep(s.get("hold", 0.08)); conn.button(s["btn"], action="up")
for s in sorted(steps, key=lambda s: s["t"]):
    time.sleep(max(0, s["t"] - now()))
    threading.Thread(target=do, args=(s,), daemon=True).start()
time.sleep(max(0, length - now()))
stop.set(); st = rs.stats(); rs.stop(); q.put(None); ths[0].join()
start = None
if audio:                                     # by the MPC's own sample positions, so that a late block does not shift the rest
    t0, rate, ch, p0, pcm = audio[0]; start = t0 - len(pcm) / 2 / ch / rate
    start = min(a[0] - len(a[4]) / 2 / ch / rate - (a[3] - p0) / rate for a in audio)     # the block that was the least late
    buf = bytearray(); lost = 0
    for _, r, c, pos, pcm in audio:
        off = (pos - p0) * 2 * ch
        if (r, c) != (rate, ch) or off < 0: continue
        if off > len(buf): lost += off - len(buf); buf += bytes(off - len(buf))
        buf[off:off + len(pcm)] = pcm
    w = wave.open(os.path.join(out, "audio.wav"), "wb"); w.setnchannels(ch); w.setsampwidth(2); w.setframerate(rate); w.writeframes(bytes(buf)); w.close()
    print("sound: %.1f s at %d Hz, missing %.3f s, starts at %.3f" % (len(buf) / 2 / ch / rate, rate, lost / 2 / ch / rate, start))
json.dump({"length": length, "frames": frames, "leds": leds, "events": events, "audio_start": start, "buttons": buttons, "knobs": knobs},
          open(os.path.join(out, "take.json"), "w"))
gaps = sorted(b[0] - a[0] for a, b in zip(frames, frames[1:]))
print("frames %d in %.1f s (%.1f/s), longest gap %.2f s; light states %d; events %d; picture level %s" % (len(frames), length, len(frames) / length, gaps[-1] if gaps else 0, len(leds), len(events), rs.level))
print("status:", status[:6])
os._exit(0)
