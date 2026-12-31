"""Runs the PC program against a server that behaves well and badly: check_net.py PODCAST_PROGRAM"""
import gzip
import http.server
import json
import os
import pathlib
import random
import re
import ssl
import subprocess
import sys
import tempfile
import threading
import time

PROGRAM = os.path.abspath(sys.argv[1])
work = pathlib.Path(tempfile.mkdtemp(prefix="podcast-net-"))
checks = wrong = 0
requests = []           # (path, headers)
state = {"episodes": 2, "audio": random.Random(1).randbytes(3_000_000), "tag": '"v1"'}


def check(condition, what):
    global checks, wrong
    checks += 1
    if not condition:
        wrong += 1
        print("wrong:", what)


def feed(count, extra="", port=0):
    items = "".join(f"<item><title>Episode {i}</title><guid>g{i}</guid><pubDate>Wed, 0{i} Oct 2024 10:00:00 GMT</pubDate>"
                    f"<enclosure url='http://127.0.0.1:{port}/audio{'' if i == 1 else i}' type='audio/mpeg'/></item>" for i in range(1, count + 1))
    return f"<rss><channel><title>Test</title>{extra}{items}</channel></rss>".encode()


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *_):
        pass

    def answer(self, status, body=b"", length=None, **headers):
        self.send_response(status)
        for name, value in headers.items():
            self.send_header(name.replace("_", "-"), value)
        self.send_header("Content-Length", str(len(body) if length is None else length))
        self.end_headers()
        self.wfile.write(body)
        if length is not None:  # cut
            self.wfile.flush()
            self.connection.close()
            self.close_connection = True

    def do_GET(self):
        try:
            self.serve()
        except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
            self.close_connection = True

    def serve(self):
        requests.append((self.path, dict(self.headers)))
        port = self.server.server_address[1]
        path, asked = self.path.replace("?2", ""), self.headers
        audio, tag = state["audio"], state["tag"]
        if path == "/feed":
            tag = f'"{state["episodes"]}"'
            if asked.get("If-None-Match") == tag:
                return self.answer(304, ETag=tag)
            return self.answer(200, feed(state["episodes"], port=port), ETag=tag)
        if path == "/with-chapters":
            return self.answer(200, f"<rss><channel><title>C</title><item><title>In a file</title><guid>1</guid><enclosure url='http://127.0.0.1:{port}/audio' type='audio/mpeg'/>"
                               f"<podcast:chapters url='http://127.0.0.1:{port}/chapters.json'/></item>"
                               f"<item><title>In the notes</title><guid>2</guid><description>&lt;p&gt;0:00 Hello&lt;br&gt;1:10 Q &amp;amp; A&lt;/p&gt;&lt;p&gt;5:00 End&lt;/p&gt;</description><enclosure url='http://127.0.0.1:{port}/audio?2' type='audio/mpeg'/></item>"
                               "</channel></rss>".encode())
        if path == "/chapters.json":
            return self.answer(200, b'{"chapters":[{"startTime":0,"title":"First"},{"startTime":61.2,"title":"Second"}]}')
        if path.startswith("/search"):
            return self.answer(200, json.dumps({"resultCount": 3, "results": [{"collectionName": "بودكاست", "artistName": "A", "feedUrl": "https://x.org/1", "artworkUrl100": "https://x.org/1.jpg", "trackCount": 7, "genres": ["B", "C"]},
                                                                              {"collectionName": "No feed"}, {"collectionName": "Two", "feedUrl": "https://x.org/2"}]}).encode())
        if path == "/gzip":
            return self.answer(200, gzip.compress(feed(2, port=port)), Content_Encoding="gzip")
        if path in ("/good", "/new-home", "/new-home-2"):
            return self.answer(200, feed(1, port=port))
        if path == "/moved":
            return self.answer(301, Location="/new-home")
        if path == "/elsewhere":
            return self.answer(302, Location="/good")
        if path == "/mixed":
            return self.answer(301, Location="/elsewhere")
        if path in ("/says-moved", "/says-dead"):
            to = "new-home-2" if path == "/says-moved" else "nothing"
            return self.answer(200, feed(1, f"<itunes:new-feed-url>http://127.0.0.1:{port}/{to}</itunes:new-feed-url>", port))
        if path == "/web":
            return self.answer(200, b"<!DOCTYPE html><html><body>Sign in</body></html>", Content_Type="text/html")
        if path == "/cut":
            body = feed(5, port=port)
            return self.answer(200, body[:len(body) // 2], length=len(body))
        if path == "/file":
            return self.answer(302, Location="file:///etc/passwd")
        if path == "/loop":
            return self.answer(302, Location="/loop")
        if path == "/silent":
            self.send_response(200)
            self.send_header("Content-Length", "1000")
            self.end_headers()
            self.wfile.write(b"<rss>")
            self.wfile.flush()
            time.sleep(45)
            self.close_connection = True
            return None
        if path == "/audio2":
            return self.answer(200, b"<html>Sign in</html>", Content_Type="text/html; charset=utf-8")
        if path == "/audio":
            mode = state.get("mode", "good")
            headers = {} if mode == "no tag" else {"ETag": tag}
            asked_range = re.match(r"bytes=(\d+)-", asked.get("Range", ""))
            if asked_range and mode != "no ranges" and (asked.get("If-Range") == tag or mode == "careless"):
                start = int(asked_range[1])
                if start >= len(audio):
                    return self.answer(416, Content_Range=f"bytes */{len(audio)}")
                return self.answer(206, audio[start:], Content_Range=f"bytes {start}-{len(audio) - 1}/{len(audio)}", **headers)
            if mode == "cut":
                state["mode"] = "good"
                return self.answer(200, audio[:1_000_000], length=len(audio), **headers)
            return self.answer(200, audio, Content_Type="audio/mpeg", **headers)
        return self.answer(404, b"no")


class Server(http.server.ThreadingHTTPServer):
    def handle_error(self, *_):  # connections cut on purpose
        pass


def serve(certificate=None):
    server = Server(("127.0.0.1", 0), Handler)
    server.daemon_threads = True
    if certificate:
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(certificate)
        server.socket = context.wrap_socket(server.socket, server_side=True)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server.server_address[1]


def run(folder, *arguments, **environment):
    result = subprocess.run([PROGRAM, str(work / folder), *map(str, arguments)], capture_output=True, text=True,
                            env={**os.environ, "no_proxy": "*", **environment}, timeout=90)
    if "Sanitizer" in result.stderr or "runtime error" in result.stderr:
        check(False, result.stderr[-1500:])
    return result.returncode, result.stdout


port = serve()
site = f"http://127.0.0.1:{port}"
silent = {}
waiting = threading.Thread(target=lambda: silent.update(start=time.time(), out=run("silent", "add", site + "/silent"), end=time.time()))
waiting.start()

# Subscribe and refresh
code, out = run("a", "add", f"  feed://127.0.0.1:{port}/feed\n")
check(code == 0 and "2 added" in out, f"subscribe: {out}")
check("\tN" not in run("a", "episodes")[1], "episodes of a new subscription are not marked new")
code, out = run("a", "refresh")
check("nothing new" in out and requests[-1][1].get("If-None-Match") == '"2"', f"not modified: {out}")
state["episodes"] = 3
code, out = run("a", "refresh")
check("1 new" in out and run("a", "episodes")[1].count("\tN") == 1, f"one new episode: {out}")
check(run("a", "add", site + "/gzip")[1].count("2 added") == 1, "gzip")

# Not feeds, not reachable
for path, expected in {"/web": "not a feed", "/nothing": "refused", "/cut": "no connection", "/file": "refused", "/loop": "refused"}.items():
    code, out = run("b", "add", site + path)
    check(code and expected in out, f"{path}: {out}")
code, out = run("b", "add", "http://127.0.0.1:1/feed")
check(code and "no connection" in out, f"nobody there: {out}")
for text in ("", "hello", "https://", "exa mple.org/feed", "ftp://example.org"):
    check(run("b", "add", text)[0], f"not an address: {text!r}")
check(run("b", "feeds")[1] == "", "what failed is not kept")

# Moving
for path, address in {"/moved": "/new-home", "/elsewhere": "/elsewhere", "/mixed": "/mixed", "/says-moved": "/new-home-2", "/says-dead": "/says-dead"}.items():
    folder = "move" + path[1:]
    run(folder, "add", site + path)
    check(run(folder, "feeds")[1].strip().endswith(site + address), f"{path}: {run(folder, 'feeds')[1]}")

# Downloads
episode = next(line.split("\t")[0] for line in run("a", "episodes")[1].splitlines() if line.endswith("Episode 1"))
target = work / "a/episodes" / f"{episode}.mp3"


def download(what, resumed, **environment):
    requests.clear()
    code, out = run("a", "download", episode, **environment)
    check(code == 0 and target.exists() and target.read_bytes() == state["audio"], f"{what}: {out}")
    ranges = [r[1].get("Range") for r in requests if r[0] == "/audio"]
    check(resumed == (ranges[-1] is not None), f"{what}: ranges {ranges}")
    check([f.name for f in target.parent.iterdir()] == [target.name], f"{what}: leftovers")
    check("D" in next(l for l in run("a", "episodes")[1].splitlines() if l.startswith(episode + "\t")).split("\t")[3], f"{what}: marked")
    run("a", "delete", episode)
    check(not target.exists(), f"{what}: deleted")


def interrupted(mode="good"):
    state["mode"] = mode
    code, out = run("a", "download", episode, STOP_AFTER="1000000")
    check(code and "cancelled" in out and not target.exists(), f"interrupted: {out}")
    size = (target.parent / (target.name + ".part")).stat().st_size
    check(1_000_000 <= size < 3_000_000, f"part of {size}")


state["mode"] = "good"
download("whole", False)
interrupted(); download("goes on", True)
interrupted(); state.update(audio=random.Random(2).randbytes(2_500_000), tag='"v2"'); download("changed meanwhile", True)
interrupted(); state.update(audio=random.Random(3).randbytes(2_600_000), tag='"v3"', mode="careless"); download("changed, careless server", False)
interrupted("no tag"); download("no way to compare", False)
interrupted(); state["mode"] = "no ranges"; download("server without ranges", True)
state["mode"] = "cut"
code, out = run("a", "download", episode)
check(code and "no connection" in out, f"connection cut: {out}")
download("after the cut", True)
interrupted()
(target.parent / (target.name + ".part")).write_bytes(state["audio"])
download("was complete already", True)
page = next(line.split("\t")[0] for line in run("a", "episodes")[1].splitlines() if line.endswith("Episode 2"))
check(run("a", "download", page)[0] and not list(target.parent.iterdir()), "a web page is not an episode")

# Leaving, and OPML
# How far they listened
def mark(): return next(l.split("\t")[3] for l in run("a", "episodes")[1].splitlines() if l.startswith(f"{episode}\t"))
run("a", "listened", episode, 600, 3600)
check(mark().endswith("S"), "started")
run("a", "listened", episode, 3569, 3600)
check(mark().endswith("S"), "31 seconds before the end is not the end")
run("a", "listened", episode, 3571, 3600)
check(mark().endswith("P"), "the last half minute is the end")
run("a", "listened", episode, 20, 40)
check(mark().endswith("P"), "played stays played")

# How long, chapters, searching
run("a", "listened", episode, 30, 3600, 25)
run("a", "listened", episode, 60, 3600, 30)
code, out = run("a", "heard")
check(out.startswith("55 today\n55\t"), f"time heard: {out}")
run("ch", "add", f"{site}/with-chapters")
notes, in_file = (next(l.split("\t")[0] for l in run("ch", "episodes")[1].splitlines() if l.endswith(e)) for e in ("In the notes", "In a file"))
check(run("ch", "chapters", notes)[1] == "0\tHello\n70\tQ & A\n300\tEnd\n", f"chapters in the notes: {run('ch', 'chapters', notes)}")
before = state.get("mode"); state["mode"] = ""
check(run("ch", "chapters", in_file)[1] == "" and run("ch", "download", in_file)[0] == 0 and run("ch", "chapters", in_file)[1] == "0\tFirst\n61\tSecond\n", "chapters in a file")
check(run("ch", "delete", in_file)[0] == 0 and not list((work / "ch" / "episodes").iterdir()), "they go with the audio")
sound = state["audio"]
(work / "chapters.txt").write_text(";FFMETADATA1\n" + "".join(f"[CHAPTER]\nTIMEBASE=1/1000\nSTART={a}\nEND={b}\ntitle={n}\n" for a, b, n in ((0, 2500, "Une é"), (2500, 9000, "اثنان"))))
for name, *options in (("c.mp3", "-id3v2_version", "3"), ("c4.mp3", "-id3v2_version", "4"), ("c.m4a", "-c:a", "aac"), ("c.opus", "-c:a", "libopus")):
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "anoisesrc=d=9:r=48000", "-i", work / "chapters.txt", "-map", "0", "-map_chapters", "1", *options, "-y", work / name], check=True)
    state["audio"] = (work / name).read_bytes()
    probe = subprocess.run(["ffprobe", "-v", "error", "-show_chapters", "-of", "json", work / name], capture_output=True, check=True)
    second = int(float(json.loads(probe.stdout)["chapters"][1]["start_time"]))  # ffmpeg moves it in Opus files
    code, out = run("ch", "download", notes)
    check(code == 0 and run("ch", "chapters", notes)[1] == f"0\tUne é\n{second}\tاثنان\n", f"chapters in {name}: {out} {run('ch', 'chapters', notes)}")
    run("ch", "delete", notes)
