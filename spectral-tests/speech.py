"""Pack independent SSF examples and evaluate their spectra directly."""
from math import exp, floor, sqrt
from functools import lru_cache
import struct
from hsf import noise_value
from rates import build,bits,octets,sync,reference
from range import Writer,tables as t

def f32(x):
    return struct.unpack('f',struct.pack('f',x))[0]

def cdf(x):
    scaled = int(max(-10,min(10,x))*32)
    return t['CDF_TABLE'][352+scaled]

@lru_cache(None)
def centroid(q,step):
    if not q:
        return 0
    # Integrate the conditional mean, independently of the analytic formula.
    xs = [(q-.5+(j+.5)/65536)*step for j in range(65536)]
    weights = [exp(-abs(x)*sqrt(2)) for x in xs]
    return sum(x*w for x,w in zip(xs,weights))/sum(weights)

def example(base,short=False,alloc=0,variation=False):
    g = base//2 if base>=1536 else base
    n = g//4 if short else g
    widths = t['speech_widths'][[192,240,256,384,512,768,960,1024].index(n)]
    groups = 4 if short else 1
    data = '01'
    lines = []
    draws = 0
    dither = 0
    for grain in range(base//g):
        intra = grain==0
        data += str(int(short))+('111' if intra else '')
        env = 2 if variation else 0
        data += '0'*(groups-int(intra))
        data += bits(env+28,5)
        if short and intra:
            data += bits(26 if variation else 28,5)
        gains = [0,3,-3,0] if variation else [0]*groups
        if short:
            data += ''.join(bits(x+8,4) for x in gains)
        for j in range(groups):
            data += '1'+bits(alloc+1 if alloc else 0,5)
        writer = Writer()
        for _ in range(2 if intra and short else 1):
            for k in range(18):
                writer.encode('ENVELOPE_CDF_LUT',16)
        for j in range(groups):
            block = []
            for band,count in enumerate(widths):
                level = j-1 if variation and intra else env
                factor = 2**(level/2)*(10**(gains[j]/10) if band>=2 else 1)
                for _ in range(count):
                    i = len(block)
                    if not alloc:
                        value = noise_value(draws)
                        draws += 1
                    else:
                        cycle,k = divmod(dither,255)
                        index = (cycle*32386+k*(k+1)//2)%256
                        r = t['DITHER_TABLE'][index]/32768 if alloc<5 else 0
                        step = t['STEP_SIZES_Q4_15'][alloc]/32768
                        q = (i+j)%2
                        mid = int((q-r)*step*32768)/32768
                        writer.interval(cdf(mid-step/2),cdf(mid+step/2))
                        post = f32(t["POST_GAIN_LUT"][alloc-1])
                        value = mid*(sqrt(post) if band>=2 else post) if alloc<5 else centroid(q,step)
                    dither += 1
                    block.append(value*factor)
            lines.extend(block+[0.]*(n-len(block)))
        data += writer.prefix()
    return data,lines,n

def fixtures():
    examples = [example(x) for x in (384,512,768,960,1024,1536,1920,2048)]
    examples += [example(x,short=True,variation=True) for x in (768,960,1024,1536,1920,2048)]
    examples += [example(384,alloc=i) for i in range(1,21)]
    examples += [example(2048,True,1),example(1536,True,2)]
    examples.extend(matrix_series())
    with (build/'speech-cases').open('wb') as f:
        f.write(struct.pack('<H',len(examples)))
        for payload,lines,n in examples:
            f.write(struct.pack('<HHH',len(lines),n,len(payload)))
            f.write(octets(payload))
            f.write(struct.pack(f'<{len(lines)}d',*lines))
    print('Generated',len(examples),'SSF cases')

def matrix_series():
    # A short I granule permits three predictions after the startup block.
    # Choose legal absolute lags reaching every predictor matrix. Force the
    # separate delayed-history case and exercise the differential lag field.
    selected = {}
    for n in [256,192]:
        for lag in range(510):
            period = 640*2**((lag-509)/170)/n
            skip = int(period>81/32)
            reduced = period-skip
            index = max(0,floor(16*reduced+.5)-4)
            selected.setdefault((index,skip),(n,lag,reduced))
    # The smallest attainable short-stride period is 80.3/256.
    assert set(i for i,_ in selected)==set(range(1,37))
    for (slot,skip),(n,lag,period) in selected.items():
        width = t['speech_widths'][0 if n==192 else 2]
        count = sum(width)
        data = '011111'+'11111'+bits(28,5)*2+'1000'*4
        data += '100000'+bits(lag,9)+'100000'+(bits(8,4)+'100000')*2
        writer = Writer()
        for _ in range(36):
            writer.encode('ENVELOPE_CDF_LUT',16)
        rows = t['ssf_pred_coeff_mat'+str(slot)]
        radius,depth = t['PRED_RFS_TABLE'][slot],t['PRED_RTS_TABLE'][slot]
        history = [[0.]*n for _ in range(5)]
        samples = []
        for j in range(4):
            if j:
                writer.encode('PREDICTOR_GAIN_CDF_LUT',12)
            gain = f32(t['PRED_GAIN_QUANT_TAB'][12]) if j else 0.
            block = []
            for i in range(count):
                terms = []
                for delay in range(depth):
                    for freq in range(-radius,radius+1):
                        p = period*(2*i+freq+1)/4
                        slot_f = floor((floor(p+.5)-p)*64/min(1,2*period)+.5)
                        eta = max(-32,min(32,slot_f))
                        pos = (radius+(freq if eta>=0 else -freq))*33*depth+delay*33+abs(eta)
                        weight = (rows[pos]-146)*1.1787855/128
                        x = history[delay+skip][max(i+freq,-1-i-freq)]
                        terms.append(x*weight*(-1)**((delay+1)*(i+int(eta<0))))
                scale = 1-gain if i<sum(width[:2]) else sqrt(1-gain*gain)
                block.append(noise_value(j*count+i)*scale+gain*sum(terms))
            block += [0.]*(n-count)
            history.insert(0,block)
            samples.extend(block)
        yield data+writer.prefix(),samples,n


def predictive():
    frame,lines,n = example(384)
    # Carry a granule into a dependent frame with an absolute predictor lag.
    writer = Writer()
    for _ in range(18):
        writer.encode('ENVELOPE_CDF_LUT',16)
    writer.encode('PREDICTOR_GAIN_CDF_LUT',8)
    following = '010010'+bits(28,5)+bits(0,9)+'100000'+writer.prefix()
    (build/'speech-start').write_bytes(octets(frame))
    (build/'speech-next').write_bytes(octets(following))
    (build/'speech-unscaled').write_bytes(octets(following[:20]+'0'+following[21:]))
    # Uniform envelope, linear weight 1. The common threshold is the
    # retained fraction in a single equal-weight group of 127 bins.
    r = round(abs(f32(t['PRED_GAIN_QUANT_TAB'][8]))*1024)
    retained = 1024-((127*r//128)*r//8)//127
    estimate = t['OFFSETS_LIN_TO_DB'][0]+t['SLOPES_LIN_TO_DB'][0]*(retained//4)//256
    weight = max(0,-4*estimate*341//1024)
    inverse = 10**(-.075*weight/1024)
    scaled = []
    missing = Writer()
    for _ in range(18):
        missing.encode('ENVELOPE_CDF_LUT',16)
    missing.interval(0,1)
    # Allocation 20 and no dither. Q0.15 target zero is below even the
    # first representable interval in pseudocode 50.
    (build/'speech-gap').write_bytes(octets('010111'+bits(28,5)+'1'+bits(21,5)+missing.prefix()))
    count = sum(t['speech_widths'][3])
    pred = []
    period = 640*2**(-509/170)/384
    gain = f32(t['PRED_GAIN_QUANT_TAB'][8])
    row = t['ssf_pred_coeff_mat0']
    for i in range(count):
        extracted = 0.
        for nu in range(-5,6):
            phase = (2*i+nu+1)*period/4
            delta = floor(phase+.5)-phase
            index = max(-32,min(32,floor(32*delta/period+.5)))
            loc = 33*(5+(nu if index>=0 else -nu))+abs(index)
            coeff = (row[loc]-146)*1.1787855/128
            x = lines[i+nu if i+nu>=0 else -1-i-nu]
            extracted += (-1)**(i+(index<0))*x*coeff
        residual = noise_value(count+i)*(sqrt(1-gain*gain) if i>=10 else 1-abs(gain))
        pred.append(gain*extracted+residual)
        scaled.append(gain*extracted+noise_value(count+i)*(1-abs(gain))*inverse)
    (build/'speech-scaled').write_bytes(struct.pack(f'<{count}d',*scaled))
    (build/'speech-predicted').write_bytes(struct.pack(f'<{count}d',*pred))

if __name__=='__main__':
    fixtures()
    predictive()
