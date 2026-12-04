"""Split the upstream generated translation into small compilation units for VitaSDK."""
from pathlib import Path
import hashlib
import re
import sys
from vita_program_index import native_index
from vita_race_math import lower_racing_math

if len(sys.argv) not in (3, 4):
    raise SystemExit(f"usage: {sys.argv[0]} SOURCE DESTINATION [MAIN_ROM]")
source, destination = map(Path, sys.argv[1:3])
text = source.read_text()
if len(sys.argv) == 4 and re.search(r'^\s*n = EXEC\(\);', text, re.M):
    raise ValueError("Vita game listing contains an untranslated V60 instruction")

# The disassembler and the game CPU use little-endian signed branch offsets.
# Freeze only the PC-relative operands of instructions in fixed program ROM.
rom = Path(sys.argv[3]).read_bytes() if len(sys.argv) == 4 else b""
label = re.compile(r'^L_([a-f0-9]+): // (.*)')
relative_branch = re.compile(r'^(\s*)PC \+= \(int(8|16)_t\)OpRead\2\(PC \+ ([12])\);$')
lines = text.splitlines(keepends=True)
pc, disassembly = 0, ''
for index, line in enumerate(lines):
    if line.startswith('L_'):
        match = label.match(line)
        pc, disassembly = (int(match[1], 16), match[2]) if match else (0, '')
    if 'OpRead' not in line or not 0xf80000 <= pc < 0x1000000:
        continue
    match = relative_branch.match(line)
    if not match:
        continue
    start = pc + int(match[3])
    end = start + int(match[2]) // 8
    if end > min(len(rom), 0x1000000):
        continue
    offset = int.from_bytes(rom[start:end], 'little', signed=True)
    target = (pc + offset) & 0xffffff
    if not re.search(rf'\b{target:06x}\b', disassembly, re.I):
        raise ValueError(f'ROM branch at {pc:06x} disagrees with listing: {disassembly}')
    lines[index] = f'{match[1]}PC += {offset};\n'
text = ''.join(lines)

if rom:
    text, math_sites = lower_racing_math(text)
    print(f"Lowered {math_sites} complete cabinet arithmetic requests to native calls.")
    text = text.replace("struct v60_gen : v60_device {", """struct v60_gen : v60_device {
    bool racing_math(unsigned kind, uint32_t left, uint32_t right, uint32_t read_pc, unsigned dest);""")

# These loops poll a work RAM byte written by the scanline interrupt handler.
# At a loop head with no interrupt pending it stays constant until the next
# slice. Leave at least one complete real iteration before that boundary to
# materialize the same flags, registers and partially executed instruction.
def batch_polling_loop(program, instructions, condition, increments_r0=False):
    labels = [f"L_{pc}: // {op}" for pc, op in instructions]
    start = program.index(labels[0] + "\n")
    end = program.index("\n}", start)
    actual = re.findall(r"^L_[0-9a-f]+: // .*", program[start:end], re.M)
    if actual[:len(labels)] != labels:
        raise ValueError(f"Unexpected polling loop at {instructions[0][0]}")
    head = start + len(labels[0])
    update = "\n\t\tm_reg[0] += static_cast<uint32_t>(iterations);" if increments_r0 else ""
    return program[:head] + f"""
\tif (rec::cycles > 48 && !irq_line_up() && ({condition})) {{
\t\tconst int iterations = (rec::cycles - 25) / 24;{update}
\t\trec::cycles -= iterations * 24;
\t}}""" + program[head:]

flag = "m_program->read_byte(0x500501)"
text = batch_polling_loop(text, [
    ("fe13db", "mov.b   500501, R0"), ("fe13e2", "test1   #0, R0"), ("fe13e5", "be      FE13DB"),
], f"({flag} & 1) == 0")
text = batch_polling_loop(text, [
    ("fe13e7", "mov.b   500501, R0"), ("fe13ee", "test1   #0, R0"), ("fe13f1", "bne     FE13E7"),
], f"({flag} & 1) != 0")
text = batch_polling_loop(text, [
    ("fe1433", "inc.w   R0"), ("fe1435", "cmp.b   #2, 500501"), ("fe143d", "blt     FE1433"),
], f"static_cast<int8_t>({flag}) < 2", increments_r0=True)

