"""Channel beds with an independent low-frequency object or a coded layer."""
from rates import bits,build,octets,struct,reference
from objects import sample
from coded_objects import produce
from channels import fixture,Element
from layers import index
from math import sqrt

def bed(mode):
    if mode<2:
        e=Element()
        e.payload='0'*(mode+1)
        values=e.group(2) if mode else [e.mono()]
        return ('10' if mode else '0'),e.payload,values
    fields,levels=fixture(mode,1)
    if mode<11:
        return bits(mode+10,4) if mode<=4 else bits(mode+115,7)+'0'*(mode>=7),fields,levels
    if mode==15:
        return bits(510,9),fields,levels
    code=bits(mode+241,8) if mode<13 else bits(mode+495,9)
    for i in (0,1):
        x=levels[i]
        if mode<13:
            levels[i]=2*x
        else:
            levels[i],levels[i+11]=x-levels[i+11],x+levels[i+11]
    levels[2]*=2
    for i in range(3,7):
        a,b=levels[i],levels[i+4]
        levels[i],levels[i+4]=(a+b)*sqrt(2),(a-b)*sqrt(2)
    return code+'1111',fields,levels

def mixed(seq,mode,coded=False,pan=False):
    head,audio,values=bed(mode)
    md='0101'+bits(120,8)+'00' if pan else '0000'
    blob=octets(audio)
    channel=struct.pack('>H',2*len(blob))+blob+octets(md+bits(1,7)+'000')
    a='1011'+head+'001000'
    if coded:
        signal,h,x,low=produce(2,1,0,0,seq,component=True)
        b='10100'+h+'001010'
        parts=[channel,signal]
        values.extend([low,x*1.0009765625])
    else:
        signal,h,x,prop=sample(0,1,seq,component=True)
        b='10101110'+h+'001010'
        parts=[channel,signal,prop]
        values.extend(x)
    prefix='10'+bits(seq,10)+'0111011100'
    pres='0101100110'+'0'*14+'0000010001'+index(len(parts))
    gains='10'+bits(0,6)+bits(63 if coded else 0,6)
    parts.append(octets('0'+bits(96,7)+'0'*7+gains+'0'*14))
    sizes=('00000' if len(parts)==4 else '11')+''.join(bits(len(x),11) for x in parts)
    return octets(prefix+pres+a+b+sizes)+b''.join(parts),values

