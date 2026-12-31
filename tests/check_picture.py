"""Makes images of many kinds with ffmpeg and cjpeg, and checks the small ones. Usage: check_picture.py build-pc/picture_test"""
import json, pathlib, random, subprocess, sys, tempfile

program, work = sys.argv[1], pathlib.Path(tempfile.mkdtemp())
checks = wrong = 0
RED, GREEN, BLUE, YELLOW = (220, 30, 30), (30, 160, 40), (30, 40, 200), (230, 220, 40)

def check(ok, what):
    global checks, wrong
    checks += 1
    if not ok: wrong += 1; print("check_picture:", what)

def make(name, width, height, *options): # four coloured quarters, in the square in the middle
    side = min(width, height); half = side // 2; x, y = (width - side) // 2, (height - side) // 2
    boxes = [(RED, x, y), (GREEN, x + half, y), (BLUE, x, y + half), (YELLOW, x + half, y + half)]
    draw = ",".join(f"drawbox=x={a}:y={b}:w={side - half}:h={side - half}:color=0x{c[0]:02x}{c[1]:02x}{c[2]:02x}:t=fill" for c, a, b in boxes)
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", f"color=black:s={width}x{height}:r=1:d=1,format=rgb24,{draw}", *options, "-frames:v", "1", "-y", work / name], check=True)
    return work / name

def small(path):
    r = subprocess.run([program, path, work / "small"], capture_output=True, text=True, timeout=50)
    check(r.returncode == 0, f"{path.name}: {r.stderr[-1500:]}")
    return json.loads(r.stdout or "[]")

def right(path, colours=(RED, GREEN, BLUE, YELLOW)):
    got = small(path)
    check(len(got) == 8 and all(abs(a - b) < 26 for p, q in zip(got, list(colours) * 2) for a, b in zip(p, q)), f"{path.name}: {got}")

right(make("large.jpg", 3000, 3000))
right(make("wide.jpg", 1600, 900))
right(make("tall.png", 500, 1111))
right(make("same.png", 128, 128))
right(make("tiny.png", 40, 40))
right(make("tiny.jpg", 100, 77))
right(make("deep.png", 700, 700, "-pix_fmt", "rgb48be"))
right(make("palette.png", 600, 600, "-pix_fmt", "pal8"))
right(make("solid.png", 600, 600, "-pix_fmt", "rgba"))
right(make("clear.png", 300, 300, "-vf", "format=rgba,colorchannelmixer=aa=0"), [(255, 255, 255)] * 4)
grey = [(v, v, v) for v in (round(.299 * r + .587 * g + .114 * b) for r, g, b in (RED, GREEN, BLUE, YELLOW))]
right(make("grey.png", 600, 600, "-pix_fmt", "gray"), grey)
source = make("source.ppm", 1400, 1400)
for name, options in {"progressive.jpg": ["-progressive"], "full.jpg": ["-sample", "1x1"], "grey.jpg": ["-grayscale"]}.items():
    (work / name).write_bytes(subprocess.run(["cjpeg", "-quality", "85", *options, source], capture_output=True, check=True).stdout)
    right(work / name, grey if name == "grey.jpg" else (RED, GREEN, BLUE, YELLOW))

(work / "page.html").write_text("<html>not found</html>" * 50)
(work / "empty").write_bytes(b"")
check(small(work / "page.html") == [] and small(work / "empty") == [] and small(work / "missing") == [], "no picture")
chance = random.Random(4)
for name in ("wide.jpg", "progressive.jpg", "tall.png", "palette.png"): # damaged: any answer, no crash
    data = (work / name).read_bytes()
    for i in range(12):
        hurt = bytearray(data[:chance.randrange(20, len(data))] if i % 3 == 0 else data)
        for _ in range(i): hurt[chance.randrange(min(len(hurt), 600))] = chance.randrange(256)
        (work / "hurt").write_bytes(hurt)
        small(work / "hurt")
print(f"picture: {checks} checks, {wrong} wrong")
sys.exit(wrong > 0)