# Use the source-level controls routine when the whole calculation and its
# condition-code tail fit before the next scanline. An interrupt or a shorter
# contribution to this frame uses the original independently resumable labels.
controls_digest = "2043f70683d14e7ac2a6cb20282ceab07488e6a6e19d9f7202d46cd434a38c3c"
if hashlib.sha256(rom[0xfe6776:0xfe68a9]).hexdigest() == controls_digest:
    marker = "L_fe6776: // movz.bw 501010[PC], R0\n"
    assert text.count(marker) == 1
    text = text.replace(marker, marker + """#if defined(__vita__) || defined(VR_SOURCE_CONTROLS)
	if (rec::cycles > 50 * 8 && !irq_line_up()) {
		rec::cycles -= 8 * vr_race_inputs(*m_program, m_reg);
		PC = 0xfe688f;
		goto L_fe688f;
	}
#endif
""")

# The scenery and pit routines each append a 3x4 transformation to the list.
# Their command marker remains at its own PC for object ownership callbacks.
matrix_digest = "aa0605643166a6edd1fc45c13ef7cbfe99ab8020182ad647bfc933320573ba2b"
for address in (0xff8504, 0xff85dc):
    resume = address + 56
    if hashlib.sha256(rom[address:resume]).hexdigest() != matrix_digest:
        continue
    marker = f"L_{address:x}: // mov.w   #8800000, [R24]\n"
    assert text.count(marker) == 1
    text = text.replace(marker, marker + f"""#if defined(__vita__) || defined(VR_SOURCE_MATRIX)
	if (rec::cycles > 13 * 8 && !irq_line_up() && m_reg[23]==0xd80000 && m_reg[24]==0xd80010 &&
		static_cast<model1 &>(m_bus).copy_racing_matrix(m_reg[5])) {{
		m_reg[5]+=48;
		rec::cycles-=13*8;
		PC=0x{resume:x};
		goto L_{resume:x};
	}}
#endif
""")

drive_digest = "ef43c11ff2cb71d87f5c76ef0280a497a1611b7501993d2d324ba362cf5db6dc"
if hashlib.sha256(rom[0xfed1f3:0xfed274]).hexdigest() == drive_digest:
    for entry, resume, steps, instruction in [
        (0xfed1f3, 0xfed22f, 13, "mov.w   #1000000, [R24]"),
        (0xfed240, 0xfed274, 9, "mov.w   156[R25], R0"),
    ]:
        marker = f"L_{entry:x}: // {instruction}\n"
        assert marker in text  # Some independently callable entries share the same tail.
        text = text.replace(marker, marker + f"""#if defined(__vita__) || defined(VR_SOURCE_MATRIX)
	if (rec::cycles>{steps}*8 && !irq_line_up() && !m_stall_io &&
		m_reg[23]==0xd80000 && m_reg[24]==0xd80010 && static_cast<model1 &>(m_bus).racing_drivetrain()) {{
		m_instflags=0x20; m_amflag=m_flag1=0; m_amout=m_op1=m_reg[23];
		m_amlength1=1; m_amlength2=0; m_modwritevalw=m_reg[0];
		rec::cycles-={steps}*8; PC=0x{resume:x}; goto L_{resume:x};
	}}
#endif
""")

view_digest = "efddc167c96e5916846d58a6586dbf5a1139b1a406151021aa47f9ee834acb6c"
if hashlib.sha256(rom[0xff84cb:0xff8500]).hexdigest() == view_digest:
    marker = "L_ff84cb: // mov.w   R2, 5017F0[PC]\n"
    assert text.count(marker) == 1
    text = text.replace(marker, marker + """#if defined(__vita__) || defined(VR_SOURCE_MATRIX)
	if (rec::cycles>13*8 && !irq_line_up() && static_cast<model1 &>(m_bus).append_racing_view(m_modwritevalw)) {
		m_instflags=0xe0; m_flag1=m_amflag; m_flag2=1;
		m_op2=2; m_op1=m_amout=m_modwritevalw; m_amlength1=m_amlength2=1;
		_Z=_S=_OV=_CY=0;
		rec::cycles-=13*8; PC=0xff8500; goto L_ff8500;
	}
#endif
""")

