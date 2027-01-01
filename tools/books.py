"""Generate build-only numeric data from the pinned ETSI publications."""
import argparse
import hashlib
import io
import json
import math
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import urllib.request
import zipfile

SITE = 'https://www.etsi.org/deliver/etsi_ts/103100_103199/'
PART1 = '10319001/01.04.01_60/ts_10319001v010401p'
PART2 = '10319002/01.03.01_60/ts_10319002v010301p'
SOURCES = (
    (PART1+'0.zip', '8c827f84e568c2df541e4ac51a1d4cf81fdf2dc48e9aaefcadf608811f7e3ea4'),
    (PART2+'0.zip', '44105a06e9b3f075e8900476a135996bc8211c88bf5df52108fb10e8c7eef9c6'),
    (PART1+'.pdf', '25c868dae73bec515dd6be2522c87312e051cec62613948a3e32ce851e16297f'),
    (PART2+'.pdf', '0f6deedf99febab50aac23b4624992cd813ce27875199b6375b743b723641cf1'),
)
MEMBERS = (
    ('ts_103190_tables.c','5832889afb5828b567447f59c219c820baea5cf864c698833de0f9cc6249d483'),
    ('ts_103190_tables_part2.c','2ee628a25e61eeed1ead1fa94cf21eac314e3c2f312e5aac6130763b9926cb7e'),
)


def checked(stream, name, digest, limit):
    with stream:
        data = stream.read(limit+1)
    if len(data) > limit or hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f'{name} SHA-256 mismatch')
    return data


def load(offline, relative, digest):
    name = Path(relative).name
    if offline is not None:
        stream = (offline / name).open('rb')
    else:
        # The site refuses Python's default client name.
        request = urllib.request.Request(SITE+relative, headers={'User-Agent': 'vespertine-ac4-tables'})
        stream = urllib.request.urlopen(request, timeout=20)
    return checked(stream, name, digest, 3_000_000)


def arrays(archive, member, digest):
    with zipfile.ZipFile(io.BytesIO(archive)) as z:
        if z.namelist() != [member]:
            raise ValueError('unexpected attachment')
        text = checked(z.open(member), member, digest, 262144).decode('ascii')
    text = re.sub(r'/\*.*?\*/|//[^\n]*', '', text, flags=re.S)
    constants = dict(re.findall(r'#define\s+(\w+)\s+(\d+)', text))
    pattern = (r'^(?:const\s+)?(int32|int|float32|float|unsigned char|unsigned int)\s+'
               r'(\w+)((?:\[\w+\])+)\s*=\s*\{(.*?)\}\s*;')
    for kind, name, size, body in re.findall(pattern, text, re.M | re.S):
        dims = [int(constants.get(n,n)) for n in re.findall(r'\[(\w+)\]', size)]
        tokens = re.sub('[{}]', '', body).split(',')
        values = [float(s.removesuffix('f')) if kind.startswith('float') else int(s,0)
                  for token in tokens if (s := token.strip())]
        if len(values) != math.prod(dims) or not all(map(math.isfinite, values)):
            raise ValueError(name)
        if len(dims) == 2:
            values = [values[i:i+dims[1]] for i in range(0,len(values),dims[1])]
        yield name, values


