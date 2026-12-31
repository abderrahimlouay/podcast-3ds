#!/usr/bin/env python3
"""Loads a 3dsx the way Luma3DS does and reports relocations it would refuse.

check3dsx.py FILE.3dsx
"""
import struct
import sys

data = open(sys.argv[1], 'rb').read()
magic, header, rel_header, _, _, code, rodata, rwdata, bss = struct.unpack_from('<4sHHIIIIII', data)
sizes = [(n + 4095) & ~4095 for n in (code, rodata, rwdata)]
tables = rel_header // 4
counts = [struct.unpack_from('<%dI' % tables, data, header + i * rel_header) for i in range(3)]
at = header + 3 * rel_header
total = sum(sizes)
memory = bytearray(total)
starts = [0, sizes[0], sizes[0] + sizes[1]]
for start, length in zip(starts, (code, rodata, rwdata - bss)):
    memory[start:start + length] = data[at:at + length]
    at += length
bad = 0
for segment in range(3):
    for kind in range(tables):
        pos = starts[segment]
        for _ in range(counts[segment][kind]):
            skip, patch = struct.unpack_from('<HH', data, at)
            at += 4
            pos += skip * 4
            for _ in range(patch):
                value = struct.unpack_from('<I', memory, pos)[0]
                if value >> 28 > (0 if kind == 0 else 1) or value & 0xFFFFFFF > total:
                    print('refused: %s at %08x, value %08x' % (('absolute', 'relative')[kind], 0x100000 + pos, value))
                    bad += 1
                pos += 4
if at != len(data) and struct.unpack_from('<I', data, 4)[0] & 0xFFFF == 32:
    print('size mismatch')
sys.exit(bad > 0)
