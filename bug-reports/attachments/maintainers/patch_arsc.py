#!/usr/bin/env python3
# Renames the "NevaOS maintainer" string in a UTF-8 resources.arsc string pool to "NevaOS maintainers".
# Usage: patch_arsc.py <in resources.arsc> <out resources.arsc>
import struct, sys
src, dst = sys.argv[1], sys.argv[2]
OLD, NEW = b"NevaOS maintainer", b"NevaOS maintainers"
d = bytearray(open(src, 'rb').read())
_, ths, tsz = struct.unpack_from('<HHI', d, 0)
o = ths
typ, hs, psz, cnt, scnt, flags, sstart, stystart = struct.unpack_from('<HHIIIIII', d, o)
assert typ == 1 and flags & 0x100, "expected UTF-8 string pool"
offs_at = o + hs
offs = list(struct.unpack_from('<%dI' % cnt, d, offs_at))
data0 = o + sstart
dataend = o + stystart if stystart else o + psz
target = bytes([len(OLD), len(OLD)]) + OLD + b'\0'
hits = [k for k, off in enumerate(offs) if d[data0+off:data0+off+len(target)] == target]
done = bytes([len(NEW), len(NEW)]) + NEW + b'\0'
if not hits and any(d[data0+off:data0+off+len(done)] == done for off in offs):
    open(dst, 'wb').write(d)  # already patched (e.g. pulled while the module is active)
    print("already patched; copied unchanged")
    sys.exit(0)
assert len(hits) == 1, hits
k = hits[0]; pos = data0 + offs[k]
repl = bytes([len(NEW), len(NEW)]) + NEW + b'\0'
grow = len(repl) - len(target)
# strings region: rebuild with new entry, then re-pad to 4 bytes
region = bytes(d[data0:dataend])
rel = offs[k]
# strip trailing zero padding beyond the last string's terminator
last_end = max(off for off in offs)
# compute end of last string
def str_end(buf, off):
    n = buf[off]; off += 2 if n & 0x80 else 1
    n = buf[off]; L = n
    if n & 0x80: L = ((n & 0x7f) << 8) | buf[off+1]; off += 2
    else: off += 1
    return off + L + 1
used = max(str_end(region, off) for off in offs)
new_region = region[:rel] + repl + region[rel+len(target):used]
new_region += b'\0' * ((-len(new_region)) % 4)
delta = len(new_region) - len(region)
offs = [off + grow if off > rel else off for off in offs]
struct.pack_into('<%dI' % cnt, d, offs_at, *offs)
out = d[:data0] + new_region + d[dataend:]
psz += delta; tsz += delta
if stystart: stystart += delta
struct.pack_into('<HHIIIIII', out, o, typ, hs, psz, cnt, scnt, flags, sstart, stystart)
struct.pack_into('<HHI', out, 0, 2, ths, tsz)
assert len(out) == tsz
open(dst, 'wb').write(out)
print("patched string", k, "delta", delta)
