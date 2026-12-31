"""Write A-SPX payloads with flat level, a one-step time change and explicit masks."""
from rates import bits,octets,build
from itertools import product
import json,struct
t=json.loads((build/'tables.json').read_text())

def code(noise,pan,coarse,way,value):
    kind='NOISE' if noise else 'ENV'
    mode='BALANCE' if pan else 'LEVEL'
    step='' if noise else ('_30' if coarse else '_15')
    name=f'ASPX_HCB_{kind}_{mode}{step}_{way}'
    widths=t[name+'_LEN']
    index=value+(len(widths)//2 if way!='F0' else 0)
    return bits(t[name+'_CW'][index],widths[index])

def packet(cls,res,style,n,coarse,mask):
    pair=style!=0
    joint=style==2
    slots=n//(128 if n>=1536 else 64)
    w=1 if slots<=8 else 2
    bands=5
    prefix=['0','10','110','111'][cls]
    border=bits(1,2)+bits(1,w)+bits(0,w)
    env=[2,2,2,3][cls]
    if cls==0:
        frame=prefix+'01'+('1' if not res else '')
        borders=[0,(slots+1)//2,slots]
        high=[int(res!=1)]*2
    else:
        frame=prefix+border*(2 if cls==3 else 1)+bits(2,3 if cls==3 else 2)
        if res==0:
            frame+='101'[:env]
        borders=([0,slots-1,slots+1] if cls==1 else [1,3,slots] if cls==2 else [1,3,slots-1,slots+1])
        high=[int([i%2==0,False,(i==0 and slots>8) or (b-a)>slots/6+3.25,True][res])
              for i,(a,b) in enumerate(zip(borders,borders[1:]))]
    packet='001'+frame
    if pair:
        packet+=('1' if joint else '0'+frame)
    packet+=('0'+'1'*(env-1)+'01')*(1+pair)
    packet+='0110'*(1+(style==1))
    packet+=('110001' if mask else '0')*(1+pair)
    if mask:
        packet+=('11010100' if pair else '101010')
        packet+=('11' if pair else '1')+'01'+'0'*(slots-2)
    else:
        packet+='00'
    for noise in (False,True):
        for c in range(1+pair):
            pan=c and joint
            start=(6 if pan else 4) if noise else (6 if coarse else 12)
            for i in range(2 if noise else env):
                width=2 if noise else (bands if high[i] else 3)
                def word(way,val):
                    return code(noise,pan,coarse,way,val)
                if not i:
                    packet+=word('F0',start)+word('DF',0)*(width-1)
                else:
                    packet+=word('DT',0 if pan else -1 if noise else 1)*width
    return packet,borders,high

if __name__=='__main__':
    total=0
    with (build/'aspx-cases').open('wb') as f:
        for cls,res,style,n,coarse in product(range(4),range(4),range(3),(384,512,768,960,1024,1536,1920,2048),range(2)):
            if not cls and res==2 and n in (384,512):
                continue
            mask=(total//3)%2
            packetdata,borders,high=packet(cls,res,style,n,coarse,mask)
            f.write(struct.pack('<6BHH',cls,res,style,coarse,mask,len(high),n,len(packetdata)))
            f.write(bytes(borders+high))
            f.write(octets(packetdata))
            total+=1
    print('Wrote',total,'A-SPX examples')

    # Four low-resolution and one high-resolution envelope, followed by
    # a dependent mono interval, starting at a non-byte-aligned bit offset.
    with (build/'aspx-follow').open('wb') as f:
        for count in (4,1):
            payload='10101'+'0010'+bits(2 if count==4 else 0,2)+'1'
            payload+='0'*(count+(1 if count==1 else 2))+'0000000'
            for noise in (False,True):
                for i in range((1 if count==1 else 2) if noise else count):
                    def w(way,x):
                        return code(noise,False,count==4,way,x)
                    payload+=w('F0',7 if noise else 10)+w('DF',0)*(1 if noise else 4)
            f.write(struct.pack('<H',len(payload))+octets(payload))
        payload='10101'+'0000'+'11'+'0000000'
        payload+=code(False,False,False,'DT',-2)*3+code(True,False,False,'DT',1)*2
        f.write(struct.pack('<H',len(payload))+octets(payload))
    # Class changes with and without actual overhang.
    with (build/'aspx-transition').open('wb') as f:
        a=packet(1,3,0,2048,False,False)[0]
        b=packet(0,3,0,2048,False,False)[0][3:]
        for item in (a[:5]+'00'+a[7:],a,b):
            f.write(struct.pack('<H',len(item)))
            f.write(octets(item))
    # One stereo channel crosses the frame boundary. The other stays fixed.
    with (build/'aspx-staggered').open('wb') as f:
        for n in (384,512,768,960,1024,1536,1920,2048):
            fixed=packet(0,3,1,n,False,False)[0]
            for left in (False,True):
                for offset in (1,2,3):
                    for i in (0,1):
                        width=1 if n<768 else 2
                        edge=bits(1,width)+bits(0,width)+'10'
                        variable='110'+edge if i else '10'+bits(offset,2)+edge
                        l,r=(variable,'001') if left else ('001',variable)
                        data=('' if i else '001')+l+'0'+r+fixed[10:]
                        f.write(struct.pack('<H',len(data))+octets(data))
