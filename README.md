# ChibiDo

An ultra-lightweight, strictly offline Windows desktop to-do widget featuring animated chibi desktop companions and a vertical bamboo progress gauge.

## Highlights
- **True Native C++20 + Win32 + Direct2D**: Single standalone executable (~1.8 MB) with zero Electron, WebView2, or .NET runtime bloat, and no external VC++ Redistributable DLL dependencies.
- **Strictly Offline**: Zero networking libraries (`ws2_32`, `winhttp`, `wininet`) compiled or linked. Includes an optional Windows Firewall outbound block helper in [scripts/block_network.ps1](scripts/block_network.ps1).
- **Floating Transparent Desktop UI**:
  - Separate hand-inked **ACTIVE QUESTS** and minimizable **DEFEATED TASKS** cards with active/defeated count badges.
  - Full word-wrapped quest text (no `...` truncation) with invisible mouse-wheel scrolling.
  - Vertical segmented bamboo progress bar with percentage readout (`0%`–`100%`), avatar portrait switcher button, and floating `+` quick-add button.
  - **5 Selectable Chibi Companions**: Switch anytime between **Samurai**, **Ginger Cat**, **Dog**, **Rabbit**, and **Black Cat**, each with its own animations, themed cards, and behaviors along the bottom taskbar edge.
- **Desktop Pinning (`Win + D` Safe)**: Stays behind active application windows (`Smart Bottom` mode via `SetWinEventHook` + `HWND_BOTTOM`) and survives `Win + D` ("Show Desktop"). Also includes an experimental `WorkerW` desktop-layer mode in the tray menu.
- **Atomic Local Persistence**: Saves tasks, priorities, window position, and settings atomically (`state.tmp` -> `state.json`) under `%APPDATA%\ChibiDo\state.json`.

## Installation

### Option 1: Windows Installer (Recommended)
1. Download `ChibiDo-Setup-v1.0.6-win64.exe` from the release/website downloads.
2. Run it (no administrator privileges required—defaults to `%LOCALAPPDATA%\Programs\ChibiDo`, with a `Browse...` button to pick any folder).
3. Uninstall anytime from **Windows Settings → Installed apps → ChibiDo**, **Start Menu → ChibiDo → Uninstall ChibiDo**, or `Uninstall.exe` in the install folder.

### Option 2: Portable ZIP
1. Download `ChibiDo-v1.0.6-win64-portable.zip` and extract anywhere.
2. Run `ChibiDo.exe` directly.

### Verify Download Integrity
Compare your downloaded file's SHA-256 hash against `SHA256SUMS.txt`:
```powershell
Get-FileHash ChibiDo-Setup-v1.0.6-win64.exe -Algorithm SHA256
```

## Controls
- **Quick Add**: Click the `+` button (bottom-right), type your quest, press `Enter` (`Esc` to cancel, `Ctrl+V` to paste).
- **Complete / Reopen**: Click the checkbox next to any quest.
- **Edit Quest**: Double-click any active quest title, edit inline, and press `Enter` to save.
- **Priority**: Click the priority dot (or right-click a quest row) to cycle Normal / High (amber) / Urgent (crimson).
- **Scroll**: Hover over either card and scroll with the mouse wheel.
- **Minimize Defeated Card**: Click the `−` / `+` toggle or the `DEFEATED TASKS` header.
- **Delete**: Hover a quest row and click `×`.
- **Move Widget**: Drag any card background/header; snaps gently to the top of the taskbar and right screen edge.
- **Switch Companion Avatar**: Click the circular companion portrait button above `+`, right-click the walking companion, or use `⋮` / System Tray → **Choose Companion Avatar...** / **Companion Avatar** to pick between Samurai, Ginger Cat, Dog, Rabbit, and Black Cat.
- **Menu / Tray**: Click `⋮` at top-right or right-click the system tray icon for Avatar selection, Pin Mode, Reset Position, Start with Windows, Clear Defeated, and Exit.

## Build from Source
Requires Visual Studio 2022 (Build Tools or Community) with the MSVC x64 C++ toolset on Windows:
```bat
build.bat
```
To build both the standalone binary and the website installer + portable ZIP release package in `dist\`:
```bat
package_release.bat
```

## License
MIT License — see [LICENSE](LICENSE).
