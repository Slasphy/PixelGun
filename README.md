# PixelGun

A lightweight, low-latency Windows color-detection and pixel-change utility written in modern C++ (Win32 + Direct3D 11 / DXGI Desktop Duplication).

## Features

- **DXGI Desktop Duplication Capture (`<1 ms`)** — Copies only the small ROI around the scan center from GPU to CPU staging memory, with automatic GDI `BitBlt` fallback on mode switches or secondary monitors.
- **Auto-Sleep Idle Mode (`~0% CPU`)** — Automatically enters OS sleep and drops thread priority whenever the trigger key is not held.
- **Dual Detection Modes**
  - **Color Match**: Fires when at least `Min Pixels` (1–9 quorum) within the 9-point scan grid match any color in the `Target` palette within its configured tolerance.
  - **Auto Trigger**: Captures a baseline when the trigger key is pressed and fires when at least `Min Pixels` exceed the sensitivity threshold.
- **Frame Veto (`Block` Palette)** — If any pixel in the 9-point scan area matches a color in the `Block` list, the entire frame is vetoed to prevent anti-aliasing/edge misfires.
- **Built-in Eyedropper (`Pick`)** — Multi-monitor color picker (`SPACE`/`Ctrl+C` to copy & fill Hex, `ENTER` to add directly to the active palette, `ESC` to close).
- **Presets & BMP Extraction** — Built-in presets for Valorant (Purple / Yellow / Red) and CS2 (T / CT), plus `.bmp` palette import and click-to-edit color entries.
- **Utilities** — Optional C4 countdown overlay, dynamic FOV box overlay, and cursor-follow mode.
- **Zero-File Persistence** — Modern dark UI with settings and color palettes stored natively in `HKCU\Software\PixelGun` (no external `config.ini` files).

## Requirements

- Windows 10 / 11 (x64)
- Visual Studio 2022 or Visual Studio 2022 Build Tools (Desktop development with C++, `v143` toolset)

## Building

Run `build.bat` from the repository root, or open `PixelGun.sln` in Visual Studio 2022 and build **Release | x64**:

```bat
build.bat
```

The compiled executable is output to `x64\Release\PixelGun.exe`.

## Usage

1. Launch `PixelGun.exe`.
2. Add target colors manually (Hex + Tolerance), pick colors with **Eyedropper**, import from a `.bmp` image, or load a preset.
3. Configure **Offset**, **Delay**, **Min Pixels**, **Auto Sens**, and **Trigger Key** (default: `MB5`).
4. Click **START COLOR MATCH** or **AUTO TRIGGER**, then hold your trigger key to scan.

## Disclaimer

This project is provided for educational and software development purposes only. Use responsibly and in accordance with the terms of service of any software you interact with.

## License

This project is licensed under the [MIT License](LICENSE).
