# Porting Roadmap (`M0`–`M7`)

| Milestone | Scope | Status |
| --- | --- | --- |
| **M0** | Repo scaffold, immutable SHA-256 manifest (`660` files), APK unpack, `elf_image.py`, `gen_imports.py` (`300` imports), `patch_guest.py` | **Done** |
| **M1** | Full Ghidra P-code extraction (`pcode_all.tsv` `20,325` + `pcode_extra.tsv` `102` `.ARM.exidx` functions), `batch_diff.py` differential check (`8/8` pass) | **Done** |
| **M2** | Boot harness (`fastfive_boot_test.exe`), `cpu.h`/`mem.h`/`dispatch.c`/`imports.c`/`vfs.c`/`java_bridge.c`/`thread_win32.c`, `433/433` `.init_array` ctors with `0` faults | **Done** |
| **M3** | Win32 + ANGLE EGL 1.5 / GLES2 bridge (`99` handlers), PVRTC 4bpp/2bpp + ETC1/DXT/ATC decoders, GLSL `#endif]` shader fix | **Done** |
| **M4** | `AudioTrack` -> WinMM `waveOut` audio (`44100 Hz` stereo), Media Foundation intro MP4 playback (`LOGO_Gameloft_480x800.mp4`) | **Done** |
| **M5** | Native PC controls (`WASD`/Arrows/Space/Esc/`C`/XInput/WinMM), full-screen `800x480` 2D UI & scissor scaling over native 3D, accurate `GS_Race`/`GS_Tutorial`/`CMenuManager` detection | **Done** |
| **M6** | PC video enhancements (`Quality`, `Draw Distance`, `Anisotropic Filtering`, `FOV`, `Aspect Ratio`, `FPS Cap`, `VSync`, `F11`/`Alt+Enter` fullscreen, `F2`/`F5`–`F10` hotkeys, icon/manifest resources) | **Done** |
| **M7** | Final GUI (`-mwindows`) production build, `tools/bootstrap.py`, complete documentation, end-to-end visual/audio/input verification, and `analysis/data-manifest.sha256` immutability audit | **Done** |
