# Fast Five: The Movie HD Native Port — Rules (`R1`–`R8`)

1. **R1 — No emulation / no interpreter / no JIT:** All guest ARMv7/Thumb functions from `libFast5.so` are statically lifted via Ghidra P-code into compiled C11 (`build/link/chunk_*.c`) and linked natively into `fastfive_win.exe`.
2. **R2 — Immutable inputs:** `00742-Fast-5-HD-1.0.9-PowerVR.apk` and all files inside `GloftF5HP/` (`660` entries tracked in `analysis/data-manifest.sha256`) are strictly read-only. Never modify, rename, unpack into, or patch game data files; all writes redirect to `build/userdata/` (or `userdata/`).
3. **R3 — Runtime fixes in host bridges/overrides only:** Engine bugs exposed by modern desktop drivers (such as the `#endif]` shader typo in `DefaultEffects.bdae`, `mp4v` Media Foundation decoding attributes, `2D` ortho/scissor `800x480` canvas scaling, or `s_GameplayFactorLOD` frustum sign) are handled cleanly in `runtime/` (`gl_win32.c`, `movie.c`, `overrides.c`).
4. **R4 — Strict C11 cleanliness:** Every C module in `runtime/` compiles with `-std=c11 -Wall -Wextra -Werror`.
5. **R5 — Self-contained distribution:** ANGLE DLLs (`libEGL.dll`, `libGLESv2.dll`, `d3dcompiler_47.dll`) are staged alongside the linked executable in `build/`. No personal paths are hardcoded in scripts or runtime code.
6. **R6 — Differential & smoke verification:** Lifting semantics are validated via `recomp/batch_diff.py`, `.init_array` via `--boot`, and graphics/audio/controls via automated screenshot/input runs.
7. **R7 — Repository hygiene:** Build outputs (`build/`), extracted APK files (`analysis/apk_extract/`), P-code dumps, and copyrighted game data remain gitignored.
8. **R8 — Observed facts only:** Documentation records only verified addresses, counts, and test outputs actually observed in this workspace.
