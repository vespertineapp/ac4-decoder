"""Direct elements with a leading LFE before the full-band codec selector."""
from channels import fixture,Element
from rates import build,bits,octets,struct,reference
def sample(n,low,sequence,component=False):
    element=Element()
    data=''
    x=[]
    if low:
        x.append(element.mono(True))
        data=element.payload
    if n in (1,2):
        element=Element()
        element.payload='0'*n
        x.extend([element.mono()] if n==1 else element.group(2))
        data+=element.payload
    elif n:
        payload,lines=fixture(2 if n==3 else 3,1)
        data+=payload
        x+=lines
    sub=octets(data)
    sub=struct.pack('>H',len(sub)*2)+sub+octets('0000'+bits(1,7)+'000')
    prefix='10'+bits(sequence,10)+'0111011100'
    presentation='1100110'+'0'*10+'0000000101'
    md='010001'+bits(0,6)+'01'+'010'*low
    for j in range(n):
        md+='01'+bits(31+j+sequence,6)+bits(15,6)+'10000'+'110'
    side=octets(md)
    group='101011100'+bits(n if n<4 else 4,3)+'1'+str(low)+'001000'
    if component: return sub,group[8:-6],x,side
    sizes='11'+bits(len(sub),11)+bits(1,11)+bits(len(side),11)
    return octets(prefix+presentation+group+sizes)+sub+b'\0'+side,x
if __name__=='__main__':
    unit=reference(2048,[(2048,[(0,1)])]*3)
    with (build/'direct').open('wb') as f:
        for n in (0,1,2,3,5):
            for bass in range(int(n==0),2):
                for i in range(3):
                    raw,scale=sample(n,bass,i)
                    f.write(struct.pack('<H',len(raw)))
                    f.write(raw)
                f.write(struct.pack('<BB',len(scale),bass))
                f.write(struct.pack('<'+'d'*len(scale),*scale))
        f.write(struct.pack('<'+'d'*len(unit),*unit))
