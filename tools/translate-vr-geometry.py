"""Compile the owner's 2048-word Virtua Racing geometry program using the shared MB86233 operations."""
from pathlib import Path
import struct
import sys


def translate(rom):
    words = struct.unpack("<2048I", rom)
    page_size = 32
    lines = [
        "// Generated from local firmware. Do not commit.",
        "bool mb86233_device::select_compiled_program()",
        "{",
        "    static constexpr u32 firmware[] = {",
    ]
    for start in range(0, len(words), 8):
        lines.append("        " + ", ".join(f"0x{op:08x}u" for op in words[start:start+8]) + ",")
    lines += [
        "    };",
        "    m_compiled_program = false;",
        "    for (unsigned pc = 0; pc < 2048; ++pc)",
        "        if (m_bus->prog_r(pc) != firmware[pc]) return false;",
        "    return m_compiled_program = true;",
        "}",
    ]
    # Fall through to the next native instruction on straight-line code. Branches
    # and repeat instructions resume at the actual PC, including across pages.
    for start in range(0, len(words), page_size):
        lines += [
            f"template<> void mb86233_device::execute_page<{start // page_size}>()",
            "{",
            f"    switch (m_pc & {page_size-1}) {{",
        ]
        for offset, opcode in enumerate(words[start:start+page_size]):
            lines += [
                f"    case {offset}:",
                f"        execute_batch<true>(0x{opcode:08x}u);",
            ]
            if offset+1 < page_size:
                stop = "m_stalled || m_icount <= 0"
                # Straight-line instructions finish their repeats inside execute_batch.
                if opcode >> 26 in (0x2f, 0x3f):
                    stop += f" || (m_pc & 0x7ff) != {start+offset+1}"
                lines += [
                    f"        if ({stop}) return;",
                    "        [[fallthrough]];",
                ]
        lines += ["    }", "}"]
    lines += [
        "void mb86233_device::execute_compiled()",
        "{",
        "    while (m_icount > 0 && !m_stalled) {",
        f"        switch ((m_pc & 0x7ff) / {page_size}) {{",
    ]
    for page in range(len(words) // page_size):
        lines.append(f"        case {page}: execute_page<{page}>(); break;")
    return "\n".join(lines + ["        }", "    }", "}", ""])


source, destination = map(Path, sys.argv[1:])
code = translate(source.read_bytes())
if not destination.exists() or destination.read_text() != code:
    destination.write_text(code)
