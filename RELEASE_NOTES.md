# ChibiDo Release Notes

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
