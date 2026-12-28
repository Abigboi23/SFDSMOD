"""
Static x64 PE/RTTI/PDB-free index builder for DarkSoulsRemastered.exe.
Uses .pdata RUNTIME_FUNCTION tables, MSVC x64 RTTI CompleteObjectLocator + vftables,
and RIP-relative LEA string references from REA-extracted string tables to build
a fast Ghidra seed file (REA_GHIDRA_SEED_FILE) and subsystem map.
"""

import bisect
import json
import re
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DSR_EXE = Path(r"C:\Program Files (x86)\Steam\steamapps\common\DARK SOULS REMASTERED\DarkSoulsRemastered.exe")
ANALYSIS_DIR = ROOT / "analysis"

IMAGE_BASE = 0x140000000

# Observed PE section layout (from objdump -h on DarkSoulsRemastered.exe)
SECTIONS = [
    (".text0", 0x140001000, 0x00000400, 0x0129B400),
    (".rdata", 0x14129D000, 0x0129B800, 0x00787C00),
    (".data",  0x141A25000, 0x01A23400, 0x00141A00),
    (".pdata", 0x141D0B000, 0x01B64E00, 0x00152A00),
]

TEXT0_VA, TEXT0_OFF, TEXT0_SIZE = SECTIONS[0][1], SECTIONS[0][2], SECTIONS[0][3]
RDATA_VA, RDATA_OFF, RDATA_SIZE = SECTIONS[1][1], SECTIONS[1][2], SECTIONS[1][3]
DATA_VA, DATA_OFF, DATA_SIZE = SECTIONS[2][1], SECTIONS[2][2], SECTIONS[2][3]
PDATA_VA, PDATA_OFF, PDATA_SIZE = SECTIONS[3][1], SECTIONS[3][2], SECTIONS[3][3]


def va_to_off(va: int):
    for _, sec_va, sec_off, sec_size in SECTIONS:
        if sec_va <= va < sec_va + sec_size:
            return sec_off + (va - sec_va)
    return None


def sanitize_symbol(s: str, max_len: int = 90) -> str:
    s = s.replace(".?AV", "").replace(".?AU", "")
    s = re.sub(r"@@$", "", s)
    parts = [p for p in s.split("@") if p]
    if len(parts) > 1:
        parts.reverse()
        s = "::".join(parts)
    s = re.sub(r"[^A-Za-z0-9_:]+", "_", s).strip("_")
    if not s:
        s = "sym"
    if s[0].isdigit():
        s = "s_" + s
    return s[:max_len]


