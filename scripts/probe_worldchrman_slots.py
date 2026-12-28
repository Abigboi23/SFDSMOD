"""
Offline Frida runtime probe for DARK SOULS: REMASTERED (DarkSoulsRemastered.exe).

Purpose:
  1. Smoke-test SDK singletons (WorldChrManImp, FrpgSessionManagerImp, FrpgNetManImp,
     MsbMan, GameDataMan) and verify whether our dinput8.dll proxy is loaded.
  2. Inspect WorldChrManImp's live slot tables (+0x18/+0x20 and +0x28/+0x30) and
     GameDataMan's guest array (+0x18/+0x28).
  3. Trace WorldChrMan_BindRemoteSlot (0x1403718f0 -> .text[8] -> 0x14037192c [r8+0x688])
     and Steam/Session creation (0x14050a740, 0x1410876e0, 0x14028c980) at runtime.

SAFETY:
  Always run DARK SOULS: REMASTERED OFFLINE before attaching Frida or deploying dinput8.dll.
"""

import argparse
import sys
import time
from pathlib import Path

import frida

PROCESS_NAME = "DarkSoulsRemastered.exe"

FRIDA_JS = r"""
'use strict';

const EXPECTED_BASE = ptr('0x140000000');
const mainMod = Process.findModuleByName('DarkSoulsRemastered.exe') || Process.enumerateModules()[0];
const base = mainMod.base;

function rebase(vaHex) {
    return ptr(vaHex).sub(EXPECTED_BASE).add(base);
}

function tryReadPtr(addr) {
    try {
        if (addr.isNull()) return null;
        return addr.readPointer();
    } catch (e) {
        return null;
    }
}

function tryReadU32(addr) {
    try {
        return addr.readU32();
    } catch (e) {
        return null;
    }
}

function readRttiName(instancePtr) {
    try {
        if (!instancePtr || instancePtr.isNull()) return null;
        const vptr = instancePtr.readPointer();
        const colPtr = vptr.sub(Process.pointerSize).readPointer();
        const sig = colPtr.readU32();
        if (sig !== 1) return null;
        const pTypeDesc = colPtr.add(12).readU32();
        const pSelf = colPtr.add(20).readU32();
        const imageBase = colPtr.sub(pSelf);
        return imageBase.add(pTypeDesc).add(16).readCString();
    } catch (e) {
        return null;
    }
}

function findLoadedDinput8() {
    for (const m of Process.enumerateModules()) {
        if (m.name.toLowerCase() === 'dinput8.dll') {
            return { name: m.name, path: m.path, base: m.base.toString(), size: m.size };
        }
    }
    return null;
}

function dumpSingletons() {
    const globals = {
        WorldChrManImp:        '0x141c77e50',
        FrpgSessionManagerImp: '0x141c7d010',
        FrpgNetManImp:         '0x141c8a9a0',
        MsbMan:                '0x141c7db38',
        GameDataMan:           '0x141c8a530',
    };

    const result = {
        mainModule: { name: mainMod.name, base: base.toString(), size: mainMod.size },
        dinput8: findLoadedDinput8(),
        singletons: {},
    };

    for (const [name, va] of Object.entries(globals)) {
        const slot = rebase(va);
        const inst = tryReadPtr(slot);
        result.singletons[name] = {
            slot: slot.toString(),
            instance: inst ? inst.toString() : null,
            rtti: inst ? readRttiName(inst) : null,
        };
    }

    // Inspect GameDataMan guest array & cookie
    const gdm = tryReadPtr(rebase('0x141c8a530'));
    if (gdm && !gdm.isNull()) {
        const hostData = tryReadPtr(gdm.add(0x10));
        const guestArr = tryReadPtr(gdm.add(0x18));
        const statusArr = tryReadPtr(gdm.add(0x28));
        let cookieCount = null;
        if (guestArr && !guestArr.isNull()) {
            try { cookieCount = guestArr.sub(8).readU64().toNumber(); } catch (_) {}
        }
        result.gameDataMan = {
            hostData: hostData ? hostData.toString() : null,
            guestArray: guestArr ? guestArr.toString() : null,
            guestArrayCookieCount: cookieCount,
            statusArray: statusArr ? statusArr.toString() : null,
        };
    }

    // Inspect FrpgSessionManagerImp caps
    const sess = tryReadPtr(rebase('0x141c7d010'));
    if (sess && !sess.isNull()) {
        result.sessionManager = {
            maxPlayers_f4: tryReadU32(sess.add(0xf4)),
            state_f8: tryReadU32(sess.add(0xf8)),
            altCap_2e8: tryReadU32(sess.add(0x2e8)),
        };
    }

    // Inspect WorldChrManImp slot descriptors & remote player pool (+0x38 / +0x50)
    const wcm = tryReadPtr(rebase('0x141c77e50'));
    if (wcm && !wcm.isNull()) {
        const groupCount = tryReadU32(wcm.add(0x18));
        const groupArr = tryReadPtr(wcm.add(0x20));
        const slotCount = tryReadU32(wcm.add(0x28));
        const slotArr = tryReadPtr(wcm.add(0x30));
        const remotePoolCap = tryReadU32(wcm.add(0x38));
        const remotePoolPtr = tryReadPtr(wcm.add(0x40));
        const remotePoolUsed = tryReadU32(wcm.add(0x48));
        const pool2Cap = tryReadU32(wcm.add(0x50));
        const pool2Ptr = tryReadPtr(wcm.add(0x58));
        const pool2Used = tryReadU32(wcm.add(0x60));
        const localPlayer = tryReadPtr(wcm.add(0x68));
        const unk1ef8 = tryReadPtr(wcm.add(0x1ef8));

        const groups = [];
        if (groupArr && groupCount !== null && groupCount <= 32) {
            for (let i = 0; i < groupCount; i++) {
                const g = groupArr.add(i * 0x20);
                groups.push({
                    index: i,
                    addr: g.toString(),
                    cap_0x10: tryReadU32(g.add(0x10)),
                    ptr_0x18: (tryReadPtr(g.add(0x18)) || ptr(0)).toString(),
                });
            }
        }

        const slots = [];
        if (slotArr && slotCount !== null && slotCount <= 64) {
            for (let i = 0; i < slotCount; i++) {
                const s = slotArr.add(i * 0xe8);
                slots.push({
                    index: i,
                    addr: s.toString(),
                    cap_0x48: tryReadU32(s.add(0x48)),
                    count_0x4c: tryReadU32(s.add(0x4c)),
                    u32_0x08: tryReadU32(s.add(0x08)),
                });
            }
        }

        result.worldChrMan = {
            groupCount,
            groupArr: groupArr ? groupArr.toString() : null,
            slotCount,
            slotArr: slotArr ? slotArr.toString() : null,
            remotePool: {
                capacity_0x38: remotePoolCap,
                ptr_0x40: remotePoolPtr ? remotePoolPtr.toString() : null,
                used_0x48: remotePoolUsed,
            },
            pool2: {
                capacity_0x50: pool2Cap,
                ptr_0x58: pool2Ptr ? pool2Ptr.toString() : null,
                used_0x60: pool2Used,
            },
            localPlayer: localPlayer ? localPlayer.toString() : null,
            localPlayerRtti: localPlayer ? readRttiName(localPlayer) : null,
            unk1ef8: unk1ef8 ? unk1ef8.toString() : null,
            groups,
            slots,
        };
    }

    return result;
}

send({ type: 'snapshot', data: dumpSingletons() });

// Hook WorldChrMan_AllocSlotPool (0x14033ec50) called on map load for +0x38 / +0x50
Interceptor.attach(rebase('0x14033ec50'), {
    onEnter(args) {
        this.pool = args[0];
        this.msbRes = args[1];
    },
    onLeave() {
        send({
            type: 'pool_alloc',
            pool: this.pool.toString(),
            msbRes: this.msbRes.toString(),
            capacity: tryReadU32(this.pool),
            entriesPtr: (tryReadPtr(this.pool.add(8)) || ptr(0)).toString(),
        });
    }
});

// Hook WorldChrMan_BindRemoteSlot (0x1403718f0) and its internal vcall site (0x14037192c)
Interceptor.attach(rebase('0x1403718f0'), {
    onEnter(args) {
        this.rcx = args[0];
        this.rdx = args[1];
        this.r8 = args[2];
        this.r9 = args[3];
        send({
            type: 'hook',
            fn: 'WorldChrMan_BindRemoteSlot (0x1403718f0)',
            args: [this.rcx.toString(), this.rdx.toString(), this.r8.toString(), this.r9.toString()],
        });
    },
    onLeave(retval) {
        send({
            type: 'hook_ret',
            fn: 'WorldChrMan_BindRemoteSlot (0x1403718f0)',
            ret: retval.toString(),
            rtti: readRttiName(retval),
        });
    }
});

// 0x14037192c: call qword ptr [r8+0x688] inside WorldChrMan_BindRemoteSlot
Interceptor.attach(rebase('0x14037192c'), {
    onEnter() {
        const target = tryReadPtr(this.context.r8.add(0x688));
        send({
            type: 'vcall',
            site: '0x14037192c',
            rcx: this.context.rcx.toString(),
            rcxRtti: readRttiName(this.context.rcx),
            rdx: this.context.rdx.toString(),
            target: target ? target.toString() : null,
            targetStaticVa: target ? target.sub(base).add(EXPECTED_BASE).toString() : null,
        });
    }
});

// Hook SessionManager_Create (0x14050a740) and SteamLobby_CreateInternal (0x1410876e0)
Interceptor.attach(rebase('0x14050a740'), {
    onEnter(args) {
        const maxPlayers = tryReadU32(args[0].add(0xf4));
        send({
            type: 'hook',
            fn: 'SessionManager_Create (0x14050a740)',
            sessionMgr: args[0].toString(),
            maxPlayers_f4: maxPlayers,
        });
    },
    onLeave(retval) {
        send({ type: 'hook_ret', fn: 'SessionManager_Create (0x14050a740)', ret: retval.toInt32() });
    }
});

Interceptor.attach(rebase('0x1410876e0'), {
    onEnter(args) {
        send({
            type: 'hook',
            fn: 'SteamLobby_CreateInternal (0x1410876e0)',
            args: [args[0].toString(), args[1].toString(), args[2].toString(), args[3].toString()],
        });
    }
});

rpc.exports = {
    snapshot: dumpSingletons,
};
"""


