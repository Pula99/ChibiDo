# ChibiDo Release Notes

## v1.0.6 — Windows 11 24H2 Desktop Fix (2026-12-03)

### Fixed
- **The widget is visible again on Windows 11 24H2 and newer.** These Windows versions changed how the desktop is built: the wallpaper layer that *Desktop Layer (WorkerW)* pin mode attaches to is now covered by the desktop itself, so the widget ran invisibly. ChibiDo now detects this layout and automatically uses **Smart Bottom** mode instead, which keeps the widget on the desktop, behind your apps, and still survives Win + D.
- On those Windows versions the menu shows *Desktop Layer (not supported on this Windows)* greyed out, so it can't be switched back into the invisible mode.
- Older Windows versions keep both pin modes as before.

---

## v1.0.5 — Desktop Layer (WorkerW) Mode Fix (2026-12-03)

### Fixed
- **The widget stays on the desktop in WorkerW (desktop layer) mode.** ChibiDo attached its window to the desktop layer without converting it to a proper child window, so Windows reported it as "not attached". ChibiDo then kept re-attaching and moving it until it disappeared. The window is now correctly switched to a child window when attached and back to a normal window when detached.
- **Clicking the tray icon opens Quick Add again.** Windows ignores focus requests for a widget inside the desktop layer. ChibiDo now activates the desktop first and then focuses the widget.
- Drawing, dragging and *Reset Position* now use the correct coordinates inside the desktop layer, so multi-monitor setups are handled properly.

---

## v1.0.4 — Widget Disappearing Fix (2026-12-03)

### Fixed
- **The widget no longer disappears a few seconds after it appears.** v1.0.3's desktop self-check misread the Windows 11 desktop layer as "hidden". It then moved the widget to the bottom of the window stack, which on Windows 11 is *behind* the desktop wallpaper. The self-check now only re-attaches when Explorer actually swaps its desktop layer.
- **Smart Bottom mode never hides the widget behind the wallpaper.** The widget is now placed directly above the desktop, still behind your app windows.
- Added a small local diagnostic log (`%APPDATA%\ChibiDo\pin.log`, max 64 KB) that records how the widget attaches to the desktop. It never leaves your PC.

---

## v1.0.3 — Invisible-at-Startup Fix (2026-12-03)

### Fixed
- **The widget no longer runs invisibly after Windows starts.** In *WorkerW (desktop layer)* pin mode, ChibiDo could start at logon and show its tray icon while the widget itself never appeared on the desktop.
  - ChibiDo now includes a Windows compatibility manifest. Windows requires one before it will draw the transparent widget inside the desktop layer.
  - Every 3 seconds ChibiDo checks that it is attached to a live, visible desktop layer. If Explorer hid or replaced that layer, ChibiDo re-attaches. If that keeps failing, it switches to *Smart Bottom* mode so the widget always stays visible.

---

## v1.0.2 — Start-with-Windows Fix (2026-12-03)

### Fixed
- **ChibiDo now reliably starts with Windows.** Previously, when "Start with Windows" was on and the *WorkerW (desktop layer)* pin mode was selected, ChibiDo could launch at logon and then silently close. Windows was still building the desktop, Explorer replaced the desktop window ChibiDo was attached to, and Windows closed ChibiDo along with it. ChibiDo now:
  - waits for the Windows taskbar and desktop to be ready before appearing, and
  - automatically rebuilds itself if Explorer replaces the desktop at logon or restarts, instead of quitting.
- **The start-up entry follows the app.** If ChibiDo was moved, reinstalled in another folder, or first enabled from a different copy, the start-up entry is pointed back at the current `ChibiDo.exe` the next time ChibiDo runs.
- **Task Manager "Disabled" state is respected and cleared on purpose.** The ☑ "Start with Windows" menu item now shows *off* when start-up was disabled in Task Manager's Startup tab. Turning it on from the menu or the installer clears that block.
- If Windows refuses to change the start-up setting (for example because security software blocks it), ChibiDo now shows a message instead of showing the wrong state.
- The uninstaller also removes ChibiDo's Task Manager start-up entry.

### Upgrade note
Run the new installer and click **Update**, then make sure **Start ChibiDo automatically when Windows starts** is ticked, or turn on **⋮ → Start with Windows** in the app.