def main():
    exe = DSR_EXE.read_bytes()

    # 1. Parse .pdata functions
    funcs = []
    for off in range(PDATA_OFF, PDATA_OFF + PDATA_SIZE, 12):
        b, e, _ = struct.unpack_from("<III", exe, off)
        if b == 0 and e == 0:
            continue
        funcs.append((IMAGE_BASE + b, IMAGE_BASE + e))
    funcs.sort()
    func_starts = [f[0] for f in funcs]
    func_set = set(func_starts)

    def find_func(va: int):
        i = bisect.bisect_right(func_starts, va) - 1
        if i >= 0 and funcs[i][0] <= va < funcs[i][1]:
            return funcs[i]
        return None

    # 2. Recover MSVC x64 RTTI TypeDescriptors in .data
    data_json = json.loads((ANALYSIS_DIR / "dsr_data_strings.json").read_text(encoding="utf-16"))
    td_rva_to_name = {}
    for item in data_json["normalized_result"]["strings"]:
        val = item["value"]
        if val.startswith(".?AV") or val.startswith(".?AU"):
            name_off = item["offset"]
            td_off = name_off - 0x10  # x64 RTTI TypeDescriptor: 8B pVFTable, 8B spare, name[]
            if DATA_OFF <= td_off < DATA_OFF + DATA_SIZE:
                td_va = DATA_VA + (td_off - DATA_OFF)
                td_rva = td_va - IMAGE_BASE
                td_rva_to_name[td_rva] = val

    # 3. Scan .rdata for RTTICompleteObjectLocator (signature == 1, pSelf == col_rva)
    col_va_to_class = {}
    for off in range(RDATA_OFF, RDATA_OFF + RDATA_SIZE - 24, 4):
        sig, offset, cd_off, p_td, p_cd, p_self = struct.unpack_from("<IIIIII", exe, off)
        if sig == 1 and p_td in td_rva_to_name:
            col_va = RDATA_VA + (off - RDATA_OFF)
            if p_self == (col_va - IMAGE_BASE):
                col_va_to_class[col_va] = (td_rva_to_name[p_td], offset)

    # 4. Scan .rdata pointer-aligned slots for vftable[-1] == col_va
    vtables = []
    for off in range(RDATA_OFF, RDATA_OFF + RDATA_SIZE - 16, 8):
        ptr = struct.unpack_from("<Q", exe, off)[0]
        if ptr in col_va_to_class:
            cls_raw, sub_off = col_va_to_class[ptr]
            vft_va = RDATA_VA + off + 8 - RDATA_OFF
            methods = []
            for m_idx in range(128):
                m_off = off + 8 + m_idx * 8
                if m_off + 8 > RDATA_OFF + RDATA_SIZE:
                    break
                m_ptr = struct.unpack_from("<Q", exe, m_off)[0]
                if not (TEXT0_VA <= m_ptr < TEXT0_VA + TEXT0_SIZE):
                    break
                methods.append(m_ptr)
            if methods:
                vtables.append({
                    "raw_name": cls_raw,
                    "class_name": sanitize_symbol(cls_raw),
                    "subobject_offset": sub_off,
                    "vftable_va": f"0x{vft_va:x}",
                    "methods": [f"0x{m:x}" for m in methods],
                })

    vtables_path = ANALYSIS_DIR / "dsr_rtti_vtables.json"
    vtables_path.write_text(json.dumps({"count": len(vtables), "vtables": vtables}, indent=2), encoding="utf-8")

    # 5. Collect key subsystem seeds (vtable methods + string xref functions + their direct callees)
    rdata_json = json.loads((ANALYSIS_DIR / "dsr_rdata_strings.json").read_text(encoding="utf-16"))
    focus_keywords = [
        "WorldChrMan", "ChrIns", "PlayerIns", "PadMan", "PadManipulator",
        "DirectInput", "QInput", "ActionCtrl", "ACTION_Action_Jump",
        "AttackL:%d Jump:%d", "Fall Height", "Slope falling",
        ".msb", "MapStudio", "MAPSTUDIO_TREE_ST", "MsbMan", "MsbResCap",
        "GameParam", "FrpgHavok", "hkpCharacter",
    ]

    seed_funcs = {}  # addr -> name
    seed_labels = {}  # addr -> name

    # Add RTTI vtable methods for focus classes
    focus_vtables = [v for v in vtables if any(k.lower() in v["raw_name"].lower() for k in focus_keywords)]
    for vt in focus_vtables:
        vft_addr = int(vt["vftable_va"], 16)
        seed_labels.setdefault(vft_addr, f"vftable_{vt['class_name']}_off{vt['subobject_offset']:x}")
        for idx, m_hex in enumerate(vt["methods"][:40]):
            m_va = int(m_hex, 16)
            seed_funcs.setdefault(m_va, f"{vt['class_name']}__vfunc_{idx}")

    # Resolve RIP-relative LEA string refs for focus strings
    target_str_vas = {}
    for item in rdata_json["normalized_result"]["strings"]:
        val = item["value"]
        if any(k.lower() in val.lower() for k in focus_keywords):
            va = RDATA_VA + (item["offset"] - RDATA_OFF)
            target_str_vas[va] = val
            seed_labels.setdefault(va, "str_" + sanitize_symbol(val, 48))

    text0 = exe[TEXT0_OFF : TEXT0_OFF + TEXT0_SIZE]
    for i in range(len(text0) - 7):
        if text0[i] in (0x48, 0x4C) and text0[i + 1] == 0x8D and (text0[i + 2] & 0xC7) == 0x05:
            disp = struct.unpack_from("<i", text0, i + 3)[0]
            instr_va = TEXT0_VA + i
            target_va = instr_va + 7 + disp
            if target_va in target_str_vas:
                fn = find_func(instr_va)
                if fn:
                    tag = sanitize_symbol(target_str_vas[target_va], 40)
                    seed_funcs.setdefault(fn[0], f"fn_ref_{tag}_{fn[0]:x}")

    # Also follow 1-hop direct CALL rel32 (E8 disp32) from key focus functions so callees get created
    initial_funcs = list(seed_funcs.keys())
    for fn_start in initial_funcs[:150]:
        fn = find_func(fn_start)
        if not fn:
            continue
        start_off = fn[0] - TEXT0_VA
        end_off = min(fn[1] - TEXT0_VA, len(text0) - 5)
        for j in range(start_off, end_off):
            if text0[j] == 0xE8:
                disp = struct.unpack_from("<i", text0, j + 1)[0]
                callee = TEXT0_VA + j + 5 + disp
                if callee in func_set:
                    seed_funcs.setdefault(callee, f"sub_{callee:x}")

    lines = []
    for addr, name in sorted(seed_funcs.items()):
        lines.append(f"0x{addr:x}\tfunction\t{name}")
    for addr, name in sorted(seed_labels.items()):
        if addr not in seed_funcs:
            lines.append(f"0x{addr:x}\tlabel\t{name}")

    seeds_path = ANALYSIS_DIR / "dsr_seeds.txt"
    seeds_path.write_text("\n".join(lines) + "\n", encoding="utf-8")

    print(f".pdata functions: {len(funcs)}")
    print(f"Total MSVC RTTI vtables recovered: {len(vtables)}")
    print(f"Focus RTTI vtables: {len(focus_vtables)}")
    print(f"Total seeds written to {seeds_path}: {len(lines)} ({len(seed_funcs)} functions, {len(lines) - len(seed_funcs)} labels)")


if __name__ == "__main__":
    main()
