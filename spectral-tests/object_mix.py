"""Two presentations with shared coded music and different direct dialogue groups."""
from rates import bits,octets,build,struct,reference
from layers import index
from seek import wrap
from coded_objects import produce
from objects import sample

def program(j,flip,kind=0,rate=13):
    assert rate in (2,13)
    factor='0' if rate==2 else ''
    def presentation(tag):
        return (('0010' if kind>=2 else '0000')+'10'+'0111'+bits(tag,2)+'0'+factor+'0'*12+'000'+bits(tag,3)+
                '0001'+index(4+tag))
    def metadata(tag):
        gains='11' if j else '10'+bits(24*(tag-1),6)+bits(12,6)
        balance='0'
        if kind>=2:
            gains='10'+bits(0,6)+bits(63 if kind in (2,3) else 0,6)
            if kind==3:
                balance='11'+bits(10,8)+'1'+bits(20,8)+'1'+bits(30,8)+'0'
        correction='0' if j else '11001'+bits(27,5)+'001'+bits(3,5)+'00111111'
        return octets('10000000'+'11000000'+bits(96,7)+'0'+bits(1,5)+'00'+gains+balance+correction)
    prefix='10'+bits(j,10)+'01'+bits(rate,4)+'10100000'
    prefix+=presentation(2 if flip else 1)+presentation(1 if flip else 2)
    audio,header,a,low=produce(2,1,0,0,j,component=True)
    groups='10100'+header+'001000'
    items=[audio]
    side=[]
    lines=[low,a*1.0009765625]
    for i in (1,2):
        direct,head,signals,md=sample(i,0,j,component=True)
        if kind==1:
            direct=direct[:-2]+octets('01101000'+bits(1,7)+'000')
        items.append(direct)
        side.append(md)
        groups+='101011'+index(2+i)+head+'001'+index(i)+'0'
        lines+=signals
    items+=side+[metadata(1),metadata(2)]
    sizes='00110'+''.join(bits(len(item),11) for item in items)
    return octets(prefix+groups+sizes)+b''.join(items),lines

if __name__=='__main__':
    for flip in (False,True):
        frames=[program(i,flip and i%2==1) for i in range(5)]
        (build/f'object-options-{int(flip)}').write_bytes(b''.join(wrap(p[0]) for p in frames))
    wave=reference(2048,[(2048,[(0,1)])]*5)
    (build/'object-options-data').write_bytes(struct.pack('<10245d',*frames[0][1],*wave))

    for kind in range(1,5):
        frames=(program(i,False,kind)[0] for i in range(5))
        (build/f'object-level-{kind}').write_bytes(b''.join(wrap(p) for p in frames))
