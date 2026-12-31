"""Plays files while they arrive. Usage: check_stream.py build-pc/stream_test"""
import concurrent.futures, json, pathlib, subprocess, sys, tempfile

program, work = sys.argv[1], pathlib.Path(tempfile.mkdtemp())
checks = wrong = 0

def check(ok, what):
    global checks, wrong
    checks += 1
    if not ok: wrong += 1; print("check_stream:", what)

def make(name, *options):
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "anoisesrc=d=60:c=pink:r=44100:seed=5", *options, "-y", work / name], check=True)

make("constant.mp3", "-b:a", "128k")
make("variable.mp3", "-q:a", "4")
make("plain.mp3", "-b:a", "64k", "-ac", "1", "-write_xing", "0", "-write_id3v1", "1", "-metadata", "title=x")
make("front.m4a", "-c:a", "aac", "-b:a", "96k", "-movflags", "+faststart")
make("back.m4a", "-c:a", "aac", "-b:a", "96k")
make("one.opus", "-c:a", "libopus", "-b:a", "64k")
picture = b"ID3\x04\x00\x00" + bytes([0, 12, 0, 0]) + b"\xff\xfb" * (196608 // 2) # a large cover before the sound
(work / "picture.mp3").write_bytes(picture + (work / "constant.mp3").read_bytes())

def play(name, kbps, way=""):
    r = subprocess.run([program, work / name, work / f"{name}-{kbps}-{way}.out", str(kbps), way], capture_output=True, text=True, timeout=50)
    try: return name, way, json.loads(r.stdout.splitlines()[-1]), r
    except (ValueError, IndexError): return name, way, {}, r

jobs = [(n, 400, w) for n in ("constant.mp3", "variable.mp3", "front.m4a") for w in ("", "cut", "restart")]
jobs += [("plain.mp3", 200, ""), ("picture.mp3", 400, ""), ("back.m4a", 400, ""), ("one.opus", 400, "")]
with concurrent.futures.ThreadPoolExecutor(5) as pool:
    for name, way, got, r in pool.map(lambda j: play(*j), jobs):
        what = f"{name} {way}: {r.stdout[-300:]}{r.stderr[-1500:]}"
        check(r.returncode == 0 and got.get("result") == 0 and got.get("same"), what)
        check(got.get("wrong") == 0 and got.get("samples", 0) > 59 * 44100, "the same sound: " + what)
        late = name in ("back.m4a", "one.opus") # their tables are at the end
        check(got.get("opened", -1) == 100 if late else 0 <= got.get("opened", -1) < 60, "begins early: " + what)
        if not late: check(got.get("waits", 0) > 0, "it had to wait: " + what)
print(f"stream: {checks} checks, {wrong} wrong")
sys.exit(wrong > 0)
