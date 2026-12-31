"""Separate waveform signals are enhancement inputs, never independent mix channels."""
import json
from rates import bits,octets,build,struct,reference
from channels import Element,fixture

tables=json.loads((build/'tables.json').read_text())
def code(name,book,index):
    stem=f'DE_HCB_{name}_{book}'
    return bits(tables[stem+'_CW'][index],tables[stem+'_LEN'][index])
def block(modern,associated,mask,cross,share,j,dynamics=False):
    mode=4
    signal,lines=fixture(mode,0)
    count=mask.bit_count()
    de='1'+bits(2+cross,2)+'01'+bits(mask,3)
    if cross: de+='00000'*(count-1)
    elif count==2: de+='0'
    de+=code('ABS',cross,25 if cross else 5)
    de+=code('DIFF',cross,60 if cross else 31)*(8*count-1)+bits(share,5)
    drc=('1'+'000'+'001'+'000'+'00'+'000'+bits(9,6)+'0'+'00'+bits(58,7)) if dynamics else '0'
    def packet(audio,fields='0',assoc=False):
        stream=octets(audio)
        head='0000' if modern else bits(96,7)+'0'+('000'+bits(20,8) if assoc else '')+'00'
        if not modern: fields=drc+fields
        data=octets(head+bits(len(fields),7)+'0'+fields+'0')
        return struct.pack('>H',len(stream)*2)+stream+data
    items=[packet(signal,de)]
    modes=['1110']
    if cross or count==1:
        e=Element()
        e.payload='0'
        e.index=3
        signals=[e.mono()]
        items.append(packet(e.payload))
        modes.append('0')
    elif count==2:
        e=Element()
        e.payload='00'
        signals=e.group(2)
        items.append(packet(e.payload))
        modes.append('10')
    else:
        more,signals=fixture(2,1)
        items.append(packet(more))
        modes.append('1100')
    if associated:
        e=Element()
        e.payload='0'
        lines[1]+=e.mono()*(10**(-6/20) if modern else 1)
        items.append(packet(e.payload,assoc=True))
        modes.append('0')
    header=('10' if modern else '00')+bits(j,10)+'011101110'+'0'*modern
    header+='0'+bits(4 if associated else 1,3)
    if modern:
        header+='100110'+'0'*12+''.join(bits(i,3) for i in range(len(items)))+'0001'
        header+='11000' if associated else '10'
        header+=''.join('1011'+m+'001'+bits(i,2)+'0' for i,m in enumerate(modes))
        assoc='10001'+bits(20,8) if associated else '0'
        gains='10'+bits(0,6)+bits(24,6) if associated else ''
        items.append(octets('0'+bits(96,7)+'0'+bits(len(drc),5)+'0'+drc+gains+assoc+'000'))
    else:
        header+='0'*16+''.join(m+'0001'+bits(i,2) for i,m in enumerate(modes))+'00'
    sizes=('00000' if len(items)==4 else bits(len(items),2))+''.join(bits(len(item),11) for item in items)
    wet=lines[:]
    targets=[i for i in range(3) if mask&(4>>i)]
    s=share/31
    extra=10**.3-1
    if cross:
        wet[targets[-1]]+=extra*(signals[0]*s-.5*(1-s)*sum(lines[i] for i in targets))
    else:
        for c,wave in zip(targets,signals,strict=True):
            wet[c]+=extra*(wave*s+.5*(1-s)*lines[c])
    if modern:
        lines=[x/len(modes) for x in lines]
        wet=[x/len(modes) for x in wet]
    return octets(header+sizes)+b''.join(items),lines,wet

if __name__=='__main__':
    with (build/'hybrid').open('wb') as f:
        for modern in (0,1):
            for associated in (0,1):
                for mask,cross,share in ((1,0,31),(5,0,31),(7,0,31),(5,1,31),(1,0,15),(5,1,12)):
                    for j in range(5):
                        packet,dry,wet=block(modern,associated,mask,cross,share,j)
                        f.write(struct.pack('<H',len(packet))+packet)
                    f.write(struct.pack('<12d',*dry,*wet))
        wave=reference(2048,[(2048,[(0,1)])]*5)
        f.write(struct.pack('<10240d',*wave))

    with (build/'hybrid-drc').open('wb') as f:
        for modern in (0,1):
            for associated in (0,1):
                for mask,cross,share in ((1,0,31),(7,0,31),(5,1,12)):
                    for j in range(5):
                        packet,dry,wet=block(modern,associated,mask,cross,share,j,True)
                        f.write(struct.pack('<H',len(packet))+packet)
                    f.write(struct.pack('<12d',*dry,*wet))
        f.write(struct.pack('<10240d',*wave))
