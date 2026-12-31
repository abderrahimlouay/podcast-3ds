#!/usr/bin/env python3
"""Makes romfs/fonts from the Noto and DejaVu fonts installed on this computer (needs fonttools)."""
import os, subprocess, sys
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
out = os.path.join(root, 'romfs/fonts')
os.makedirs(out, exist_ok=True)
noto = '/usr/share/fonts/truetype/noto/'

def subset(source, name, unicodes, *extra):
    listing = os.path.join(out, name + '.txt')
    with open(listing, 'w') as f:
        f.write('\n'.join('%04X' % c for c in sorted(unicodes)))
    subprocess.check_call([sys.executable, '-m', 'fontTools.subset', source, '--unicodes-file=' + listing,
        '--output-file=' + os.path.join(out, name), '--no-hinting', '--layout-features=*', '--name-IDs=0,1,2,13,14', *extra])
    os.remove(listing)

def coded(codec, first, last):
    found = set()
    for a in range(first, last + 1):
        for b in range(0x40, 0x100):
            try:
                text = bytes((a, b)).decode(codec)
            except UnicodeDecodeError:
                continue
            found.update(map(ord, text))
    return found

every = set(range(0x20, 0x30000))
latin = set(range(0x20, 0x590)) | set(range(0x1D00, 0x2C80)) | set(range(0xA640, 0xA800)) | set(range(0xFB00, 0xFB07)) | {0xFFFD}
subset(noto + 'NotoSans-Regular.ttf', 'latin.ttf', latin)
subset(noto + 'NotoSans-Bold.ttf', 'latin-bold.ttf', latin)
subset(noto + 'NotoNaskhArabic-Regular.ttf', 'arabic.ttf', every)
subset(noto + 'NotoSansHebrew-Regular.ttf', 'hebrew.ttf', every)
subset(noto + 'NotoSansThai-Regular.ttf', 'thai.ttf', every)
subset(noto + 'NotoSansDevanagari-Regular.ttf', 'devanagari.ttf', every)
subset('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf', 'symbols.ttf',
       set(range(0x2000, 0x2C00)) | set(range(0x1F600, 0x1F650)) | set(range(0x1D400, 0x1D800)))
cjk = coded('shift_jis', 0x81, 0xEF) | coded('gb2312', 0xA1, 0xF7) | coded('euc_kr', 0xA1, 0xFD) | coded('big5', 0xA1, 0xC6)
cjk |= set(range(0x3000, 0x3130)) | set(range(0x31F0, 0x3200)) | set(range(0xFF00, 0xFFF0))
cjk = {c for c in cjk if c >= 0x2E80}
subset('/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc', 'cjk.otf', cjk, '--font-number=0', '--desubroutinize')
