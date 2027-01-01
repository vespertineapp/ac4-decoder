"""All legal legacy base rates, measured before output-rate conversion."""
from functools import lru_cache
from itertools import accumulate, product
import math
from pathlib import Path
import struct

build = Path('.build')
codes = (build/'books').read_bytes()

def bits(x,n):
    assert 0 <= x < 1<<n
    return f'{x:0{n}b}'

def octets(s):
    return int(s+'0'*(-len(s)%8),2).to_bytes((len(s)+7)//8,'big')

def huff(i):
    length, word = struct.unpack_from('>BI',codes,i*5)
    return bits(word,length)

def sync(rate,seq,audio,scale=1,extension=b'',metadata=None):
    md = octets(bits(96,7)+'000'+bits(2,7)+'0000') if metadata is None else metadata
    payload = struct.pack('>H',2*len(audio))+audio+md
    header = '00'+bits(seq,10)+'01'+bits(rate,4)+'110'
    factor = '0' if rate in (0,1,2,3,4,7,8,9) else ''
    config = '0101' if extension else '1'
    pres = config+'00000'+factor+'0'*10+('1' if extension else '')
    pres += '0'+{1:'0',2:'10',4:'11'}[scale]+'00100'+('01' if extension else '')+'00'
    sizes = ('10' if extension else '011')+bits(len(payload),11)
    if extension:
        sizes += bits(len(extension),11)
    raw = octets(header+pres+sizes)+payload+extension
    return struct.pack('>HH',0xac40,len(raw))+raw

@lru_cache(None)
def taper(n,alpha):
    # Quadrature of I0. The common scale cancels in the ratio.
    w = []
    for j in range(n+1):
        z = math.pi*alpha*math.sqrt(1-(2*j/n-1)**2)
        w.append(sum(math.exp(z*math.cos((i+.5)*math.pi/32)) for i in range(32)))
    denom = sum(w)
    return [math.sqrt(v/denom) for v in accumulate(w[:-1])]

def reference(base,blocks):
    out = [0.]*(sum(n for n,_ in blocks)+base)
    def window(n,other):
        short = min(n,other)
        pad = (n-short)//2
        alpha = 3 if short>=1536 else 4 if short>=768 else 4.5 if short>=384 else 5 if short>=192 else 6
        return [0]*pad + taper(short,alpha) + [1]*pad
    at = 0
    for i,(n,bins) in enumerate(blocks):
        left = blocks[i-1][0] if i else base
        right = blocks[i+1][0] if i+1<len(blocks) else n
        weights = window(n,left)+window(n,right)[::-1]
        for j,w in enumerate(weights):
            phase = math.pi/n*(j+.5+n/2)
            out[at+(base-n)//2+j] += w/n*sum(a*math.cos(phase*(k+.5)) for k,a in bins)
        at += n
    return out[:at]
