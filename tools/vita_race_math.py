"""Recognise complete, interruptible Model 1 arithmetic requests in the offline listing."""
import re

LABEL = re.compile(r'^L_([0-9a-f]+): // (.*)\n', re.M)
PORT_WRITE = re.compile(r'mov\.w +(.*), \[R24\]')
PORT_READ = re.compile(r'in\.w +\[R23\], R(\d+)')
REGISTER = r'm_reg\[(?:[0-9]|[12][0-9]|3[01])\]'
TERM = rf'(?:{REGISTER}|0x[0-9a-f]+)'
ADDRESS = rf'{TERM}(?: [+-] {TERM})?(?: \* [1248])?'
MEMORY = re.compile(rf'm_amout = m_program->read_dword_unaligned\(({ADDRESS})\);')


def operand(source, body):
    if reg := re.fullmatch(r'R(\d+)', source):
        value = f'm_reg[{reg[1]}]'
        if int(reg[1]) < 32 and (f'm_op1 = {value};' in body or f'm_amout = {value};' in body):
            return value, False
    if immediate := re.fullmatch(r'#([0-9A-F]+)', source):
        value = hex(int(immediate[1], 16))
        if f'm_amout = {value};' in body:
            return value, False
    # No deferred pointers, postincrement, stack pushes or other operand side effects.
    if not re.search(r'm_reg\[\d+\] (?:[+-]=|=)|\+\+|--', body):
        if address := MEMORY.search(body):
            return address[1], True
    return None


def lower_racing_math(program):
    labels = list(LABEL.finditer(program))
    inserts = []
    for index, label in enumerate(labels[:-4]):
        header = re.fullmatch(r'mov\.w +#(0|800000|1000000|1800000), \[R24\]', label[2])
        if not header:
            continue
        group = labels[index:index+5]
        left, right = (PORT_WRITE.fullmatch(m[2]) for m in group[1:3])
        dest = PORT_READ.fullmatch(group[3][2])
        if not (left and right and dest):
            continue
        pcs = [int(m[1],16) for m in group]
        bodies = [program[a.end():b.start()] for a,b in zip(group,group[1:])]
        lengths = [re.search(r'm_amlength1 = (\d+);', b) for b in bodies]
        if not all(lengths) or any(pcs[i+1]-pcs[i] != int(lengths[i][1])+(3 if i<3 else 2)
                                   for i in range(4)):
            continue
        # Each address is independently resumable. Combine only consecutive labels
        # within one procedure, without tracing past any other exit or jump target.
        if any(not b.rstrip().endswith('if (!n) goto dispatch;') or '\n}' in b for b in bodies):
            continue
        if any('m_program->write_dword_unaligned(m_reg[24], m_modwritevalw);' not in b for b in bodies[:3]):
            continue
        a, b = operand(left[1],bodies[1]), operand(right[1],bodies[2])
        target = int(dest[1])
        if not a or not b or target>31 or f'm_instflags = 0x{0x20|target:x};' not in bodies[3]:
            continue
        if 'm_io->read_dword_unaligned(m_op1)' not in bodies[3] or f'm_reg[{target}] = m_modwritevalw;' not in bodies[3]:
            continue
        operation = int(header[1],16)>>23
        kind = operation | int(a[1])<<2 | int(b[1])<<3
        code = f"""#if defined(__vita__) || defined(VR_SOURCE_MATH)
	if (racing_math({kind}, {a[0]}, {b[0]}, 0x{pcs[3]:x}, {target})) {{
		PC = 0x{pcs[4]:x};
		goto L_{pcs[4]:x};
	}}
#endif
"""
        inserts.append((label.end(),code))
    chunks, offset = [], 0
    for pos,code in inserts:
        chunks += [program[offset:pos],code]
        offset = pos
    chunks.append(program[offset:])
    return ''.join(chunks),len(inserts)
