"""Compares the parser with Python's XML reader on real feeds: check_feeds.py FEED_DUMP FILE..."""
import subprocess
import sys
import xml.etree.ElementTree as ET
from datetime import timezone
from email.utils import parsedate_to_datetime

ITUNES = "{http://www.itunes.com/dtds/podcast-1.0.dtd}"
CONTENT = "{http://purl.org/rss/1.0/modules/content/}encoded"


def fields(line):
    result = {}
    for part in line.split("\t")[1:]:
        name, _, value = part.partition("=")
        result[name] = value.replace("\\\\", "\0").replace("\\n", "\n").replace("\\t", "\t").replace("\0", "\\")
    return result


def text(node, name):
    return ((node.findtext(name) or "").strip(" \t\r\n\v\f")) if node is not None else ""


def moment(date):
    parsed = parsedate_to_datetime(date)
    return int((parsed if parsed.tzinfo else parsed.replace(tzinfo=timezone.utc)).timestamp())  # Python gives no zone for "-0000"


wrong = total = 0
for name in sys.argv[2:]:
    out = subprocess.run([sys.argv[1], name], capture_output=True).stdout.decode("utf-8").rstrip("\n").split("\n")
    mine = [fields(line) for line in out if line.startswith("E\t")]
    feed = fields(next(line for line in out if line.startswith("F\t")))
    try:
        channel = ET.parse(name).getroot().find("channel")
    except ET.ParseError as error:
        print(f"{name}: Python cannot read it ({error}); ours gives {len(mine)} episodes")
        continue
    theirs = []
    for item in channel.findall("item"):
        audio = next((e for e in item.findall("enclosure") if (e.get("type") or "").startswith("audio/")), None)
        if audio is not None:
            theirs.append((item, audio))
    problems = []
    if feed["title"] != text(channel, "title"):
        problems.append(("feed title", feed["title"], text(channel, "title")))
    if len(mine) != len(theirs):
        problems.append(("count", len(mine), len(theirs)))
    for m, (item, audio) in zip(mine, theirs):
        date = text(item, "pubDate")
        expected = {
            "title": text(item, ITUNES + "title") or text(item, "title"),
            "audio": audio.get("url"),
            "guid": text(item, "guid") or audio.get("url"),
            "published": str(moment(date)) if date else "0",
            "notes": max((text(item, "description"), text(item, CONTENT)), key=lambda t: len(t.encode())) or text(item, ITUNES + "summary"),
        }
        problems += [(key, m[key][:90], value[:90]) for key, value in expected.items() if m[key] != value]
    total += len(mine)
    wrong += len(problems)
    print(f"{name}: {len(mine)} episodes, {len(problems)} differ, whole={feed['whole']}, {sum(m['duration'] == '0' for m in mine)} without duration")
    for problem in problems[:4]:
        print("   ", *problem, sep=" | ")
print(f"feeds: {total} episodes, {wrong} wrong")
sys.exit(bool(wrong))
