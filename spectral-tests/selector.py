"""Three dialogue sources in a 5.1 presentation. Test each pair before rematrixing."""
from channels import fixture
from rates import build,octets,bits,struct,reference

def write(seq,modern,selector):
    main,lines=fixture(4,1)
    dialogue,matrix=fixture(2,1,8)
    if selector:
        # sf_data indices carry 2**(index-5) before joint synthesis.
        chosen=[2**(i-5) for i in range(3) if i+1!=selector]
        lines[2]+=chosen[0]
        lines[0]+=chosen[1]
    else:
        for i in range(3):
            lines[i]+=matrix[i]
    def element(data,dialog):
        blob=octets(data)
        pan='01'+bits(0,8)+bits(220,8)+bits(selector,2) if selector and (not seq or modern) else '00'
        head='0'+str(int(dialog)) if modern else bits(96,7)+'0'
        md=head+(pan if dialog else '')+'00'+bits(1 if modern else 2,7)+'0'*(3 if modern else 4)
        return struct.pack('>H',len(blob)*2)+blob+octets(md)
    pieces=[element(main,False),element(dialogue,True)]
    if modern:
        prefix='10'+bits(seq,10)+'0111011100'
        pres='0000100110'+'0'*10+'00000001000110'
        groups='10111110001000'+'10111100001010'
        pieces.append(octets('0'+bits(96,7)+'0'*17))
        lines=[x*.5 for x in lines]
    else:
        prefix='00'+bits(seq,10)+'011101'+str(int(not seq))+'10'
        pres='0'*20
        groups=''.join(x+'000'+str(int(not seq))+bits(i,2) for i,x in enumerate(('1110','1100')))
        groups+='00'
    sizes=bits(len(pieces),2)+''.join(bits(len(x),11) for x in pieces)
    return octets(prefix+pres+groups+sizes)+b''.join(pieces),lines

with (build/'dialogue-selector').open('wb') as f:
    wave=reference(2048,[(2048,[(0,1)])]*5)
    f.write(struct.pack('<10240d',*wave))
    for modern in (False,True):
        for selector in range(4):
            for seq in range(5):
                raw,lines=write(seq,modern,selector)
                f.write(struct.pack('<H',len(raw))+raw)
            f.write(struct.pack('<6d',*lines))

# Change which one of the three tracks is omitted on successive frames.
with (build/'selector-changes').open('wb') as f:
    f.write(struct.pack('<10240d',*wave))
    for seq,selector in enumerate((1,2,3,1,2)):
        raw,lines=write(seq,True,selector)
        f.write(struct.pack('<H',len(raw))+raw+struct.pack('<6d',*lines))
