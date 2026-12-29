"""Run NevaOS's freestanding bpfloader in a CPU emulator and log its bpf() calls.

Nothing touches a real kernel: every syscall is answered with a fake success.
Usage: python emu_bpfloader.py <bpfloader> <out.json>
"""
import json
import os
FAILPROG = os.environ.get("FAILPROG") == "1"
FAILMAP = os.environ.get("FAILMAP") == "1"
import struct
import sys

from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_INTR
from unicorn.arm64_const import (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2,
                                 UC_ARM64_REG_X8, UC_ARM64_REG_SP)

MAP_TYPES = {1: "HASH", 2: "ARRAY", 3: "PROG_ARRAY", 4: "PERF_EVENT_ARRAY", 5: "PERCPU_HASH",
             6: "PERCPU_ARRAY", 7: "STACK_TRACE", 8: "CGROUP_ARRAY", 9: "LRU_HASH",
             10: "LRU_PERCPU_HASH", 11: "LPM_TRIE", 12: "ARRAY_OF_MAPS", 13: "HASH_OF_MAPS",
             14: "DEVMAP", 15: "SOCKMAP", 16: "CPUMAP", 17: "XSKMAP", 18: "SOCKHASH",
             19: "CGROUP_STORAGE", 20: "REUSEPORT_SOCKARRAY", 21: "PERCPU_CGROUP_STORAGE",
             22: "QUEUE", 23: "STACK", 24: "SK_STORAGE", 25: "DEVMAP_HASH", 26: "STRUCT_OPS",
             27: "RINGBUF"}
PROG_TYPES = {1: "SOCKET_FILTER", 3: "SCHED_CLS", 4: "SCHED_ACT", 5: "TRACEPOINT", 6: "XDP",
              8: "CGROUP_SKB", 9: "CGROUP_SOCK", 13: "SOCK_OPS", 18: "CGROUP_SOCK_ADDR",
              25: "CGROUP_SOCKOPT"}


def load_elf(uc, data):
    phoff, = struct.unpack_from("<Q", data, 0x20)
    phentsize, phnum = struct.unpack_from("<HH", data, 0x36)
    entry, = struct.unpack_from("<Q", data, 0x18)
    for i in range(phnum):
        p_type, _flags, off, vaddr, _paddr, filesz, memsz, _align = struct.unpack_from(
            "<IIQQQQQQ", data, phoff + i * phentsize)
        if p_type != 1:  # PT_LOAD
            continue
        start = vaddr & ~0xFFF
        end = (vaddr + memsz + 0xFFF) & ~0xFFF
        try:
            uc.mem_map(start, end - start)
        except Exception:
            pass  # overlapping page already mapped
        uc.mem_write(vaddr, data[off:off + filesz])
    return entry


