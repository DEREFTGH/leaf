# Leaf recorder

Leaf recorder (called simply **Leaf** inside the app) is a simple, fast screen recorder for Windows, made for gamers and everyday users. Record your screen, clip your gameplay, meetings and tutorials in a few clicks — no account, no uploads, everything stays on your PC. Leaf is vibe-coded (built with AI assistance).

## Features

- **Recording formats**: MP4, MKV and WebM
- **Frame rates**: 15, 24, 30 or 60 FPS, plus one-click presets (1080p/60, 1080p/30, 720p/30, 480p/15)
- **Resolutions**: original screen size, 1920×1080, 1280×720 or 854×480
- **Webcam overlay**: choose the device, position (four corners or fully custom — drag the preview anywhere on the screen) and size (240px, 320px or 420px)
- **Microphone**: separate device selection with adjustable gain (0–200%), plus an optional **listen-to-yourself** mode (real-time mic monitoring through your speakers/headphones)
- **System audio** captured automatically (Windows WASAPI loopback) and mixed with the microphone, timestamp-aligned to the video
- **Screen capture** via DXGI Desktop Duplication with automatic fallback to GDI capture, so 60 FPS recordings don't freeze when games/fullscreen apps take over
- **Global hotkeys** for record, pause and stop (customizable), recording pause/resume without adding paused time or desyncing audio
- Settings that affect recording (format, FPS, resolution, devices, presets) are locked while recording, including while paused
- **Portuguese (BR) and English** interface, adjustable UI scale
- Hardware-accelerated encoding when available (AMD AMF / NVIDIA NVENC / Intel QSV), with a fast software fallback

FFmpeg is embedded in the executable — there is nothing else to install.

## Privacy — no data collection

Leaf does **not** collect, track or send any data anywhere:

- No network code at all: no telemetry, analytics, ads, accounts or update checks
- No internet connection is ever opened by the app
- Everything stays on your PC:
  - Recordings are saved only to the folder **you** choose (local folders only)
  - Settings (devices, resolution, camera position, hotkeys…) are saved only in `%LOCALAPPDATA%\Leaf\Leaf.ini` on your machine
  - The embedded FFmpeg is extracted to `%LOCALAPPDATA%\Leaf\ffmpeg.exe` on first run and used locally

See [`SECURITY_AUDIT.md`](SECURITY_AUDIT.md) for the full security audit behind these statements.

## System requirements

- Windows 10 or 11 (64-bit)
- A webcam and/or microphone are optional

## Download

Download the latest `LeafSetup.exe` from this repository's **Releases** page and run it. Leaf recorder installs to `Program Files\Leaf recorder` with Start Menu (and optional desktop) shortcuts and a standard uninstaller. Because the installer is not code-signed yet, Windows SmartScreen may show an "unknown publisher" warning — choose *More info → Run anyway*.

## Building from source

Requirements:

- Visual Studio 2022/2026 with the **Desktop development with C++** workload
- Inno Setup 6 (only for building the installer)

The FFmpeg binary used as an embedded resource is **not** committed to this repository (it is larger than GitHub's per-file limit). You don't need to fetch it by hand: on the first build, `build.ps1` automatically downloads the official FFmpeg essentials build and places `ffmpeg.exe` in `Leaf\resources\`. (Manual alternative: download an official static FFmpeg build from ffmpeg.org and copy `ffmpeg.exe` to that same folder before building.)

Either way, the finished app is fully self-contained: FFmpeg is embedded inside `Leaf.exe`, extracted automatically on first run — end users need nothing external and no internet.

Then build the app:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

This produces a single `Leaf.exe` in the repository root (the script removes any previous copies first, so nothing accumulates).

To build the installer:

```powershell
& "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" .\Leaf.iss
```

This produces `Output\LeafSetup.exe`.

## Support the project

Leaf is free and made in spare time. If it helped you, consider supporting its development with a donation via PayPal:

- PayPal: https://www.paypal.com/donate/?business=F9ZCRMPGPGVC6&no_recurring=0&currency_code=BRL

## Notes

- The app runs without administrator rights; settings and the extracted FFmpeg live in your private `%LOCALAPPDATA%\Leaf` folder (access restricted to your user account).
- Recordings go to the folder you pick in the app (the Windows Videos folder by default). Network/UNC paths are intentionally rejected so recordings always stay on your PC.

## License

Copyright © 2026 Zeniel Otsuka. All rights reserved.

Leaf recorder is free to download and use from the official Releases. Copying, redistributing, selling, reselling, publishing modified versions, or claiming authorship of Leaf recorder (in whole or in part) is prohibited without written permission. See the [LICENSE](LICENSE) file for details.
