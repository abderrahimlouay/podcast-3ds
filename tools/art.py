#!/usr/bin/env python3
"""Draws the icon and the HOME menu banner, and with an address the QR code of the website. Needs Pillow, and qrcode for the last one."""
import math, os, sys
from PIL import Image, ImageDraw, ImageFont
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
S, RED, FONT = 8, '#C8202E', '/usr/share/fonts/truetype/noto/NotoSans-%s.ttf'

def microphone(d, x, y, s, white='#FFFFFF', pale='#F3B9BE'):  # in a square of side s
    def at(a, b): return (x + a * s, y + b * s)
    d.rounded_rectangle((*at(.36, .08), *at(.64, .56)), .14 * s, fill=white)
    w = int(.07 * s)
    d.arc((*at(.24, .2), *at(.76, .7)), 0, 180, fill=white, width=w)
    d.line([at(.5, .68), at(.5, .86)], fill=white, width=w)
    d.rounded_rectangle((*at(.32, .83), *at(.68, .9)), .035 * s, fill=white)
    for r in (.4, .52):  # the sound
        box = (*at(.5 - r, .34 - r), *at(.5 + r, .34 + r))
        d.arc(box, -28, 28, fill=pale, width=int(.055 * s))
        d.arc(box, 152, 208, fill=pale, width=int(.055 * s))

def icon(size, corner=0):
    im = Image.new('RGBA', (size * S, size * S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((0, 0, size * S - 1, size * S - 1), corner * S, fill=RED)
    microphone(d, .1 * size * S, .1 * size * S, .8 * size * S)
    return im.resize((size, size), Image.LANCZOS)

icon(48).convert('RGB').save(f'{root}/assets/icon.png')
icon(192, 40).save(f'{root}/docs/img/icon.png')
b = Image.new('RGBA', (256 * S, 128 * S), (0, 0, 0, 0))
d = ImageDraw.Draw(b)
d.rounded_rectangle((4 * S, 20 * S, 252 * S, 108 * S), 14 * S, fill=RED)
microphone(d, 14 * S, 27 * S, 74 * S)
d.text((98 * S, 30 * S), 'Podcast', font=ImageFont.truetype(FONT % 'Bold', 35 * S), fill='white')
d.text((99 * S, 74 * S), 'on your 3DS', font=ImageFont.truetype(FONT % 'Regular', 17 * S), fill='#FBE3E5')
b.resize((256, 128), Image.LANCZOS).save(f'{root}/assets/banner.png')
if len(sys.argv) > 1:
    import qrcode
    code = qrcode.QRCode(border=3, box_size=6)
    code.add_data(sys.argv[1])
    code.make(fit=True)
    code.make_image().save(f'{root}/docs/img/install-qr.png')
