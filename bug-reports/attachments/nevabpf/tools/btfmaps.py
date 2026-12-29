"""Print BTF-defined maps (.maps DATASEC) from a BPF ELF object as JSON.

Usage: python btfmaps.py <file.o>   (needs pyelftools)
"""
import json
import struct
import sys

from elftools.elf.elffile import ELFFile

KINDS = {1: "INT", 2: "PTR", 3: "ARRAY", 4: "STRUCT", 5: "UNION", 6: "ENUM", 7: "FWD",
         8: "TYPEDEF", 9: "VOLATILE", 10: "CONST", 11: "RESTRICT", 12: "FUNC",
         13: "FUNC_PROTO", 14: "VAR", 15: "DATASEC", 16: "FLOAT", 17: "DECL_TAG",
         18: "TYPE_TAG", 19: "ENUM64"}


def parse_btf(data):
    magic, ver, flags, hdr_len, type_off, type_len, str_off, str_len = struct.unpack_from(
        "<HBBIIIII", data, 0)
    assert magic == 0xEB9F
    tbase, sbase = hdr_len + type_off, hdr_len + str_off
    strs = data[sbase:sbase + str_len]

    def name(off):
        return strs[off:strs.index(b"\0", off)].decode()

    types = [None]
    p, end = tbase, tbase + type_len
    while p < end:
        name_off, info, size_type = struct.unpack_from("<III", data, p)
        p += 12
        kind, vlen = (info >> 24) & 0x1F, info & 0xFFFF
        t = {"kind": KINDS.get(kind, kind), "name": name(name_off), "st": size_type}
        if kind == 1:
            p += 4
        elif kind == 3:
            t["elem"], t["index"], t["nelems"] = struct.unpack_from("<III", data, p)
            p += 12
        elif kind in (4, 5):
            t["members"] = []
            for _ in range(vlen):
                mn, mt, mo = struct.unpack_from("<III", data, p)
                p += 12
                t["members"].append((name(mn), mt))
        elif kind in (6,):
            p += 8 * vlen
        elif kind == 19:
            p += 12 * vlen
        elif kind == 13:
            p += 8 * vlen
        elif kind == 14:
            p += 4
        elif kind == 15:
            t["vars"] = []
            for _ in range(vlen):
                vt, vo, vs = struct.unpack_from("<III", data, p)
                p += 12
                t["vars"].append(vt)
        elif kind == 17:
            p += 4
        types.append(t)
    return types


def resolve_size(types, tid):
    t = types[tid]
    while t["kind"] in ("TYPEDEF", "VOLATILE", "CONST", "RESTRICT", "TYPE_TAG"):
        t = types[t["st"]]
    if t["kind"] == "ARRAY":
        return resolve_size(types, t["elem"]) * t["nelems"]
    if t["kind"] == "PTR":
        return 8
    return t["st"]  # size for INT/STRUCT/UNION/ENUM


def main(path):
    e = ELFFile(open(path, "rb"))
    types = parse_btf(e.get_section_by_name(".BTF").data())
    out = {}
    for t in types[1:]:
        if t["kind"] != "DATASEC" or t["name"] != ".maps":
            continue
        for vid in t["vars"]:
            var = types[vid]
            st = types[var["st"]]
            m = {}
            for mname, mt in st["members"]:
                ptr = types[mt]
                target = ptr["st"]
                if mname in ("key", "value"):
                    m[mname] = resolve_size(types, target)
                else:
                    arr = types[target]
                    m[mname] = arr["nelems"] if arr["kind"] == "ARRAY" else arr
            out[var["name"]] = m
    json.dump(out, sys.stdout, indent=1, default=str)


if __name__ == "__main__":
    main(sys.argv[1])