def bands(pdf):
    # Annex B.4–B.6 each have two sets of columns, B.7 has one.
    text = subprocess.run(['pdftotext','-layout','-f','284','-l','287','-','-'],
                          input=pdf, stdout=subprocess.PIPE, timeout=15, check=True).stdout.decode()
    result = {}
    for number, section in enumerate(re.split(r'Table B\.[4-7]:',text)[1:],4):
        columns = 6 if number == 7 else 3
        rows = {}
        for line in section.splitlines():
            if len(line.split()) < columns+1 or not re.fullmatch(r'\s*\d+[\d \-]+',line):
                continue
            parts = [line] if columns == 6 else line.split(' - ',1)
            for part in parts:
                index, rest = part.strip().split(None,1)
                if index == '-':
                    continue
                nums = re.findall(r'\d \d{3}|\d+|-',rest)
                if len(nums) != columns or int(index) in rows:
                    raise ValueError(f'B.{number}, row {index}')
                rows[int(index)] = nums
        for col in range(columns):
            base = (2048,1920,1536)[col%3] >> (number-4+col//3)
            edges = [int(rows[i][col].replace(' ','')) for i in range(len(rows))
                     if rows[i][col] != '-']
            if (edges[0] or edges[-1] != base*4 or base not in edges or base*2 not in edges
                    or any(not 0 < b-a <= 128 or (b-a)%4 for a,b in zip(edges,edges[1:]))):
                raise ValueError(f'invalid band offsets for {base}')
            result[base] = edges
    if len(result) != 15:
        raise ValueError('missing band offsets')
    return result


def alignment_cases(pdf):
    text = subprocess.run(['pdftotext','-layout','-f','192','-l','192','-','-'],
                          input=pdf,stdout=subprocess.PIPE,timeout=15,check=True).stdout.decode()
    rows = re.findall(r'^ +\d+(?:,\d+)?(?: \(see Note \d\))? +(\d ?\d{1,3}) +([124]) *$',text,re.M)
    if len(rows)!=15:
        raise ValueError('incomplete delay table')
    lengths = (1920,1920,2048,1536,1536,960,960,1024,768,768,512,384,384,2048,2048)
    return ''.join(f"{n} {d.replace(' ','')} {c}\n" for n,(d,c) in zip(lengths,rows,strict=True))


def entropy_book(t,name):
    widths=t[name+'_LEN']
    data=bytearray(struct.pack('>H',len(widths)))
    for length,word in zip(widths,t[name+'_CW'],strict=True):
        data.extend(struct.pack('>BI',length,word))
    return data


def aspx_pack(pdf,t):
    text = subprocess.run(['pdftotext','-layout','-f','203','-l','203','-','-'],
                          input=pdf,stdout=subprocess.PIPE,timeout=15,check=True).stdout.decode()
    data=bytearray()
    for res,count in (('low',21),('high',23)):
        row=re.search(r'sbg_template_'+res+r'res\s*=\s*\[([\d, ]+)\]',text)
        if row is None:
            raise ValueError('missing master frequency template')
        data.extend(struct.pack('>'+str(count)+'B',*map(int,row[1].split(','))))
    for group in ('ENV_LEVEL_15','ENV_LEVEL_30','ENV_BALANCE_15','ENV_BALANCE_30',
                  'NOISE_LEVEL','NOISE_BALANCE'):
        for kind in ('F0','DF','DT'):
            data.extend(entropy_book(t,'ASPX_HCB_'+group+'_'+kind))
    page=subprocess.run(['pdftotext','-layout','-f','219','-l','219','-','-'],
                        input=pdf,stdout=subprocess.PIPE,timeout=15,check=True).stdout.decode()
    rows=page.split('Table 195: Calculation of new_chirp values')[-1]
    chirp=[float(x.replace(',','.')) for x in re.findall(r'\b0,\d+',rows)]
    data.extend(struct.pack('>16d',*chirp))
    for r,i in t['ASPX_NOISE']:
        data.extend(struct.pack('>dd',r,i))
    return data


def coupling_pack(pdf,t):
    text=subprocess.run(['pdftotext','-layout','-f','233','-l','246','-','-'],
                        input=pdf,stdout=subprocess.PIPE,timeout=15,check=True).stdout.decode()
    def rows(number):
        section=text.split(f'Table {number}:',1)[1].split('Table ',1)[0]
        for line in section.splitlines():
            yield line.strip().replace(',','.')
    data=bytearray()
    for param in ('ALPHA','BETA','BETA3','GAMMA'):
        for resolution in ('FINE','COARSE'):
            for role in ('F0','DF','DT'):
                data.extend(entropy_book(t,f'ACPL_HCB_{param}_{resolution}_{role}'))
    count=0
    for row in rows(197):
        m=re.fullmatch(r'(\d+)(?:\s*-\s*(\d+))?\s+(\d+)\s+(\d+)\s+(\d+)\s+(\d+)',row)
        if not m:
            continue
        start,end,*bands=m.groups()
        if int(start)!=count:
            raise ValueError(f'table 197, row {start}')
        count=int(end or start)+1
        data.extend(bytes(map(int,bands))*(count-int(start)))
    if count!=64:
        raise ValueError('missing parameter bands')
    for line in rows(198):
        cells=line.split()
        if len(cells)==4 and re.fullmatch(r'k\d',cells[0]):
            data.extend(bytes([int(cells[1].split('-')[1]),int(cells[2]),int(cells[3])]))
    for n,size in enumerate((8,5,3),199):
        entries=[r.split()[1:] for r in rows(n) if re.fullmatch(r'\d+(?:\s+-?\d+\.\d+){3}',r)]
        if len(entries)!=size:
            raise ValueError(f'table {n}')
        for row in entries:
            data.extend(struct.pack('>ddd',*map(float,row)))
    for n,width in ((203,9),(205,5)):
        alpha=[r.split() for r in rows(n) if re.fullmatch(r'\d+\s+\d+\s+-?\d+\.\d+',r)]
        beta=[r.split() for r in rows(n+1) if re.fullmatch(r'\d+(?:\s+\d+\.\d+){'+str(width)+'}',r)]
        if len(alpha)!=4*width-3 or len(beta)!=width:
            raise ValueError(f'tables {n}, {n+1}')
        for i,(index,group,value) in enumerate(alpha):
            if i!=int(index) or int(group)>=width:
                raise ValueError('alpha index')
            data.extend(struct.pack('>Bd',int(group),float(value)))
        for i,(index,*row) in enumerate(beta):
            if i!=int(index):
                raise ValueError('beta index')
            data.extend(struct.pack('>'+str(width)+'d',*map(float,row)))
    for kind in ('DRY','WET'):
        for q in ('FINE','COARSE'):
            for role in ('F0','DF','DT'):
                data.extend(entropy_book(t,f'AJCC_HCB_{kind}_{q}_{role}'))
    return data


def side_counts(pdf):
    text = subprocess.run(['pdftotext','-layout','-f','288','-l','296','-','-'],
                          input=pdf,stdout=subprocess.PIPE,timeout=15,check=True).stdout.decode()
    sides = {}
    for i,section in enumerate(re.split(r'Table B\.\d+: Mapping from max_sfb_master',text)[1:]):
        depth = 4-i%4
        length = (2048,1920,1536)[i//4] >> (4-depth)
        rows = []
        for line in section.splitlines():
            cells = line.split()
            if len(cells)==depth+1 and all(x.isdigit() for x in cells):
                index,*row = map(int,cells)
                if index!=len(rows) or max(row)>index or row!=sorted(row,reverse=True):
                    raise ValueError(f'side mapping {length} at {index}')
                rows.append(row)
        if len(rows) != (32 if length>=480 else 16 if length>=240 else 8):
            raise ValueError(f'missing side mapping at {length}')
        sides[length] = rows
    if len(sides)!=12:
        raise ValueError('missing side mapping')
    return sides


def speech_widths(pdf):
    text = subprocess.run(['pdftotext','-layout','-f','297','-l','297','-','-'],
                          input=pdf, stdout=subprocess.PIPE, timeout=15, check=True).stdout.decode()
    widths = []
    for line in text.splitlines():
        cells = line.split()
        if len(cells)==9 and cells[0].isdigit() and int(cells[0])<19 and all(x.isdigit() for x in cells):
            if int(cells[0])!=len(widths):
                raise ValueError('C.1 row order')
            widths.append(list(map(int,cells[1:])))
    if len(widths)!=19:
        raise ValueError('incomplete table C.1')
    return list(zip(*widths,strict=True))


def speech_pack(t):
    data = bytearray()
    def append(fmt,values):
        data.extend(struct.pack('>'+fmt*len(values),*values))
    for key in ('ENVELOPE_CDF_LUT','PREDICTOR_GAIN_CDF_LUT','CDF_TABLE','DITHER_TABLE'):
        append('H',t[key])
    for key in ('STEP_SIZES_Q4_15','AC_COEFF_MAX_INDEX','SLOPES_DB_TO_LIN',
                'OFFSETS_DB_TO_LIN','SLOPES_LIN_TO_DB','OFFSETS_LIN_TO_DB'):
        append('i',t[key])
    for key in ('POST_GAIN_LUT','PRED_GAIN_QUANT_TAB'):
        append('f',t[key])
    for row in t['speech_widths']:
        append('B',row)
    for i in range(37):
        append('B',[t['PRED_RFS_TABLE'][i],t['PRED_RTS_TABLE'][i]])
        append('B',t[f'ssf_pred_coeff_mat{i}'])
    return data


def pack(tables):
    result = bytearray()
    for name in ['SCALEFAC', *range(1,12), 'SNF']:
        prefix = 'ASF_HCB_' + str(name)
        for length, word in zip(tables[prefix+'_LEN'],tables[prefix+'_CW'],strict=True):
            result.extend(struct.pack('>BI',length,word))
    for value in tables['RANDOM_NOISE_TABLE']:
        result.extend(struct.pack('>f',value))
    for top in (2048,1920,1536):
        for index in range(5):
            n = top >> (4-index)
            edges = tables['bands'][n]
            result.extend(struct.pack('>HB'+'H'*len(edges),n,len(edges),*edges))
    return result


def metadata_pack(pdf,t):
    output=bytearray()
    for name in ('DRC_HCB','DE_HCB_ABS_0','DE_HCB_ABS_1','DE_HCB_DIFF_0','DE_HCB_DIFF_1'):
        output.extend(entropy_book(t,name))
    text=subprocess.run(['pdftotext','-layout','-f','124','-l','124','-','-'],
                        input=pdf,stdout=subprocess.PIPE,timeout=15,check=True).stdout.decode()
    panel=text.split('Compression curve\n')[-1].split('NOTE 2:')[0]
    rows=[]
    for line in panel.splitlines():
        cells=re.split(r'  +',line.strip())
        if len(cells)==7:
            rows.append([int(x.replace(' ','')) if x not in ('N/A','-') else 0 for x in cells[1:]])
    if len(rows)!=16:
        raise ValueError('incomplete profile definitions')
    for row in zip(*rows,strict=True):
        output.extend(struct.pack('>16h',*row))
    text=subprocess.run(['pdftotext','-layout','-f','132','-l','133','-','-'],
                        input=pdf,stdout=subprocess.PIPE,timeout=15,check=True).stdout.decode()
    weights=[]
    for row in re.findall(r'^ +de_mix_coefX +(.+)$',text,re.M):
        row=re.sub(r'(?:(\d+,\d+) × )?10-(\d)',lambda m:(m[1] or '1')+'e-'+m[2],row)
        weights.extend(float(x.replace(',','.')) for x in row.split())
    output.extend(struct.pack('>32d',*weights))
    panel=text.split('Table 173:')[1].split('4.3.14.5.2')[0]
    ends=re.findall(r'^\s+[0-7] +\d+ +(\d+) *$',panel,re.M)
    output.extend(struct.pack('>8B',*map(int,ends)))
    return output


def oamd_pack(pdf):
    pages=subprocess.run(['pdftotext','-layout','-f','186','-l','197','-','-'],
                         input=pdf,stdout=subprocess.PIPE,timeout=15,check=True).stdout.decode()
    def table(number,count):
        text=pages.split('Table '+str(number)+':',1)[1].split('\n\n\n',1)[0]
        data={}
        for line in text.replace(',','.').splitlines():
            cells=re.split(r'  +',line.strip())
            if not re.fullmatch(r'(?:0b)?\d+',cells[0]):
                continue
            for i in range(0,len(cells),2):
                index=int(cells[i],0)
                value=cells[i+1].replace(' ','')
                if index in data:
                    raise ValueError('duplicate index')
                data[index]=float(value) if value!='reserved' else -1
        if sorted(data)!=list(range(count)):
            raise ValueError('incomplete table '+str(number))
        return [data[i] for i in range(count)]
    return (struct.pack('>16H',*map(int,table(95,16)))+
            struct.pack('>84d',*table(108,16),*table(110,4),*table(111,64)))


def ajoc_pack(pdf,t):
    data=bytearray()
    for kind in ('DRY','WET'):
        for resolution in ('FINE','COARSE'):
            for role in ('F0','DF','DT'):
                data.extend(entropy_book(t,f'AJOC_HCB_{kind}_{resolution}_{role}'))
    page=subprocess.run(['pdftotext','-layout','-f','82','-l','82','-','-'],
                        input=pdf,stdout=subprocess.PIPE,timeout=15,check=True).stdout.decode()
    count=0
    for row in page.split('Table 28:')[1].split('5.7.3.2')[0].splitlines():
        parts=re.split(r'\s+',re.sub(r'\s*-\s*','-',row.strip()))
        if len(parts)!=9 or not parts[0][0].isdigit():
            continue
        interval=list(map(int,parts[0].split('-')))
        if count!=interval[0]:
            raise ValueError('parameter band discontinuity')
        data.extend(bytes(map(int,parts[1:]))*(interval[-1]+1-count))
        count=interval[-1]+1
    if count!=64:
        raise ValueError('incomplete parameter bands')
    return data


def isf_pack(tables):
    data=bytearray()
    for name in ('3100','5300','7300','9500','7530','15951'):
        rows=sum(map(int,name)) if len(name)==4 else 30
        for base in (2,5,7,9):
            for height in range(0,1 if base==2 else 5,2):
                suffix=str(base)+(f'0{height}' if height else '')
                matrix=tables[f'SR{name}_to_{suffix}']
                if len(matrix)!=rows or any(len(v)!=base+height for v in matrix):
                    raise ValueError('ISF dimensions')
                for row in matrix:
                    for value in row:
                        data.extend(struct.pack('>d',value))
    return data


def generate(offline, output):
    first, second, pdf, part2 = [load(offline,*s) for s in SOURCES]
    tables = {'bands': bands(pdf), 'speech_widths': speech_widths(pdf), 'sides': side_counts(pdf)}
    for archive, member in zip([first,second],MEMBERS,strict=True):
        for name, values in arrays(archive,*member):
            if name in tables:
                raise ValueError('duplicate array '+name)
            tables[name] = values
    books = pack(tables)+speech_pack(tables)
    for rows in tables['sides'].values():
        for row in rows:
            books.extend(row)
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as tmp:
        stage = Path(tmp)
        (stage/'tables.json').write_text(json.dumps(tables,sort_keys=True,allow_nan=False))
        (stage/'books').write_bytes(books)
        (stage/'ssf').write_bytes(speech_pack(tables))
        (stage/'qmf').write_bytes(struct.pack('>640d',*tables['QWIN']))
        (stage/'alignments').write_text(alignment_cases(pdf))
        (stage/'aspx').write_bytes(aspx_pack(pdf,tables))
        (stage/'acpl').write_bytes(coupling_pack(pdf,tables))
        (stage/'metadata').write_bytes(metadata_pack(pdf,tables))
        (stage/'oamd').write_bytes(oamd_pack(part2))
        (stage/'ajoc').write_bytes(ajoc_pack(part2,tables))
        (stage/'isf').write_bytes(isf_pack(tables))
        for name in ('isf','ajoc','oamd','metadata','tables.json','ssf','books','qmf','alignments','aspx','acpl'):
            (stage/name).replace(output/name)
    print(f'checked 4 sources, {len(tables)-3} arrays, {len(books)} binary bytes')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--offline',type=Path,help='directory with both ZIPs and both PDFs')
    mode.add_argument('--fetch',action='store_true',help='obtain the pinned publications from ETSI')
    parser.add_argument('--output',type=Path,default=Path('.build'))
    args = parser.parse_args()
    try:
        generate(args.offline,args.output)
    except (ValueError,OSError,subprocess.SubprocessError) as error:
        parser.error(str(error))