state["mode"], state["audio"] = before, sound
code, out = run("a", "search", "علم & فن", DIRECTORY=f"{site}/search?term=")
check(code == 0 and out.splitlines()[1:] == ["بودكاست\tA\t7\thttps://x.org/1\thttps://x.org/1.jpg", "Two\t\t0\thttps://x.org/2\t"], f"search: {out}")
check(requests[-1][0] == "/search?term=%D8%B9%D9%84%D9%85%20%26%20%D9%81%D9%86", f"asked: {requests[-1][0]}")
check(run("a", "search", "x", DIRECTORY=f"{site}/good?")[0] and not (work / "a" / "search.tmp").exists(), "not a directory")

# Covers
picture = work / "cover.png"
subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "color=red:s=300x300", "-frames:v", "1", "-y", picture], check=True)
sound, state["audio"] = state["audio"], picture.read_bytes()
code, out = run("a", "picture", f"{site}/audio")
check(code == 0 and pathlib.Path(out.strip()).stat().st_size == 4 + 2 * (64 * 64 + 240 * 240), f"a cover: {out}")
state["audio"] = sound
check(run("a", "picture", f"{site}/audio")[0] and not list((work / "a" / "covers").glob("*.tmp")), "sound is not a cover")

# The queue: what plays after an episode
run("a", "download", episode)
others = [l.split("\t")[0] for l in run("a", "episodes")[1].splitlines() if l.split("\t")[0] not in (episode, page)]
def queue(): return [l.split("\t")[0] for l in run("a", "queue")[1].splitlines()]
def after(name, *more): return run("a", "finished", name, *more)[1].strip()
first = others[0]
for name in (first, page, episode): run("a", "enqueue", name)
check(queue() == [first, page, episode], "the queue keeps its order")
check(after(first) == episode and queue() == [page, episode], "what is not downloaded is passed over")
run("a", "enqueue", first)
check(after(first) == episode, "the last one is over: from the beginning")
check(after(first) == episode, "one outside the queue is over: the first of the queue")
check(after(episode, "delete") == "0" and queue() == [page] and not list(target.parent.iterdir()), "the end of the queue, file gone")
check(mark() == "--P", "it is played")

