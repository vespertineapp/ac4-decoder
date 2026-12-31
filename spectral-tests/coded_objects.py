"""Static and variable downmix tests with a single moving object and an optional LFE."""
from channels import Element,fixture
from rates import build,bits,octets,struct,reference
from ajoc import plane
from aspx import packet

def timing(offset=0):
    return '0'+'001'+bits(offset,6)+'00'
def produce(n,low,fixed,triple,seq,extended=False,component=False,offset=0,alternate=None,core=False,dialogue=False):
    e=Element()
    if fixed:
        body,lines=fixture(4 if low else 3,1)
        bass=lines[-1] if low else 0
    else:
        e.payload='00'
        if extended:
            config='0'+'101'+'10'+'0'+'100'+'11'+'1'+'11'
            e.payload='1'+'1'*n+'1'+config+('00' if n==1 else '100' if n<=5 else '')
        bass=e.mono(True) if low else 0
        lines=[]
        if n==1: lines.append(e.mono())
        else:
            for i in range(n//2-(n%2)):
                lines+=e.group(2)
            if n%2:
                e.payload+=str(triple)
                lines+=e.group(3) if triple else list(e.group(2))+[e.mono()]
        if extended:
            for pair in [1]*(n//2)+[0]*(n%2):
                part,_,_=packet(0,3,pair,2048,False,False)
                if pair: e.payload+=part[:29]+'11'+'1'*16+part[30:]
                else: e.payload+=part[:16]+'1'+'1'*16+part[17:]
        body=e.payload+'1'+timing()+'10'*(n+low)+('00000' if alternate is not None else '')+'0'
        if n>3:
            shift=2+n%2
            lines=lines[-shift:]+lines[:-shift]
    matrix='0001'+'01'+'0'*11+'11101'+'1'+'0'*(n-1)+'1'+plane(False,0,1,10)
    gains='10011'+'1111'+'0'*(n-1) if dialogue else '00'
    body+=matrix+gains+'1'+timing(offset)+'010'*low
    body+='01'+bits(8+seq,6)+bits(24,6)+'10000'+'110'
    if alternate is not None: body+=alternate
    data=octets(body)
    stream=struct.pack('>H',len(data)*2)+data+octets('0000'+bits(1,7)+'000')
    prefix='10'+bits(seq,10)+'0111011100'
    presentation='1100110'+'0'*10+'0000000101'
    group='101001'+str(low)+str(fixed)+('' if fixed else bits(n-1,4)+'1')+'0'+'00001'+'001000'
    if core:
        bed=lines[:n]
        if low: bed.insert(3 if fixed else 0,bass)
        lines=[bed]
    if component: return stream,group[5:-6],lines[0],bass
    sizes='10'+bits(len(stream),11)+bits(1,11)
    return octets(prefix+presentation+group+sizes)+stream+b'\0',lines[0],bass

if __name__=='__main__':
    with (build/'coded-objects').open('wb') as f:
        unit=reference(2048,[(2048,[(0,1)])]*4)
        f.write(struct.pack('<'+'d'*len(unit),*unit))
        for n in range(1,17):
            for fixed in range(2 if n==5 else 1):
                for triple in range(2 if n%2 and n>1 and not fixed else 1):
                    for low in range(2):
                        for seq in range(4):
                            raw,x,bass=produce(n,low,fixed,triple,seq)
                            f.write(struct.pack('<H',len(raw)))
                            f.write(raw)
                        f.write(struct.pack('<Bdd',low,x,bass))

        for n in (1,2,3,5,6):
            for seq in range(4):
                raw,x,bass=produce(n,1,0,0,seq,True)
                f.write(struct.pack('<H',len(raw)))
                f.write(raw)
            f.write(struct.pack('<Bdd',1,x,bass))

    with (build/'coded-core').open('wb') as f:
        f.write(struct.pack('<8192d',*unit))
        for n in range(1,17):
            for fixed in range(2 if n==5 else 1):
                for low in range(2):
                    for boost in range(2):
                        for seq in range(4):
                            raw,columns,_=produce(n,low,fixed,0,seq,core=True,dialogue=boost)
                            f.write(struct.pack('<H',len(raw))+raw)
                        if boost:
                            columns[0 if fixed else low]*=1+(10**.3-1)*1.0009765625
                        f.write(struct.pack('<BBBB',n,low,fixed,boost)+struct.pack('<'+'d'*(n+low),*columns))