object_digest = "8f34ae60e332ef31b81805f002ce6e7c20959d05cfe6b38152817cacb924dd7b"
if hashlib.sha256(rom[0xff853c:0xff857b]).hexdigest() == object_digest:
    marker = "L_ff853c: // mov.w   [R0+], R3\n"
    assert text.count(marker) == 1
    text = text.replace(marker, marker + """#if defined(__vita__) || defined(VR_SOURCE_MATRIX)
	if (rec::cycles>13*8 && !irq_line_up()) {
		uint16_t kind;
		uint32_t limit;
		unsigned steps=static_cast<model1 &>(m_bus).append_racing_object(kind,limit);
		if (steps==2) {
			m_instflags=0x63; m_flag1=m_amflag; m_op1=m_amout=m_modwritevalw=0;
			m_amlength1=1; m_amlength2=0;
			rec::cycles-=16; PC=0xff857b; goto L_ff857b;
		}
		if (steps) {
			uint16_t compared=kind;
			SUBW(compared,17,0);
			m_op2=kind; m_modm=m_amflag=m_flag1=m_flag2=0;
			m_instflags=0xa0; m_amout=m_op1=m_modwritevalw=limit;
			m_amlength1=5; m_amlength2=1;
			rec::cycles-=8*steps; PC=0xff853c; goto L_ff853c;
		}
	}
#endif
""")

cell_digest = "101e4f18f85f75cd36a665e39aa46dad7eb0004f22465e7435883cb3a82aa6e7"
if hashlib.sha256(rom[0xfed52b:0xfed55d]).hexdigest() == cell_digest:
    marker = "L_fed52b: // cvt.sw  R5, R5\n"
    assert text.count(marker) == 1
    text = text.replace(marker, marker + """#if defined(__vita__) || defined(VR_SOURCE_MATRIX)
	if (rec::cycles > 10*8 && !irq_line_up() &&
	    vr_road_cell(m_reg[5],m_reg[6],TKCW,m_reg[5],m_reg[6],m_modwritevalw)) {
		m_amlength1=0; m_amlength2=1; m_flag1=m_amflag; m_amflag=m_flag2=1;
		m_amout=m_op2=5; m_op1=m_reg[6]; m_instflags=0xe1;
		_Z=(m_reg[5]==0); _S=_OV=_CY=0;
		rec::cycles-=10*8; PC=0xfed55d;
		goto L_fed55d;
	}
#endif
""")

contact_digest = "265cc801f423016699099fc04cbcf7ca614cd90883d802951ad2902e7c9259a6"
if hashlib.sha256(rom[0xfed56f:0xfed5d7]).hexdigest() == contact_digest:
    marker = "L_fed56f: // mov.w   #1B010000, [R24]\n"
    assert text.count(marker) == 1
    text = text.replace(marker, marker + """#if defined(__vita__) || defined(VR_SOURCE_MATRIX)
	if (rec::cycles > 19*8 && !irq_line_up() && !m_stall_io && m_reg[24]==0xd80010 &&
	    static_cast<model1 &>(m_bus).racing_road_contact(m_reg[1],m_reg[5],m_reg[0],m_reg[2],m_reg[0],m_reg[1])) {
		m_modwritevalb=0xff; m_modwritevalh=0x8001; m_modwritevalw=m_reg[1];
		m_op2=0x8001; m_amout=m_op1=0xd20000;
		m_amflag=m_flag1=m_flag2=0; m_amlength1=5; m_amlength2=0;
		m_modm=1; m_instflags=0x21;
		_Z=1; _S=_OV=_CY=0;
		rec::cycles-=19*8; PC=0xfed5d7;
		goto L_fed5d7;
	}
#endif
""")

