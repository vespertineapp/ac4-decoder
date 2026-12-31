"""A selected stereo description with an otherwise unspecified version 2 channel code."""
from rates import bits,octets,struct
from channels import Element

def description(ident=0,mask=1,mode=1):
    header=bits(1,3)+bits(2,7)+'1'+bits(13,4)+bits(2,9)+'0'*72
    p='111110001'+bits(ident,5)+'0'*19+'1'+bits(mode,5)+bits(mask,24)
    p+='00'+'101'+bits(1,8)+'000'+bits(1,24)+'00000'
    v1=octets(p)+bytes([64])
    return octets(header)+bytes([2,1,0,1,len(v1)])+v1

def packet(i):
    prefix='10'+bits(i,10)+'0111011100'
    pres='11100001000'+'0'*11+'000'+'000101'
    group='1011'+'1111001'+'001000'
    e=Element()
    e.payload='00'
    lines=e.group(2)
    audio=octets(e.payload)
    blob=struct.pack('>H',len(audio)*2)+audio+octets('0000'+bits(1,7)+'000')
    meta=octets('0'+bits(104,7)+'0'*17)
    return octets(prefix+pres+group+'10'+bits(len(blob),11)+bits(len(meta),11))+blob+meta,lines

def movie(config,audio):
    def words(*v): return struct.pack('>'+'I'*len(v),*v)
    def box(tag,*v):
        data=b''.join(v)
        return words(8+len(data))+tag.encode()+data
    ac=box('ac-4',words(0,1,0,0,0x20010,0,48000<<16),box('dac4',config))
    head=box('ftyp',words(0x69736f6d,0,0x69736f6d))
    payload=box('mdat',*audio)
    n=len(audio)
    stbl=box('stbl',box('stsd',words(0,1),ac),box('stsz',words(0,len(audio[0]),n)),
             box('stsc',words(0,1,1,n,1)),box('stco',words(0,1,len(head)+8)),box('stts',words(0,1,n,2048)))
    refs=box('dref',words(0,1),box('url ',words(1)))
    media=box('mdia',box('mdhd',words(0,0,0,48000,n*2048,0)),box('hdlr',words(0,0,0x736f756e,0,0,0,0)),
              box('minf',box('smhd',words(0,0)),box('dinf',refs),stbl))
    return head+payload+box('moov',box('trak',media))