run("a", "download", episode)
run("a", "export", work / "all.opml")
check("2 imported" in run("c", "import", work / "all.opml")[1] and "0 imported" in run("c", "import", work / "all.opml")[1], "opml")
(work / "page.html").write_text("<html><body><p>A web page</p></body></html>")
check(run("c", "import", work / "page.html")[0], "not opml")
check("4 new" not in run("c", "refresh")[1] and run("c", "episodes")[1].count("Episode") == 5, "refresh after import")
for line in run("a", "feeds")[1].splitlines():
    run("a", "remove", line.split("\t")[0])
check(run("a", "feeds")[1] == "" and not list(target.parent.iterdir()), "unsubscribed, files gone")

# HTTPS
pem = work / "server.pem"
subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2", "-subj", "/CN=127.0.0.1", "-addext",
                "subjectAltName=IP:127.0.0.1", "-keyout", work / "key.pem", "-out", work / "cert.pem"], check=True, capture_output=True)
pem.write_bytes((work / "key.pem").read_bytes() + (work / "cert.pem").read_bytes())
secure = f"https://127.0.0.1:{serve(pem)}/good"
code, out = run("d", "add", secure)
check(code and "not secure" in out and not run("d", "feeds")[1], f"unknown certificate: {out}")
code, out = run("d", "add", secure, CERTIFICATES=str(work / "cert.pem"))
check(code == 0 and "1 added" in out, f"known certificate: {out}")

waiting.join()
check("no connection" in silent["out"][1] and 25 < silent["end"] - silent["start"] < 44, f"silent server: {silent}")
print(f"net: {checks} checks, {wrong} wrong")
if not wrong:
    subprocess.run(["find", work, "-delete"])
sys.exit(bool(wrong))
