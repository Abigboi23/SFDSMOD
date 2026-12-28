# AGENTS.md

## Project Goal

This repository is a workspace for **reverse-engineering, modding, and building tooling for `DARK SOULS: REMASTERED`** (`DarkSoulsRemastered.exe`).

We decompile and inspect the game binary, data files, and runtime behavior so we can understand how the engine works internally and build reliable mods and tools on top of verified evidence.

### Roadmap & Milestones

1. **Reverse Engineering Foundation (`rea/` + Ghidra + Frida)**
   - Analyze `DarkSoulsRemastered.exe` and its supporting game files/data formats.
   - Document verified virtual addresses, pointer chains, structs, input handling, character physics/state, networking/session managers, and file formats (e.g., map placement `.msb`, `param` tables, `ChrIns` / `WorldChrMan`).
2. **Milestone 1 — Open-Source In-Process Modding SDK (`dinput8.dll`)**
   - Build a clean, modular open-source C++ modding framework/SDK compiled as an in-process Windows x64 proxy DLL (`dinput8.dll`) loaded by `DarkSoulsRemastered.exe`, keeping original game binaries untouched.
   - Provide safe `DirectInput8Create` proxying, hooking/memory-patching primitives (MinHook), structured logging, configuration, and strongly typed C++ engine headers/APIs (e.g., `WorldChrMan`, `PlayerIns`, `ActionCtrl`, `PadManipulator`, `FrpgSessionManager`, `MsbMan`) so gameplay, physics, and custom multiplayer/session mods can be built cleanly on top of verified evidence.
3. **Long-Term Goal — Local Desktop Map Editor**
   - Build/extend the standalone desktop **Map Editor application** (`editor/`, containing `DSMapStudio`) to inspect and edit what is in the game world (map geometry/collisions references, enemy/NPC/object/bonfire/item placements, regions, events, and related game parameters).
   - Design shared format parsers, memory/address specs, and documentation so findings from the in-process SDK directly inform the map editor.

---

## Target Environment & Paths

- **Game Installation:** `C:\Program Files (x86)\Steam\steamapps\common\DARK SOULS REMASTERED`
- **Target Executable:** `C:\Program Files (x86)\Steam\steamapps\common\DARK SOULS REMASTERED\DarkSoulsRemastered.exe`
  - Observed binary facts: x86_64 Windows PE, `image_base: 0x140000000`, `dynamic_base: disabled` (ASLR disabled), imports `DINPUT8.dll` (`DirectInput8Create`) and `XINPUT1_3.dll`.
- **Save Data (always back up before testing):** `%USERPROFILE%\Documents\NBGI\DARK SOULS REMASTERED`

---

## Repository Structure

- `rea/` — Git submodule of [`morluto/rea`](https://github.com/morluto/rea) used for evidence-based static and runtime reverse engineering. **Do not edit files inside `rea/`** unless intentionally updating or maintaining the submodule.
- Planned project directories as work expands:
  - `docs/` — Reverse-engineering notes, memory maps, function signatures, struct layouts, and file-format specs.
  - `mods/` — Open-source in-process C++ Modding SDK and mod modules (e.g., `mods/sdk/` producing `dinput8.dll`).
  - `editor/` — Desktop Map Editor application (`DSMapStudio`) and map/asset parsers.
  - `scripts/` — Frida runtime probes, REA/Ghidra extraction scripts, build helpers, and deployment scripts.

---

## Installed Toolchain & Commands

### REA (`rea/`) + Ghidra 12.2
- **Node.js (pinned for `rea/`):** `C:\tools\node-v24.24.0-win-x64\node.exe` (matches `rea\.nvmrc` `24.24.0`)
- **Ghidra:** `C:\tools\ghidra_12.2_PUBLIC` (`GHIDRA_INSTALL_DIR`)
- **JDK:** `C:\Program Files\Eclipse Adoptium\jdk-25.0.5.10002-hotspot` (`JAVA_HOME`)
- **Provider:** `REA_ANALYSIS_PROVIDER=ghidra`

Before running REA workflows, read `rea\.agents\skills\reverse-engineer-anything\SKILL.md`.
Invoke the local REA CLI using Node `24.24.0`:
```powershell
$env:PATH = "C:\tools\node-v24.24.0-win-x64;" + $env:PATH
node.exe C:\Users\19056\Documents\Dark_souls_mods\rea\scripts\rea.mjs doctor --provider ghidra --json
```
Note: Windows Ghidra P0 is read-only (Ghidra database mutation tools such as `set_address_name` / `annotate_native_function` are unavailable on Windows), so record discovered symbols, structs, and annotations in `docs/` in this repository.

### Compilers & Runtime Tooling
- **C++ / Native DLL Builds:** WinLibs MinGW-w64 (`g++` 16.2.0, `cmake` 4.4.4, `ninja`, `gdb`).
- **.NET Desktop / Tooling:** `.NET 9.0.320 SDK` (`dotnet`) — available for building the desktop Map Editor or companion tools.
- **Live Runtime Instrumentation:** Python `3.12.10` with `frida` / `frida-tools` (`17.32.3`), plus `rea\node_modules\frida`.

---

## Working Rules for Agents

1. **Evidence Over Assumptions**
   - Always verify virtual addresses, struct offsets, calling conventions, and file formats directly against `DarkSoulsRemastered.exe` and the local game files using REA/Ghidra/Frida.
   - In notes and code comments, clearly separate **observed** facts (citing VA, file offset, instruction/decompilation, or REA Evidence ID) from **inferred** behavior.
   - Never assume offsets from other Dark Souls versions (e.g., PTDE or older patches) match this binary without verifying them.

2. **Safe & Non-Destructive Modding**
   - **Always test offline:** Never launch the game online while hooks, injected DLLs, Frida scripts, or modified game files are active.
   - Do not overwrite original game files in `C:\Program Files (x86)\Steam\steamapps\common\DARK SOULS REMASTERED` without keeping clean backups or using reversible deployment (such as `dinput8.dll` proxy loading or staging).
   - Never commit copyrighted game assets, `DarkSoulsRemastered.exe`, unpacked game archives, save files, or huge raw evidence dumps into Git.

3. **Architecture for Reuse**
   - Keep reverse-engineered constants/offsets, memory-access/hooking helpers, and file-format parsers modular so discoveries made for the in-process SDK can be reused by individual mods and the Map Editor.
   - Verify builds and tests after every change; never claim in-game runtime behavior was tested unless it was actually executed and observed.