if __name__=='__main__':
    with (build/'bed-program').open('wb') as f:
        wave=reference(2048,[(2048,[(0,1)])]*5)
        f.write(struct.pack('<10240d',*wave))
        for k,mode in enumerate((0,1,3,4,5,6,7,8,9,10,11,12,13,14,15,0,4)):
            coded=k==16
            for j in range(5):
                raw,lines=mixed(j,mode,coded,k==15)
                f.write(struct.pack('<H',len(raw))+raw)
            f.write(struct.pack('<'+'d'*len(lines),*lines))

    # Each list is the order of our analytic test components. Work out
    # the expected union by physical name, separately from bitstream syntax.
    front='L R C S T'
    layouts=['C','L R','L R C']
    for pair in ('',' B D',' W X',' F G',' F G B D H I',' F G B D H I L R'):
        order=(front if len(layouts)<13 else 'A Z C S T')+pair
        layouts.extend((order,order+' LF'))
    layouts.append('LF LF2 L R C TC S T B D F G H I TS TT FC BC BL BR CB RB W X')
    layouts=[s.split() for s in layouts]
    with (build/'channel-unions').open('wb') as f:
        f.write(struct.pack('<2048d',*reference(2048,[(2048,[(0,1)])])))
        for a in range(16):
            for b in range(16):
                headers=''
                items=[]
                amplitudes={}
                for idx,mode in enumerate((a,b)):
                    head,audio,x=bed(mode)
                    blob=octets(audio)
                    headers+='1011'+head+'001'+bits(idx,2)+'0'
                    items.append(struct.pack('>H',2*len(blob))+blob+octets('0000'+bits(1,7)+'000'))
                    assert len(x)==len(layouts[mode])
                    for key,value in zip(layouts[mode],x):
                        amplitudes[key]=amplitudes.get(key,0)+value/2
                combined=set(amplitudes)
                target=next((i for i,names in enumerate(layouts) if combined<=set(names)),None)
                if {a,b}=={0,1}:
                    target=1
                    for k in ('L','R'): amplitudes[k]+=amplitudes['C']/sqrt(2)
                items.append(octets('0'+bits(96,7)+'0'*36))
                prefix='10'+bits(0,10)+'0111011100'
                pres='0010100110'+'0'*10+'00'+'000001'+'000110'
                sizes='11'+''.join(bits(len(x),11) for x in items)
                data=octets(prefix+pres+headers+sizes)+b''.join(items)
                expected=[] if target is None else [amplitudes.get(k,0.) for k in layouts[target]]
                f.write(struct.pack('<HB',len(data),len(expected))+data)
                f.write(struct.pack('<'+'d'*len(expected),*expected))

    # Use nonzero sentinels in nominally silent columns to catch leakage.
    # A single top pair denotes side heights regardless of its carrier.
    with (build/'channel-presence').open('wb') as f:
        f.write(struct.pack('<2048d',*reference(2048,[(2048,[(0,1)])])))
        for a in range(16):
            for b in range(16):
                mode=11+(a+b)%4
                headers=''
                items=[]
                levels=[0.]*mode
                sides=[0.,0.]
                for idx,flags in enumerate((a,b)):
                    head,audio,x=bed(mode)
                    blob=octets(audio)
                    headers+='1011'+head[:-4]+bits(flags,4)+'001'+bits(idx,2)+'0'
                    items.append(struct.pack('>H',2*len(blob))+blob+octets('0000'+bits(1,7)+'000'))
                    for col,amp in enumerate(x):
                        if col==2 and not flags&4: continue
                        if col in (7,8) and not flags&8: continue
                        if col in (5,6,9,10) and flags%4!=3:
                            if flags%4==1 and col in (5,6): sides[col-5]+=amp/2
                            if flags%4==2 and col in (9,10): sides[col-9]+=amp/2
                            continue
                        levels[col]+=amp/2
                pairs=max((0,1,1,2)[a%4],(0,1,1,2)[b%4])
                for j,v in enumerate(sides):
                    if pairs==2:
                        levels[5+j]+=v/sqrt(2)
                        levels[9+j]+=v/sqrt(2)
                    else: levels[5+j]+=v
                mask=(a|b)&12 | (0,1,3)[pairs]
                items.append(octets('0'+bits(96,7)+'0'*36))
                prefix='10'+bits(0,10)+'0111011100'
                pres='0010100110'+'0'*10+'00'+'000001'+'000110'
                sizes='11'+''.join(bits(len(x),11) for x in items)
                data=octets(prefix+pres+headers+sizes)+b''.join(items)
                f.write(struct.pack('<HBB',len(data),mode,mask)+data)
                f.write(struct.pack('<'+'d'*mode,*levels))

    with (build/'bed-core').open('wb') as f:
        f.write(struct.pack('<10240d',*wave))
        for mode in range(11,15):
            for j in range(5):
                raw,all_channels=mixed(j,mode)
                f.write(struct.pack('<H',len(raw))+raw)
            _,mid=fixture(mode,1)
            expected=[2*v for v in mid[:7]]
            if mode%2==0: expected.append(mid[-1])
            expected.append(all_channels[-1])
            f.write(struct.pack('<'+'d'*len(expected),*expected))

    # A reduced music bed with a second group. The latter may be a
    # conventional source or another independently coded immersive bed.
    with (build/'core-groups').open('wb') as f:
        f.write(struct.pack('<10240d',*wave))
        for a in range(11,15):
            for b in (0,1,2,3,4,11,12,13,14):
                low=a%2==0 or b in (4,12,14)
                levels=[0.]*(7+low)
                headers=''
                items=[]
                for idx,mode in enumerate((a,b)):
                    head,audio,x=bed(mode)
                    blob=octets(audio)
                    headers+='1011'+head+'001'+bits(idx,2)+'0'
                    items.append(struct.pack('>H',2*len(blob))+blob+octets('0000'+bits(1,7)+'000'))
                    if mode>=11:
                        _,mid=fixture(mode,1)
                        for i in range(7): levels[i]+=mid[i]
                    elif mode==0: levels[2]+=x[0]/2
                    else:
                        for i,v in enumerate(x[:5]): levels[i]+=v/2
                    if mode in (4,12,14): levels[-1]+=x[-1]/2
                drc='100000100000000'+bits(9,6)+'000'+bits(58,7)
                items.append(octets('0'+bits(96,7)+'0'+bits(len(drc),5)+'0'+drc+'0'*30))
                pres='0010100110'+'0'*10+'00'+'000001'+'000110'
                sizes='11'+''.join(bits(len(x),11) for x in items)
                for j in range(5):
                    prefix='10'+bits(j,10)+'0111011100'
                    raw=octets(prefix+pres+headers+sizes)+b''.join(items)
                    f.write(struct.pack('<H',len(raw))+raw)
                f.write(struct.pack('<'+'d'*len(levels),*levels))

    # One channel presentation, with each possible combination of the
    # presence fields. The routing query must work before reading audio.
    from seek import wrap
    for flags in range(16):
        mode=12 if flags==7 else 11+flags%4
        head,audio,_=bed(mode)
        payload=octets(audio)
        blob=struct.pack('>H',2*len(payload))+payload+octets('0000'+bits(1,7)+'000')
        meta=octets('0'+bits(96,7)+'0'*36)
        prefix='10'+bits(0,10)+'0111011100'
        pres='1100110'+'0'*10+'0000000101'
        group='1011'+head[:-4]+bits(flags,4)+'001000'
        sizes='10'+bits(len(blob),11)+bits(len(meta),11)
        (build/f'carrier-{flags}').write_bytes(wrap(octets(prefix+pres+group+sizes)+blob+meta))
