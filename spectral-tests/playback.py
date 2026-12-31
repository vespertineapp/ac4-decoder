"""Known constant gain controls on the same frequency coefficient in each channel."""
from channels import movie_frame
from rates import bits,octets,build,struct,reference
import json
tables=json.loads((build/'tables.json').read_text())
def code(key,i):
    name='DE_HCB_'+key+'_0'
    return bits(tables[name+'_CW'][i],tables[name+'_LEN'][i])
def generate():
    drc='1'+'000'+'001'+'000'+'00'+'000'+bits(9,6)+'0'+'00'+bits(58,7)
    de='1'+'00'+'01'+'001'+code('ABS',10)+code('DIFF',31)*7
    fields=drc+de
    metadata=octets(bits(96,7)+'000'+bits(len(fields),7)+'0'+fields+'0')
    with (build/'playback').open('wb') as f:
        for j in range(6):
            source,lines=movie_frame(4,j,0)
            raw=bytearray(source[4:-3]+metadata)
            old=int.from_bytes(source[4:12],'big')
            signal=f'{old:064b}'
            start=len('00'+bits(j,10)+'011101110'+'100000'+'0'*10+'1110'+'00'+'0100000110')
            signal=signal[:start]+bits(int(signal[start:start+10],2)+len(metadata)-3,10)+signal[start+10:]
            raw[:8]=int(signal,2).to_bytes(8,'big')
            f.write(struct.pack('<I',len(raw)))
            f.write(raw)
        for x in lines:
            y=reference(2048,[(2048,[(0,x)])]*6)
            f.write(struct.pack('<'+'f'*len(y),*y))
generate()

# Standalone S-CPL with distinct output corrections for 5.X.2, 5.X and LoRo.
from coupled_cli import payload
from channels import fixture
with (build/'core-programs').open('wb') as f:
    unit=reference(2048,[(2048,[(0,1)])]*5)
    f.write(struct.pack('<10240d',*unit))
    for mode in range(11,15):
        for seq in range(5):
            info=octets('0'+bits(96,7)+'0'*8+'0'*6+'1'+bits(3,5)+'1'+bits(27,5)+'1'+bits(15,5)+bits(3,5))
            frame=payload(mode,seq,0,program=info)[4:]
            f.write(struct.pack('<H',len(frame))+frame)
        _,levels=fixture(mode,1)
        data=[x*2 for x in levels[:7]]+([levels[-1]] if not mode%2 else [])
        f.write(struct.pack('<'+'d'*len(data),*data))
# Switch between primary and simulcast parameters on wide channel layouts.
with (build/'dialogue-core').open('wb') as f:
    unit=reference(2048,[(2048,[(0,1024)])]*5)
    f.write(struct.pack('<10240d',*unit))
    for mode in (11,12,13,14):
        for codec in (1,2,3,4):
            for index in range(5):
                data='10001100'+code('ABS',5)+code('DIFF',31)*7
                if mode>=13:
                    data+='1'+code('ABS',10)+code('DIFF',31)*7
                md=octets('0000'+bits(len(data),7)+'0'+data+'0')
                drc='1'+'000'+'001'+'000'+'00'+'000'+bits(9,6)+'0'+'00'+bits(58,7)
                info=octets('0'+bits(96,7)+'0'+bits(len(drc),5)+'0'+drc+'0'*13)
                packet=payload(mode,index,codec,True,True,program=info,audio_info=md)[4:]
                f.write(struct.pack('<H',len(packet))+packet)
