"""Two independent A-JOC matrices, optionally enclosing a direct object."""
from rates import bits,build,octets,struct,reference
from coded_objects import produce
from objects import sample

def index(i):
    return bits(i,2) if i<3 else '11'+bits(i-3,2)+'0'

def layers(seq,mixed):
    prefix='10'+bits(seq,10)+'0111011100'
    pres='1100110'+'0'*10+'00000001'+index(2+mixed)
    group='100'+bits(mixed,2)+'0'+('11'+index(4) if mixed else '0')
    first,head,a,_=produce(2,0,0,0,seq,component=True)
    second,tail,b,low=produce(5,1,1,0,seq,component=True,offset=3)
    group+=head+'001'+index(0)
    streams=[first]
    levels=[a*1.0009765625]
    if mixed:
        direct,body,signals,metadata=sample(1,0,seq,component=True)
        group+=body+'001'+index(1)
        streams.append(direct)
        levels+=signals
    group+=tail+'001'+index(1+mixed)+'0'
    streams+=[second,b'\0']
    levels+=[low,b*1.0009765625]
    if mixed: streams.append(metadata)
    sizes=(bits(len(streams),2) if len(streams)<4 else '00'+bits(len(streams)-4,2)+'0')
    sizes+=''.join(bits(len(s),11) for s in streams)
    return octets(prefix+pres+group+sizes)+b''.join(streams),levels

if __name__=='__main__':
    with (build/'layers').open('wb') as out:
        wave=reference(2048,[(2048,[(0,1)])]*4)
        out.write(struct.pack('<8192d',*wave))
        for mixed in range(2):
            for seq in range(4):
                raw,levels=layers(seq,mixed)
                out.write(struct.pack('<H',len(raw))+raw)
            out.write(struct.pack('<'+'d'*len(levels),*levels))
