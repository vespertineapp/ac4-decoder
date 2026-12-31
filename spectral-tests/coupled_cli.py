"""Joined A-SPX and A-CPL frames, with prescribed outputs for full stereo."""
from rates import bits,octets,huff,build,struct
from coupling import acpl
from joint import packet as joint_packet
from aspx import packet

def payload(mode,seq,tool=3,center=False,core=False,kind=0,program=b'\0',audio_info=bytes(3)):
    config='0'+'101'+'10'+'0'+'100'+'11'+'1'+'11'
    width=2 if mode==1 or 5<=mode<=10 else 3
    audio=(bits(tool,width) if tool!=4 else "1")+config+('000' if tool==3 else '000000' if tool==2 else '')
    def source(active):
        return ('000100000'+huff(121+67)+bits(140,8)+'0') if active else bits(90,8)+'0'
    def mono(active=False):
        return '01'+bits(int(active),6)+source(active)
    def pair(active=False):
        return '11'+bits(int(active),6)+'00'+source(active)*2
    if mode in (4,6,8,10,12,14):
        audio+=('001'+source(True) if core else '000'+source(False))
    if mode==1:
        audio+='00'+mono(True)
        groups=[0]
    elif mode<=4:
        audio+='100'+'0'+pair()+mono()
        groups=[1,0]
    elif mode<=10 or tool==4:
        audio+='100'+'000'+pair(center)*2+mono(center)
        groups=[1,1,0]
    else:
        audio+='000'+pair(center)*2+mono(center)+'0'+pair(center)
        groups=([1,1,0]+[1]*(4 if mode>=13 else 3)) if tool==1 else [1,1,1,0]
    for group in groups:
        piece,_,_=packet(0,3,group,2048,False,False)
        if group:
            audio+=piece[:29]+'11'+'1'*16+piece[30:]
        else:
            audio+=piece[:16]+'1'+'1'*16+piece[17:]
    runs=1 if mode==1 else 2 if mode<=10 else 4 if mode<=12 else 6
    ctl=acpl(15,False,1,0,False,False)
    if tool in (1,2):
        audio+=pair()*2+'00'*4
        if mode>=13:
            audio+=pair()+'00'*2
    if tool==2:
        ctl=acpl(15,False,1,0,False,True)
    if tool==4:
        audio+=joint_packet(2 if mode>=13 else kind if core else seq%2,0,1,0,0)
    elif tool!=1:
        audio+=(ctl[:2]+'00000'+ctl[7:])*runs
    if tool==0:
        from channels import fixture
        audio,_=fixture(mode,1)
    unit=octets(audio)
    sub=struct.pack('>H',len(unit)*2)+unit+audio_info
    prefix='10'+bits(seq,10)+'01'+'1101'+'110'+'0'
    presentation='1'+'10'+'011'+'0'+'0'*10+'0'+'000'+'00'+'01'+'01'
    ch='10' if mode==1 else bits(mode+10,4) if mode<=4 else bits(mode+115,7) if mode<=10 else (
        bits(241+mode,8) if mode<=12 else bits(495+mode,9))+'1111'
    group='1011'+ch+'00'+('0' if 7<=mode<=10 else '')+'1000'
    sizes='10'+bits(len(sub),11)+bits(len(program),11)
    raw=octets(prefix+presentation+group+sizes)+sub+program
    return struct.pack('>HH',0xac40,len(raw))+raw
