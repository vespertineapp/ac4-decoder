"""Rate-multiplied presentations. Independent time samples and slot gains."""
import json
from rates import bits,octets,huff,reference,build,struct

tables=json.loads((build/'tables.json').read_text())

def var(n,width):
    return (var((n>>width)-1,width)[:-1]+'1' if n>>width else '')+bits(n%(1<<width),width)+'0'

def index(n):
    return bits(n,2) if n<3 else '11'+var(n-3,2)

def field(payload,width,digit):
    n=len(payload)
    return bits(n%(1<<width),width)+('1'+var(n>>width,digit) if n>>width else '0')+payload

def packet(rate,total,count,seq,multi,deltas=False):
    n=total//count
    factor='1'+(bits(count==4,1) if 2<=rate<=4 else '')
    head='10'+bits(seq,10)+'01'+bits(rate,4)+'1100'
    pres='1100110'+factor+'0'*10+'00000001'+index(count*(1+multi))
    group='100001' if multi else '1011'
    parts=[]
    for i in range(1+multi):
        group+='000'+'1'*count+index(count*i)
        for j in range(count):
            audio=octets('00'+('10' if n<=512 else '11')+bits(1,6)+'0001'+
                         '0'*(3 if n<=512 else 5)+huff(121+67)+bits(100+4*j,8)+'0')
            parts.append(struct.pack('>H',len(audio)*2)+audio+octets('0000'+bits(1,7)+'000'))
    group+='0'
    gains='00'+bits(58,7)
    if deltas:
        diff=bits(tables['DRC_HCB_CW'][128],tables['DRC_HCB_LEN'][128])
        gains+=diff*(total//(320 if total==1920 else 256)-1)
    drc='1000001000'+bits(int(deltas),2)+'000'+field(gains,6,2)
    parts.append(octets('0'+bits(96,7)+'0'+field(drc,5,3)+'0'*8))
    sizes=(bits(len(parts),2) if len(parts)<4 else '00'+var(len(parts)-4,2))
    sizes+=''.join(bits(len(x),11) for x in parts)
    return octets(head+pres+group+sizes)+b''.join(parts)

if __name__=='__main__':
    with (build/'fast-controls').open('wb') as f:
        for rate,total in ((0,1920),(1,1920),(2,2048),(3,1536),(4,1536),(7,1024),(8,768),(9,768)):
            for count in ([2,4] if 2<=rate<=4 else [2]):
                n=total//count
                f.write(struct.pack('<HH',count,n))
                expected=reference(n,[(n,[(0,2**j)]) for j in list(range(count))*6])
                f.write(struct.pack('<'+'f'*len(expected),*expected))
                for multi in (False,True):
                    for seq in range(6):
                        raw=packet(rate,total,count,seq,multi)
                        f.write(struct.pack('<H',len(raw))+raw)
                raw=packet(rate,total,count,0,False,True)
                f.write(struct.pack('<H',len(raw))+raw)