def main(path, out):
    data = open(path, "rb").read()
    uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    entry = load_elf(uc, data)
    stack_base, stack_size = 0x7F000000, 0x100000
    uc.mem_map(stack_base, stack_size)
    uc.reg_write(UC_ARM64_REG_SP, stack_base + stack_size - 0x1000)

    state = {"next_fd": 10, "fds": {}, "events": [], "maps": {}}

    def cstr(addr, limit=256):
        raw = bytes(uc.mem_read(addr, limit))
        return raw.split(b"\0", 1)[0].decode(errors="replace")

    def on_svc(uc_, _intno, _ud):
        nr = uc_.reg_read(UC_ARM64_REG_X8)
        a0 = uc_.reg_read(UC_ARM64_REG_X0)
        a1 = uc_.reg_read(UC_ARM64_REG_X1)
        a2 = uc_.reg_read(UC_ARM64_REG_X2)
        ret = 0
        if nr == 280:  # bpf(cmd, attr, size)
            cmd = a0 & 0xFFFFFFFF
            attr = bytes(uc_.mem_read(a1, max(a2, 0x48)))
            if cmd == 0:
                mt, ks, vs, me, fl = struct.unpack_from("<IIIII", attr, 0)
                if FAILMAP and fl:
                    state["events"].append({"kind": "map_fail", "type": MAP_TYPES.get(mt, mt), "flags": fl, "kv": [ks, vs, me]})
                    uc_.reg_write(UC_ARM64_REG_X0, (-22) & 0xFFFFFFFFFFFFFFFF)
                    return
                name = attr[28:44].split(b"\0", 1)[0].decode(errors="replace")
                fd = state["next_fd"]; state["next_fd"] += 1
                m = {"kind": "map", "type": MAP_TYPES.get(mt, mt), "key": ks, "value": vs,
                     "max": me, "flags": fl, "name": name}
                state["fds"][fd] = m; state["maps"][fd] = m
                ret = fd
            elif cmd == 5:
                pt, cnt, insns, _lic = struct.unpack_from("<IIQQ", attr, 0)
                name = attr[48:64].split(b"\0", 1)[0].decode(errors="replace")
                eat, = struct.unpack_from("<I", attr, 68) if len(attr) >= 72 else (0,)
                if FAILPROG and eat == 0 and pt in (9, 18, 25):
                    state["events"].append({"kind": "prog_fail", "type": PROG_TYPES.get(pt, pt), "name": name})
                    uc_.reg_write(UC_ARM64_REG_X0, (-22) & 0xFFFFFFFFFFFFFFFF)
                    return
                fd = state["next_fd"]; state["next_fd"] += 1
                code = bytes(uc_.mem_read(insns, cnt * 8)).hex()
                state["fds"][fd] = {"kind": "prog", "type": PROG_TYPES.get(pt, pt),
                                    "insn_cnt": cnt, "insns": code, "name": name,
                                    "expected_attach": eat}
                ret = fd
            elif cmd == 6:
                pathp, bfd = struct.unpack_from("<QI", attr, 0)
                obj = dict(state["fds"].get(bfd, {"kind": "?", "fd": bfd}))
                obj["path"] = cstr(pathp)
                state["events"].append(obj)
            elif cmd in (1, 2):
                mfd, = struct.unpack_from("<I", attr, 0)
                kp, vp = struct.unpack_from("<QQ", attr, 8)
                m = state["maps"].get(mfd, {"key": 4, "value": 8})
                state["events"].append({"kind": "lookup" if cmd == 1 else "update", "map_fd": mfd,
                                        "key": bytes(uc_.mem_read(kp, m["key"])).hex(),
                                        "value": bytes(uc_.mem_read(vp, m["value"])).hex()})
            else:
                state["events"].append({"kind": "bpf_cmd", "cmd": cmd})
        elif nr in (93, 94):  # exit / exit_group
            state["events"].append({"kind": "exit", "code": a0})
            uc_.emu_stop()
            return
        elif nr == 56:  # openat
            ret = 3
        elif nr == 34:  # mkdirat
            state["events"].append({"kind": "mkdir", "path": cstr(a1), "mode": oct(a2)})
        elif nr == 35:  # unlinkat
            state["events"].append({"kind": "unlink", "path": cstr(a1)})
        elif nr == 53:  # fchmodat(dirfd, path, mode)
            state["events"].append({"kind": "chmod", "path": cstr(a1), "mode": oct(a2)})
        elif nr == 54:  # fchownat(dirfd, path, uid, gid, flags)
            from unicorn.arm64_const import UC_ARM64_REG_X3
            state["events"].append({"kind": "chown", "path": cstr(a1), "uid": a2,
                                    "gid": uc_.reg_read(UC_ARM64_REG_X3)})
        elif nr == 57:  # close
            pass
        elif nr == 64:  # write
            pass
        else:
            state["events"].append({"kind": "syscall", "nr": nr})
        uc_.reg_write(UC_ARM64_REG_X0, ret & 0xFFFFFFFFFFFFFFFF)

    uc.hook_add(UC_HOOK_INTR, on_svc)
    uc.emu_start(entry, 0, count=5_000_000)
    for ev in state["events"]:
        if ev.get("kind") in ("lookup", "update"):
            ev["map"] = next((e["path"] for e in state["events"]
                              if e.get("kind") == "map" and e.get("path") and
                              state["maps"].get(ev["map_fd"]) and
                              e["name"] == state["maps"][ev["map_fd"]]["name"] and
                              e["key"] == state["maps"][ev["map_fd"]]["key"]), None)
    json.dump(state["events"], open(out, "w"), indent=1)
    kinds = {}
    for ev in state["events"]:
        kinds[ev["kind"]] = kinds.get(ev["kind"], 0) + 1
    print(kinds)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
