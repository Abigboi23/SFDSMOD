# Dark Souls: Remastered — Verified Engine Addresses & SDK Bindings

Target binary: `DarkSoulsRemastered.exe` (x86_64 Windows PE, `image_base = 0x140000000`, `dynamic_base = disabled`, SHA-256 `a45aaa36dd2f6cc151670a639ea5547043cf38ea79ff4178b963c6ed71f98d7b`).

All entries below are mirrored in [addresses.hpp](../mods/sdk/include/dsr_sdk/engine/addresses.hpp).

---

## Global Singleton Pointers (`.data`)

| Symbol | Static VA | Allocation Size | Evidence (Observed) |
| --- | --- | --- | --- |
| `WorldChrManImp*` | `0x141c77e50` | `0x1f30` | `0x14027bf4d` allocates `0x1f30`, calls ctor `0x14036d8d0`, stores at `0x14027bf6d` (`mov qword ptr [0x141c77e50], rax`) |
| `FrpgSessionManagerImp*` | `0x141c7d010` | `0x3f8` | `0x1402c8834` allocates `0x3f8`, calls ctor `0x1405094e0`, stores at `0x1402c8853` (`mov qword ptr [0x141c7d010], rbx`) |
| `FrpgNetManImp*` | `0x141c8a9a0` | `0xbc0` | `0x14015dec8` allocates `0xbc0`, calls ctor `0x14077bbc0`, stores at `0x14015dee5` (`mov qword ptr [0x141c8a9a0], rax`) |
| `MsbMan*` | `0x141c7db38` | `0x30` | `0x14051dbb0` allocates `0x30`, `0x14051dc18` stores `rbx` into `[0x141c7db38]` |

---

## MSVC x64 RTTI VTable Addresses (`.rdata`)

Recovered via [build_dsr_seeds.py](../scripts/build_dsr_seeds.py) in `analysis/dsr_rtti_vtables.json`:

| Class (`NS_FRPG::*`) | VTable VA (`vftable[0]`) | Virtual Methods Counted |
| --- | --- | --- |
| `WorldChrManImp` | `0x141328210` | 1 |
| `PlayerIns` | `0x1413251f0` | 128 |
| `PlayerCtrl` | `0x14132c258` | 41 |
| `ActionCtrl` | `0x14132d318` | 1 |
| `PadManipulator` | `0x14132f1e8` | 44 |
| `FrpgSessionManagerImp` | `0x14136e640` | 1 |
| `PartyMemberInfo` | `0x141315af0` | 1 |
| `FrpgNetManImp` | `0x1413e0e48` | 1 |
| `MsbMan` | `0x141370a80` | 1 |

---

## Early Struct Observations

- **`FrpgSessionManagerImp` (`0x1405094e0`, size `0x3f8`):**
  - **Observed:** At `0x14050951d`: `[this + 0xf0] = 0` (dword); at `0x140509527`: `mov qword ptr [rbx+0xf4], 0x6` (`[this + 0xf4] = 6`, `[this + 0xf8] = 0`).
  - **Inferred (requires xref/Frida verification):** `[this + 0xf4]` is a strong candidate for the default session max-player / party restriction count (`6`), while `[this + 0xf0]`, `[this + 0xf8]`, and the containers initialized at `[this + 0x110]`, `[this + 0x128]`, `[this + 0x158]`, `[this + 0x178]` hold session state/member lists.
