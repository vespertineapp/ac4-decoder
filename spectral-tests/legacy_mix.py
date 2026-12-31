"""Version 0 dialogue and associated audio. Compute each contribution separately."""
from rates import bits,octets,build,struct,reference
from channels import Element,fixture

def frame(mode,cfg,angle,seq,different):
    if mode==1:
        e=Element()
        e.payload='00'
        lines=e.group(2)
        audio=e.payload
    else:
        audio,lines=fixture(mode,1)
    def element(payload,norm,extra):
        blob=octets(payload)
        return struct.pack('>H',len(blob)*2)+blob+octets(bits(norm,7)+'0'+extra+'00'+bits(2,7)+'0000')
    items=[element(audio,96,'')]
    modes=[{1:'10',4:'1110'}[mode]]
    if cfg in (0,3):
        e=Element()
        e.payload='0'
        lines.append(e.mono())
        # The pan and positive gain limit are transmitted just once.
        control='1011'+bits(angle,8) if seq==0 else '00'
        items.append(element(e.payload,104 if different else 96,control))
        modes.append('0')
    if cfg in (2,3):
        e=Element()
        e.payload='0'
        e.index=1
        lines.append(e.mono())
        scale='1'+bits(10,8)+'1'+bits(20,8)+'1'+bits(30,8) if not seq else '000'
        items.append(element(e.payload,108,scale+bits(20,8)))
        modes.append('0')
    prefix='00'+bits(seq,10)+'011101'+str(int(not seq))+'10'
    pres='0'+bits(cfg,3)+'0'*16
    for i,m in enumerate(modes):
        pres+=m+'000'+str(int(not seq))+bits(i,2)
    sizes=bits(len(items),2)+''.join(bits(len(x),11) for x in items)
    return octets(prefix+pres+'00'+sizes)+b''.join(items),lines

if __name__=='__main__':
    with (build/'legacy-mix').open('wb') as f:
        for mode in (1,4):
            for cfg in (0,2,3):
                for angle in (220,0,20):
                    for different in (0,1):
                        for i in range(5):
                            raw,lines=frame(mode,cfg,angle,i,different)
                            f.write(struct.pack('<H',len(raw))+raw)
                        f.write(struct.pack('<'+'d'*len(lines),*lines))
        unit=reference(2048,[(2048,[(0,1)])]*5)
        f.write(struct.pack('<'+'d'*len(unit),*unit))
