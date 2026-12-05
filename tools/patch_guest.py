#!/usr/bin/env python3
"""Build build/guest.bin and resolve Android libc data and GOT/rel.ro function-pointer symbols."""
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "recomp"))
from elf_image import Image, DT_JMPREL, DT_PLTRELSZ, R_ARM_JUMP_SLOT  # noqa: E402

PLT_BASE = 0x297D4C

# Guest data cells populated by runtime/guest_data.c above image_end (0x8b85bc)
SYMBOLS = {
    "_ctype_": 0x00900000,
    "_tolower_tab_": 0x00900200,
    "_toupper_tab_": 0x00900480,
    "__sF": 0x00902000,
    "__stack_chk_guard": 0x00902200,
    "__dso_handle": 0x00902204,
}


def main() -> int:
    img = Image(ROOT / "analysis/apk_extract/lib/armeabi-v7a/libFast5.so")
    img.apply_relocations()

    jmprel = img.dyn[DT_JMPREL]
    pltrelsz = img.dyn[DT_PLTRELSZ]
    plt_by_name = {}
    for i in range(pltrelsz // 8):
        _off, r_info = struct.unpack_from("<II", img.mem, jmprel + i * 8)
        name = img.syms[r_info >> 8]["name"]
        plt_by_name[name] = PLT_BASE + i * 12

    patched_data = 0
    patched_fn = 0
    for off, name, rtype in getattr(img, "undefined_relocs", []):
        if rtype == R_ARM_JUMP_SLOT:
            continue
        if name in SYMBOLS:
            struct.pack_into("<I", img.mem, off, SYMBOLS[name])
            patched_data += 1
        elif name in plt_by_name:
            struct.pack_into("<I", img.mem, off, plt_by_name[name])
            patched_fn += 1
        else:
            print(f"WARN: unresolved non-PLT symbol {name} at 0x{off:08x} (type {rtype})")

    out = ROOT / "build/guest.bin"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(bytes(img.mem))
    print(f"patched {patched_data} data + {patched_fn} fn-ptr symbol slot(s); wrote {out} ({len(img.mem):,} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
