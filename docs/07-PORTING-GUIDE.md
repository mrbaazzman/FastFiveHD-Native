# Porting Guide & Reproducible Pipeline

## Prerequisites

- MinGW-w64 `gcc` (`x86_64-w64-mingw32`, POSIX threads / UCRT) + `windres`
- Python 3.10+ (`pyelftools`, `capstone` for analysis scripts)
- Ghidra (for initial P-code extraction)
- ANGLE runtime DLLs (`libEGL.dll`, `libGLESv2.dll`, `d3dcompiler_47.dll`) staged in `build/`
- Legal `00742-Fast-5-HD-1.0.9-PowerVR.apk` + `GloftF5HP/` folder in repository root

## Step-by-Step Build

1. **Verify immutable game data & toolchain:**
   ```powershell
   python tools/bootstrap.py --no-build
   ```
2. **Extract ARMv7 P-code from `libFast5.so`:**
   ```powershell
   python tools/dump_pcode.py
   ```
   Generates `analysis/reports/pcode_all.tsv` (`20,325` functions) and recovers `102` `.ARM.exidx`-only functions into `analysis/reports/pcode_extra.tsv`.
3. **Generate `.plt` import table & patch guest image:**
   ```powershell
   python recomp/gen_imports.py
   python tools/patch_guest.py
   ```
4. **Emit C11 chunks & link (`--boot` smoke check or full build):**
   ```powershell
   python recomp/link_all.py --jobs 8
   python tools/build_win.py --force --jobs 8
   ```
   Use `--console` on `tools/build_win.py` when capturing stderr diagnostics; omit it for the windowless `-mwindows` GUI executable.
