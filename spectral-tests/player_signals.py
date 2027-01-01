"""Encode playback controls using the codebooks in this build's .build directory."""
import json
from rates import bits, build, huff, octets, sync
from mix_program import mix
from object_mix import program
from programs import dual
from seek import wrap


def write_signals(out, unity, zero_delta):
    def mono(j,rate,metadata=None):
        audio=octets('001000001000100000'+huff(121+67)+bits(140+4*(j%5),8)+'0')
        return sync(rate,j,audio,metadata=metadata)
    for rate in [13,3]:
        (out/f'mono-{rate}').write_bytes(b''.join(mono(i,rate) for i in range(1,43)))
    (out/'dual').write_bytes(b''.join(wrap(dual(i)[0]) for i in range(10)))
    (out/'swap').write_bytes(b''.join(wrap(dual(i,i%2)[0]) for i in range(10)))
    (out/'associated').write_bytes(b''.join(wrap(mix(i,4,True,0)[0]) for i in range(8)))
    (out/'direct').write_bytes(b''.join(wrap(program(i,False)[0]) for i in range(8)))
    (out/'direct-25').write_bytes(b''.join(wrap(program(i,False,rate=2)[0]) for i in range(10)))
    (out/'dialogue').write_bytes(b''.join(wrap(mix(i,4,False,0)[0]) for i in range(8)))
    # One full-band direct gain at -6 dB2. Modes 2 and 3 have the
    # same target range but differ on speakers and headphones.
    for mode in [2,3]:
        drc='1000'+bits(mode,3)+'00000000'+bits(9,6)+'000'+bits(58,7)
        tools=bits(len(drc),5)+'0'+drc
        (out/f'drc-{mode}').write_bytes(b''.join(wrap(mix(i,4,True,0,tools)[0]) for i in range(8)))
    # Legacy mono. The real-time field requests -6 dB, and the
    # diagonal dialogue adjustment is capped at +6 dB on eight bands.
    loudness='0'*16+'1'+bits(9,5)+'1'+bits(104,8)
    fields='0'+'10001001'+unity+zero_delta*7
    metadata=octets(bits(96,7)+'11'+loudness+'000'+bits(len(fields),7)+'0'+fields+'0')
    (out/'enhance').write_bytes(b''.join(mono(i,13,metadata) for i in range(1,9)))


if __name__ == '__main__':
    # This runs under etsi-player. The spectral suite has its own dual
    # and direct files with different framing.
    tables = json.loads((build / 'tables.json').read_text())

    def code(kind, index):
        name = f'DE_HCB_{kind}_0'
        return bits(tables[name + '_CW'][index], tables[name + '_LEN'][index])

    write_signals(build, code('ABS', 10), code('DIFF', 31))
