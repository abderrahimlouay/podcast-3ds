"""Keeps the architecture true: a module may only include the modules listed here. See docs/ARCHITECTURE.md."""
import pathlib
import re
import sys

ALLOWED = {
    "model": set(),
    "parser": {"model"},
    "storage": {"model"},
    "net": {"model"},
    "app": {"model", "parser", "storage", "net", "picture"},
    "platform": {"model", "playback"},
    "page": set(),
    "picture": set(),
    "playback": {"model"},
    "ui": {"model", "page", "storage", "net", "app", "platform", "picture"},
    "main.c": {"app", "platform", "ui"},
}
CONSOLE_ONLY = {"ui", "platform", "main.c"}  # the only modules that may include <3ds.h>

root = pathlib.Path(__file__).resolve().parent.parent / "src"
wrong = []
for file in sorted(root.rglob("*.[ch]")):
    module = file.relative_to(root).parts[0]
    if module not in ALLOWED:
        wrong.append(f"{file.relative_to(root)}: module '{module}' is not in tests/check_layers.py")
        continue
    for number, line in enumerate(file.read_text().splitlines(), 1):
        if m := re.match(r'\s*#include\s+"([^"]+)"', line):
            target = (file.parent / m[1]).resolve()
            used = target.relative_to(root).parts[0] if target.is_relative_to(root) else m[1]
            if used != module and used not in ALLOWED[module]:
                wrong.append(f"{file.relative_to(root)}:{number}: {module} may not use {used}")
        elif re.match(r"\s*#include\s+<(3ds|citro)", line) and module not in CONSOLE_ONLY:
            wrong.append(f"{file.relative_to(root)}:{number}: {module} must also run on a PC")
print("\n".join(wrong) or "layers: ok")
sys.exit(bool(wrong))
