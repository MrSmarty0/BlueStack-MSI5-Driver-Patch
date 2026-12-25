<div align="center">

# BlueStacks / MSI5 Driver Patch

**Standalone C++ utility to patch `BstkDrv_msi5.sys` and `BstkVMM.dll` on latest MSI App Player 5 (`BlueStacks_msi5`, e.g. `5.22.75.6322`) for full external memory region access.**

[![Language](https://img.shields.io/badge/C%2B%2B-Win32-00599C?style=flat-square&logo=cplusplus&logoColor=white)](https://isocpp.org/)
[![Platform](https://img.shields.io/badge/Platform-Windows%20x64-0078D6?style=flat-square&logo=windows&logoColor=white)](https://github.com/MrSmarty0/BlueStack-MSI5-Driver-Patch/releases)
[![Release](https://img.shields.io/github/v/release/MrSmarty0/BlueStack-MSI5-Driver-Patch?style=flat-square&color=38bdf8)](https://github.com/MrSmarty0/BlueStack-MSI5-Driver-Patch/releases/latest)
[![License: MIT](https://img.shields.io/badge/License-MIT-2ea44f?style=flat-square)](LICENSE)

</div>

---

## Overview

Newer **MSI App Player 5 (`BlueStacks_msi5`)** builds (such as `5.22.75.6322`) restrict external usermode memory access to emulator guest RAM regions via updated `BstkDrv_msi5.sys` and `BstkVMM.dll` binaries.

This tool embeds the unlocked `BstkDrv_msi5.sys` and `BstkVMM.dll` as Win32 resources (`resources.rc`) and safely replaces them inside:

```text
C:\Program Files\BlueStacks_msi5
├── BstkDrv_msi5.sys
└── BstkVMM.dll
```

If either file is currently locked by a running driver/emulator process, `DriverReplacer_Run()` schedules the swap to complete automatically on next reboot (`MoveFileExW` / `MOVEFILE_DELAY_UNTIL_REBOOT`).

---

## Repository Structure

```text
BlueStack-MSI5-Driver-Patch/
├── BlueStack Driver Patch.sln
├── LICENSE
├── README.md
└── BlueStack Driver Patch/
    ├── BlueStack Driver Patch.vcxproj
    ├── BlueStack Driver Patch.vcxproj.filters
    ├── DriverReplacer.cpp        # Service stop, backup & atomic/reboot file replacement
    ├── DriverReplacer.h          # Colored console logger & public API
    ├── main.cpp                  # Admin privilege check & entry point
    ├── resources.rc              # Embeds BstkDrv_msi5.sys & BstkVMM.dll
    ├── BstkDrv_msi5.sys          # Unlocked MSI5 kernel driver
    └── BstkVMM.dll               # Unlocked VMM usermode/hypervisor bridge DLL
```

---

## Usage (Prebuilt Binary)

1. Close **MSI App Player 5** (`HD-Player.exe` / tray icon).
2. Download `BlueStack.Driver.Patch.exe` (or the `.zip` archive) from the [Latest Release](https://github.com/MrSmarty0/BlueStack-MSI5-Driver-Patch/releases/latest).
3. Right-click `BlueStack Driver Patch.exe` → **Run as administrator**.
4. Wait for `[ OK ] ===== SUCCESS =====` (reboot if prompted for locked-file swap).
5. Launch MSI App Player 5 — full external memory regions are now accessible.

---

## Build from Source

- **Requirements:** Visual Studio 2022 (`v143` toolset, Desktop development with C++)
- Open `BlueStack Driver Patch.sln` → select **Release | x64** → **Build Solution** (`Ctrl+Shift+B`), or run from Developer PowerShell:

```powershell
msbuild "BlueStack Driver Patch.sln" /p:Configuration=Release /p:Platform=x64
```

Output binary: `x64\Release\BlueStack Driver Patch.exe`

---

## License

MIT — see [LICENSE](LICENSE).
