"""Target metadata in shared presentation, direct audio and both A-JOC locations."""
from rates import bits,octets,struct,build,reference
from seek import wrap
from coded_objects import produce,timing
from objects import sample

def packet(kind,index):
    alternate='00101'+'01'+'1'+bits(20,6)+'1'+bits(0,6)+bits(0,6)+'10000'+'0'
    prefix='10'+bits(index,10)+'0111011100'
    presentation='1100110'+'0'*10+'0000001101'
    target='11'+bits(2,5)+bits(65,8)+'0'*8+'10'
    target+='0000100'+'001'+bits(27,5)+'11000'
    target+='0000010'+'000'+'10'
    target+='0000001'+'000'+'0'
    meta=octets(target+'0'+bits(96,7)+'0'*20)
    if kind:
        data,head,level,_=produce(5 if kind==1 else 2,0,int(kind==1),0,index,component=True,alternate=alternate)
        group='10100'+head+'001000'
        items=[data,meta]
        level*=1.0009765625
    else:
        sub,header,lines,_=sample(1,0,index,component=True)
        group='10101110'+header+'001000'
        basic='0000'
        position='01'+bits(31,6)+bits(18,6)+'10000'+'110'
        stream=sub[:-2]+octets(basic+position+alternate+bits(1,7)+'000')
        items=[stream,meta,octets('01'+timing())]
        level=lines[0]
    sizes=bits(len(items),2)+''.join(bits(len(item),11) for item in items)
    return wrap(octets(prefix+presentation+group+sizes)+b''.join(items)),level

if __name__=='__main__':
    for kind in range(3):
        data=[packet(kind,i) for i in range(5)]
        (build/f'target-{kind}').write_bytes(b''.join(d[0] for d in data))
        wave=reference(2048,[(2048,[(0,data[0][1])])]*5)
        (build/f'target-expected-{kind}').write_bytes(struct.pack('<10240d',*wave))
