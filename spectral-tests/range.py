"""Exact interval arithmetic writer using unlimited-precision endpoints."""
import json
from pathlib import Path
from rates import bits,octets,build

tables = json.loads((build/'tables.json').read_text())

class Writer:
    def __init__(self):
        self.low,self.high,self.precision = 0,2**29,30

    def interval(self,a,b):
        assert 0<=a<b<=32768
        count = (self.high-self.low)//32768
        if b!=32768:
            self.high = self.low+count*b
        self.low += count*a
        k = max(0,29-(self.high-self.low-1).bit_length()+1)
        while k and (self.high-self.low)*2**(k-1)>2**28:
            k -= 1
        self.precision += k
        self.low *= 2**k
        self.high *= 2**k
        assert 2**28 < self.high-self.low <= 2**29

    def encode(self,table,index):
        row = tables[table]
        self.interval(row[index],row[index+1])

    def prefix(self):
        for length in range(1,self.precision+1):
            size = 2**(self.precision-length)
            first = -(-self.low//size)
            if (first+1)*size<=self.high:
                return bits(first,length)
        raise ValueError('empty interval')

if __name__=='__main__':
    data = ''
    for n in [1,11,31,32,43,93,129]:
        writer = Writer()
        for i in range(n):
            writer.encode('ENVELOPE_CDF_LUT' if i%2 else 'PREDICTOR_GAIN_CDF_LUT',(i*7+n)%32)
        prefix = writer.prefix()
        data += bits(n,8)+bits(len(prefix),16)+prefix+'1010111'
    (build/'range-test').write_bytes(octets(data))
