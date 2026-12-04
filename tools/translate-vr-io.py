"""Generate ARM-compilable steering and pedal firmware from the cabinet I/O ROM."""
import argparse
import re
from pathlib import Path


def translate(rom, core):
    mapped = rom[:0x4000]
    if len(mapped) != 0x4000:
        raise ValueError('truncated cabinet I/O firmware')
    lines = ['/* Generated from the local I/O board ROM and the Z80 core. */',
             '#include <string.h>', 'static const uint8_t io_program[0x4000] = {']
    for i in range(0, len(mapped), 32):
        lines.append('    ' + ','.join(map(str, mapped[i:i+32])) + ',')
    lines.extend(['};', '''
int vr_io_matches(const uint8_t *rom) { return !memcmp(rom, io_program, sizeof(io_program)); }
static inline uint8_t io_nextb(z80 *z)
{
    return z->pc < sizeof(io_program) ? io_program[z->pc++] : nextb(z);
}
static inline uint16_t io_nextw(z80 *z)
{
    if (z->pc >= sizeof(io_program)-1) return nextw(z);
    unsigned pc = z->pc;
    z->pc += 2;
    return io_program[pc] | (io_program[pc+1] << 8);
}
#define nextb io_nextb
#define nextw io_nextw
'''])
    # Compile the established core's flag and cycle rules with fixed opcodes.
    # All writable memory, EEPROM and ADC accesses still go through the board.
    for name in ('exec_opcode', 'exec_opcode_cb', 'exec_opcode_ed', 'exec_opcode_ddfd', 'exec_opcode_dcb'):
        match = re.search(r'^void ' + name + r'(\([^;{}]*\) \{.*?^\})', core, re.S | re.M)
        if not match:
            raise ValueError(f'missing Z80 handler {name}')
        lines.append('static inline __attribute__((always_inline)) void io_' + name + match[1])
    lines.extend(['#undef nextb', '#undef nextw'])
    for page in range(12):
        lines.extend([f'static void io_page_{page}(z80 *z)', '{', '    switch (z->pc & 255u) {'])
        for low in range(256):
            pc = page*256 + low
            opcode = mapped[pc]
            second = mapped[pc+1]
            lines.append(f'    case 0x{low:02x}:')
            if opcode in (0xdd, 0xfd, 0xed, 0xcb):
                lines.append(f'        z->pc = 0x{pc+2:04x}; z->cyc += cyc_00[0x{opcode:02x}]; inc_r(z);')
                if opcode in (0xdd, 0xfd):
                    register = 'ix' if opcode == 0xdd else 'iy'
                    if second == 0xcb:
                        offset = mapped[pc+2]
                        lines.append(f'        z->cyc += cyc_ddfd[0xcb]; inc_r(z); z->pc = 0x{pc+4:04x};')
                        lines.append(f'        io_exec_opcode_dcb(z, 0x{mapped[pc+3]:02x}, displace(z, z->{register}, 0x{offset:02x})); break;')
                    else:
                        lines.append(f'        io_exec_opcode_ddfd(z, 0x{second:02x}, &z->{register}); break;')
                else:
                    suffix = 'ed' if opcode == 0xed else 'cb'
                    lines.append(f'        io_exec_opcode_{suffix}(z, 0x{second:02x}); break;')
            else:
                lines.append(f'        z->pc = 0x{pc+1:04x}; io_exec_opcode(z, 0x{opcode:02x}); break;')
        lines.extend(['    }', '}'])
    lines.extend(['void vr_io_step(z80 *z)', '{',
                  '    if (z->halted || z->pc >= 0xc00) { z80_step(z); return; }',
                  '    switch (z->pc >> 8) {'])
    for page in range(12):
        lines.append(f'    case {page}: io_page_{page}(z); break;')
    lines.extend(['    }', '    process_interrupts(z);', '}', ''])
    # The steering board burns time with DEC A / JR NZ back to DEC A. Only
    # taken iterations are combined. Leave the terminating branch and any
    # partially executed iteration to the instruction path.
    delay = mapped[0x910:0x913] == bytes.fromhex('3d 20 fd')
    lines.append('void vr_io_run(z80 *z, unsigned long ticks) {')
    lines.append('    const unsigned long start = z->cyc;')
    lines.append('    while (z->cyc - start < ticks) {')
    if delay:
        lines.extend('''        if (z->pc == 0x910 && !z->halted && !z->iff_delay &&
            !z->int_pending && !z->nmi_pending) {
            unsigned long count = (ticks - (z->cyc - start)) / 16;
            const unsigned taken = (uint8_t)(z->a - 1);
            if (count > taken) count = taken;
            if (count) {
                z->a = dec(z, (uint8_t)(z->a - count + 1));
                z->r = (z->r & 0x80) | ((z->r + 2 * count) & 0x7f);
                z->mem_ptr = z->pc;
                z->cyc += 16 * count;
                continue;
            }
        }'''.splitlines())
    lines.extend(['        vr_io_step(z);', '    }', '}', ''])
    return '\n'.join(lines)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for item in ('rom', 'core', 'output'):
        parser.add_argument(item, type=Path)
    args = parser.parse_args()
    args.output.write_text(translate(args.rom.read_bytes(), args.core.read_text()))
