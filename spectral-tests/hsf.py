"""Analytic lines on both sides of the HSF split, plus complete noise sequences."""
import json
from math import cos,pi,sqrt
import struct
import sys
from rates import bits, build, huff, octets, sync, taper

annex = json.load((build/'tables.json').open())
def section(n,width,cb):
    escape = (1<<width)-1
    repeat,tail = divmod(n-1,escape)
    return bits(cb,4)+'1'*(width*repeat)+bits(tail,width)

def frame(n,scale):
    bands = annex['bands'][str(n)]
    low = bands.index(n)
    end = bands.index(n*scale)
    width = 3 if n<=512 else 5
    framing = '1' if n>=1536 else '11' if n>=768 else '10'
    # One section spans the frequency split. One nonzero tuple per side.
    zero = huff(121+40)
    plus = huff(121+67)
    minus = huff(121+13)
    base = '00'+framing+bits(low,6)+section(end,width,1)
    base += plus+zero*(n//4-1)+bits(120,8)+'0'
    extra = bits(end-low,6)+zero*((n*scale-n)//4-1)+minus+huff(64)
    return octets(base),octets(extra)

def noise_value(draw):
    # Closed form from triangular sums over complete and partial 255-sample cycles.
    def f32(x):
        return struct.unpack('f',struct.pack('f',x))[0]
    cycle,k = divmod(draw,255)
    triangle = k*(k+1)//2
    a = (cycle*(254*255//2+1)+triangle)%256
    b = (1+cycle+255*cycle*(255+cycle)//2+(cycle+1)*k+triangle)%256
    row = annex['RANDOM_NOISE_TABLE']
    return f32(f32(row[a])+f32(row[b]))

def noise(seq,scale):
    edges = annex['bands']['2048']
    total = edges.index(2048*scale)
    low = edges.index(2048)
    base = '001'+bits(low,6)+section(1,5,1)+section(total-1,5,0)
    base += huff(121+67)+bits(104,8)+'1'
    start = sum(len(v) for k,v in annex.items() if k.startswith('ASF_HCB_')
                and k.endswith('_CW') and 'SNF' not in k)
    extra = bits(total-low,6)
    expected = [2.,0.,0.,0.]
    draw = (seq%256)*255
    db = 0
    for band in range(1,total):
        index = (19,0,15,17)[(band-1)%4]
        if band<low:
            base += huff(start+index)
        else:
            extra += huff(start+index)
        n = edges[band+1]-edges[band]
        if index:
            db += index-17
            expected.extend(noise_value(draw+i)*sqrt(2**db) for i in range(n))
            draw += n
        else:
            expected.extend([0.]*n)
    return octets(base),octets(extra) if scale>1 else b'',expected

def fixtures():
    for scale in (1,2,4):
        for seq in (0,1,255,256,1020):
            a,b,lines = noise(seq,scale)
            prefix = f'noise-{scale}-{seq}'
            (build/(prefix+'.base')).write_bytes(a)
            (build/(prefix+'.high')).write_bytes(b)
            (build/(prefix+'.lines')).write_bytes(struct.pack(f'<{len(lines)}d',*lines))

if __name__ == '__main__':
    fixtures()
