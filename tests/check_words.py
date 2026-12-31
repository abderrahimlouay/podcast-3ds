"""Every text of the interface is translated, and fits the way it is used."""
import pathlib, re, sys
ui = pathlib.Path(__file__).resolve().parent.parent / "src/ui"
LITERAL = r'"((?:[^"\\]|\\.)*)"'
wrong, used, known = [], set(), {}
table = (ui / "words.c").read_text()
for m in re.finditer(r"\{\s*" + LITERAL + r",\s*\{\s*" + LITERAL + r",\s*" + LITERAL + r"\s*\}\s*\}", table):
    if m[1] in known: wrong.append(f"twice: {m[1]}")
    known[m[1]] = m.groups()[1:]
    for other in m.groups()[1:]:
        if re.findall(r"%[\d.]*[a-z%]", m[1]) != re.findall(r"%[\d.]*[a-z%]", other): wrong.append(f"other values than in English: {other}")
        if not other: wrong.append(f"empty: {m[1]}")
    if not re.search("[\u0600-\u06ff]", m[3]): wrong.append(f"not Arabic: {m[3]}")
# Texts that stay as they are: names, addresses, what the log says.
PLAIN = re.compile(r"romfs:|sdmc:|https?:|\.(h|c|opml|xml|com|txt)$|^www|^podcasts|^/|English|Fran|^Podcast 3DS$|^%[^a-zA-Z]*l?l?[ds]")
for file in sorted(ui.glob("*.c")):
    if file.name in ("words.c", "text.c"): continue
    for number, line in enumerate(file.read_text().splitlines(), 1):
        code = re.sub(r"//(?![^\"]*\"[^\"]*$).*", "", line)
        if "#include" in code: continue
        for m in re.finditer(r"\bW\(", code):
            depth, end, quoted = 1, m.end(), False
            while depth and end < len(code):
                if code[end] == '"' and code[end - 1] != "\\": quoted = not quoted
                if not quoted: depth += (code[end] == "(") - (code[end] == ")")
                end += 1
            for text in re.findall(LITERAL, code[m.end():end]):
                used.add(text)
                if text not in known: wrong.append(f"{file.name}:{number}: not translated: {text}")
        if re.search(r"platform_doing|health\(|setting\(|fprintf|fopen|KEYS\[|\{\"", code) or file.name in ("keyboard.c", "icons.c"): 
            if file.name != "feeds_page.c": continue
        rest = re.sub(r'\bW\((?:[^()"]|"(?:[^"\\]|\\.)*"|\([^()]*\))*\)', "", code)
        rest = re.sub(r"(storage_set_setting|platform_doing|storage_setting)\([^;]*;", "", rest)
        for text in re.findall(LITERAL, rest):
            if re.search(r"[A-Za-z]{2}", re.sub(r"%[\d.]*l*[a-z]|\\x..|\\n", "", text)) and not PLAIN.search(text) and text not in ("rss", "closed", "open") and text not in "Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec": wrong.append(f"{file.name}:{number}: without W: {text}")
MONTHS = "Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec".split()
used |= {"Today", "Last 7 days", "In all", *MONTHS}  # translated where they are drawn
wrong += [f"never used: {k}" for k in known if k not in used]
print("\n".join(wrong) or f"words: {len(known)} texts, 0 wrong")
sys.exit(bool(wrong))
