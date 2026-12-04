"""Index repeated polygon-ROM vertices and lighting normals before packaging."""
import argparse
import array
import sys
import zlib
from pathlib import Path


def build(rom):
    words = array.array('I')
    words.frombytes(rom)
    if sys.byteorder != 'little':
        words.byteswap()
    # Faces advance ten words each. Index every alignment so indirect object
    # pointers, alternate car models and all three courses share the same table.
    stride = ((len(words) + 9) // 10 + 127) & ~127
    directory = [0] * (10 * stride // 128)
    blocks = [tuple([0] * 128)]
    block_ids = {blocks[0]: 0}
    for lane in range(10):
        vertices, normals = {}, {}
        block = [0] * 128
        for face, at in enumerate(range(lane, len(words) - 9, 10)):
            flags = words[at]
            kind = flags & 3
            if face % 128 == 0:
                block = [0] * 128
            # Bit 24 is set on many VR road and car faces. Geometry still
            # advances ten words there, so references span these faces too.
            if not kind or (flags & 0xfe0000fc):
                vertices.clear()
                normals.clear()
            else:
                normal = (rom[(at+1)*4:(at+4)*4], flags & 0x5e0000)
                back = face - normals.get(normal, -32)
                refs = (back << 10) if back <= 31 else 0
                normals[normal] = face
                for side in range(2):
                    pos = 2 * face + side
                    start = (at + (7 if side and kind != 2 else 4)) * 4
                    xyz = rom[start:start+12]
                    back = pos - vertices.get(xyz, -32)
                    if back <= 31:
                        refs |= back << (5 * side)
                    vertices[xyz] = pos
                coords = words[at+1:at+(7 if kind == 2 else 10)]
                if all(not (v & 0x7fffffff) or 0x35800000 <= (v & 0x7fffffff) <= 0x49800000 for v in coords):
                    refs |= 0x8000
                block[face % 128] = refs
            if face % 128 == 127 or at + 19 >= len(words):
                key = tuple(block)
                if key not in block_ids:
                    block_ids[key] = len(blocks)
                    blocks.append(key)
                directory[(lane * stride + face) // 128] = block_ids[key]
    assert len(blocks) <= 65536
    return stride, directory, blocks


def write_index(rom, path):
    stride, directory, blocks = build(rom)
    lines = [f'static constexpr uint32_t mesh_crc = 0x{zlib.crc32(rom):08x}u;',
             f'static constexpr unsigned mesh_bytes = {len(rom)}, mesh_stride = {stride};']
    for name, data in [('mesh_pages', directory), ('mesh_refs', [v for block in blocks for v in block])]:
        lines.append('static constexpr uint16_t ' + name + '[] = {')
        for p in range(0, len(data), 24):
            lines.append('    ' + ','.join(map(str, data[p:p+24])) + ',')
        lines.append('};')
    path.write_text('\n'.join(lines) + '\n')
    print(f'Indexed {len(rom)} polygon ROM bytes in {2*(len(directory)+128*len(blocks))} bytes')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('rom', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    write_index(args.rom.read_bytes(), args.output)
