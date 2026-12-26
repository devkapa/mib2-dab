"""test_dabd.py <dabair> <dabd> <work folder> scan|play|usbscan|usbplay|usbhang|usbbad: scan; play, change of station and channel, mute, a station that is not there, the stick pulled out. About 40 s each; they can run side by side. usb...: through the USB layer, librtlsdr and a pretend stick (fakeusb.c) in place of rtl_tcp."""
import array, math, os, socket, subprocess, sys, time
air, dabd, w, part = sys.argv[1:5]; k = ["scan", "play", "usbscan", "usbplay", "usbhang", "usbbad"].index(part); AP, DP = 21234 + k, 25393 + k; usb = part[:3] == "usb"; part = part[3:] if usb else part; pcm = w + "/pcm-%d.raw" % k; bad = 0
def check(ok, what):
    global bad; print("ok    " if ok else "FAILED", what, flush=True); bad += not ok
def tones(x, rate, ch):   # strongest tone of a list, and how much of the energy it holds
    y = x[ch::2]; e = sum(v * v for v in y) + 1; r = []
    for s in range(6):
        f = 500 + 150 * s + 75 * ch; a = sum(v * math.sin(2 * math.pi * f * i / rate) for i, v in enumerate(y)); b = sum(v * math.cos(2 * math.pi * f * i / rate) for i, v in enumerate(y)); r.append(((a * a + b * b) * 2 / len(y) / e, s))
    return max(r)
size = lambda: os.path.getsize(pcm) if os.path.exists(pcm) else 0
start_air = lambda: subprocess.Popen([air, str(AP), "tones"], stderr=subprocess.DEVNULL)
A = None if part == "play" else start_air(); time.sleep(.5); D = subprocess.Popen([dabd, "-p", str(DP), "-s", "usb" if usb else "127.0.0.1:%d" % AP, "-w", pcm], env=dict(os.environ, STICK="127.0.0.1:%d" % AP, STICK_HANG="900" if part == "hang" else "0", STICK_BAD="400" if part == "bad" else "0")); time.sleep(.5)
for k in range(20):
    try: c = socket.create_connection(("127.0.0.1", DP)); break
    except OSError: time.sleep(.3)
assert D.poll() is None, "dabd did not start"
buf = b""; log = []
def wait(start, t):
    global buf; end = time.time() + t
    while time.time() < end:
        while b"\n" in buf:
            l, buf = buf.split(b"\n", 1); l = l.decode(); log.append(l)
            if l.startswith(start): return l
        c.settimeout(max(.01, end - time.time()))
        try: d = c.recv(4096)
        except socket.timeout: break
        if not d: break
        buf += d
    return None
say = lambda s: c.sendall((s + "\n").encode())
def station(khz, sid, rate, n):   # every sample from the moment it plays must be the new station's, however late the sound starts on a busy computer
    t = time.time(); say("play %d %x" % (khz, sid)); ok = wait("playing %d %x" % (khz, sid), 6); t = time.time() - t; b = size() // 4 * 4; u = time.time(); first = 0
    while size() - b < rate * 7 // 10 * 4 and time.time() - u < 5: first = first or (size() > b and time.time() - u); time.sleep(.02)
    x = array.array("h", open(pcm, "rb").read()[b:][:rate * 7 // 10 * 4]); late = len(x) < rate * 7 // 10 * 2; k = next((i for i, v in enumerate(x) if abs(v) > 300), len(x)) // 2 * 2; f = (960 if rate == 48000 else 1920) * 2 * 3
    h = tones(x[k:k + f], rate, 0)[1] == n and k < f; l, r = tones(x[k + f:], rate, 0), tones(x[k + f:], rate, 1)   # the decoder's first frames swell; they too must be this station's
    check(bool(ok) and not late and h and l[1] == r[1] == n and min(l[0], r[0]) > .999, "station %x: %s after %.1f s, first sound %.2f s later, tone of station %d left / %d right, purity %.4f / %.4f" % (sid, "plays" if ok else "silent", t, first, l[1], r[1], l[0], r[0]))
def scan():
    t = time.time(); say("scan"); done = wait("scan done", 60); st = sorted(set(" ".join(l.split()[1:3] + l.split()[4:]) for l in log if l.startswith("station"))); en = sorted(set(l for l in log if l.startswith("ensemble")))
    check(bool(done) and len(st) == 6 and len(en) >= 2, "scan of 38 channels in %.0f s: %s" % (time.time() - t, "; ".join(st))); check("ensemble 201072 1001 e1 Test ensemble" in en and "ensemble 206352 1002 e1 Second ensemble" in en, "ensembles " + str(en))
def plays():
    global A
    say("play 201072 1201"); time.sleep(1); A = start_air(); check(bool(wait("playing 201072 1201", 10)), "asked before the stick is there: plays once it is")
    station(201072, 0x1201, 48000, 0); station(201072, 0x1202, 48000, 1); station(201072, 0x1203, 32000, 2); station(206352, 0x1303, 48000, 5); station(206352, 0x1301, 48000, 3)
    for k in range(3):   # quick changes: only the last one may be heard
        for sid in (0x1301, 0x1302, 0x1303, 0x1301): say("play 206352 %x" % sid); time.sleep(.25)
        station(206352, 0x1302, 48000, 4)
    say("mute 1"); time.sleep(.5); a = size(); time.sleep(1); b = size(); say("mute 0"); time.sleep(1.5); e = size(); check(a == b < e, "mute stops the sound, unmute brings it back")
    say("play 201072 1299"); check(bool(wait("failed 201072 1299", 8)), "unknown station is refused"); station(201072, 0x1201, 48000, 0)
    g = len([l for l in log if l.startswith("gap")]); time.sleep(8); wait("gap", .2); h = len([l for l in log if l.startswith("gap")]); check(h == g == 0, "gaps in the sound: %d during station changes, %d in 8 s of play" % (g, h - g))
    A.kill(); A.wait(); check(bool(wait("source 0", 5)), "stick pulled out is noticed"); A = start_air(); check(bool(wait("source 1", 6)), "stick back is noticed"); time.sleep(3); x = array.array("h", open(pcm, "rb").read()[-24000 * 4:]); check(tones(x, 48000, 0)[1] == 0 and tones(x, 48000, 0)[0] > .999, "and the station plays on by itself"); station(206352, 0x1302, 48000, 4)
    say("stop"); time.sleep(.5); a = size(); time.sleep(1); check(a == size(), "stop"); check(D.poll() is None, "still running")
def hangs():   # the stick falls silent without being unplugged: it is started again by itself; or every 400th buffer (3 s) fails
    station(201072, 0x1201, 48000, 0)
    if part == "hang": check(bool(wait("source 0", 12)), "silent stick is noticed"); check(bool(wait("source 1", 8)), "and started again")
    else: check(not wait("source 0", 14), "single faults do not stop the stick")
    if part == "hang": check(bool(wait("sync 1", 8)), "in step again")
    station(201072, 0x1202, 48000, 1); a = size(); time.sleep(4); check(size() - a > 3 * 48000 * 4, "%.1f of 4 s of sound" % ((size() - a) / 192000.))
    check(D.poll() is None, "still running")
try: scan() if part == "scan" else plays() if part == "play" else hangs()
finally: A and A.kill(); D.kill(); os.path.exists(pcm) and os.remove(pcm)
print("FAILED" if bad else "ALL PASS"); sys.exit(bad > 0)