chassis_digest = "5d97c47557e648ddfc36ea3bfdd167f0549b4cc2680cd84841cfca543ad9b34b"
if hashlib.sha256(rom[0xfeda02:0xfedac9]).hexdigest() == chassis_digest:
    marker = "L_feda02: // mov.w   #2800000, [R24]\n"
    assert text.count(marker) == 1
    text = text.replace(marker, marker + """#if defined(__vita__) || defined(VR_SOURCE_MATRIX)
	if (rec::cycles > 39 * 8 && !irq_line_up() && m_reg[23]==0xd80000 && m_reg[24]==0xd80010 &&
		static_cast<model1 &>(m_bus).project_racing_car(m_reg[25])) {
		m_reg[3]=0xfd3856;
		m_reg[4]=m_reg[25]+0xa2;
		rec::cycles-=39*8;
		PC=0xfedac9;
		goto L_fedac9;
	}
#endif
""")

rank_digest = "cbe2e2f8659aa21e3e76c7363fb28202cfc34f4ad900520b7e16d92bb9ca62a9"
if hashlib.sha256(rom[0xfea5d7:0xfea616]).hexdigest() == rank_digest:
    marker = "L_fea5d7: // inc.w   R3\n"
    assert text.count(marker) == 1
    text = text.replace(marker, marker + """#if defined(__vita__) || defined(VR_SOURCE_MATRIX)
	{
		static const bool watch=getenv("M1_WATCHW")!=nullptr;
		if (!watch && !irq_line_up()) {
			auto &board=static_cast<model1 &>(m_bus);
			const int steps=vr_rank_car(board.nvram(),board.work_ram(),m_reg,rec::cycles);
			if (steps) {
				rec::cycles-=8*steps;
				PC=0xfea616;
				goto L_fea616;
			}
		}
	}
#endif
""")

steering_digest = "8d3a06464fd1b5ded216bd06e194b73168800113d6802b3f5fc0fb56f55d2cee"
if hashlib.sha256(rom[0xfece36:0xfece6b]).hexdigest() == steering_digest:
    marker = "L_fece36: // sub.h   36[R25], R4\n"
    assert text.count(marker) == 1
    text = text.replace(marker, marker + """#if defined(__vita__) || defined(VR_SOURCE_MATRIX)
	static const bool watch_steering_writes=getenv("M1_WATCHW")!=nullptr;
	if (!watch_steering_writes && rec::cycles>14*8 && !irq_line_up() && vr_follow_road(*m_program,m_reg)) {
		rec::cycles-=13*8;
		PC=0xfece67;
		goto L_fece67;
	}
#endif
""")

motion_digest = "ccd9341fe1078344382064e729360c7143c7d4c8195b4d9e26bc020530c41fc5"
if hashlib.sha256(rom[0xfece76:0xfecec4]).hexdigest() == motion_digest:
    marker = "L_fece76: // mov.w   #E800000, [R24]\n"
    assert text.count(marker) == 1
    text = text.replace(marker, marker + """#if defined(__vita__) || defined(VR_SOURCE_MATRIX)
	if (rec::cycles>18*8 && !irq_line_up() && m_reg[23]==0xd80000 && m_reg[24]==0xd80010 &&
		static_cast<model1 &>(m_bus).advance_racing_rival(m_reg[25],m_reg[0],m_reg[1],m_reg[2])) {
		rec::cycles-=18*8;
		PC=0xfecec4;
		goto L_fecec4;
	}
#endif
""")

tasks_digest = "16286b9c656192589c2342eb64107d8ab39b532f88f90526ec12b9ca7ac83716"
if hashlib.sha256(rom[0xfe1c18:0xfe1c60] + rom[0xfd26e0:0xfd26e4]).hexdigest() == tasks_digest:
    marker = "L_fe1c18: // dec.w   5012FC[PC]\n"
    assert text.count(marker) == 1
    text = text.replace(marker,marker + """#if defined(__vita__) || defined(VR_SOURCE_MATRIX)
	static const bool watch_tasks=getenv("M1_WATCHW")!=nullptr;
	if (!watch_tasks && rec::cycles>13*8 && !irq_line_up()) {
		auto &board=static_cast<model1 &>(m_bus);
		if (vr_next_race_task(board.nvram(),board.work_ram(),m_reg,m_flags,[&]{return board.read32(0xe0000c);})) {
			m_amflag=1;
			rec::cycles-=13*8;
			PC=0xfe1c09;
			goto L_fe1c09;
		}
	}
#endif
""")

