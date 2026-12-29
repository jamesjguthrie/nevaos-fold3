#!/usr/bin/env python3
# Copies an APK and overwrites its stored (uncompressed) resources.arsc in place with a same-size
# replacement, fixing the CRCs. Nothing moves, so zip alignment is kept.
# Usage: patch_apk.py <in.apk> <new resources.arsc> <out.apk>
import zipfile, struct, zlib, sys, shutil
apk, arsc, out = sys.argv[1:4]
new = open(arsc,'rb').read()
shutil.copy(apk, out)
z = zipfile.ZipFile(out); zi = z.getinfo('resources.arsc'); z.close()
assert zi.compress_type == 0 and zi.file_size == len(new)
crc = zlib.crc32(new) & 0xffffffff
with open(out, 'r+b') as f:
    f.seek(zi.header_offset); h = f.read(30)
    assert h[:4] == b'PK\x03\x04'
    n, m = struct.unpack('<HH', h[26:30])
    f.seek(zi.header_offset + 30 + n + m); f.write(new)
    f.seek(zi.header_offset + 14); f.write(struct.pack('<I', crc))
    # central directory entry
    f.seek(0); buf = f.read()
    cd = buf.rfind(b'PK\x01\x02', 0, len(buf))
    i = buf.find(b'PK\x01\x02')
    while i != -1:
        nl = struct.unpack_from('<H', buf, i+28)[0]
        if buf[i+46:i+46+nl] == b'resources.arsc':
            f.seek(i+16); f.write(struct.pack('<I', crc)); break
        i = buf.find(b'PK\x01\x02', i+46)
print('ok')