def main():
    parser = argparse.ArgumentParser(
        description="Offline Frida probe for DarkSoulsRemastered.exe WorldChrManImp & session slots."
    )
    parser.add_argument(
        "--process",
        default=PROCESS_NAME,
        help=f"Target process name (default: {PROCESS_NAME})",
    )
    parser.add_argument(
        "--wait",
        type=int,
        default=0,
        help="Seconds to wait for process if not currently running (default: 0 = fail immediately).",
    )
    parser.add_argument(
        "--duration",
        type=int,
        default=30,
        help="Seconds to stay attached logging hooks (default: 30, 0 = snapshot only and exit).",
    )
    parser.add_argument(
        "--validate-only",
        action="store_true",
        help="Validate script syntax/imports without attaching to a game process.",
    )
    args = parser.parse_args()

    if args.validate_only:
        print(f"Frida {frida.__version__} probe validated ({len(FRIDA_JS)} bytes JS payload).")
        return 0

    session = None
    deadline = time.time() + max(0, args.wait)
    while True:
        try:
            session = frida.attach(args.process)
            break
        except frida.ProcessNotFoundError:
            if time.time() >= deadline:
                print(f"Process '{args.process}' not found. Launch DARK SOULS: REMASTERED offline first.", file=sys.stderr)
                return 1
            time.sleep(1.0)

    def on_message(message, data):
        if message.get("type") == "send":
            import json
            print(json.dumps(message["payload"], indent=2))
        else:
            print("[frida]", message, file=sys.stderr)

    script = session.create_script(FRIDA_JS)
    script.on("message", on_message)
    script.load()

    if args.duration > 0:
        print(f"Attached to {args.process}. Listening for {args.duration}s (Ctrl+C to stop)...", file=sys.stderr)
        try:
            time.sleep(args.duration)
        except KeyboardInterrupt:
            pass

    script.unload()
    session.detach()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
