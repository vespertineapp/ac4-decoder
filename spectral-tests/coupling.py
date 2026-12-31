"""Generate steep and smooth A-CPL data with known matrix coefficients."""
from rates import build,octets,bits
from itertools import product
import json,struct
tables=json.loads((build/'tables.json').read_text())
def code(kind,coarse,direction,value):
    group='ACPL_HCB_'+kind+('_COARSE_' if coarse else '_FINE_')+direction
    width=tables[group+'_LEN']
    index=value+(len(width)//2 if direction!='F0' or kind=='GAMMA' else 0)
    return bits(tables[group+'_CW'][index],width[index])

def acpl(n,coarse,steep,two,pair,partial):
    payload=str(steep)+str(two)
    if steep:
        payload+=bits(2,5)+(bits(10,5) if two else '')
    params=[('ALPHA',4 if coarse else 8),('BETA',0)]
    if pair:
        params=[params[0],('ALPHA',12 if coarse else 24),params[1],params[1],('BETA3',0)]
        params+=[('GAMMA',v) for v in (3,-1,0,2,4,1)]
    for kind,value in params:
        q=not coarse if kind=='GAMMA' else coarse
        payload+='0'+code(kind,q,'F0',value)+code(kind,q,'DF',0)*(n-1-partial)
        if two:
            dx=1 if kind=='ALPHA' else 0
            payload+='1'+code(kind,q,'DT',dx)*(n-partial)
    return payload
if __name__=='__main__':
    count=0
    with (build/'couple-cases').open('wb') as f:
        for band,coarse,steep,two,kind in product(range(4),range(2),range(2),range(2),range(3)):
            width=(15,12,9,7)[band]
            payload=acpl(width,coarse,steep,two,kind==2,kind==1)
            f.write(struct.pack('<BBBBBH',band,coarse,steep,two,kind,len(payload)))
            f.write(octets(payload))
            count+=1
    print('Wrote',count,'coupling payloads')
