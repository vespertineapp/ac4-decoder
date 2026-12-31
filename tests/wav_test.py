"""Validate the public commands against generated packets and analytic samples."""
from pathlib import Path
import json
import struct
import sys
from tempfile import TemporaryDirectory
from smoke import run

sys.path.insert(0,str(Path(__file__).resolve().parents[1] / 'spectral-tests'))
from dsi_stereo import movie, description, packet
from rates import build, reference

def wave(path, channels, size):
    data=path.read_bytes()
    assert len(data)==80+size*channels*4
    assert data[:4]==b'RIFF' and data[8:16]==b'WAVEfmt ' and data[72:76]==b'data'
    assert struct.unpack_from('<I',data,4)[0]+8==len(data)
    assert struct.unpack_from('<H',data,20)[0]==0xfffe
    assert struct.unpack_from('<HI',data,22)==(channels,48000)
    assert struct.unpack_from('<I',data,44)[0]==3
    assert struct.unpack_from('<I',data,68)[0]==size
    assert struct.unpack_from('<I',data,76)[0]==len(data)-80
    return struct.unpack_from(f'<{size*channels}f',data,80)

with TemporaryDirectory(dir='.') as folder:
    root=Path(folder)
    src,out=root/'stereo.mp4',root/'take.wav'
    audio=[packet(i)[0] for i in range(5)]
    src.write_bytes(movie(description(),audio))
    args=['decode',src,out,'--start','8192','--count','2048']
    assert '--dsi-stereo' in run(*args,status=1) and not out.exists()
    run(*args,'--dsi-stereo')
    values=wave(out,2,2048)
    for c,line in enumerate(packet(4)[1]):
        expected=reference(2048,[(2048,[(0,line)])]*5)[8192-1313:10240-1313]
        assert max(abs(32768*x-y) for x,y in zip(values[c::2],expected))<.005*max(map(abs,expected))
    run(*args,'--dsi-stereo',status=1)
    assert values==wave(out,2,2048)
    raw=root/'input.ac4'
    raw.write_bytes(b''.join(struct.pack('>HH',0xac40,len(x))+x for x in audio))
    run('decode',raw,root/'copy.wav','--start','8192','--dsi-from',src)
    assert out.read_bytes()==(root/'copy.wav').read_bytes()
    raw.write_bytes(raw.read_bytes()[:-1]+bytes([raw.read_bytes()[-1]^1]))
    run('decode',raw,root/'bad.wav','--dsi-from',src,status=1)
    assert not (root/'bad.wav').exists()
    for cfg in (description(1),description(mask=3),description(mode=4)):
        src.write_bytes(movie(cfg,audio))
        run('verify',src,'--dsi-stereo',status=1)

    mono=build/'seek-13'
    assert 'checks=3' in run('verify',mono)
    info=json.loads(run('info',mono,'--json'))
    assert info['groups'][0]['audio'][0]['layout']=='mono'
    assert info['presentations'][0]['loudness']['dialnorm']==-24
    assert 'approximate settling_frames=8' in run('decode',mono,root/'fast.wav','--fast','--start','45000')
    wave(root/'fast.wav',1,41016)
    obj=build/'object-options-0'
    for layout,width in [('5.1',6),('7.1.4',12),('9.1.6',16)]:
        dest=root/(layout+'.wav')
        run('render',obj,dest,'--layout',layout,'--count','32','--fade','linear-power')
        wave(dest,width,32)
    assert 'range' in run('decode',mono,root/'missing.wav','--id','7',status=1).lower()
    assert 'range' in run('render',obj,root/'missing.wav','--layout','7.1.4','--id','7',status=1).lower()
    carrier=build/'carrier-7'
    active=[0,1,2,3,4,5,6,9,10,11]
    assert json.loads(run('info',carrier,'--json'))['presentations'][0]['active_columns']==active
    assert 'Active columns  0 1 2 3 4 5 6 9 10 11' in run('info',carrier)
    assert json.loads(run('info',obj,'--json'))['presentations'][0]['active_columns'] is None
