"""Independent channel bit writer and arithmetic checks on synthetic inputs."""
import math
import struct
import sys
from rates import build,bits,huff,octets,reference

def parameters(i):
    return '111'+huff(60+(5 if i%2==0 else -5))

def pair(a,b,id):
    side = b+a*(.5 if id%2==0 else -.5)
    return a+side,a-side

def triple(x,y,z,selector):
    # Evaluate each row by direct scalar products with gains +0.5 and -0.5.
    # Scale the three results by four to keep all coefficients integral.
    match selector:
        case 0: v = (3*x+2*y+4*z,2*x-4*y,9*x+6*y-4*z)
        case 1: v = (-4*x+2*y,2*x+3*y+4*z,6*x+9*y-4*z)
        case 2: v = (3*x+4*y+2*z,9*x-4*y+6*z,2*x-4*z)
        case 3: v = (2*x+2*y-4*z,6*y+4*z,6*x-2*y+4*z)
        case 4: v = (6*x+4*z,2*x+2*y-4*z,-2*x+6*y+4*z)
        case 5: v = (2*x-4*y+2*z,6*x+4*y-2*z,4*y+6*z)
        case 6: v = (4*x-2*y+6*z,4*x+6*y,-4*x+2*y+2*z)
        case 7: v = (6*x+4*y,-2*x+4*y+6*z,2*x-4*y+2*z)
        case 8: v = (4*x+6*y-2*z,-4*x+2*y+2*z,4*x+6*z)
        case 9: v = (-4*x+6*y+9*z,-4*y+2*z,4*x+2*y+3*z)
        case 10: v = (-4*x+2*z,6*x-4*y+9*z,2*x+4*y+3*z)
        case 11: v = (-4*x+9*y+6*z,4*x+3*y+2*z,2*y-4*z)
    return [n/4 for n in v]

class Element:
    def __init__(self):
        self.payload = ''
        self.index = 0

    def source(self):
        i = self.index
        self.index += 1
        self.payload += '000100000'+huff(121+67)+bits(80+4*i,8)+'0'
        return 2**(i-5)

    def mono(self,lfe=False):
        self.payload += '001' if lfe else '01000001'
        return self.source()

    def group(self,n,selector=0):
        if n==2:
            self.payload += '1'
        self.payload += '1000001'
        if n in (3,5):
            self.payload += bits(selector,4)
        for i in range({2:1,3:2,4:4,5:5}[n]):
            self.payload += parameters(i)
        x = [self.source() for _ in range(n)]
        if n==2:
            return list(pair(*x,0))
        if n in (3,5):
            x[:3] = triple(*x[:3],selector)
            if n==3:
                return x
            first = 3
        else:
            x[:2] = pair(*x[:2],0)
            first = 2
        x[first:] = pair(*x[first:],first-1)
        for i in range(2):
            x[i],x[first+i] = pair(x[i],x[first+i],first+i)
        return x

def fixture(mode,cfg,selector=0,cross=False,additional=False):
    e = Element()
    if mode==15:
        e.payload = '0'
        x = [e.mono(True),e.mono(True)]
        for _ in range(11):
            x.extend(e.group(2))
        return e.payload,x
    e.payload = '0'*(1 if mode==2 else 3 if mode in (3,4) or mode>=11 else 2)
    low = [e.mono(True)] if mode in (4,6,8,10,12,14) else []
    e.payload += bits(cfg,1 if mode==2 else 2)
    if mode==2:
        x = e.group(3,selector) if cfg else e.group(2)+[e.mono()]
        return e.payload,x
    if cfg==0:
        e.payload += bits(int(cross),1)
        a,b = e.group(2)
        d,f = e.group(2)
        x = [a,d,0,b,f] if cross else [a,b,0,d,f]
    elif cfg==1:
        x = e.group(3,selector)+e.group(2)
    elif cfg==2:
        x = e.group(4)
        x.insert(2,0)
    else:
        x = e.group(5,selector)
    if mode>=11 and cfg%2==0:
        x[2] = e.mono()
    if mode>=5:
        e.payload += bits(int(additional),1)
        if additional:
            e.payload += '1010'
        x.extend(e.group(2))
        if additional:
            for i in range(2):
                at = i if 7<=mode<=10 else 3+i
                x[at],x[5+i] = x[at]+x[5+i],x[at]-x[5+i]
    if mode<11 and cfg%2==0:
        x[2] = e.mono()
    if mode>=11:
        x.extend(e.group(2)+e.group(2))
        for j in range(4):
            e.payload += parameters(j)
            x[7+j] += x[3+j]*(.5 if j%2==0 else -.5)
        if mode>=13:
            x.extend(e.group(2))
            for j in range(2):
                e.payload += parameters(j)
                x[11+j] += x[j]*(.5 if j%2==0 else -.5)
    return e.payload,x+low

def write():
    count = 0
    with (build/'channel-cases').open('wb') as f:
        for mode in range(2,16):
            for cfg in range(1 if mode==15 else 2 if mode==2 else 4):
                for selector in range(12 if cfg%2 else 1):
                    for variant in range(2 if 5<=mode<15 or (cfg==0 and mode in (3,4)) else 1):
                        data,values = fixture(mode,cfg,selector,bool(variant),bool(variant))
                        f.write(struct.pack('<BBH',mode,len(values),len(data)))
                        f.write(octets(data))
                        f.write(struct.pack(f'<{len(values)}d',*values))
                        count += 1
    print('Generated',count,'channel combinations')
    # In each layout apply the time-domain matrix to a direct scalar basis.
    unit = reference(2048,[(2048,[(0,1)])])
    with (build/'coupling-cases').open('wb') as f:
        for mode in (11,12,13,14,15):
            data,x = fixture(mode,0,0,True,True)
            if mode<15:
                orig = x.copy()
                for side in range(2):
                    x[side] = 2*orig[side]
                    if mode>=13:
                        x[side] = orig[side]-orig[11+side]
                        x[11+side] = orig[side]+orig[11+side]
                x[2] *= 2
                for i in range(3,7):
                    x[i] = math.sqrt(2)*(orig[i]+orig[i+4])
                    x[i+4] = math.sqrt(2)*(orig[i]-orig[i+4])
            f.write(struct.pack('<BH',len(x),len(data)))
            f.write(octets(data))
            for v in unit:
                f.write(struct.pack(f'<{len(x)}f',*(gain*v for gain in x)))

def movie_frame(mode,seq,cfg):
    data,x = fixture(mode,cfg,seq,True,True)
    audio = octets(data)
    md = octets(bits(96,7)+'000'+bits(2,7)+'0000')
    payload = struct.pack('>H',len(audio)*2)+audio+md
    ch = bits(mode+10,4) if mode<5 else bits(mode+115,7)
    toc = '00'+bits(seq,10)+'011101110'+'100000'+'0'*10+ch
    toc += '00'+('0' if mode>=7 else '')+'0100000110'+bits(len(payload),10)
    raw = octets(toc)+payload
    return struct.pack('>HH',0xac40,len(raw))+raw,x

if __name__=='__main__':
    write()
