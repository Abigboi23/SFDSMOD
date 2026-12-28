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
| `GameDataMan*` | `0x141c8a530` | `0xf0` | `0x1407578ce` allocates `0xf0`, calls ctor `0x140754b10`, stores at `0x1407578eb` (`mov qword ptr [0x141c8a530], rax`) |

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

## Multiplayer Session & 6-Player Limit Findings

- **`FrpgSessionManagerImp` (`0x1405094e0`, size `0x3f8`):**
  - **Observed:**
    - `0x140509527` initializes `[this + 0xf4] = 6` (dword) and `[this + 0xf8] = 0` (dword).
    - `0x1405094e0` also initializes `[this + 0x2e8] = 6` (`param_1[0x5d] = 6`) and `[this + 0x360] = 0xe`.
    - `0x14050a740` (CreateSession) passes `*(uint32_t*)(this + 0xf4)` as session property `0x80000001` into `0x141070c40` -> `0x1410876e0` (Steam/session transport).
    - `0x14028c980` (remote player join handler) checks `if (*(int*)(FrpgSessionManagerImp + 0xf4) <= *(int*)(lVar5 + 0x14))` to lock/stop matchmaking (`0x140419c40`).
- **`GameDataMan` (`0x141c8a530`, ctor `0x140754b10`, dtor `0x140754ff0`, size `0xf0`):**
  - **Observed:**
    - `[this + 0x10]`: host `PlayerGameData` (`0x660` bytes, ctor `0x1407613a0(self, isHost=1, -1)`).
    - `[this + 0x18]`: fixed **5-element** heap array (`0x1ff0` bytes = `0x10`-byte array header + `5 * 0x660` bytes) of remote guest `PlayerGameData` structs (`0x140754c72..0x140754ce1`).
    - `[this + 0x28]`: fixed **5-byte** bitflag array (`new uint8_t[5]`, zero-initialized at `0x140754cf5..0x140754d1e`).
    - `[this + 0x30]`: pointer array of `40` (`0x28`) NPC `PlayerGameData*` slots (`0x140755960`).
    - `[this + 0xc8]`: embedded **5-byte** flag array (`+0xc8..+0xcc`) situated immediately before `[this + 0xd0]` (`uint32_t[3]` accessed by `0x140758fd0`), so expanding past 5 guests requires redirecting `+0xc8` accessors to an external buffer to avoid overwriting `+0xd0`.
    - Verified `GameDataMan` 5-guest-slot functions (all `< 5` / `<= 4` bounds checked):
      - `0x1407555d0`: `GetGuestSlot(uint32_t slot)`
      - `0x140755600`: `FindByPlayerId(int32_t playerId)`
      - `0x140755680`: `FindByPlayerIdWithFlag(int32_t playerId, uint8_t* outIsGuest)`
      - `0x140755710`: `GetByOnlineId(const void* onlineId)` (calls `0x1410666a0`, `0x141065db0`, `0x14050d3b0`)
      - `0x1407557c0`: `FindFreeGuestSlot()` (scans `+0x28[0..4]`)
      - `0x1407557f0`: `ClaimGuestSlot(int32_t slot)` (`|= 0x01`, clears `+0xc8[slot]`)
      - `0x140755820`: `FreeGuestSlot(int32_t slot)` (clears `id=-1`, `+0x611=0`, `+0x28[slot]=0`, `+0xc8[slot]=0`)
      - `0x140755880` / `0x1407558b0` / `0x1407558e0` / `0x140755910`: set/clear `+0x28[slot]` bits `0x02`, `0x04`, `0x08`, `0x10`
      - `0x140755940`: `IsGuestSlotReady(int32_t slot)` (`+0x28[slot] == 0x1F`)
      - `0x140758e90` / `0x140758ee0` / `0x140758f30` / `0x140758f80`: `+0xc8[slot]` readers/writers by `playerId`
    - Static scan found 73 total `0x660` immediates in `.text[0]`, of which all `PlayerGameData[5]` array indexing/allocation sites reside inside `GameDataMan` (`0x140754b10..0x140758fc6`).
- **`WorldChrManImp` (`0x141c77e50`, ctor `0x14036d8d0`, size `0x1f30`):**
  - **Observed:**
    - `0x14028c980` calls `0x1403718f0` to obtain/bind a remote `PlayerIns` slot; `0x1403718f0` jumps into `.text[8]` (`0x142a8e7b9`), which advances `rcx += 0x38` (`WorldChrManImp + 0x38`), bounces back to `.text[0]` (`0x140371917`), calls `0x14033f7a0`, and dispatches `call qword ptr [r8 + 0x688]` at `0x14037192c`.
    - `0x140371d90` (`FindRemotePlayerByOnlineId`) iterates `[WorldChrManImp + 0x38]` (`capacity` dword at `+0x00`, `entries*` at `+0x08`, `stride = 0x38` bytes per entry in `0x14033ec10`).
    - `0x14033ee60` (`WorldChrMan_AllocRemotePool`, called at `0x14036e1c6` in `0x14036e1b0`) allocates `WorldChrManImp + 0x38` on `GameHeap` (`0x141b68f10`) with hardcoded `capacity = 6` (`0x150` bytes = `6 * 0x38`) and constructs each `0x38`-byte entry via `0x14031d4b0`.
    - `0x14033ef00` (`WorldChrMan_AllocPool2`, called at `0x14036e1cf` in `0x14036e1b0`) allocates `WorldChrManImp + 0x50` with hardcoded `capacity = 15` (`0x348` bytes = `15 * 0x38`).
    - `0x14033ec50` / `0x14051f780` are used by `MapArea` (`0x14036a0d0`) rather than `WorldChrManImp + 0x38`.
    - **Live Frida Runtime Verification (2026-12-28):** Attached to `DarkSoulsRemastered.exe` with `dinput8.dll` proxy loaded at `0x7ff8defd0000` (`WorldChrManImp = 0x1c75cfd0`, `localPlayer = 0xdba3bf0` `.?AVPlayerIns@NS_FRPG@@`, `FrpgSessionManagerImp = 0xc2075d0`, `FrpgNetManImp = 0xc1e0d60`, `MsbMan = 0xc1d9990`, `GameDataMan = 0xc1e2900`). Confirmed live `WorldChrManImp + 0x38` (`remotePool.capacity = 6`), `+0x50` (`pool2.capacity = 15`), `GameDataMan` `guestArrayCookieCount = 5`, and `FrpgSessionManagerImp` `maxPlayers_f4 = 6` / `altCap_2e8 = 6`.
- **Implication for 16-Player Sessions:** Increasing the cap from 6 to 16 requires expanding `GameDataMan`'s 5-guest arrays and all hardcoded `<= 4` / `< 5` slot checks, reversing/hooking `WorldChrManImp`'s `.text[8]` slot allocator (`0x1403718f0`), raising `FrpgSessionManagerImp` (`+0xf4`, `+0x2e8`) and Steam lobby limits (`0x1410876e0`), and bypassing/replacing `FromNet` official server matchmaking RPCs so sessions run safely over custom P2P or a private server.
