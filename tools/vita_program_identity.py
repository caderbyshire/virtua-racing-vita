"""Record the ROM ranges consumed by each offline Vita compiler."""
from pathlib import Path
import sys
import zlib

PROGRAMS = (
    ('maincpu', 0xf80000, 0x80000),
    ('sndcpu', 0, 0x2000),
    ('tgp_program', 0, 0x2000),
    ('ioboard', 0, 0x4000),
)


def generate(directory):
    rows=[]
    for name,offset,size in PROGRAMS:
        with (directory / (name+'.bin')).open('rb') as region:
            region.seek(offset)
            code=region.read(size)
        if len(code)!=size:
            raise ValueError(f'{name} lacks its complete compiled program')
        rows.append(f'    {{"{name}", &model1::regions::{name}, 0x{offset:x}, 0x{size:x}, 0x{zlib.crc32(code):08x}u}},')
    return '// Generated from the original program regions during the Vita build.\n'+ '\n'.join(rows)+'\n'


if __name__=='__main__':
    source,dest=map(Path,sys.argv[1:])
    data=generate(source)
    if not dest.exists() or dest.read_text()!=data: dest.write_text(data)
