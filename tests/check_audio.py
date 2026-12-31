"""Makes audio files with ffmpeg and checks what src/playback reads from them. Usage: check_audio.py build-pc/audio_test"""
import json
import pathlib
import random
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

program = sys.argv[1]
work = pathlib.Path(tempfile.mkdtemp())
SECONDS = 150
# A tone that rises by 10 Hz every second. In every other stretch of 20 s there is noise too, so that a variable bit rate varies.
TONE = "0.5*sin(2*PI*(200*t+5*t*t))"
checks = wrong = 0

def check(ok, what):
    global checks, wrong
    checks += 1
    if not ok:
        wrong += 1
        print("check_audio:", what)

def make(name, rate, *options, channels=2):
    path = work / name
    expression = "|".join([TONE, f"{TONE}+0.2*(random(1)-0.5)*lt(mod(t,40),20)"][:channels])
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", f"aevalsrc='{expression}':s={rate}:d={SECONDS}", *options, "-y", path], check=True)
    return path

def read(path, *places):
    r = subprocess.run([program, path, *map(str, places)], capture_output=True, text=True, timeout=50)
    check(r.returncode == 0, f"{path.name}: {r.stderr[-1500:]}")
    return json.loads(r.stdout)

FILES = {
    "constant.mp3": (44100, 2, 0.1, "-b:a", "128k"),
    "bare.mp3": (44100, 2, 0.1, "-b:a", "128k", "-write_xing", "0", "-id3v2_version", "0"),
    "mono.mp3": (44100, 1, 0.1, "-b:a", "64k"),
    "low.mp3": (22050, 1, 0.1, "-b:a", "32k"),
    "wide.mp3": (48000, 2, 0.1, "-b:a", "320k"),
    "constant.m4a": (44100, 2, 0.1, "-c:a", "aac", "-b:a", "128k"),
    "front.m4a": (48000, 2, 0.1, "-c:a", "aac", "-b:a", "96k", "-movflags", "+faststart"),
    "mono.m4a": (22050, 1, 0.1, "-c:a", "aac", "-b:a", "48k"),
    "stereo.opus": (48000, 2, 0.1, "-c:a", "libopus", "-b:a", "64k"),
    "mono.opus": (48000, 2, 0.1, "-af", "pan=mono|c0=c0", "-c:a", "libopus", "-b:a", "32k"), # one channel is played as two
    "variable.mp3": (44100, 2, 5, "-q:a", "4"), # what the file says about its places is coarse
}
PLACES = [60, 90, 80, 110, 5, 0, 145, 33.3, 63.3]

def one(item):
    name, (rate, channels, _, *options) = item
    path = make(name, rate, *options, channels=channels)
    return name, read(path, *PLACES)

with ThreadPoolExecutor(4) as pool:
    for name, r in pool.map(one, FILES.items()):
        rate, channels, tolerance, *_ = FILES[name]
        check((r["result"], r["rate"], r["channels"]) == (0, rate, channels), f"{name}: {r}")
        check(abs(r["duration"] - SECONDS) < 0.2, f"{name}: duration {r['duration']}")
        check(abs(r["samples"] / rate - SECONDS) < 0.2 and abs(r["end"] - SECONDS) < 0.2, f"{name}: {r['samples']} samples, end {r['end']}")
        for place, claimed, heard in r["heard"]:
            check(abs(claimed - place) < 0.4, f"{name}: asked for {place}, says {claimed}")
            check(abs(heard - claimed) < tolerance, f"{name}: says {claimed}, is {heard}")

# In a file with a variable bit rate, places that were played are exact.
data = (work / "constant.mp3").read_bytes()
picture = b"ID3\x04\x00\x00" + bytes([0, 24, 0, 0]) + random.Random(1).randbytes(24 << 14)
(work / "picture.mp3").write_bytes(picture + data + b"TAG" + bytes(125))
r = read(work / "picture.mp3", 60)
check(r["result"] == 0 and abs(r["duration"] - SECONDS) < 0.2 and abs(r["heard"][0][2] - r["heard"][0][1]) < 0.1, f"a large picture first: {r}")
(work / "cut.mp3").write_bytes(data[:len(data) // 2])
r = read(work / "cut.mp3", 60, 140)
check(r["result"] == 0 and abs(r["end"] - SECONDS / 2) < 0.3, f"cut: {r}")
hurt = bytearray(data)
hurt[500000:520000] = bytes(20000)
(work / "hurt.mp3").write_bytes(hurt)
r = read(work / "hurt.mp3", 90)
check(r["result"] == 0 and SECONDS - 2 < r["samples"] / 44100 <= SECONDS + .2, f"damaged: {r}")
for name, content in {"empty.mp3": b"", "page.mp3": b"<html>" * 5000, "noise.mp3": random.Random(2).randbytes(3 << 20), "tag.mp3": picture[:900], "zero.mp3": bytes(2 << 20)}.items():
    (work / name).write_bytes(content)
    check(read(work / name)["result"] == 2, f"{name} is not audio")
check(read(work / "missing.mp3")["result"] == 1, "missing file")

# Speed: the pitch at each place must stay, and the waves must join without a click.
def fast(job):
    name, speed = job
    r = subprocess.run([program, work / name, "--speed", str(speed)], capture_output=True, text=True, timeout=50)
    return name, speed, json.loads(r.stdout) if r.returncode == 0 else r.stderr[-1500:]
quiet = work / "tone.mp3"
subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", f"aevalsrc='{TONE}':s=44100:d={SECONDS}", "-b:a", "128k", "-y", quiet], check=True)
JOBS = [("tone.mp3", s) for s in (0.5, 0.8, 1, 1.2, 1.5, 2, 3)] + [("constant.m4a", 1.5), ("stereo.opus", 1.5)]
with ThreadPoolExecutor(4) as pool:
    jumps = {}
    for name, speed, r in pool.map(fast, JOBS):
        if isinstance(r, str): check(False, f"{name} at {speed}: {r}"); continue
        rate = 48000 if name.endswith("opus") else 44100
        jumps[name, speed] = r["jump"]
        check(abs(r["samples"] / rate - SECONDS / speed) < 0.3, f"{name} at {speed}: {r['samples'] / rate} s")
        check(abs(r["end"] - SECONDS) < 0.3, f"{name} at {speed}: ends at {r['end']}")
        for at, heard in r["heard"]: check(abs(at - heard) < 1.0, f"{name} at {speed}: at {at} the pitch is that of {heard}")
    for (name, speed), jump in jumps.items():
        if name == "tone.mp3": check(jump < jumps[name, 1] * 1.15, f"a click at {speed}: {jump}, without speed {jumps[name, 1]}")

# Damaged MP4 files must not crash it; the memory checks watch.
data = (work / "front.m4a").read_bytes()
moov = data.index(b"moov")
chance = random.Random(3)
def broken(i):
    hurt = bytearray(data[:400000])
    for _ in range(chance.choice([1, 3, 20])): hurt[chance.randrange(moov, moov + 1500)] = chance.choice([0, 1, 127, 255, chance.randrange(256)])
    path = work / f"broken{i}.m4a"
    path.write_bytes(hurt)
    return path
with ThreadPoolExecutor(4) as pool:
    for r in pool.map(lambda path: read(path, 3), [broken(i) for i in range(60)]): check(r["result"] in (0, 2, 3), f"broken: {r}")
print(f"audio: {checks} checks, {wrong} wrong")
sys.exit(wrong > 0)
