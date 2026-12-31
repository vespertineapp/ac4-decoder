"""Generate the spectral portions of extended elements, stopping at A-SPX."""
from channels import Element,bits,build,octets,pair
import struct

def generate(mode,tool,cfg):
    e=Element()
    immersive=11<=mode<=14
    width=1 if mode in (0,2,15) else 3 if mode in (3,4) or immersive else 2
    e.payload='1' if immersive and tool==4 else bits(tool,width)
    e.payload+='101101101101001'
    if tool==2:
        e.payload+='011010'
    elif tool==3:
        e.payload+='100'
    elif tool==4 and not immersive:
        e.payload+='1110'
    low=[e.mono(True)] if mode in (4,6,8,10,12,14) else []
    n=0
    if mode<=2:
        n=(1,2,3)[mode] if tool==1 else 1
    elif mode<=4:
        n={1:5,2:3,3:3,4:2}[tool]
    elif mode<=10 and tool>1 or immersive and tool==4:
        n=5
    if n:
        e.payload+=('1' if n>1 else '')+'01'
    def residual(x,source):
        e.payload+='00001'+'1010'
        for i in range(2):
            y=e.source()
            a=x[source+i]
            x[source+i]=a+y
            x.append(a-y)
    if mode==0:
        x=[e.mono()]
    elif mode==1:
        if tool==3:
            x=[e.mono(),0]
        elif tool==2:
            e.payload+='11'+'000001'+'000001'+'10' if cfg else '0010000010100001'
            a,b=e.source(),e.source()
            x=[a+b,a-b] if cfg else [a,b]
        else:
            x=e.group(2)
    elif mode==2:
        e.payload+=str(cfg)
        x=e.group(3) if cfg else e.group(2)+[e.mono()]
    elif mode==15:
        x=[e.mono(True),e.mono(True)]
        for _ in range(11):
            x+=e.group(2)
    elif mode<=4 and tool>=2:
        if tool==4:
            x=e.group(2)+[0,0,0]
        else:
            e.payload+=str(cfg)
            x=e.group(3) if cfg else e.group(2)+[0]
            if tool==2:
                residual(x,0)
            else:
                x+=[0,0]
            if not cfg:
                x[2]=e.mono()
    else:
        e.payload+=bits(cfg,2)
        if cfg==0:
            e.payload+='0'
            x=e.group(2)+[0]+e.group(2)
        elif cfg==1:
            x=e.group(3)+e.group(2)
        elif cfg==2:
            x=e.group(4)
            x.insert(2,0)
        else:
            x=e.group(5)
        if immersive and cfg%2==0:
            x[2]=e.mono()
        if mode>=5:
            if tool==1 or immersive and tool!=4:
                e.payload+='0'
                x+=e.group(2)
            elif tool==2:
                residual(x,0 if mode in (7,8,9,10) else 3)
            else:
                x+=[0,0]
        if not immersive and cfg%2==0:
            x[2]=e.mono()
        if immersive:
            x+=[0]*(6 if mode>=13 else 4)
    return e.payload,x+low,n

with (build/'extended-cores').open('wb') as f:
    total=0
    for mode in range(16):
        last=1 if mode in (0,2,15) else 4 if mode in (3,4) or mode>=11 else 3
        for tool in range(1,last+1):
            configs=1 if mode in (0,15) else 2 if mode<=2 or mode<=4 and tool!=1 else 4
            for cfg in range(configs):
                payload,x,n=generate(mode,tool,cfg)
                f.write(struct.pack('<BBBBH',mode,tool,len(x),n,len(payload)))
                f.write(octets(payload))
                f.write(struct.pack('<'+'d'*len(x),*x))
                total+=1
print('Generated',total,'extended channel cores')
