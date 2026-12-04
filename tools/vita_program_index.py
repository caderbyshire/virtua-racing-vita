"""Index all resumable instruction addresses in the offline V60 translation."""
import re


def native_index(program):
    table = program.split("const rec_entry rec_table[] = {", 1)[1].split("};", 1)[0]
    starts = [int(x, 16) for x in re.findall(r"\{ 0x([0-9a-f]+), t_[0-9a-f]+ \}", table)]
    if not starts or starts != sorted(set(starts)) or len(starts) >= 65535:
        raise ValueError("unexpected translated procedure table")
    owners = {pc: index + 1 for index, pc in enumerate(starts)}
    bodies = re.split(r"^void v60_gen::f_([0-9a-f]+)\(\)", program, flags=re.M)
    for name, body in zip(bodies[1::2], bodies[2::2]):
        entry = int(name, 16)
        cases = re.findall(r"^\s*case 0x([0-9a-f]+): goto L_([0-9a-f]+);", body, re.M)
        if not cases or (name, name) not in cases or any(a != b for a, b in cases):
            raise ValueError(f"unexpected native resume switch in {name}")
        for pc, _ in cases:
            owners.setdefault(int(pc, 16), owners[entry])
    pages = sorted({pc >> 8 for pc in owners})
    first = pages[0]
    directory = [0] * (pages[-1] - first + 1)
    rows = [[0] * 256]
    for page in pages:
        directory[page - first] = len(rows)
        rows.append([owners.get((page << 8) + offset, 0) for offset in range(256)])
    def values(array):
        return "\n".join("    " + ",".join(map(str, array[i:i + 32])) + ","
                         for i in range(0, len(array), 32))
    lines = ["// Generated from resumable native labels. Zero denotes an unmapped instruction.",
             "#include <cstdint>", "static constexpr uint16_t vr_page_directory[] = {",
             values(directory), "};", "static constexpr uint16_t vr_page_entries[][256] = {"]
    for row in rows:
        lines.extend(["{", values(row), "},"])
    lines += ["};", "static inline unsigned vr_native_owner(uint32_t pc)", "{",
              f"    const uint32_t page = (pc >> 8) - 0x{first:x}u;",
              f"    if (page >= {len(directory)}u) return 0;",
              "    return vr_page_entries[vr_page_directory[page]][pc & 255];", "}", ""]
    return "\n".join(lines), len(owners), len(starts)