---

## v1.0.1 — Security Hardening Release (2026-12-02)

This is a security-focused maintenance release. No features were added or removed. Your saved quests (`%APPDATA%\ChibiDo\state.json`) are fully compatible and carry over automatically.

**All users should upgrade.** Just run the new installer. It detects your existing install and shows an **Update** button.

### Security Fixes

#### Installer / Uninstaller (`ChibiDo-Setup-v1.0.1-win64.exe`)
- **Command-line switch parsing fixed (unintended uninstall / silent install).** Switches were matched by substring, so any argument that *contained* `/u` or `/s` (for example `/update` or a path such as `C:/stuff`) could trigger an uninstall or a silent install. Switches are now parsed with `CommandLineToArgvW` and must match exactly: `/s`, `/silent`, `/u`, `/uninstall` (or the `-` forms).
- **DLL search-order hijacking mitigated.** Setup is usually run from the Downloads folder, where a planted DLL could be loaded. Setup now restricts DLL loading to `System32` (`SetDefaultDllDirectories`, `SetDllDirectoryW("")`, and the `/DEPENDENTLOADFLAG:0x800` linker flag).
- **Install-folder validation.** Setup now rejects relative paths, drive roots, `..` segments, Windows/System32 locations, and characters that `cmd.exe` would interpret (`" % ^ & | < > * ?`). This blocks installing into unsafe locations and prevents command injection into the deferred self-delete step of the uninstaller.
- **Uninstaller trusts the registry less.** The `InstallLocation` value read from `HKCU` is validated with the same rules before files are deleted. If it fails validation, the uninstaller falls back to its own folder.
- **Explicit `asInvoker` UAC manifest** so Setup never requests elevation through installer-detection heuristics.

#### Widget (`ChibiDo.exe`)
- **State-file parser hardening (`state.json`):**
  - Limits nesting depth to 32 levels, which prevents a stack-overflow crash from a crafted, deeply nested file.
  - Caps task titles at 240 characters, the same limit as the UI, and the task list at 5,000 entries.
  - Decodes `\uXXXX` surrogate pairs correctly and replaces unpaired surrogates with U+FFFD instead of emitting invalid UTF-8.
  - Drops embedded NUL and control characters from titles.
  - Clamps window coordinates to a sane range and guards against `nextId` wrap-around.
- **Clipboard paste bounds check.** Reads are now limited to the clipboard allocation size (`GlobalSize`), so clipboard data without a NUL terminator can no longer cause an out-of-bounds read. Control characters are filtered, tabs become spaces (this was previously broken), and the caret position is clamped before inserting.

#### Build Hardening (all binaries)
- Enabled Control Flow Guard (`/guard:cf`), CET Shadow Stack compatibility (`/CETCOMPAT`), and explicit ASLR/DEP (`/DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT`), plus buffer security checks (`/GS`). These apply in `build.bat`, `package_release.bat`, and `CMakeLists.txt`.

### Unchanged Security Properties (verified)
- Still **strictly offline**: no networking libraries (`ws2_32`, `winhttp`, `wininet`) are compiled or linked.
- Still installs per-user with **no administrator rights**, and writes only to `HKCU`.
- State is still saved atomically (`state.tmp` → `state.json`) and capped at 2 MB on load.

### Packaging & Housekeeping
- `RELEASE_NOTES.md` now ships inside both the installer and the portable ZIP. The uninstaller removes it cleanly.
- Build scripts work when started from any folder.
- v1.0.0 packages are retired. Only v1.0.1 downloads are published, and `SHA256SUMS.txt` lists only the v1.0.1 files.
- Removed stale build intermediates and Python cache files from the source tree.

### Downloads
| File | Description |
|---|---|
| `ChibiDo-Setup-v1.0.1-win64.exe` | Windows installer (recommended) |
| `ChibiDo-v1.0.1-win64-portable.zip` | Portable build |
| `SHA256SUMS.txt` | SHA-256 checksums. Verify them with `Get-FileHash <file> -Algorithm SHA256` |

---

## v1.0.0 — Initial Release
- Native C++20 / Win32 / Direct2D offline to-do widget with 5 animated chibi companions, a bamboo progress gauge, desktop pinning, and atomic local persistence.
