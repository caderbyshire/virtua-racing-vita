"""Decode MultiPCM sample ROMs into banked, signed 16-bit waveforms for Vita."""
import argparse
import array
import struct
import sys
import zlib
from pathlib import Path


def prepare(source, output):
    rom = source.read_bytes()
    bank_size = 1 << 20
    fixed = rom[:bank_size].ljust(bank_size, b'\0')
    headers = [rom[i:i + 12] for i in range(0, 512 * 12, 12)]
    if len(headers[-1]) != 12:
        raise ValueError("truncated MultiPCM instrument table")

    locations = [[0] * 4 for _ in headers]
    pool = bytearray()
    offsets = {}
    for bank in range(4):
        switched = rom[bank * bank_size:(bank + 1) * bank_size].ljust(bank_size, b'\0')
        # The top bits wrap at 4 MiB. A sample can continue into the fixed bank.
        memory = fixed + switched * 3 + fixed
        decoded = {}
        for index, header in enumerate(headers):
            address = int.from_bytes(header[:3], 'big')
            packed = bool(address & 0x400000)
            start = address & 0x3fffff
            count = 65536 - int.from_bytes(header[5:7], 'big')
            key = start, count, packed
            if key not in decoded:
                if packed:
                    raw = memory[start:start + 3 * ((count + 1) // 2)]
                    words = array.array('H')
                    for a, b, c in zip(raw[::3], raw[1::3], raw[2::3]):
                        words.append((a << 8) | ((b & 15) << 4))
                        words.append((c << 8) | (b & 0xf0))
                    del words[count:]
                    if sys.byteorder != 'little':
                        words.byteswap()
                    wave = words.tobytes()
                else:
                    wave = bytearray(2 * count)
                    wave[1::2] = memory[start:start + count]
                    wave = bytes(wave)
                if wave not in offsets:
                    offsets[wave] = len(pool) // 2
                    pool.extend(wave)
                decoded[key] = offsets[wave]
            locations[index][bank] = decoded[key]
    index = b''.join(struct.pack('<4I', *row) for row in locations)
    out = struct.pack('<4sIII', b'VRP1', zlib.crc32(rom), len(pool) // 2, zlib.crc32(pool, zlib.crc32(index)))
    output.parent.mkdir(parents=True, exist_ok=True)
    temp = output.with_suffix('.tmp')
    temp.write_bytes(out + index + pool)
    temp.replace(output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('rom', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    prepare(args.rom, args.output)
