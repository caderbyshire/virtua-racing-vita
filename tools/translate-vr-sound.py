"""Specialize the arcade 68000 sound program into native C at package build time."""
import argparse
import re
import struct
from pathlib import Path


# The sound driver and interrupt entries occupy the first 8 KiB. Tunes and
# instrument tables above it remain data. Each even address is an entry so
# computed jumps do not rely on any particular race recording.
DRIVER_SIZE = 0x2000
PAGE_BYTES = 256


def handlers(ops):
    bodies = dict(re.findall(r'static void (m68k_op_\w+)\(void\)\s*\n(\{.*?\n\})', ops, re.S))
    entries = re.findall(r'\{(m68k_op_\w+)\s*,\s*(0x\w+),\s*(0x\w+),\s*\{\s*(\d+),', ops)
    if not entries or not bodies:
        raise ValueError('unrecognized Musashi instruction table')
    table = [None] * 65536
    for name, mask, match, cycles in entries:
        free_bits = 0xffff ^ int(mask, 16)
        subset = free_bits
        while True:
            table[int(match, 16) | subset] = (name, int(cycles)) if int(cycles) else None
            if subset == 0:
                break
            subset = (subset - 1) & free_bits
    return bodies, table


def translate(rom, ops):
    if len(rom) < DRIVER_SIZE:
        raise ValueError('truncated sound CPU program')
    words = struct.unpack_from('>' + str(DRIVER_SIZE // 2) + 'H', rom)
    bodies, table = handlers(ops)
    used = sorted({table[w][0] for w in words if table[w]})
    lines = ['/* Generated from the local sound ROM and Musashi handlers. */',
             '#include <stdint.h>', 'static const uint16_t vr_sound_words[] = {']
    for i in range(0, len(words), 12):
        lines.append('    ' + ', '.join(f'0x{w:04x}' for w in words[i:i + 12]) + ',')
    lines.extend(['};', '''
/* Validate the data once when a board opens. A different sound ROM keeps its
   normal execution path. Code that leaves the immutable image can do so too. */
int vr_sound_matches(const unsigned char *rom, size_t size)
{
    if (size < sizeof(vr_sound_words)) return 0;
    for (size_t i = 0; i < sizeof(vr_sound_words)/sizeof(*vr_sound_words); ++i)
        if (vr_sound_words[i] != ((rom[2*i] << 8) | rom[2*i+1])) return 0;
    return 1;
}
int vr_sound_enabled;

static inline unsigned vr_sound_word(void)
{
    const unsigned pc = REG_PC;
    if ((pc & 1) || pc >= sizeof(vr_sound_words)) return m68ki_read_imm_16();
    REG_PC = pc + 2;
    return vr_sound_words[pc >> 1];
}
static inline unsigned vr_sound_long(void)
{
    const unsigned pc = REG_PC;
    if ((pc & 1) || pc > sizeof(vr_sound_words)-4) return m68ki_read_imm_32();
    REG_PC = pc + 4;
    return ((unsigned)vr_sound_words[pc >> 1] << 16) | vr_sound_words[(pc >> 1)+1];
}
#undef REG_IR
#define REG_IR opcode
#define m68ki_read_imm_8() (vr_sound_word() & 255u)
#define m68ki_read_imm_16() vr_sound_word()
#define m68ki_read_imm_32() vr_sound_long()
'''])
    for name in used:
        lines.extend([f'static inline void vr_{name}(unsigned opcode)', bodies[name]])
    lines.extend(['#undef m68ki_read_imm_8', '#undef m68ki_read_imm_16', '#undef m68ki_read_imm_32',
                  '#undef REG_IR', '#define REG_IR m68ki_cpu.ir'])
    for base in range(0, DRIVER_SIZE, PAGE_BYTES):
        lines.extend([f'static int vr_sound_page_{base:04x}(void)', '{', '    int ran = 0;',
                      '    do {', '        switch (REG_PC) {'])
        for pc in range(base, base + PAGE_BYTES, 2):
            opcode = words[pc // 2]
            if table[opcode] is None:
                continue
            name, cycles = table[opcode]
            lines.append(f'        case 0x{pc:04x}:')
            # The timer flag only advances after the 68000 returns its slice.
            # Run one complete poll and account for identical remaining passes.
            loop = words[pc // 2:pc // 2 + 6]
            if loop[:5] == (0x207c, 0x00d0, 1, 0x1010, 0xe248) and len(loop) == 6 and loop[5] in (0x64f4, 0x65f4):
                instructions = [(pc + offset, words[(pc + offset) // 2]) for offset in (0, 6, 8, 10)]
                # LSR.W #1 adds two clocks. The taken branch uses its table cost.
                period = sum(table[op][1] for _, op in instructions) + 2
                lines.append(f'            if (GET_CYCLES() >= {period}) {{')
                for addr, op in instructions:
                    handler, cost = table[op]
                    lines.append(f'                REG_PPC = 0x{addr:04x}; REG_PC = 0x{addr+2:04x}; REG_IR = 0x{op:04x};')
                    lines.append(f'                vr_{handler}(0x{op:04x}); USE_CYCLES({cost});')
                # The high byte of D0.W shifts down on every poll. Let it
                # settle before skipping. A fresh MOVE.B then supplies all
                # significant input bits to LSR, reproducing D0 and the CCR.
                lines.extend([f'                if (REG_PC == 0x{pc:04x} && !(REG_D[0] & 0xff80u))',
                              f'                    USE_CYCLES((GET_CYCLES() / {period}) * {period});',
                              '                break;', '            }'])
            else:
                lines.append(f'            m68ki_instr_hook(0x{pc:04x});')
            lines.extend([f'            REG_PPC = 0x{pc:04x}; REG_PC = 0x{pc+2:04x}; REG_IR = 0x{opcode:04x};',
                          f'            vr_{name}(0x{opcode:04x});',
                          f'            USE_CYCLES({cycles}); break;'])
        lines.extend(['        default: return ran;', '        }', '        ran = 1;',
                      '    } while (GET_CYCLES() > 0);', '    return 1;', '}'])
    lines.extend(['static int vr_sound_run(void)', '{', '    switch (REG_PC >> 8) {'])
    lines.extend(f'    case {base//PAGE_BYTES}: return vr_sound_page_{base:04x}();'
                 for base in range(0, DRIVER_SIZE, PAGE_BYTES))
    lines.extend(['    default: return 0;', '    }', '}', ''])
    # Exception timing may consult the current opcode even in native code.
    # The port's fixed clock table contains only instructions its driver uses.
    lines.extend(['#ifdef VR_STATIC_SOUND_ONLY','const unsigned char vr_sound_costs[0x10000] = {'])
    for opcode in sorted(set(words)):
        if table[opcode]:
            lines.append(f'    [0x{opcode:04x}] = {table[opcode][1]},')
    lines.extend(['};','#endif',''])
    return '\n'.join(lines)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('rom', 'handlers', 'output'):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    source = translate(args.rom.read_bytes(), args.handlers.read_text())
    if not args.output.exists() or args.output.read_text() != source:
        args.output.write_text(source)
