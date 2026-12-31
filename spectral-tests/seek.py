"""Contiguous generated frames with nonzero overlap and controlled sequence gaps."""
from rates import build,sync,bits,octets,reference,huff,struct
from coded_objects import produce
from objects import sample
from programs import dual

def mono(seq,rate=13):
    data=octets('00'+'1'+'000001000100000'+huff(121+67)+bits(80+4*(seq%5),8)+'0')
    return sync(rate,seq,data)

def wrap(frame):
    return struct.pack('>HH',0xac40,len(frame))+frame

if __name__=='__main__':
    for rate in (13,2,3):
        (build/f'seek-{rate}').write_bytes(b''.join(mono(i,rate) for i in range(1,43)))
    x=reference(2048,[(2048,[(0,2**(j%5-5))]) for j in range(1,43)])
    (build/'seek-expected').write_bytes(struct.pack('<'+'f'*len(x),*x))
    (build/'seek-gap').write_bytes(b''.join(mono(j) for j in range(1,15) if j not in (5,6)))
    (build/'seek-dual').write_bytes(b''.join(wrap(dual(j,j%2)[0]) for j in range(20)))
    (build/'seek-direct').write_bytes(b''.join(wrap(sample(2,1,j)[0]) for j in range(20)))
    (build/'seek-coded').write_bytes(b''.join(wrap(produce(3,1,0,1,j)[0]) for j in range(20)))

if __name__=='__main__':
    # A zero sequence counter denotes a splice. A fresh synthesis bank
    # starts at that point even when the coefficient is unchanged.
    prefix=b''.join(mono(i) for i in (1,2,3))
    suffix=b''.join(mono(i) for i in range(6))
    (build/'splice').write_bytes(prefix+suffix)
    y=reference(2048,[(2048,[(0,2**(j%5-5))]) for j in range(6)])
    (build/'splice-expected').write_bytes(struct.pack('<'+'f'*len(y),*y))
    def counter(packet,i):
        word=int.from_bytes(packet[4:6],'big')
        return packet[:4]+struct.pack('>H',(word&0xc00f)|(i<<4))+packet[6:]
    left=mono(1,3)+mono(2,3)
    right=mono(0,3)+mono(4,3)+mono(5,3)
    (build/'splice-fractional').write_bytes(left+right)
    (build/'splice-phase').write_bytes(counter(right,3))
    def dependent(i):
        raw=bytearray(mono(i))
        for pos in (18,41):
            assert raw[4+pos//8] & (128>>(pos%8))
            raw[4+pos//8]^=128>>(pos%8)
        return bytes(raw)
    (build/'leading-dependents').write_bytes(dependent(1)+dependent(2)+b''.join(mono(j) for j in range(3,9)))

if __name__=='__main__':
    # Legacy mono with 64 explicitly sized streams. The first has
    # payload, the other 63 are empty. A large TOC exercises lazy I/O.
    packet = mono(1,3)[4:]
    # 21 fixed and 26 presentation bits, 14 size bits then byte padding.
    raw = bits(int.from_bytes(packet[:8],'big'),64)
    assert raw[47:50]=='011' and int(raw[50:61],2)==len(packet)-8
    count = '00' + '101101000'  # 4 + variable_bits(2) = 64
    toc = octets(raw[:47]+count+raw[50:61]+'0'*(63*11))
    assert len(toc)==96
    (build/'seek-long-toc').write_bytes(wrap(toc+packet[8:]))
