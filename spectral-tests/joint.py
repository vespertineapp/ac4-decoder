"""A-JCC independent assignments for both 7.X.4 core modes and wide layouts."""
from rates import build,bits,octets
from coupling import tables,code
from itertools import product
import struct

def packet(kind,coarse,transient,second,delta,n=7):
    wide=kind==2
    times='10'+'00000' if transient else '00'
    if second:
        times=times[0]+'1'+times[2:]+('00011' if transient else '')
    s=bits(int(not delta),1)+'11'+('' if wide else str(kind))+str(coarse)*2+times*(4 if wide else 2)
    fields=[]
    if not wide:
        fields=[('ALPHA',8 if coarse else 16)]*2+[('BETA',0)]*2
    units=4 if wide else 2
    fields+=([('DRY',4 if coarse else 8),('DRY',5 if coarse else 10)]*units)
    fields+=[('WET',10 if coarse else 20)]*3*units
    for name,value in fields:
        def word(role,v):
            if name in ('ALPHA','BETA'):
                return code(name,coarse,role,v)
            key='AJCC_HCB_'+name+('_COARSE_' if coarse else '_FINE_')+role
            width=tables[key+'_LEN']
            index=v+(0 if role=='F0' else len(width)//2)
            return bits(tables[key+'_CW'][index],width[index])
        sequence=word('F0',value)+word('DF',0)*(n-1)
        s+=('0' if delta else '')+sequence
        if second:
            s+=('1'+word('DT',0)*n) if delta else sequence
    return s

if __name__=='__main__':
    with (build/'joint-cases').open('wb') as f:
        for kind,q,steep,two,delta in product(range(3),range(2),range(2),range(2),range(2)):
            p=packet(kind,q,steep,two,delta)
            f.write(struct.pack('<BBBH',kind,steep,two,len(p)))
            f.write(octets(p))
