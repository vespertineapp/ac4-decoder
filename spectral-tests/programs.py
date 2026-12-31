"""Two presentations with independent IDs, optional pre-rendering and swapped TOC order."""
from rates import bits,octets,build,struct,reference
from channels import Element,fixture

def dual(seq,reverse=False,duplicate=False,immersive=True):
    def presentation(index):
        ident=1 if duplicate else index+1
        return ('1100111'+bits(ident,2)+'0'+'0'*11+bits(index,3)
                +str(int(immersive and not index))+'001'+bits(index+1,2))
    def audio(payload):
        blob=octets(payload)
        return struct.pack('>H',2*len(blob))+blob+octets('0000'+bits(1,7)+'000')
    prefix='10'+bits(seq,10)+'01110110100000'
    body=presentation(int(reverse))+presentation(int(not reverse))
    groups='101110001000'+'10111110001110000'
    e=Element()
    e.payload='00'
    left=e.group(2)
    bed,right=fixture(4,1)
    one=octets('10000000'+('10' if immersive else '00')+'000000'+bits(96,7)+'0'*15)
    two=octets('0'+bits(104,7)+'0'*17)
    parts=[audio(e.payload),one,two,audio(bed)]
    lengths='00000'+''.join(bits(len(x),11) for x in parts)
    return octets(prefix+body+groups+lengths)+b''.join(parts),left,right

if __name__=='__main__':
    with (build/'dual').open('wb') as f:
        for i in range(7):
            frame,l,r=dual(i,i%2,i==6,i!=5)
            f.write(struct.pack('<H',len(frame))+frame)
        for x in l+r:
            y=reference(2048,[(2048,[(0,x)])]*6)
            f.write(struct.pack('<'+'f'*len(y),*y))
