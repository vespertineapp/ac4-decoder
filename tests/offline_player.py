"""Private test alphabet for exercising the player without ETSI publications.

Everything here, including the encoded symbols, belongs together. This
deliberately nonstandard alphabet cannot decode a recording. Use a separate
scratch directory and never install these files or mix with generated data.
"""
from pathlib import Path
import json
import os
import sys
import struct

def symbols(n):
    return b''.join(struct.pack('>BI', (n-1).bit_length(), i) for i in range(n))

def trees(count, total):
    sizes = [total//count + (i < total%count) for i in range(count)]
    return b''.join(struct.pack('>H', n) + symbols(n) for n in sizes)

def generate():
    data = bytearray()
    for n in [121]+[81]*6+[64]*2+[169]*2+[289,22]:
        data += symbols(n)
    data += bytes(256*4)
    sides = 0
    for top in [2048,1920,1536]:
        for i in range(5):
            n = top >> (4-i)
            # First band carries exactly one four-line tuple.
            bands = 83 if i == 4 else 53
            edges = [0,4]
            for stop in [n,2*n,4*n]:
                while edges[-1] < stop:
                    edges.append(min(edges[-1]+128, stop))
            while len(edges) < bands:
                j = max(range(1,len(edges)), key=lambda j: edges[j]-edges[j-1])
                edges.insert(j, ((edges[j]+edges[j-1])//8)*4)
            assert len(edges) == bands
            data += struct.pack('>HB'+'H'*bands,n,bands,*edges)
            sides += i * (32 if n >= 480 else 16 if n >= 240 else 8)
    # Unused speech fields still have to satisfy the loader's invariants.
    for n in (33,33,705):
        data += bytes(2*(n-1)) + b'\x80\0'
    data += bytes(512) + struct.pack('>42I',0,*([2]*20),0,*([1]*20))
    data += bytes(4*120) + struct.pack('>20f',*([1]*20)) + bytes(4*32) + bytes([1])*152
    for radius,depth in [(3,3)]*25 + [(2,3)]*12:
        data += bytes([radius,depth]) + bytes((2*radius+1)*depth*33)
    data += bytes(sides)
    assert len(data) == 37032, len(data)
    yield 'books', data
    yield 'qmf', struct.pack('>640d',*([0.5]*128 + [0.0]*512))
    yield 'aspx', bytes(range(1,22))+bytes(range(1,24))+trees(18,928)+bytes(128+8192)
    regions = bytes([11,1,1,33,1,1,63,1,1])
    coeff = (struct.pack('>3d',1,1,1)+bytes(24))*3
    yield 'acpl', trees(24,840)+bytes(256)+regions+coeff+bytes(450+848)+trees(12,429)
    yield 'metadata', trees(5,532)+bytes(192+256)+bytes(range(8))
    yield 'ajoc', trees(12,852)+bytes(512)
    yield 'oamd', bytes(32)+struct.pack('>16d',*([1]*16))+bytes(32)+struct.pack('>d',-1)+bytes(63*8)
    yield 'isf', bytes(81*83*8)

if __name__ == '__main__':
    # Existing bit writers read .build/books relative to the working directory.
    sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'spectral-tests'))
    base=Path(sys.argv[1])/'offline-player'
    base.mkdir(parents=True, exist_ok=True)
    os.chdir(base)
    out=Path('.build')
    out.mkdir(exist_ok=True)
    for name,blob in generate():
        (out/name).write_bytes(blob)
    # The A-JOC writer uses exactly two named symbols from our fixed-width tree.
    (out/'tables.json').write_text(json.dumps({
        f'AJOC_HCB_DRY_FINE_{role}_{field}': list(range(71)) if field=='CW' else [7]*71
        for role in ['F0','DF'] for field in ['LEN','CW']}))
    from rates import bits
    from player_signals import write_signals
    # Our test alphabet uses symbol 10 for unity and 53 for zero delta.
    write_signals(out, bits(10,7), bits(53,7))
