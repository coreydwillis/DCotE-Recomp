#!/usr/bin/env python3
# Makes notice_font.h: the letters of the multiplayer line on Linux (d3d9_draw.h, notice_draw), from DejaVu Sans Bold.
#   python3 linux/notice_font.py /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf > linux/notice_font.h
# Needs Pillow. Letters 32 to 126 and 160 to 255, 26 pixels, 4 bits of coverage per pixel.
import sys
from PIL import Image, ImageDraw, ImageFont
SIZE = 26
font = ImageFont.truetype(sys.argv[1], SIZE)
asc, desc = font.getmetrics()
codes = list(range(32, 127)) + list(range(160, 256))
glyphs, data = [], bytearray()
for c in codes:
    ch = chr(c)
    adv = round(font.getlength(ch))
    box = font.getbbox(ch)            # from the top of the line (ascent)
    w, h = max(0, box[2] - box[0]), max(0, box[3] - box[1])
    nib = []
    if w and h:
        img = Image.new('L', (w, h), 0)
        ImageDraw.Draw(img).text((-box[0], -box[1]), ch, font=font, fill=255)
        nib = [(v * 15 + 127) // 255 for v in img.tobytes()]
    if len(nib) % 2: nib.append(0)
    glyphs.append((c, adv, box[0], box[1], w, h, len(data)))
    for i in range(0, len(nib), 2): data.append(nib[i] << 4 | nib[i + 1])
out = sys.stdout
out.write('// Made by notice_font.py from DejaVu Sans Bold (see notice_font_LICENSE.txt). Do not edit.\n')
out.write('#pragma once\n#include <stdint.h>\n')
out.write('enum { NOTICE_FONT_LINE = %d, NOTICE_FONT_ASCENT = %d };\n' % (asc + desc, asc))
out.write('// code, advance, x and y of the bitmap from the pen and the top of the line, width, height, offset in notice_font_bits\n')
out.write('struct NoticeGlyph { uint8_t code, advance; int8_t x, y; uint8_t w, h; uint16_t at; };\n')
out.write('static const NoticeGlyph notice_glyphs[] = {\n')
for g in glyphs: out.write('    {%d, %d, %d, %d, %d, %d, %d},\n' % g)
out.write('};\n// 4 bits a pixel, high bits first, rows top to bottom\nstatic const uint8_t notice_font_bits[] = {\n')
for i in range(0, len(data), 24): out.write('    ' + ','.join('0x%02x' % b for b in data[i:i + 24]) + ',\n')
out.write('};\n')
