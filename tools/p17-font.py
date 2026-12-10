"""Reproducible BRVD numeric 120px derivative of pinned LVGL Montserrat 48.
No packages or outline font downloads. SIL OFL 1.1; modified name BRVD Numeric.
4bpp source coverage is bilinearly resampled 5/2, then quantized to 4bpp.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re

p = argparse.ArgumentParser()
p.add_argument('source')
p.add_argument('output')
a = p.parse_args()
source = Path(a.source).read_bytes()
assert hashlib.sha256(source).hexdigest() == 'e68fa0e706d2a18d66dfbe536d9fab83068145159b40091fd261e8be21ace985'
text = source.decode()
bitmap_text = text.split('glyph_bitmap[] = {', 1)[1].split('};', 1)[0]
bitmap_text = re.sub(r'/\*.*?\*/', '', bitmap_text, flags=re.S)
bitmap = bytes(int(x, 16) for x in re.findall(r'0x([0-9a-fA-F]+)', bitmap_text))
rows = re.findall(r'\{\.bitmap_index = (\d+), \.adv_w = (\d+), \.box_w = (\d+), \.box_h = (\d+), \.ofs_x = (-?\d+), \.ofs_y = (-?\d+)\}', text)
assert len(rows) > 95
glyphs = [(0, 0, 0, 0, 0, 0)]
output = bytearray()
metrics = {}
for code in [45, *range(48, 58)]:
    index, advance, w, h, ox, oy = map(int, rows[code - 32 + 1])
    nw, nh = (w * 5 + 1) // 2, (h * 5 + 1) // 2
    def pixel(x, y):
        x, y = max(0, min(w - 1, x)), max(0, min(h - 1, y))
        pos = y * w + x
        return (bitmap[index + pos // 2] >> (0 if pos % 2 else 4)) & 15
    coverage = []
    for y in range(nh):
        sy = (y + .5) / 2.5 - .5
        iy = int(sy // 1)
        fy = sy - iy
        for x in range(nw):
            sx = (x + .5) / 2.5 - .5
            ix = int(sx // 1)
            fx = sx - ix
            v = ((pixel(ix, iy) * (1-fx) + pixel(ix+1, iy) * fx) * (1-fy)
                 + (pixel(ix, iy+1) * (1-fx) + pixel(ix+1, iy+1) * fx) * fy)
            coverage.append(int(v + .5))
    start = len(output)
    for i in range(0, len(coverage), 2):
        output.append((coverage[i] << 4) | (coverage[i+1] if i+1 < len(coverage) else 0))
    adv = (advance * 5 + 1) // 2
    glyphs.append((start, adv, nw, nh, round(ox * 2.5), round(oy * 2.5)))
    metrics[chr(code)] = dict(advance16=adv, width=nw, height=nh)
lines = ['/* BRVD Numeric: modified Montserrat derivative, SIL OFL 1.1. See desktop/licenses. */', '#include <lvgl.h>',
         'static const uint8_t bitmap[] = {']
for i in range(0, len(output), 20):
    lines.append(','.join(str(x) for x in output[i:i+20]) + ',')
lines += ['};', 'static const lv_font_fmt_txt_glyph_dsc_t glyphs[] = {']
for index, adv, w, h, ox, oy in glyphs:
    lines.append(f'{{.bitmap_index={index},.adv_w={adv},.box_w={w},.box_h={h},.ofs_x={ox},.ofs_y={oy}}},')
lines += ['};', 'static const lv_font_fmt_txt_cmap_t cmaps[] = {',
          '{.range_start=45,.range_length=1,.glyph_id_start=1,.type=LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},',
          '{.range_start=48,.range_length=10,.glyph_id_start=2,.type=LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY}};',
          'static const lv_font_fmt_txt_dsc_t dsc={.glyph_bitmap=bitmap,.glyph_dsc=glyphs,.cmaps=cmaps,.cmap_num=2,.bpp=4,.bitmap_format=0};',
          'const lv_font_t brvd_numeric_120={.get_glyph_dsc=lv_font_get_glyph_dsc_fmt_txt,.get_glyph_bitmap=lv_font_get_bitmap_fmt_txt,.line_height=130,.base_line=23,.subpx=LV_FONT_SUBPX_NONE,.dsc=&dsc};']
Path(a.output).parent.mkdir(parents=True, exist_ok=True)
Path(a.output).write_text('\n'.join(lines) + '\n', encoding='utf-8')
metrics.update(bitmap_bytes=len(output), line_height=130,
               max_three_digit_advance_px=3 * max(v['advance16'] for k, v in metrics.items() if k.isdigit()) / 16)
print(json.dumps(metrics, indent=2))
