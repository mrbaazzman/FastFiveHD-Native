# Fast Five: The Movie HD (v1.0.9) — Native Windows x86-64 Port

Static ARMv7-A -> Ghidra P-code -> C11 -> MinGW-w64 x86-64 recompilation of **Fast Five: The Movie HD v1.0.9 PowerVR** (`libFast5.so`).

- **No copyrighted game assets are included**: supply your own legal APK (`00742-Fast-5-HD-1.0.9-PowerVR.apk`) and Gameloft resource folder (`GloftF5HP/`). See [NOTICE.md](NOTICE.md) and [LICENSE](LICENSE).
- **Strictly immutable inputs (`R2`)**: `00742-Fast-5-HD-1.0.9-PowerVR.apk` and `GloftF5HP/` (`660` SHA-256 verified files in `analysis/data-manifest.sha256`) are strictly read-only and never modified, moved, or repacked. All saves and configuration writes go under `build/userdata/` (or `userdata/` in standalone runs).
- **No emulator, no ARM interpreter, no JIT, no Android runtime** in the shipped executable.

## Quick Install (End Users)

1. Download **`FastFive_Installer.exe`** from the [Releases](https://github.com/mrbaazzman/FastFiveHD-Native/releases) page.
2. Run `FastFive_Installer.exe` and select your own legal **Fast Five: The Movie HD v1.0.9** APK (`00742-Fast-5-HD-1.0.9-PowerVR.apk`), your `GloftF5HP` game data folder, and your target install folder (e.g., `C:\Games\FastFive`).
3. Click **Install**, then launch **`FastFive.exe`** (or **`Fast Five - Debug Logs.lnk`** for `fastfive_debug.log` diagnostics).

## Status

Verified playable end-to-end on Windows x86-64 (`M0`–`M7` complete — see [docs/04-ROADMAP.md](docs/04-ROADMAP.md), [docs/05-STATE.md](docs/05-STATE.md), and [docs/06-EVIDENCE.md](docs/06-EVIDENCE.md)):

- **Execution:** `build/fastfive_win.exe` (`20,427` translated ARMv7/Thumb functions across `82` C11 chunks, `300` `.plt` imports, `433/433` `.init_array` constructors)
- **Graphics:** Win32 + ANGLE EGL 1.5 / OpenGL ES 2.0 (`Per-Monitor V2` DPI-aware default `1920x1080` — with `MONITOR NATIVE`, `800x600`..`3840x2160` resolution presets, live `WM_SIZE` / Maximize scaling, and `Auto` / `16:9` / `16:10` / `21:9` / `4:3` aspect ratio fitting), **Ultra** graphics defaults (`4.0x` draw distance, zero LOD pop-in, high-res detail tiers, 16x Anisotropic Filtering), software **PVRTC 4bpp/2bpp** + ETC1 + DXT1/3/5 + ATC texture decoding, `GL_EXT_texture_format_BGRA8888` / `GL_IMG_texture_format_BGRA8888` color upload conversion, runtime GLSL `#endif]` sanitizer for `DefaultEffects.bdae`, and `0.5`-texel UV inset on 2D quads (`0x65d22c`) to eliminate atlas seam lines
- **Video:** Intro `LOGO_Gameloft_480x800.mp4` (`mp4v`/`mp4a`) decoded via Windows Media Foundation (`MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING`) over ANGLE GLES2 + WinMM `waveOut` (`Esc`/`Space`/`Enter` skips)
- **Audio:** `vox::DriverAndroid` `AudioTrack` mixer bridged to WinMM `waveOut` (`44100 Hz`, 2 ch, 16-bit PCM)
- **Storage:** Read-only `GloftF5HP/` VFS with `build/userdata/` copy-on-write for saves (`profile1.sav`), `video.cfg`, and `controls.cfg`

## Launch

Run from the repository root:

```powershell
.\build\fastfive_win.exe
```

Optional environment variables:

- `FASTFIVE_WINDOWED=1`: Launch centered in windowed mode (`1920x1080` default, or custom `FASTFIVE_WIDTH` / `FASTFIVE_HEIGHT`; supports live Maximize / resize)
- `FASTFIVE_FULLSCREEN=1`: Force borderless fullscreen
- `FASTFIVE_WIDTH` / `FASTFIVE_HEIGHT`: Initial resolution override
- `FASTFIVE_NO_VSYNC=1`: Uncap framerate (`eglSwapInterval(0)`)
- `FASTFIVE_FPS=<0|30|60|120|144>`: Frame pacer cap (`30` default)
- `FASTFIVE_QUALITY=<0..3>`: Graphics quality preset (`0`=Low, `1`=Medium, `2`=High, `3`=Ultra)
- `FASTFIVE_DRAW_DIST=<0..3>`: Far clip multiplier (`1.0x`, `1.75x`, `2.75x`, `4.0x`, default `4.0x` Ultra)
- `FASTFIVE_ANISO=<0..4>`: Anisotropic filtering index (`Off`, `2x`, `4x`, `8x`, `16x`)
- `FASTFIVE_SKIP_MOVIE=1`: Skip intro MP4 playback
- `FASTFIVE_MUTE=1`: Mute WinMM audio output
- `FASTFIVE_ALWAYS_ACTIVE=1`: Keep running while unfocused
- `FASTFIVE_ANGLE_DIR`: Override search directory for `libEGL.dll`, `libGLESv2.dll`, `d3dcompiler_47.dll`

## Controls, Video & Display UI

- **In-Game PC Video & Controls Overlay (`F3` / `F4`):**
  - Press **`F3`** (Video & Display tab) or **`F4`** (Controls & Rebinding tab), or click the **`PC VIDEO [F3] & CONTROLS [F4]`** pill on menu screens to open the tabbed PC settings overlay (`pc_ui.c`), using `Tab` or the top header buttons to switch pages.
  - **Video & Display Tab (`F3`):** Configure **Display Mode** (`Fullscreen`/`Windowed`), **Screen Resolution** (`800x600`..`3840x2160` + `Monitor Native`), **Aspect Ratio** (`Auto`, `16:9`, `16:10`, `21:9`, `4:3`), **2D HUD & Menu Fit** (`Fill Screen` / `Keep Ratio`), **Graphics Quality** (`Low`..`Ultra`), **Draw Distance** (`1x`..`4x`), **Anisotropic Filter** (`1X`..`16X`), **Camera FOV** (`Default`/`Wide`/`Ultra Wide`), **Frame Rate Limit** (`30` default, `60`, `120`, `144`, `Unlimited`), and **VSync** (`On`/`Off`), persisted to `build/userdata/video.cfg`.
  - **Controls Tab (`F4`):** Toggle between **`PC (KB + CONTROLLER)`** (true PC keyboard + analog/digital controller driving independent of mobile Tilt pitch) and **`LEGACY (TILT / TOUCH)`**, configure **`Auto-Accelerate`** (`Off`/`On`), **`Steer Sensitivity`** (`10%–100%`), **`Analog Deadzone`** (`5%–40%`), or click any **`[KEYBOARD]`** / **`[CONTROLLER]`** slot to rebind (Right-Click / `Del` clears a slot, `Reset Defaults`, `Save & Back`), persisted to `build/userdata/controls.cfg`.
- **Universal Controller Support (XInput + DirectInput/HID via WinMM `joyGetPosEx`):** Supports Xbox controllers via XInput (`xinput1_4`/`1_3`/`9_1_0`) as well as non-XInput DirectInput/HID/USB controllers (DualSense, DualShock 4, Switch Pro, Logitech, 8BitDo, generic USB pads) with analog left-stick steering & automatic fallback defaults.
- **Default PC Controls:**
  - **Mouse / Touch:** Full menu, Garage, PC Controls overlay, and HUD touch support
  - **Throttle:** `W` / `Up` Arrow, XInput `RT` / WinMM `Btn 8` (`R2`)
  - **Brake / Reverse:** `S` / `Down` Arrow, XInput `LT` / WinMM `Btn 7` (`L2`)
  - **Steer Left / Right:** `A` / `D` or `Left` / `Right` Arrow, Left Stick / D-Pad
  - **Nitro:** `Space` / `Left Shift`, XInput `A` / WinMM `Btn 2` (`Cross`)
  - **Camera:** `C`, XInput `Y` / WinMM `Btn 4` (`Triangle`)
  - **Rewind:** `R`, XInput `X` / WinMM `Btn 1` (`Square`)
  - **Pause / Back:** `Esc` / `P`, XInput `Start` / WinMM `Btn 10` (`Options`)
- **Window & Live PC Video Hotkeys:**
  - `F3`: Open/Toggle **Video & Display** settings tab (`Tab` switches to Controls)
  - `Alt+Enter` / `F11`: Toggle Borderless Fullscreen / Windowed
  - `F2`: Toggle VSync (`On` / `Off`)
  - `F5`: Cycle Quality (`Low` / `Medium` / `High` / `Ultra`)
  - `F6`: Cycle Draw Distance (`Default 1x` / `Far 1.75x` / `Very Far 2.75x` / `Ultra 4x`)
  - `F7`: Cycle Anisotropic Filtering (`1X` .. `16X`)
  - `F8`: Cycle Camera FOV (`Default` / `Wide` / `Ultra Wide`)
  - `F9`: Cycle Aspect Ratio (`Auto` / `16:9` / `16:10` / `21:9` / `4:3`)
  - `F10`: Cycle FPS Limit (`30` / `60` / `120` / `144` / `Unlimited`)

## Build From Scratch

With `analysis/apk_extract/` unpacked from the APK, `GloftF5HP/` present, and Ghidra available:

```powershell
python tools/bootstrap.py --no-build
python tools/dump_pcode.py
python recomp/gen_imports.py
python tools/patch_guest.py
python recomp/link_all.py --jobs 8
python tools/build_win.py --jobs 8
python tools/build_installer.py
```

## Documentation

| Document | Contents |
| --- | --- |
| [docs/00-RULES.md](docs/00-RULES.md) | Engineering rules (`R1`–`R8`) |
| [docs/01-TARGET.md](docs/01-TARGET.md) | `libFast5.so` & `GloftF5HP/` target inventory and symbols |
| [docs/02-ARCHITECTURE.md](docs/02-ARCHITECTURE.md) | Memory map, dispatch, JNI/AudioTrack/GLES2/MF bridges, and 2D/3D scaling |
| [docs/04-ROADMAP.md](docs/04-ROADMAP.md) | Milestones `M0`–`M7` completion status |
| [docs/05-STATE.md](docs/05-STATE.md) | Current verified build & gameplay state |
| [docs/06-EVIDENCE.md](docs/06-EVIDENCE.md) | Observed tool runs, shader/LOD fixes, and visual test results |
| [docs/07-PORTING-GUIDE.md](docs/07-PORTING-GUIDE.md) | Reproducible pipeline and Fast Five HD-specific findings |
