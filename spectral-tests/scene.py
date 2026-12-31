"""Independent test projections of each official array, before pack conversion."""
import json
from pathlib import Path
import math
matrices=json.loads(Path('.build/tables.json').read_bytes())
with open('.build/isf-test','w') as f:
    for code,name in enumerate(('3100','5300','7300','9500','7530','15951')):
        for layout,suffix in enumerate(('2','5','502','504','7','702','704','9','902','904')):
            rows=matrices['SR'+name+'_to_'+suffix]
            expected=[math.fsum((i-4)*v for i,v in enumerate(column)) for column in zip(*rows,strict=True)]
            print(code,layout,len(rows),len(expected),*expected,file=f)
