"""Convert genuine packed RGB565 captures to lossless PNG and write a manifest."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import zlib

p=argparse.ArgumentParser()
p.add_argument('directory')
a=p.parse_args()
root=Path(a.directory)
records=[]
for raw_path in sorted(root.glob('*.rgb565')):
    raw=raw_path.read_bytes()
    assert len(raw)==768000, str(raw_path)
    rgb=bytearray()
    for pixel, in struct.iter_unpack('<H',raw):
        r,g,b=(pixel>>11)&31,(pixel>>5)&63,pixel&31
        rgb.extend(((r<<3)|(r>>2),(g<<2)|(g>>4),(b<<3)|(b>>2)))
    def chunk(kind,payload):
        return struct.pack('>I',len(payload))+kind+payload+struct.pack('>I',zlib.crc32(kind+payload))
    scanlines=b''.join(b'\0'+rgb[y*2400:(y+1)*2400] for y in range(480))
    png=(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',800,480,8,2,0,0,0))
         +chunk(b'IDAT',zlib.compress(scanlines,9))+chunk(b'IEND',b''))
    path=raw_path.with_suffix('.png')
    path.write_bytes(png)
    record=dict(raw=raw_path.name,png=path.name,width=800,height=480,stride=1600,format='RGB565 LE',
                bytes=len(raw),rgb565_sha256=hashlib.sha256(raw).hexdigest(),png_sha256=hashlib.sha256(png).hexdigest(),
                renderer='LVGL 9.4.0 c016f72d4c125098287be5e83c0f1abed4706ee5 / SDL2 2.32.10')
    sidecar=raw_path.with_suffix('.json')
    if sidecar.exists():record['sample']=json.loads(sidecar.read_text())
    records.append(record)
assert records,'No actual captures found'
(root/'capture-manifest.json').write_text(json.dumps(records,indent=2)+'\n',encoding='utf-8')
print(json.dumps(dict(captures=len(records),manifest=str(root/'capture-manifest.json')),indent=2))
