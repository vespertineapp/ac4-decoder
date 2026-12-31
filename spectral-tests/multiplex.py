"""One program carried by two synchronized elementary streams."""
from rates import bits,octets,build,struct,reference
from channels import Element,fixture
from coded_objects import produce
from objects import sample
from layers import index
from seek import wrap
import subprocess,sys

def pair(seq,objects,side,tag=2):
    if objects:
        audio,head,x,low=produce(2,1,0,0,seq,component=True)
        other,extra,v,props=sample(1,0,seq,component=True)
        lines=[low,x*1.0009765625]+v
    else:
        def packed(blob):
            body=octets(blob)
            return struct.pack('>H',2*len(body))+body+octets('0000'+bits(1,7)+'000')
        main,lines=fixture(4,1)
        audio=packed(main)
        e=Element()
        e.payload='0'
        voice=e.mono()
        other=packed(e.payload)
        lines=[x/2 for x in lines]
        lines[2]+=voice/2
    streams=[]
    def put(data):
        streams.append(data)
        return index(len(streams)-1)
    def group(right):
        present=side==2 or side==right
        prefix=str(int(present))+'01'
        if objects:
            if right: prefix+='011'+(put(props) if present else '')+extra
            else: prefix+='00'+head
        else: prefix+='1'+('0' if right else '1110')
        return prefix+'001'+(put(other if right else audio) if present else '')+'0'
    groups=group(0)+group(1)
    meta=put(octets('0'+bits(96,7)+'0'*36))
    prefix='10'+bits(seq,10)+'0111011100'
    pres='0010100111'+bits(tag,2)+'0'+'0'*11+str(int(side!=2))+'0000010001'+meta
    sizes=('00000' if len(streams)==4 else bits(len(streams),2))+''.join(bits(len(x),11) for x in streams)
    return octets(prefix+pres+groups+sizes)+b''.join(streams),lines

if __name__=='__main__':
    for objects in (0,1):
        for side in range(3):
            series=[pair(j,objects,side) for j in range(5)]
            (build/f'es-{objects}-{side}').write_bytes(b''.join(wrap(x) for x,_ in series))
        lines=series[0][1]
        (build/f'es-{objects}-lines').write_bytes(struct.pack('<'+'d'*len(lines),*lines))
        (build/f'es-{objects}-wrong').write_bytes(wrap(pair(0,objects,1,1)[0]))
    wave=reference(2048,[(2048,[(0,1)])]*5)
    (build/'es-basis').write_bytes(struct.pack('<10240d',*wave))
