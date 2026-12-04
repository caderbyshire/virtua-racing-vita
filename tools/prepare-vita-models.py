"""Build compact indexed geometry for complete Model 1 polygon-ROM objects."""
import argparse
import array
import sys
import struct
from pathlib import Path


def compile_models(rom, *, packed_faces=False):
    words = array.array('I')
    words.frombytes(rom)
    if sys.byteorder != 'little':
        words.byteswap()
    models, vertices, faces = [], [], []
    layouts = {}
    end = 0
    for start in range(5, len(words) - 16):
        # The VR exporter writes a header and three zero normal words before
        # the two seed points. All addresses outside this index use the ROM path.
        if start < end or words[start-5] not in (0, 0xffffffff):
            continue
        header = words[start-4]
        if not header & 3 or header & 0xfe0000fc or any(words[start-3:start]):
            continue
        at = start + 6
        while at + 10 <= len(words) and at - start <= 65525:
            flags = words[at]
            if not flags & 3 or flags & 0xfe0000fc:
                break
            at += 10
        if at == start + 6 or at >= len(words) or words[at] != 0:
            continue
        offsets = [0, 3]
        indices = {tuple(words[start:start+3]): 0, tuple(words[start+3:start+6]): 1}
        draws = []
        shade_ids = {}
        previous0, previous1 = 0, 1
        texture = 0
        safe = True

        def index(offset):
            nonlocal safe
            xyz = tuple(words[start+offset:start+offset+3])
            if xyz not in indices:
                indices[xyz] = len(offsets)
                offsets.append(offset)
                for value in xyz:
                    magnitude = value & 0x7fffffff
                    if magnitude and not 0x35800000 <= magnitude <= 0x49800000:
                        safe = False
            return indices[xyz]

        for cursor in range(start + 6, at, 10):
            first = index(cursor - start + 4)
            second = first if words[cursor] & 3 == 2 else index(cursor - start + 7)
            # Resolve the strip links and material cursor at build time. Faces
            # with zero link still supply both corners for the next strip.
            flags = words[cursor]
            link = (flags >> 8) & 3
            texture += int(bool(flags & 0x1000))
            if link:
                normal = tuple(words[cursor+1:cursor+4])
                shade_key = (normal,flags & 0x5e0000)
                shade = shade_ids.setdefault(shade_key,len(shade_ids)+1)
                if all(not (v & 0x7fffffff) or 0x35800000 <= (v & 0x7fffffff) <= 0x49800000 for v in normal):
                    shade |= 0x8000
                draw = ((cursor-start-6)//10, texture, previous1, previous0, first, second, shade)
                if packed_faces:
                    face_type = flags & 3
                    sort_mode = (flags >> 10) & 3
                    two_sided = bool(flags & 0x4000)
                    moire = bool(flags & 0x2000)
                    style = face_type | (sort_mode << 2) | (two_sided << 4) | (moire << 5)
                    light = ((flags >> 17) & 15) | (0x80 if flags & 0x400000 else 0)
                    draw += (style, light)
                draws.append(draw)
            if link in (0,2):
                previous0,previous1 = first,second
            elif link == 1:
                previous1 = first
            else:
                previous0 = second
        key = (tuple(offsets), tuple(draws))
        if key not in layouts:
            layouts[key] = (len(vertices), len(faces))
            vertices.extend(offsets)
            faces.extend(draws)
        vertex_at, face_at = layouts[key]
        bounds = [0.0]*6
        for axis in range(3):
            values = [struct.unpack_from('<f', rom, (start + offset + axis)*4)[0] for offset in offsets]
            seed_bits = [words[start+offset+axis] & 0x7fffffff for offset in (0,3)]
            safe = safe and all(not v or 0x35800000 <= v <= 0x49800000 for v in seed_bits)
            if safe:
                bounds[axis], bounds[axis+3] = min(values), max(values)
        models.append((start, vertex_at, face_at, len(offsets), (at-start-6)//10,len(draws),texture,int(safe), bounds))
        end = at + 1
    return models, vertices, faces


def model_pages(models):
    pages = []
    index = 0
    for page in range((models[-1][0] // 256 + 2) if models else 2):
        while index < len(models) and models[index][0] < page * 256:
            index += 1
        pages.append(index)
    return pages


def pack_positions(rom, models, offsets):
    # Group four immutable points by coordinate. The Vita can now load all
    # twelve float words in three reads without gathering from the strip.
    packed = bytearray()
    locations = []
    stored = {}
    for start, vertex_at, _, count, _, _, _, safe, _ in models:
        words = bytearray()
        if safe:
            for vertex in range(2, count - 3, 4):
                sources = [4 * (start + offsets[vertex_at + vertex + lane]) for lane in range(4)]
                for axis in range(3):
                    for source in sources:
                        at = source + 4 * axis
                        words.extend(rom[at:at+4])
        key = bytes(words)
        if key not in stored:
            stored[key] = len(packed) // 4
            packed.extend(key)
        locations.append(stored[key])
    return packed, locations


def write(rom, destination, positions):
    models, vertices, faces = compile_models(rom, packed_faces=True)
    packed, locations = pack_positions(rom, models, vertices)
    positions.write_bytes(packed)
    with destination.open('w') as out:
        out.write('struct VitaRomModel { uint32_t address, vertices, faces, positions; uint16_t vertex_count, face_count, draw_count, texture_increments; bool bounded; float limits[6]; };\n')
        out.write('static constexpr VitaRomModel vita_models[] = {\n')
        for model, location in zip(models, locations):
            model = (*model[:3], location, *model[3:])
            out.write('    {' + ','.join(map(str, model[:-1])) + ',{' + ','.join(x.hex()+'f' for x in model[-1]) + '}},\n')
        out.write('};\n')
        pages = model_pages(models)
        out.write('static constexpr uint16_t vita_model_pages[] = {\n')
        for start in range(0, len(pages), 32):
            out.write('    ' + ','.join(map(str, pages[start:start+32])) + ',\n')
        out.write('};\n')
        out.write('static constexpr uint16_t vita_model_vertices[] = {\n')
        for offset in range(0, len(vertices), 32):
            out.write('    ' + ','.join(map(str, vertices[offset:offset+32])) + ',\n')
        out.write('};\n')
        out.write('struct alignas(16) VitaModelFace { uint16_t source, texture, old1, old0, first, second, shade; uint8_t style, light; };\n')
        out.write('static_assert(sizeof(VitaModelFace) == 16);\n')
        out.write('static constexpr VitaModelFace vita_model_draws[] = {\n')
        for face in faces:
            out.write('    {'+','.join(map(str,face))+'},\n')
        out.write('};\n')
    print(f'Prepared {len(models)} ROM models, {len(vertices)} vertex offsets and {len(faces)} draw commands')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('rom', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('positions', type=Path)
    args = parser.parse_args()
    write(args.rom.read_bytes(), args.output, args.positions)
