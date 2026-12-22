# Security Audit — Leaf recorder

Date: 12/12/2026 · Scope: `Leaf\main.cpp`, `Leaf.rc`, `resource.h`, `Leaf.vcxproj`, `Leaf.iss` and the final `Leaf.exe` binary (via `dumpbin`).

## Verdict

**The app does not send any data anywhere. There is no network communication in the code.** Everything is processed and saved only on the user's PC: recordings in the chosen folder, settings and the extracted FFmpeg in `%LOCALAPPDATA%\Leaf`.

## Evidence (what was verified)

- No network APIs in the source code: no WinINet, WinHTTP, Winsock (`WSAStartup`/`socket`/`send`/`recv`), no `URLDownloadToFile`, no `http://`/`https://`, no telemetry/analytics — searching for all of these terms returned zero matches.
- No network headers included: the includes are only Windows/GDI+/DirectShow/WASAPI/COM (see the top of `main.cpp`).
- Final `Leaf.exe` dependencies (dumpbin): only `KERNEL32, USER32, GDI32, SHELL32, ole32, OLEAUT32, gdiplus` — no network DLLs and, with the static `/MT` runtime, no Visual C++ DLLs.
- All FFmpeg inputs are local: webcam/microphone via DirectShow (`-f dshow`), screen via DXGI Desktop Duplication (`ddagrab`) with a `gdigrab -i desktop` fallback and system audio via a local named pipe (`\\.\pipe\...`). No network protocol (`http`, `tcp`, `rtmp`, etc.) is built on any code path; the output is always a local file in the chosen folder.
- Disk write surface: (1) recordings in the user's folder; (2) the settings file `Leaf.ini` (AppData + mirror next to the exe); (3) `ffmpeg.exe`/`ffmpeg.ini` extracted to `%LOCALAPPDATA%\Leaf`. Nothing else.
- No persistence: no `RegSetValue`, no `Run` key, no service/scheduled task, no update checker.
- Runs without elevation (no admin manifest): if something goes wrong, the blast radius stays at the user-account level, not the whole machine.

## Hardening applied in this revision

- `QuoteArgW()` rewritten with proper quote/backslash escaping (Windows style), so no path or device name can inject an extra argument into the FFmpeg command line.
- `ffmpeg.exe` lookup no longer uses `SearchPath` (PATH/current folder): only the extracted embedded copy, one next to the app, and known absolute paths — this prevents execution of a third-party planted `ffmpeg.exe`.
- Recording folder validated as **local** (no `://` URLs and no network UNC paths) and confirmed to be an existing directory before recording.
- System-audio pipe name uses a random GUID + `FILE_FLAG_FIRST_PIPE_INSTANCE`: another local process cannot predict/pre-create the pipe to intercept the audio.
- The "Open folder" button only opens the path if it is an existing directory.
- Static runtime (`/MT` in Release|x64): the installer does not need the Visual C++ redistributable.
- Binary mitigations checked via dumpbin: ASLR with high-entropy addresses, DEP/NX, `/GS` (buffer security check) and CFG metadata present.

## Honest limitations (what no app of this kind solves alone)

- Programs running as the same Windows user can read the recordings and settings in the user's folder — that is Windows' own security boundary. Leaf runs without admin rights, so it does not widen that reach.
- If the user runs the portable `Leaf.exe` from a folder writable by third parties, that folder is trusted by definition (same premise as any portable exe). Installed via `LeafSetup.exe` into `Program Files`, only administrators can modify the executable.
- The installer is not digitally signed: SmartScreen will show "unknown publisher". Code signing is optional for public distribution.
- The embedded FFmpeg is an official build (see `LEAF_FFMPEG_BUNDLE` in `resource.h`); keeping it updated is part of maintenance.

## Follow-up revision (same day): fixes applied

- **Hang on close — FIXED.** The cause was a shutdown race: the prewarm thread (FFmpeg encoder probing) could keep running while the process was shutting down, and the probe pipe read had no timeout. Fixes: the prewarm thread is now waited on (5 s bound) in `WM_DESTROY`; the probe pipe read has a 10 s total deadline (with `TerminateProcess` if the child hangs); and the webcam graph is stopped in `WM_DESTROY`, before `CoUninitialize`. Verified with 5 consecutive clean exits (exit code 0).
- **AppData folder with explicit private ACL**: `%LOCALAPPDATA%\Leaf` gets a protected DACL (no inheritance) for the current user + SYSTEM only, applied by the app on creation (`EnsurePrivateFolderAclW`). Checked with `icacls`: only the owning user and SYSTEM have full access.
- **Final `.exe` without debug information**: Release built with `GenerateDebugInformation=false` + LTCG; no PDB name/path is embedded in the shipped executable, and the installer carries only `Leaf.exe` (no `.pdb`). Final imports checked: only Windows DLLs (`KERNEL32, USER32, GDI32, ADVAPI32, SHELL32, ole32, OLEAUT32, gdiplus`), including no network DLLs.
- **Honest note about "taking apart" the executable**: a local native app can never fully prevent reverse engineering by a determined person (the instructions live on the user's PC). The real protection is: no secret/key is embedded in the `.exe`, no debug symbols are shipped, and the install folder (`Program Files`) is writable only by administrators. Aggressive packers/obfuscators were deliberately avoided because they trigger antivirus false positives on GitHub downloads.
- Second sweep for data collection (machine/user identifiers, clipboard, registry, environment variables, passwords/tokens): no matches. The only writes remain those listed above.
