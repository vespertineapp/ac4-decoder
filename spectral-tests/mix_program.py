"""Main plus mono dialogue or associated audio at five pan settings."""
from rates import bits,octets,build,struct,reference
from channels import Element,fixture

def mix(seq,mode,associated,angle,tools='000000'):
    if mode==1:
        e=Element()
        e.payload='00'
        lines=e.group(2)
        main=e.payload
    else:
        main,lines=fixture(mode,1)
    e=Element()
    e.payload='0'
    value=e.mono()
    def element(audio,dialog):
        blob=octets(audio)
        metadata='0'+('101'+bits(angle,8) if dialog else '0')+'00'+bits(1,7)+'000'
        return struct.pack('>H',len(blob)*2)+blob+octets(metadata)
    prefix='10'+bits(seq,10)+'0111011100'
    pres='0'+bits(2 if associated else 0,3)+'100110'+'0'*10+'00'+'000001'+'000110'
    groups='1011'+('10' if mode==1 else '1110')+'001000'+'10110001010'
    sg='11' if seq else '10'+bits(24,6)+bits(12,6)
    assoc='11'+bits(10,8)+'01'+bits(20,8)+'1'+bits(angle,8) if associated else '0'
    program=octets('0'+bits(100,7)+'0'+tools+sg+assoc+'0'*10)
    items=[element(main,False),element(e.payload,not associated),program]
    sizes='11'+''.join(bits(len(x),11) for x in items)
    return octets(prefix+pres+groups+sizes)+b''.join(items),lines,value

if __name__=='__main__':
    with (build/'mix-program').open('wb') as f:
        for mode in (1,4):
            for assoc in (0,1):
                for angle in (0,10,20,120,220):
                    for i in range(5):
                        raw,lines,v=mix(i,mode,assoc,angle)
                        f.write(struct.pack('<H',len(raw))+raw)
                    f.write(struct.pack('<'+'d'*(len(lines)+1),*lines,v))
        unit=reference(2048,[(2048,[(0,1)])]*5)
        f.write(struct.pack('<'+'d'*len(unit),*unit))

    # Isolate the embedded program by muting the immersive main via group gain.
    with (build/'mix-rear').open('wb') as f:
        for mode in (0,5):
            for seq in range(5):
                e=Element()
                e.payload='0'
                value=e.mono()
                main,_=fixture(11,1)
                second,lines=fixture(5,1) if mode else (e.payload,[value])
                desc=('1111000' if mode else '0')
                prefix='10'+bits(seq,10)+'0111011100'
                pres='0010'+'100110'+'0'*10+'00'+'000001'+'000110'
                groups='1011111111001111'+'001000'+'1011'+desc+'001010'
                gains='10'+bits(63,6)+bits(0,6)
                program=octets('0'+bits(100,7)+'0'*7+gains+'1000'+('0' if mode else '1'+bits(150,8))+'0'*12)
                def sub(audio):
                    data=octets(audio)
                    return struct.pack('>H',len(data)*2)+data+octets('0000'+bits(1,7)+'000')
                items=[sub(main),sub(second),program]
                sizes='11'+''.join(bits(len(x),11) for x in items)
                raw=octets(prefix+pres+groups+sizes)+b''.join(items)
                f.write(struct.pack('<H',len(raw))+raw)
            values=lines[:5]+[0,0]+lines[5:]+[0,0] if mode else [0]*7+lines+[0]*3
            f.write(struct.pack('<11d',*values))
        f.write(struct.pack('<10240d',*unit))


if __name__=='__main__':
    import json
    tables=json.loads((build/'tables.json').read_text())
    def delta(d):
        return bits(tables['DRC_HCB_CW'][d+127],tables['DRC_HCB_LEN'][d+127])
    def variable(n,width):
        return (variable((n>>width)-1,width)[:-1]+'1' if n>>width else '')+bits(n%(1<<width),width)+'0'
    def field(payload,width,digit):
        n=len(payload)
        return bits(n%(1<<width),width)+('1'+variable(n>>width,digit) if n>>width else '0')+payload
    with (build/'mix-drc').open('wb') as f:
        unit=reference(2048,[(2048,[(0,1)])]*5)
        f.write(struct.pack('<10240d',*unit))
        for cfg in (1,2,3):
            # Program gains are -6 dB front, 0 centre and +6 surround.
            values='00'+bits(58,7)
            for c in range(3):
                for band in range(2**(cfg-1)):
                    for sub in range(8):
                        if c or band or sub:
                            values+=delta(0 if sub or band else 6)
            drc='1000001000'+bits(cfg,2)+'000'+field(values,6,2)
            for assoc in (False,True):
                for j in range(5):
                    raw,x,v=mix(j,4,assoc,20,field(drc,5,3))
                    f.write(struct.pack('<H',len(raw))+raw)
                f.write(struct.pack('<7d',*x,v))
    with (build/'mix-curve').open('wb') as f:
        f.write(struct.pack('<10240d',*unit))
        # A mode 1 curve with flat outer regions at +6 and -12 dB.
        curve=bits(2,4)+bits(3,4)+bits(6,4)+bits(3,5)+'0'+bits(12,5)+bits(5,6)+'01'
        drc='1000001001'+curve+'000100'
        for assoc in (False,True):
            for j in range(5):
                raw,x,v=mix(j,4,assoc,20,field(drc,5,3))
                f.write(struct.pack('<H',len(raw))+raw)
            f.write(struct.pack('<7d',*x,v))