# Fixed subroutine destinations become ordinary C++ calls. If an interrupt
# handler changed the saved return address during TICK, use the new PC.
entries = set(re.findall(r"^void v60_gen::f_([0-9a-f]+)\(\)", text, re.M))
fixed_call = re.compile(r"^L_[0-9a-f]+: // (?:jsr|bsr|call) +([0-9a-f]{6})(?:\[PC\])?(?:, .*)?$", re.I)
lines = text.splitlines(keepends=True)
target = None
direct_sites = 0
for i, line in enumerate(lines):
    if line.startswith("L_"):
        match = fixed_call.fullmatch(line.rstrip())
        target = match[1].lower() if match else None
    elif target in entries and "if (!n) { CALL(PC);" in line:
        lines[i] = line.replace("CALL(PC);", f"if (PC == 0x{target}) f_{target}(); else CALL(PC);")
        direct_sites += 1
        target = None
text = "".join(lines)
print(f"Linked {direct_sites} fixed subroutine call sites ahead of time.")

functions = list(re.finditer(r"^void v60_gen::f_[0-9a-f]+\(\)", text, re.M))
wrappers = text.index("static void t_", functions[-1].end())
destination.mkdir(parents=True, exist_ok=True)
def write(path, content):
    if not path.exists() or path.read_text() != content:
        path.write_text(content)
write(destination / "functions.h", text[:functions[0].start()])
parts = []
for offset in range(0, len(functions), 12):
    end = offset + 12
    stop = functions[end].start() if end < len(functions) else wrappers
    path = destination / f"part-{offset:04}.cpp"
    body = text[functions[offset].start():stop]
    includes = '#include "functions.h"\n'
    if 'vr_race_inputs(' in body:
        includes += '#if defined(__vita__) || defined(VR_SOURCE_CONTROLS)\n#include "vita_race_inputs.h"\n#endif\n'
    if any(call in body for call in ('.copy_racing_matrix(', '.racing_road_contact(', '.racing_drivetrain(', '.append_racing_object(', '.append_racing_view(', '.project_racing_car(', '.advance_racing_rival(', 'vr_next_race_task(', 'vr_rank_car(')):
        includes = '#if defined(__vita__) || defined(VR_SOURCE_MATRIX)\n#include "src/machine/model1.h"\n#endif\n' + includes
    if 'vr_next_race_task(' in body:
        includes += '#if defined(__vita__) || defined(VR_SOURCE_MATRIX)\n#include "vita_race_tasks.h"\n#endif\n'
    if 'vr_rank_car(' in body:
        includes = '#if defined(__vita__) || defined(VR_SOURCE_MATRIX)\n#include "vita_race_order.h"\n#endif\n' + includes
    if 'vr_road_cell(' in body:
        includes += '#if defined(__vita__) || defined(VR_SOURCE_MATRIX)\n#include "vita_road_cell.h"\n#endif\n'
    if 'vr_follow_road(' in body:
        includes += '#if defined(__vita__) || defined(VR_SOURCE_MATRIX)\n#include "vita_rival_steering.h"\n#endif\n'
    write(path, includes + body)
    parts.append(path)
for old in destination.glob("part-*.cpp"):
    if old not in parts:
        old.unlink()
index, labels_count, functions_count = native_index(text)
write(destination / "vr-native-index.inc", index)
table_header = '#include "functions.h"\n'
if rom:
    condition = 'defined(__vita__) || defined(VR_SOURCE_MATH)'
    table_header = (f'#if {condition}\n#include "src/machine/model1.h"\n#endif\n' + table_header +
                    f'#if {condition}\n#include "vita_race_math.inc"\n#endif\n')
write(destination / "table.cpp", table_header + text[wrappers:] + """
#include "vr-native-index.inc"
const rec_entry *vr_native_entry(uint32_t pc)
{
    const unsigned owner = vr_native_owner(pc);
    return owner ? rec_table + owner - 1 : nullptr;
}
""")
print(f"Indexed {labels_count} native instruction addresses in {functions_count} game routines.")
