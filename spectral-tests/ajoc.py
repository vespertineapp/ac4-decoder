"""Synthetic A-JOC parameter sets, independent of file measurements."""
from rates import bits,build,octets,struct
import json
from itertools import product
t=json.loads((build/'tables.json').read_text())
def symbol(wet,coarse,role,index):
    key='AJOC_HCB_'+('WET' if wet else 'DRY')+('_COARSE_' if coarse else '_FINE_')+role
    if role=='DT':
        index+=len(t[key+'_LEN'])//2
    return bits(t[key+'_CW'][index],t[key+'_LEN'][index])
def plane(wet,coarse,bands,value):
    return symbol(wet,coarse,'F0',(10 if wet else 25)*(1 if coarse else 2)+value)+symbol(wet,coarse,'DF',0)*(bands-1)
def generate(code,coarse,sparse,wet):
    n=max((build/'ajoc').read_bytes()[-512+code::8])+1
    # Two downmix signals, active and silent outputs, two data points.
    s=bits(wet,3)+'1'*wet+'10'+'10'+bits(0,5)+bits(3,6)+bits(6,5)+bits(9,6)
    s+=bits(code,3)+str(coarse)+str(sparse)
    if sparse: s+='10'+'1'*wet
    s+='1'
    for i in range(2):
        def emit(effect,change):
            if i: return '1'+symbol(effect,coarse,'DT',-change)*n
            return plane(effect,coarse,n,change)
        s+=emit(False,5)
        if not sparse: s+=emit(False,-2)
        if wet: s+=emit(True,2)
    # Dialogue on first output, coefficient one then zero.
    return s+'10'+'01'+'10'+'1111'+'0'
if __name__=='__main__':
    with (build/'ajoc-cases').open('wb') as f:
        for args in product(range(8),range(2),range(2),range(2)):
            s=generate(*args)
            f.write(struct.pack('<BBBBH',*args,len(s)))
            f.write(octets(s))
    with (build/'ajoc-changing').open('wb') as f:
        for d in (0,2,7,4,1,6,0,5,3):
            s=bits(d,3)+'1'*d+'11'
            if not f.tell():
                s+='01'+bits(0,5)+bits(31,6)
                s+='1110110'+'1110101'
                s+='1'+plane(False,0,1,1)+plane(False,0,1,2)
            else:
                s+='001'
            blob=octets(s+'00')
            f.write(bytes([len(blob)])+blob)
