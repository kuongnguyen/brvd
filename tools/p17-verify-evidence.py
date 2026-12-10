"""Independent artifact/state/count checks over actual P1.7 execution evidence."""
import hashlib
import json
import math
from pathlib import Path
import struct
import xml.etree.ElementTree as ET

root=Path(__file__).resolve().parent.parent
evidence=root/'build-desktop-p17-evidence'
captures=evidence/'pipeline-captures'
manifest=json.loads((captures/'capture-manifest.json').read_text())
ids=set()
for record in manifest:
    raw=(captures/record['raw']).read_bytes()
    png=(captures/record['png']).read_bytes()
    assert len(raw)==768000 and record['stride']==1600 and record['format']=='RGB565 LE'
    assert hashlib.sha256(raw).hexdigest()==record['rgb565_sha256']
    assert hashlib.sha256(png).hexdigest()==record['png_sha256']
    assert png[:8]==b'\x89PNG\r\n\x1a\n' and struct.unpack('>II',png[16:24])==(800,480)
    sample=record['sample'];ids.add(sample['scenario'])
    assert sample['source']=='SIMULATED' and sample['ble']=='OFF' and len(sample['signals'])==5
    for i,signal in enumerate(sample['signals']):
        current=sample['connection']=='MOCK CONNECTED' and signal['validity']=='Valid' and signal['history'] and math.isfinite(signal['value'])
        if not current:assert signal['display']=='--'
        else:
            factor=10 if i==4 else 1
            rounded=math.floor(abs(signal['value'])*factor+.5)*(1 if signal['value']>=0 else -1)
            expected=f'{rounded/10:.1f}' if i==4 else str(rounded)
            assert signal['display']==expected,(record['raw'],i,signal,expected)
assert len(ids)==10 and len(manifest)==105
required=['S01_09_0111','S02_06_0142','S03_18_0142','S04_06_0142','S05_09_freshness_1999','S05_10_freshness_2000','S06_07_disconnect','S07_08_reconnect','S07_09_010D','S07_10_010C','S08_02_010D','S08_07_010D','S09_04_010D','S10_06_0142','S10_12_0142']
for name in required:assert (captures/(name+'.png')).is_file()
before=json.loads((captures/'S05_09_freshness_1999.json').read_text())
after=json.loads((captures/'S05_10_freshness_2000.json').read_text())
assert before['fake_ms']==1999 and before['signals'][0]['display']=='0'
assert after['fake_ms']==2000 and after['signals'][0]['display']=='--' and after['signals'][1]['display']=='800'
def tests(path,expected):
    cases=ET.parse(path).findall('.//testcase')
    assert len(cases)==expected and len({x.attrib['name'] for x in cases})==expected
    assert all(x.find('failure') is None and x.find('error') is None and x.find('skipped') is None and x.attrib.get('status')!='notrun' for x in cases)
    return len(cases)
native=tests(root/'build-host-p17-final/regression.xml',25)
desktop=tests(evidence/'U5-clean-desktop.xml',41)
benchmark=json.loads((evidence/'benchmark-windows.json').read_text())
assert benchmark['backend']=='windows' and benchmark['samples']>0 and benchmark['elapsed_ms']>=10000 and benchmark['fps']>=20
assert benchmark['full_redraw'] and benchmark['capture_enabled']
for key in ('update_render_flush','flush_present','capture_copy'):
    assert 0<benchmark[key+'_median_us']<=benchmark[key+'_p95_us']
print(json.dumps(dict(result='PASS',pipeline_captures=len(manifest),scenarios=len(ids),foundation_cases=native,
                      desktop_cases=desktop,new_desktop_cases=desktop-native,required_review_images=required,
                      source_state_format_checks='PASS',benchmark=benchmark),indent=2))
