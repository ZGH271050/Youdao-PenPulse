"""Integrity and ABI checks for a newly built S6 Pro package."""
from io import BytesIO
from pathlib import Path
from hashlib import md5,sha256
import zipfile, json
from PIL import Image
from elftools.elf.elffile import ELFFile

root=Path(__file__).resolve().parents[1]
meta=json.loads((root/'ui/package.json').read_text(encoding='utf-8'))
path=root/'out/PenPulse.amr'
with zipfile.ZipFile(path) as z:
    assert z.testzip() is None
    files={n for n in z.namelist() if not n.endswith('/')}
    assert files=={'assets/penpulse','libs/libjsapi_penpulse.so','app.js.bin','app_icon.png','manifest.json'}
    m=json.loads(z.read('manifest.json'))
    assert m['appid']==meta['appid']=='8001797697600126'
    assert m['version']==meta['version'] and m['appName']==meta['name']=='性能监视'
    assert m['quickjs']=={'version':'20200705','bigNum':False}
    assert set(m['cert'])==files-{'manifest.json','app_icon.png'}
    assert Image.open(BytesIO(z.read(m['icon']))).size==(150,150)
    for filename,rec in m['cert'].items():
        data=z.read(filename)
        assert len(data)==rec['size'] and md5(data).hexdigest()==rec['md5']
        if filename=='app.js.bin':
            assert b'penpulse' in data
            continue
        assert data==(root/'ui'/filename).read_bytes()
        elf=ELFFile(BytesIO(data))
        assert elf['e_machine']=='EM_ARM' and elf.elfclass==32 and elf.little_endian
        assert elf['e_flags']&0x400, 'hard-float ABI required'
        assert not any((seg['p_flags'] & 3)==3 for seg in elf.iter_segments() if seg['p_type']=='PT_LOAD')
        if filename.endswith('.so'):
            assert elf['e_type']=='ET_DYN'
            exports=[s.name for s in elf.get_section_by_name('.dynsym').iter_symbols() if s['st_shndx']!='SHN_UNDEF']
            assert exports==['custom_init_jsapis']
        else:
            assert any(seg['p_type']=='PT_INTERP' and seg.get_interp_name()=='/lib/ld-linux-armhf.so.3'
                       for seg in elf.iter_segments())
    print('OK: S6 Pro AMR / app ID / bytecode / icon / native ABI / content hashes')
    print('SHA256',sha256(path.read_bytes()).hexdigest())
