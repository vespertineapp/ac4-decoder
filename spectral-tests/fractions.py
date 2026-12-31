"""Split real syntax at changing byte boundaries including zero-sized fragments."""
from rates import bits,build,huff,octets,struct
from seek import wrap
from coded_objects import produce
from objects import sample

def split(rate,n,j,kind,change=None):
    if kind==0:
        large=rate<5 or (rate<10 and n==2) or n==4
        audio=octets('00'+('1000001' if large else '11000001')+'000100000'+huff(121+67)+bits(88,8)+'0')
        stream=struct.pack('>H',2*len(audio))+audio+octets('0000'+bits(1,7)+'000')
        group='10110001000'
        md=b''
    elif kind==1:
        raw=sample(1,1,j)[0]
        group='10101110000111001000'
        md=raw[-5:]
        stream=raw[13:-6]
    else:
        raw=produce(3,1,0,1,j)[0]
        group='10100110'+'0010'+'10'+'00001'+'001000'
        md=b''
        stream=raw[13:-1]
    chunks=[]
    for i in range(n):
        seq=j*n+i
        first=i==0
        prefix='10'+bits(seq,10)+'01'+bits(rate,4)+str(int(first))+'100'
        field=('0' if rate<=4 or rate in (7,8,9) else '')+('1' if n>1 else '0' if rate>=5 else '')
        if rate>=10 and n!=1: field+=str(int(n==4))
        pres='1100110'+field+'0'*10+'0000000101'
        def part(x):
            return x[len(x)*i//n:len(x)*(i+1)//n]
        pieces=[part(stream),b'\0' if first else b'']
        if md:pieces.append(part(md))
        sizes=bits(len(pieces),2)+''.join(bits(len(x),11) for x in pieces)
        route=group
        if i==n-1:
            if change=='mode': route=group[:4]+'10'+group[5:]
            if change=='index': route=group[:8]+'01'+group[10:]
            if change=='alternative': pres=pres[:-4]+'1'+pres[-3:]
            if change=='clock': route=group[:5]+'10'+group[6:]
            if change=='id': pres=pres[:6]+'1000'+pres[7:]
        chunks.append(wrap(octets(prefix+pres+route+sizes)+b''.join(pieces)))
    return b''.join(chunks)

if __name__=='__main__':
    for rate in range(5,13):
        for n in ((2,) if rate<10 else (2,4)):
            target=rate-5 if rate<10 else rate-(8 if n==4 else 3)
            for kind in range(3 if rate==7 else 1):
                for k,f in ((rate,n),(target,1)):
                    (build/f'frac-{k}-{f}-{kind}').write_bytes(b''.join(split(k,f,j,kind) for j in range(6)))

    for n in (2,4):
        for change in ('mode','index','alternative','clock','id'):
            (build/f'route-{n}-{change}').write_bytes(split(11,n,0,0,change))
