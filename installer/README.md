# Installers

| System | Folder | Steps | Result |
|---|---|---|---|
| Windows | `installer\` | `1-PREPARE.bat` → `2-BUILD-INSTALLER.bat` (Inno Setup) | `Output\CAW-Setup-<version>.exe` |
| Linux | `installer/linux/` | `1-prepare.sh` → `2-build-appimage.sh` (or `2-build-tarball.sh`) | `Output/CAW-<version>-x86_64.AppImage` |
| macOS | `installer/macos/` | `1-prepare.sh` → `2-build-dmg.sh` | `Output/CAW-<version>.dmg` |

Each one bundles CAW together with **Csound 7**, **libpd** and **CAW's SuperCollider**, so users install nothing else. Build CAW and the engines first (see `HOW to Build.md`). Step 1 warns about anything missing.

**Windows:** `CAW-Setup.iss` is in `installer\` (Inno Setup 6). It wipes `SuperCollider\`, `PureData\` and `Csound\` under the install folder before copying in the new build, so a second install (or an update to a newer SuperCollider/Csound/libpd) never leaves an old DLL or class-library file mixed in with the new ones - that mismatch is what causes errors like SuperCollider's "There is a discrepancy". Edit the version number near the top of the file before each release.

CAW looks for the bundled engines next to itself first:

| System | Folders |
|---|---|
| Windows | `Csound\`, `PureData\`, `SuperCollider\` beside `caw.exe` |
| Linux (AppImage) | `usr/lib/caw/` |
| macOS | `CAW.app/Contents/Resources/` |
