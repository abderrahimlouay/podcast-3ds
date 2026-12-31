#!/usr/bin/env python3
"""Draws the icons and discs of the interface: romfs/icons.bin (one byte of coverage per pixel) and src/ui/icons.h. Needs Pillow."""
import math, os
from PIL import Image, ImageDraw
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
WIDTH, HEIGHT, FINE = 256, 128, 8  # the console wants powers of two; drawn 8 times larger, then made small
sheet, x0, y0, row, entries = Image.new('L', (WIDTH, HEIGHT)), 0, 0, 0, []

def add(name, size, draw):
    global x0, y0, row
    large = Image.new('L', (size * FINE, size * FINE))
    draw(ImageDraw.Draw(large), size * FINE / 24)  # every icon is drawn on 24 x 24
    if x0 + size + 1 > WIDTH: x0, y0, row = 0, y0 + row + 1, 0
    assert y0 + size <= HEIGHT, name
    sheet.paste(large.resize((size, size), Image.BOX), (x0, y0))
    entries.append((name, x0, y0, size))
    x0 += size + 1; row = max(row, size)

def lines(*paths, width=2.2):
    def draw(d, s):
        for path in paths:
            d.line([(x * s, y * s) for x, y in path], fill=255, width=round(width * s), joint='curve')
            for x, y in (path[0], path[-1]):
                r = width / 2
                d.ellipse([(x - r) * s, (y - r) * s, (x + r) * s, (y + r) * s], fill=255)
    return draw

def shape(*points): return lambda d, s: d.polygon([(x * s, y * s) for x, y in points], fill=255)
def both(*draws): return lambda d, s: [draw(d, s) for draw in draws]
def arc(cx, cy, r, a, b): return [(cx + r * math.cos(math.radians(t)), cy + r * math.sin(math.radians(t))) for t in range(a, b + 1, 6)]
def disc(d, s): d.ellipse([0, 0, 24 * s - 1, 24 * s - 1], fill=255)
def bars(d, s):
    d.rectangle([6 * s, 4 * s, 10.5 * s, 20 * s], fill=255)
    d.rectangle([13.5 * s, 4 * s, 18 * s, 20 * s], fill=255)

star = [(12 + (9.5 if i % 2 == 0 else 4.2) * math.sin(math.pi * i / 5), 12.6 - (9.5 if i % 2 == 0 else 4.2) * math.cos(math.pi * i / 5)) for i in range(10)]
play = shape((7, 4), (20, 12), (7, 20))
add('DISC_80', 80, disc)
add('DISC_28', 28, disc)
add('DISC_24', 24, disc)
add('PLAY_38', 38, play)
add('PAUSE_38', 38, bars)
add('PLAY_24', 24, play)
add('PLAY_14', 14, play)
add('PAUSE_16', 16, bars)
add('PLAY_16', 16, play)
add('PODCASTS', 20, both(lines([(12, 6), (12, 11)], width=6.4), lines(arc(12, 11, 7, 0, 180), [(12, 18), (12, 21)])))
add('QUEUE', 20, both(lines([(4, 6), (20, 6)], [(4, 12), (14, 12)], [(4, 18), (14, 18)]), shape((17, 11.5), (23, 15.5), (17, 19.5))))
add('DOWNLOAD', 20, lines([(12, 4), (12, 15)], [(7, 11), (12, 16), (17, 11)], [(5, 20.5), (19, 20.5)]))
add('MORE', 20, lines([(4, 7), (20, 7)], [(4, 12), (20, 12)], [(4, 17), (20, 17)]))
add('PLUS', 22, lines([(12, 5), (12, 19)], [(5, 12), (19, 12)]))
add('BACK', 22, lines([(15, 5), (8, 12), (15, 19)]))
add('CHECK', 20, lines([(5, 12.5), (10, 17.5), (19, 7)]))
add('STAR', 20, lines(star + star[:2], width=1.9))
add('STAR_FULL', 20, shape(*star))
add('DELETE', 20, lines([(4, 7), (20, 7)], [(9, 7), (9, 4), (15, 4), (15, 7)], [(6, 7), (7, 20), (17, 20), (18, 7)], width=2))

with open(os.path.join(root, 'romfs/icons.bin'), 'wb') as f: f.write(sheet.tobytes())
with open(os.path.join(root, 'src/ui/icons.h'), 'w') as f:
    f.write('// Made by tools/icons.py: where each icon is in romfs/icons.bin.\n#pragma once\n')
    f.write(f'enum {{ ICONS_W = {WIDTH}, ICONS_H = {HEIGHT} }};\n')
    f.write('typedef enum { ' + ', '.join('ICON_' + e[0] for e in entries) + ', ICONS } Icon;\n')
    f.write('#define ICON_PLACES { ' + ', '.join('{ %d, %d, %d }' % e[1:] for e in entries) + ' } // x, y, size\n')
print(y0 + row, "of", HEIGHT, "rows used")
