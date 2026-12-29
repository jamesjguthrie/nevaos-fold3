"""Generate neva_table.h (baseline maps/progs/perms) from the emulator trace."""
import json
import sys

ev = json.load(open(sys.argv[1]))
perm = {}
for e in ev:
    if e["kind"] == "chown":
        perm.setdefault(e["path"], {})["own"] = (e["uid"], e["gid"])
    elif e["kind"] == "chmod":
        perm.setdefault(e["path"], {})["mode"] = int(e["mode"], 8)
DIRS = ["net_shared", "netd_shared", "tethering", "netd_readonly", "loader"]
TYPES = {"HASH": 1, "ARRAY": 2, "PERCPU_ARRAY": 6, "LRU_HASH": 9, "LPM_TRIE": 11,
         "DEVMAP_HASH": 25, "SOCKET_FILTER": 1, "SCHED_CLS": 3, "SCHED_ACT": 4,
         "CGROUP_SKB": 8, "CGROUP_SOCK": 9, "CGROUP_SOCK_ADDR": 18, "CGROUP_SOCKOPT": 25}
out = ["/* Generated from NevaOS bpfloader behaviour (emulated). Do not edit. */", ""]
out.append("static const char *const k_dirs[] = {" + ", ".join(f'"{d}"' for d in DIRS) + "};")
out.append("#define N_DIRS %d" % len(DIRS))
out.append("")
out.append("struct base_map { unsigned char dir; const char *name; unsigned type, key, value, max, flags; unsigned uid, gid, mode; };")
out.append("static const struct base_map k_base_maps[] = {")
n = 0
for e in ev:
    if e["kind"] != "map":
        continue
    d, name = e["path"][len("/sys/fs/bpf/"):].split("/")
    p = perm[e["path"]]
    out.append(f'    {{{DIRS.index(d)}, "{name}", {TYPES[e["type"]]}, {e["key"]}, {e["value"]}, {e["max"]}, {e["flags"]}, {p["own"][0]}, {p["own"][1]}, 0{p["mode"]:o}}},')
    n += 1
out.append("};")
out.append("#define N_BASE_MAPS %d" % n)
out.append("")
out.append("struct base_prog { unsigned char dir; const char *name; unsigned type; unsigned uid, gid, mode; };")
out.append("static const struct base_prog k_base_progs[] = {")
n = 0
for e in ev:
    if e["kind"] != "prog":
        continue
    d, name = e["path"][len("/sys/fs/bpf/"):].split("/")
    p = perm[e["path"]]
    out.append(f'    {{{DIRS.index(d)}, "{name}", {TYPES[e["type"]]}, {p["own"][0]}, {p["own"][1]}, 0{p["mode"]:o}}},')
    n += 1
out.append("};")
out.append("#define N_BASE_PROGS %d" % n)
md = perm["/sys/fs/bpf/netd_shared/mainline_done"]
out.append(f"#define MAINLINE_DONE_UID {md['own'][0]}\n#define MAINLINE_DONE_GID {md['own'][1]}\n#define MAINLINE_DONE_MODE 0{md['mode']:o}")
open(sys.argv[2], "w").write("\n".join(out) + "\n")
