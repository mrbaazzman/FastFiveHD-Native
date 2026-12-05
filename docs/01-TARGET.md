# Target Binary & Asset Inventory

- **APK:** `00742-Fast-5-HD-1.0.9-PowerVR.apk` (Gameloft *Fast Five: The Movie HD* v1.0.9 PowerVR, package `com.gameloft.android.GAND.GloftF5HP`)
- **Primary Shared Library:** `analysis/apk_extract/lib/armeabi-v7a/libFast5.so`
  - Architecture: 32-bit ARMv7-A (ARM + Thumb), little-endian
  - `image_end`: `0x008b85bc`
  - Symbols: `23,688`
  - Dynamic relocations: `62,432`
  - `.plt` range: `0x00297d38` .. `0x00298b5c` (`PLT_BASE = 0x297d4c`, `300` imported functions)
  - `.init_array`: `0x0079f090` (`433` C++ static constructors)
  - `.dynsym` functions: `19,023` (`0` missing from P-code recovery)
  - `.ARM.exidx` functions: `20,134` (`102` recovered separately via `RECOVERED` in `tools/dump_pcode.py` -> `pcode_extra.tsv`)
- **Game Data (`GloftF5HP/`):**
  - Data manifest: `analysis/data-manifest.sha256` (`660` immutable entries covering `GloftF5HP/` and the APK)
  - Asset pack metadata: `analysis/apk_extract/res/raw/data.txt` (`Fast5_Samsung_i9000_Ver105_PVRT.zip`, mapped into `GloftF5HP/res/file*.dat`)
  - Intro movie: `GloftF5HP/res/LOGO_Gameloft_480x800.mp4` (`mp4v` video `854x480` + `mp4a` audio, `1,528,266` bytes)
  - Tracks (`10`): `Abandoned.track`, `Desert.track`, `DominicanRepublic.track`, `Favelas.track`, `HongKong.track`, `Multi_Level1.track`, `Multi_Level2.track`, `Rio.track`, `Rio_Generic.track`, `Rio_night.track`

## Key Guest Entry Points & Singletons

| Symbol | Address |
| --- | --- |
| `JNI_OnLoad` | `0x0029c604` |
| `GLResLoader_nativeInit` | `0x0029bf2c` |
| `Device_nativeInit` | `0x0029a1b4` |
| `GLMediaPlayer_nativeInit` | `0x0029a814` |
| `GLGame_nativeInit` | `0x002996ec` |
| `GameRenderer_nativeInit` | `0x002991d8` |
| `GameRenderer_nativeResize` | `0x00299440` |
| `GameRenderer_nativeRender` | `0x00299460` |
| `GameRenderer_nativeDestroy` | `0x00299470` |
| `GLGame_nativeTouchMoved` | `0x00299d5c` |
| `GLGame_nativeTouchPressed` | `0x00299d6c` |
| `GLGame_nativeTouchReleased` | `0x00299de4` |
| `GLGame_nativeSetOnKeyUp` | `0x00299cf4` |
| `GLGame_nativeSetOnKeyDown` | `0x00299d28` |
| `GLGame_nativeAccelerometer` | `0x00299e28` |
| `Application::s_pInstance` | `0x007f8758` |
| `Game::s_pInstance` | `0x007f980c` |
| `StateStack::s_pInstance` | `0x007fa884` |
| `CMenuManager::s_pInstance` | `0x007fa86c` |
| `DeviceConfig::SetupGameForDevice` | `0x002b6680` |
| `glitch::video::CCommonGLDriverBase::set2DProjection` | `0x0065d014` |
| `glitch::video::IVideoDriver::onResize` | `0x00564954` |
