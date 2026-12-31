"""High sampling rates on both TOC routes, with a nonzero final spectral tuple."""
from hsf import frame,section,annex
from rates import bits,huff,octets,sync,build,taper
from seek import wrap
import math,struct

def halves(n):
    # Table 105 forbids code 2 for the two short 192 kHz frame sizes.
    edges=annex['bands'][str(n//2)]
    low,end=edges.index(n//2),edges.index(n*2)
    data='0001'+bits(low,5)+'1'+section(end,3,1)
    data+=huff(188)+huff(161)*(n//4-1)+bits(120,8)+'0'
    ext=bits(end-low,6)+huff(161)*(3*n//4-1)+huff(134)+huff(64)
    return octets(data),octets(ext)

def modern(rate,seq,data,scale,ext):
    prefix='10'+bits(seq,10)+'01'+bits(rate,4)+'1100'
    control=('0' if rate<=4 or rate in (7,8,9) else '')+('0' if 5<=rate<=12 else '')
    pres='1100110'+control+'0'*10+'0000000110'
    group='11110'+('11' if scale==4 else '10')+'0100010'
    payload=struct.pack('>H',2*len(data))+data+octets('0000'+bits(1,7)+'000')
    meta=octets('0'+bits(104,7)+'0'*17)
    sizes='11'+''.join(bits(len(x),11) for x in (payload,ext,meta))
    return wrap(octets(prefix+pres+group+sizes)+payload+ext+meta)

def multi(rate,seq,data,scale,ext,separate=True,second=None,collision=False):
    prefix='10'+bits(seq,10)+'01'+bits(rate,4)+'1100'
    control=('0' if rate<=4 or rate in (7,8,9) else '')+('0' if 5<=rate<=12 else '')
    def signal(m,i,j):
        def index(x):
            return bits(x,2) if x<3 else '11'+bits(x-3,2)+'0'
        return '0'+('11' if m==4 else '10')+'01'+index(i)+index(j)
    first=signal(scale,0,1)
    other=signal(second or scale,3,1 if collision else 4)
    if separate:
        pres='0000100110'+control+'0'*10+'00'+'000001'+'000110'
        groups='1111'+first+'0'+'1111'+other+'0'
        levels='10'+bits(0,6)+bits(24,6)
    else:
        pres='1100110'+control+'0'*10+'0000000110'
        groups='110001'+first+other+'0'
        levels=''
    payload=struct.pack('>H',2*len(data))+data+octets('0000'+bits(1,7)+'000')
    meta=octets('0'+bits(104,7)+'0'*7+levels+'0'*10)
    items=(payload,ext,meta,payload,ext)
    sizes='00010'+''.join(bits(len(x),11) for x in items)
    return wrap(octets(prefix+pres+groups+sizes)+b''.join(items))

if __name__=='__main__':
    data,ext=frame(2048,4)
    (build/'grouped-192').write_bytes(modern(13,0,data,4,ext)[4:])
    for tag,opts in (('pair',{}),('shared',{'separate':False}),('collision',{'collision':True}),
                     ('mismatch',{'second':2})):
        (build/('grouped-'+tag)).write_bytes(multi(13,0,data,4,ext,**opts)[4:])
    w=taper(8192,3)
    signal=[]
    for j in range(8192):
        phase=math.pi/8192*(j+.5+4096)
        signal.append(w[j]*(math.cos(phase*.5)-2*math.cos(phase*8188.5))/256)
    (build/'grouped-192-expected').write_bytes(struct.pack('<8192d',*signal))
