/*
 * nevabpf: replacement for the NevaOS Fold3 bpfloader (Linux 5.4).
 *
 * Like the NevaOS loader, it creates and pins the BPF maps that Android's
 * networking code opens, and pins 2-instruction stub programs (r0 = 0; exit)
 * where real programs would be. It never loads Google's BPF code.
 *
 * Difference: map definitions are read at boot from the BTF ".maps" section
 * of the active Tethering module's objects, so key/value sizes always match
 * the Java and native code of whatever module version is active. NevaOS's own
 * table (neva_table.h) is the baseline: it supplies owners and modes, the
 * Samsung maps, and every map the ROM's netd still uses. Map types this
 * kernel cannot create (ring buffers, socket storage) are skipped, as before.
 *
 * Usage: nevabpf [-r ROOT] [-a APEXBPFDIR] [-b] [-n] [-d]
 *   -r ROOT  bpffs root to populate (default /sys/fs/bpf)
 *   -a DIR   module BPF objects (default /apex/com.android.tethering/etc/bpf/mainline)
 *   -b       baseline only: ignore the module, behave exactly like NevaOS's loader
 *   -n       dry run: print the plan, change nothing
 *   -d       dump: list maps/programs under ROOT with attributes and permissions
 *
 * Built freestanding (no libc) for aarch64 Linux.
 */

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long u64;
typedef long s64;

#include "neva_table.h"

/* ---------------------------------------------------------------- syscalls */

#define SYS_mkdirat 34
#define SYS_unlinkat 35
#define SYS_fchmodat 53
#define SYS_fchownat 54
#define SYS_openat 56
#define SYS_close 57
#define SYS_getdents64 61
#define SYS_lseek 62
#define SYS_write 64
#define SYS_newfstatat 79
#define SYS_exit_group 94
#define SYS_munmap 215
#define SYS_mmap 222
#define SYS_bpf 280

#define AT_FDCWD (-100)
#define O_RDONLY 0
#define O_WRONLY 1
#define O_DIRECTORY 040000
#define O_CLOEXEC 02000000

static s64 sc6(s64 n, s64 a, s64 b, s64 c, s64 d, s64 e, s64 f)
{
    register s64 x8 __asm__("x8") = n;
    register s64 x0 __asm__("x0") = a;
    register s64 x1 __asm__("x1") = b;
    register s64 x2 __asm__("x2") = c;
    register s64 x3 __asm__("x3") = d;
    register s64 x4 __asm__("x4") = e;
    register s64 x5 __asm__("x5") = f;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory", "cc");
    return x0;
}
#define sc(n, a, b, c) sc6(n, (s64)(a), (s64)(b), (s64)(c), 0, 0, 0)

/* compiler may emit calls to these */
void *memset(void *d, int c, u64 n)
{
    u8 *p = d;
    while (n--) *p++ = (u8)c;
    return d;
}
void *memcpy(void *d, const void *s, u64 n)
{
    u8 *p = d;
    const u8 *q = s;
    while (n--) *p++ = *q++;
    return d;
}
static u64 slen(const char *s)
{
    u64 n = 0;
    while (s[n]) n++;
    return n;
}
static int seq(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}

/* ----------------------------------------------------------------- output */

static int g_kmsg = -1;
static int g_stdout = 1;

static char g_line[512];
static u32 g_ll;

static void put(const char *s)
{
    while (*s && g_ll < sizeof(g_line) - 2) g_line[g_ll++] = *s++;
}
static void putu(u64 v)
{
    char b[24];
    int i = 0;
    do b[i++] = (char)('0' + v % 10), v /= 10; while (v);
    while (i && g_ll < sizeof(g_line) - 2) g_line[g_ll++] = b[--i];
}
static void puti(s64 v)
{
    if (v < 0) put("-"), v = -v;
    putu((u64)v);
}
static void puto(u32 v)
{
    char b[12];
    int i = 0;
    do b[i++] = (char)('0' + (v & 7)), v >>= 3; while (v);
    put("0");
    while (i && g_ll < sizeof(g_line) - 2) g_line[g_ll++] = b[--i];
}
/* level: 3 = error, 6 = info. kmsg only when tokmsg. */
static void flush(int level, int tokmsg)
{
    g_line[g_ll++] = '\n';
    if (g_stdout >= 0) sc(SYS_write, g_stdout, g_line, g_ll);
    if (tokmsg && g_kmsg >= 0) {
        char pre[24] = "<6>nevabpf: ";
        pre[1] = (char)('0' + level);
        char buf[sizeof(pre) + sizeof(g_line)];
        u32 n = 0;
        for (u32 i = 0; pre[i]; i++) buf[n++] = pre[i];
        for (u32 i = 0; i < g_ll; i++) buf[n++] = g_line[i];
        sc(SYS_write, g_kmsg, buf, n);
    }
    g_ll = 0;
}

/* --------------------------------------------------------------- bpf glue */

#define BPF_MAP_CREATE 0
#define BPF_PROG_LOAD 5
#define BPF_OBJ_PIN 6
#define BPF_OBJ_GET 7
#define BPF_OBJ_GET_INFO_BY_FD 15

static const u64 k_stub_insns[2] = {0x00000000000000b7UL, 0x0000000000000095UL};
static const char k_license[] = "Apache 2.0";

static u8 g_attr[128] __attribute__((aligned(8)));

static s64 bpf_call(int cmd, u32 size)
{
    return sc(SYS_bpf, cmd, g_attr, size);
}

static s64 map_create(u32 type, u32 key, u32 value, u32 max, u32 flags)
{
    memset(g_attr, 0, sizeof(g_attr));
    u32 *a = (u32 *)g_attr;
    a[0] = type, a[1] = key, a[2] = value, a[3] = max, a[4] = flags;
    return bpf_call(BPF_MAP_CREATE, 120);
}

static s64 prog_load(u32 type)
{
    memset(g_attr, 0, sizeof(g_attr));
    u32 *a = (u32 *)g_attr;
    a[0] = type;
    a[1] = 2;
    *(u64 *)(g_attr + 8) = (u64)k_stub_insns;
    *(u64 *)(g_attr + 16) = (u64)k_license;
    return bpf_call(BPF_PROG_LOAD, 120);
}

static s64 obj_pin(const char *path, int fd)
{
    memset(g_attr, 0, sizeof(g_attr));
    *(u64 *)g_attr = (u64)path;
    *(u32 *)(g_attr + 8) = (u32)fd;
    return bpf_call(BPF_OBJ_PIN, 16);
}

static s64 obj_get(const char *path)
{
    memset(g_attr, 0, sizeof(g_attr));
    *(u64 *)g_attr = (u64)path;
    return bpf_call(BPF_OBJ_GET, 16);
}

/* ------------------------------------------------------------- map table */

#define MAX_MAPS 256
#define NAME_MAX_LEN 96

struct map {
    u8 dir;
    u8 from_module; /* definition came from the active module */
    u8 in_base;     /* NevaOS creates it too */
    char name[NAME_MAX_LEN];
    u32 type, key, value, max, flags;
    u32 uid, gid, mode;
};
static struct map g_maps[MAX_MAPS];
static u32 g_nmaps;

static struct map *find_map(u32 dir, const char *name)
{
    for (u32 i = 0; i < g_nmaps; i++)
        if (g_maps[i].dir == dir && seq(g_maps[i].name, name)) return &g_maps[i];
    return 0;
}

/* Owners/modes for maps NevaOS's table doesn't know (new in a module). */
static void default_perm(u32 dir, u32 *uid, u32 *gid, u32 *mode)
{
    *uid = 0;
    *mode = 0660;
    if (dir == 0) *gid = 1000;      /* net_shared: system */
    else if (dir == 1) *gid = 3007; /* netd_shared: net_bw_acct */
    else *gid = 1073;               /* tethering: network_stack */
}

static int type_supported(u32 t)
{
    /* hash, array, percpu hash/array, lru (percpu), lpm trie, devmap, devmap hash */
    return t == 1 || t == 2 || t == 5 || t == 6 || t == 9 || t == 10 || t == 11 || t == 14 ||
           t == 25;
}

/* ----------------------------------------------------------- BTF parsing */

#define MAX_BTF_TYPES 65536
static u32 g_toff[MAX_BTF_TYPES]; /* offset of each type record in the type area */

struct btf {
    const u8 *types; /* type area */
    u32 tlen;
    const char *strs;
    u32 slen;
    u32 ntypes; /* including void at 0 */
};

static u32 rd32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static u64 rd64(const u8 *p) { return (u64)rd32(p) | (u64)rd32(p + 4) << 32; }
static u16 rd16(const u8 *p) { return (u16)(p[0] | p[1] << 8); }

static const char *bstr(const struct btf *b, u32 off)
{
    if (off >= b->slen) return 0;
    for (u32 i = off; i < b->slen; i++)
        if (!b->strs[i]) return b->strs + off;
    return 0;
}

static int btf_parse(struct btf *b, const u8 *data, u64 size)
{
    if (size < 24 || rd16(data) != 0xEB9F) return -1;
    u32 hdr = rd32(data + 4), toff = rd32(data + 8), tlen = rd32(data + 12);
    u32 soff = rd32(data + 16), sl = rd32(data + 20);
    if ((u64)hdr + toff + tlen > size || (u64)hdr + soff + sl > size) return -1;
    b->types = data + hdr + toff;
    b->tlen = tlen;
    b->strs = (const char *)(data + hdr + soff);
    b->slen = sl;
    u32 n = 1, p = 0;
    while (p + 12 <= tlen) {
        if (n >= MAX_BTF_TYPES) return -1;
        g_toff[n++] = p;
        u32 info = rd32(b->types + p + 4);
        u32 kind = (info >> 24) & 0x1f, vlen = info & 0xffff;
        p += 12;
        switch (kind) {
        case 1: p += 4; break;                  /* INT */
        case 3: p += 12; break;                 /* ARRAY */
        case 4: case 5: p += 12 * vlen; break;  /* STRUCT, UNION */
        case 6: p += 8 * vlen; break;           /* ENUM */
        case 13: p += 8 * vlen; break;          /* FUNC_PROTO */
        case 14: p += 4; break;                 /* VAR */
        case 15: p += 12 * vlen; break;         /* DATASEC */
        case 17: p += 4; break;                 /* DECL_TAG */
        case 19: p += 12 * vlen; break;         /* ENUM64 */
        case 2: case 7: case 8: case 9: case 10: case 11: case 12: case 16: case 18: break;
        default: return -1;
        }
    }
    if (p != tlen) return -1;
    b->ntypes = n;
    return 0;
}

static int tkind(const struct btf *b, u32 id) { return (rd32(b->types + g_toff[id] + 4) >> 24) & 0x1f; }
static u32 tvlen(const struct btf *b, u32 id) { return rd32(b->types + g_toff[id] + 4) & 0xffff; }
static u32 tst(const struct btf *b, u32 id) { return rd32(b->types + g_toff[id] + 8); }
static const u8 *textra(const struct btf *b, u32 id) { return b->types + g_toff[id] + 12; }

/* size in bytes of a type, 0 if unknown */
static u64 tsize(const struct btf *b, u32 id, int depth)
{
    if (!id || id >= b->ntypes || depth > 32) return 0;
    switch (tkind(b, id)) {
    case 8: case 9: case 10: case 11: case 18: return tsize(b, tst(b, id), depth + 1);
    case 3: {
        const u8 *x = textra(b, id);
        return tsize(b, rd32(x), depth + 1) * rd32(x + 8);
    }
    case 2: return 8;
    case 1: case 4: case 5: case 6: case 16: case 19: return tst(b, id);
    default: return 0;
    }
}

/* __uint(name, N) is encoded as: member -> PTR -> ARRAY[N] */
static int uint_member(const struct btf *b, u32 mtype, u32 *out)
{
    if (!mtype || mtype >= b->ntypes || tkind(b, mtype) != 2) return -1;
    u32 arr = tst(b, mtype);
    if (!arr || arr >= b->ntypes || tkind(b, arr) != 3) return -1;
    *out = rd32(textra(b, arr) + 8);
    return 0;
}

/* __type(name, T) is encoded as: member -> PTR -> T */
static int type_member(const struct btf *b, u32 mtype, u32 *out)
{
    if (!mtype || mtype >= b->ntypes || tkind(b, mtype) != 2) return -1;
    u64 s = tsize(b, tst(b, mtype), 0);
    if (!s || s > 0xffffffffUL) return -1;
    *out = (u32)s;
    return 0;
}

/* --------------------------------------------------------------- objects */

struct objspec {
    const char *file;   /* object in the module's BPF dir */
    const char *prefix; /* pinned name: map_<prefix>_<var> */
    u8 dir;
};
static const struct objspec k_objs[] = {
    {"clatd.o", "clatd", 0},     {"dscpPolicy.o", "dscpPolicy", 0}, {"netd.o", "netd", 1},
    {"offload.o", "offload", 2}, {"test.o", "test", 2},
};

static int g_dry, g_baseline;
static u32 g_mod_maps, g_mod_changed, g_mod_added;

static void mkpath(char *out, u32 cap, const char *a, const char *b, const char *c)
{
    u32 n = 0;
    const char *parts[3] = {a, b, c};
    for (int i = 0; i < 3; i++) {
        if (!parts[i]) continue;
        if (n && out[n - 1] != '/' && n < cap - 1) out[n++] = '/';
        for (const char *s = parts[i]; *s && n < cap - 1; s++) out[n++] = *s;
    }
    out[n] = 0;
}

static void merge_module_map(const struct objspec *o, const char *var, u32 type, u32 key,
                             u32 value, u32 max, u32 flags)
{
    char name[NAME_MAX_LEN];
    u32 n = 0;
    const char *parts[4] = {"map_", o->prefix, "_", var};
    for (int i = 0; i < 4; i++)
        for (const char *s = parts[i]; *s && n < sizeof(name) - 1; s++) name[n++] = *s;
    name[n] = 0;
    g_mod_maps++;

    struct map *m = find_map(o->dir, name);
    if (m) {
        if (m->type != type || m->key != key || m->value != value || m->max != max ||
            m->flags != flags) {
            put("module changes "), put(name), put(": key "), putu(m->key), put("->"), putu(key),
                put(" value "), putu(m->value), put("->"), putu(value), put(" max "), putu(m->max),
                put("->"), putu(max), put(" type "), putu(m->type), put("->"), putu(type),
                put(" flags "), putu(m->flags), put("->"), putu(flags);
            flush(6, 1);
            g_mod_changed++;
        }
    } else {
        if (g_nmaps >= MAX_MAPS) return;
        m = &g_maps[g_nmaps++];
        memset(m, 0, sizeof(*m));
        m->dir = o->dir;
        memcpy(m->name, name, n + 1);
        default_perm(o->dir, &m->uid, &m->gid, &m->mode);
        put("module adds "), put(name), put(" type "), putu(type), put(" key "), putu(key),
            put(" value "), putu(value), put(" max "), putu(max);
        flush(6, 1);
        g_mod_added++;
    }
    m->type = type, m->key = key, m->value = value, m->max = max, m->flags = flags;
    m->from_module = 1;
}

static int load_object(const char *dir, const struct objspec *o)
{
    char path[256];
    mkpath(path, sizeof(path), dir, o->file, 0);
    s64 fd = sc(SYS_openat, AT_FDCWD, path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        put("cannot open "), put(path), put(": "), puti(fd), flush(3, 1);
        return -1;
    }
    s64 size = sc(SYS_lseek, fd, 0, 2);
    if (size < 64 || size > (64L << 20)) {
        sc(SYS_close, fd, 0, 0);
        return -1;
    }
    s64 mem = sc6(SYS_mmap, 0, size, 1 /*PROT_READ*/, 2 /*MAP_PRIVATE*/, fd, 0);
    sc(SYS_close, fd, 0, 0);
    if (mem < 0 && mem > -4096) return -1;
    const u8 *d = (const u8 *)mem;
    int rc = -1;

    /* ELF64 little-endian, find .BTF */
    if (d[0] != 0x7f || d[1] != 'E' || d[2] != 'L' || d[3] != 'F' || d[4] != 2 || d[5] != 1)
        goto out;
    u64 shoff = rd64(d + 0x28);
    u32 shentsize = rd16(d + 0x3a), shnum = rd16(d + 0x3c), shstrndx = rd16(d + 0x3e);
    if (shentsize < 64 || shstrndx >= shnum || shoff + (u64)shnum * shentsize > (u64)size) goto out;
    const u8 *sstr = d + shoff + (u64)shstrndx * shentsize;
    u64 strtab_off = rd64(sstr + 24), strtab_size = rd64(sstr + 32);
    if (strtab_off + strtab_size > (u64)size) goto out;
    const u8 *btf_data = 0;
    u64 btf_size = 0;
    for (u32 i = 0; i < shnum; i++) {
        const u8 *sh = d + shoff + (u64)i * shentsize;
        u32 nm = rd32(sh);
        if (nm + 5 > strtab_size) continue;
        const char *sn = (const char *)(d + strtab_off + nm);
        if (sn[0] == '.' && sn[1] == 'B' && sn[2] == 'T' && sn[3] == 'F' && sn[4] == 0) {
            u64 off = rd64(sh + 24), sz = rd64(sh + 32);
            if (off + sz <= (u64)size) btf_data = d + off, btf_size = sz;
        }
    }
    if (!btf_data) goto out;

    struct btf b;
    if (btf_parse(&b, btf_data, btf_size)) goto out;

    int found = 0;
    for (u32 id = 1; id < b.ntypes; id++) {
        if (tkind(&b, id) != 15) continue;
        const char *dsn = bstr(&b, rd32(b.types + g_toff[id]));
        if (!dsn || !seq(dsn, ".maps")) continue;
        u32 vlen = tvlen(&b, id);
        const u8 *vs = textra(&b, id);
        for (u32 v = 0; v < vlen; v++) {
            u32 var = rd32(vs + v * 12);
            if (!var || var >= b.ntypes || tkind(&b, var) != 14) continue;
            const char *vname = bstr(&b, rd32(b.types + g_toff[var]));
            u32 st = tst(&b, var);
            if (!vname || !st || st >= b.ntypes || tkind(&b, st) != 4) continue;
            u32 type = 0, key = 0, value = 0, max = 0, flags = 0, ok = 1;
            u32 mcount = tvlen(&b, st);
            const u8 *ms = textra(&b, st);
            for (u32 k = 0; k < mcount; k++) {
                const char *mn = bstr(&b, rd32(ms + k * 12));
                u32 mt = rd32(ms + k * 12 + 4);
                if (!mn) continue;
                if (seq(mn, "type")) ok &= !uint_member(&b, mt, &type);
                else if (seq(mn, "max_entries")) ok &= !uint_member(&b, mt, &max);
                else if (seq(mn, "map_flags")) ok &= !uint_member(&b, mt, &flags);
                else if (seq(mn, "key_size")) ok &= !uint_member(&b, mt, &key);
                else if (seq(mn, "value_size")) ok &= !uint_member(&b, mt, &value);
                else if (seq(mn, "key")) ok &= !type_member(&b, mt, &key);
                else if (seq(mn, "value")) ok &= !type_member(&b, mt, &value);
            }
            if (!ok || !type) {
                put("cannot decode map "), put(vname), put(" in "), put(o->file), flush(3, 1);
                continue;
            }
            found++;
            merge_module_map(o, vname, type, key, value, max, flags);
        }
    }
    rc = found ? 0 : -1;
out:
    sc(SYS_munmap, mem, size, 0);
    if (rc) put("no usable map definitions in "), put(path), put("; keeping built-in ones"), flush(3, 1);
    return rc;
}

/* ------------------------------------------------------------- creation */

static void set_perm(const char *path, u32 uid, u32 gid, u32 mode)
{
    sc6(SYS_fchownat, AT_FDCWD, (s64)path, uid, gid, 0, 0);
    sc6(SYS_fchmodat, AT_FDCWD, (s64)path, mode, 0, 0, 0);
}

static u32 g_made_maps, g_made_progs, g_skipped, g_failed;

static void create_maps(const char *root)
{
    for (u32 i = 0; i < g_nmaps; i++) {
        struct map *m = &g_maps[i];
        char path[256];
        mkpath(path, sizeof(path), root, k_dirs[m->dir], m->name);
        if (!type_supported(m->type)) {
            put("skip "), put(k_dirs[m->dir]), put("/"), put(m->name), put(": map type "),
                putu(m->type), put(" not supported on this kernel");
            flush(6, 1);
            g_skipped++;
            continue;
        }
        if (m->key > 1024 || m->value > 65536 || m->max > (1u << 22)) {
            put("skip "), put(m->name), put(": implausible size"), flush(3, 1);
            g_skipped++;
            continue;
        }
        if (g_dry) {
            put("plan map "), put(k_dirs[m->dir]), put("/"), put(m->name), put(" type "), putu(m->type),
                put(" key "), putu(m->key), put(" value "), putu(m->value), put(" max "), putu(m->max),
                put(" flags "), putu(m->flags), put(" owner "), putu(m->uid), put(":"), putu(m->gid),
                put(" mode "), puto(m->mode), put(m->from_module ? " [module]" : " [built-in]");
            flush(6, 0);
            continue;
        }
        s64 fd = map_create(m->type, m->key, m->value, m->max, m->flags);
        if (fd < 0) {
            /* same as NevaOS: a map this kernel rejects is skipped */
            put("map create failed "), put(m->name), put(": "), puti(fd), flush(3, 1);
            g_failed++;
            continue;
        }
        sc(SYS_unlinkat, AT_FDCWD, path, 0);
        s64 r = obj_pin(path, (int)fd);
        if (r < 0) {
            put("pin failed "), put(path), put(": "), puti(r), flush(3, 1);
            g_failed++;
        } else {
            set_perm(path, m->uid, m->gid, m->mode);
            g_made_maps++;
        }
        sc(SYS_close, fd, 0, 0);
    }
}

static void create_progs(const char *root)
{
    for (u32 i = 0; i < N_BASE_PROGS; i++) {
        const struct base_prog *p = &k_base_progs[i];
        char path[256];
        mkpath(path, sizeof(path), root, k_dirs[p->dir], p->name);
        if (g_dry) {
            put("plan prog "), put(k_dirs[p->dir]), put("/"), put(p->name), put(" type "), putu(p->type),
                put(" owner "), putu(p->uid), put(":"), putu(p->gid), put(" mode "), puto(p->mode);
            flush(6, 0);
            continue;
        }
        s64 fd = prog_load(p->type);
        if (fd < 0) fd = prog_load(1); /* NevaOS falls back to a socket filter stub */
        if (fd < 0) {
            put("prog load failed "), put(p->name), put(": "), puti(fd), flush(3, 1);
            g_failed++;
            continue;
        }
        sc(SYS_unlinkat, AT_FDCWD, path, 0);
        s64 r = obj_pin(path, (int)fd);
        if (r < 0) {
            put("pin failed "), put(path), put(": "), puti(r), flush(3, 1);
            g_failed++;
        } else {
            set_perm(path, p->uid, p->gid, p->mode);
            g_made_progs++;
        }
        sc(SYS_close, fd, 0, 0);
    }
}

/* ------------------------------------------------------------------ dump */

static void dump(const char *root)
{
    static u8 dbuf[16384];
    for (u32 di = 0; di < N_DIRS; di++) {
        char dpath[256];
        mkpath(dpath, sizeof(dpath), root, k_dirs[di], 0);
        s64 dfd = sc(SYS_openat, AT_FDCWD, dpath, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (dfd < 0) continue;
        for (;;) {
            s64 n = sc(SYS_getdents64, dfd, dbuf, sizeof(dbuf));
            if (n <= 0) break;
            for (s64 off = 0; off < n;) {
                u16 reclen = rd16(dbuf + off + 16);
                const char *nm = (const char *)(dbuf + off + 19);
                off += reclen;
                if (nm[0] == '.') continue;
                char path[256];
                mkpath(path, sizeof(path), dpath, nm, 0);
                u8 st[128];
                u32 mode = 0, uid = 0, gid = 0;
                if (sc6(SYS_newfstatat, AT_FDCWD, (s64)path, (s64)st, 0, 0, 0) == 0)
                    mode = rd32(st + 16) & 07777, uid = rd32(st + 24), gid = rd32(st + 28);
                put(k_dirs[di]), put("/"), put(nm), put(" owner "), putu(uid), put(":"), putu(gid),
                    put(" mode "), puto(mode);
                s64 fd = obj_get(path);
                if (fd >= 0) {
                    u8 info[96];
                    memset(info, 0, sizeof(info));
                    memset(g_attr, 0, sizeof(g_attr));
                    *(u32 *)g_attr = (u32)fd;
                    *(u32 *)(g_attr + 4) = sizeof(info);
                    *(u64 *)(g_attr + 8) = (u64)info;
                    if (bpf_call(BPF_OBJ_GET_INFO_BY_FD, 16) == 0) {
                        if (nm[0] == 'm' && nm[1] == 'a' && nm[2] == 'p')
                            put(" map type "), putu(rd32(info)), put(" key "), putu(rd32(info + 8)),
                                put(" value "), putu(rd32(info + 12)), put(" max "), putu(rd32(info + 16)),
                                put(" flags "), putu(rd32(info + 20));
                        else
                            put(" prog type "), putu(rd32(info));
                    } else {
                        put(" (no info)");
                    }
                    sc(SYS_close, fd, 0, 0);
                } else {
                    put(" (cannot open: "), puti(fd), put(")");
                }
                flush(6, 0);
            }
        }
        sc(SYS_close, dfd, 0, 0);
    }
}

/* ------------------------------------------------------------------ main */

static int cmain(long *sp)
{
    int argc = (int)sp[0];
    char **argv = (char **)(sp + 1);
    const char *root = "/sys/fs/bpf";
    const char *apexdir = "/apex/com.android.tethering/etc/bpf/mainline";
    int do_dump = 0;
    for (int i = 1; i < argc; i++) {
        if (seq(argv[i], "-r") && i + 1 < argc) root = argv[++i];
        else if (seq(argv[i], "-a") && i + 1 < argc) apexdir = argv[++i];
        else if (seq(argv[i], "-n")) g_dry = 1;
        else if (seq(argv[i], "-b")) g_baseline = 1;
        else if (seq(argv[i], "-d")) do_dump = 1;
    }
    if (do_dump) {
        dump(root);
        return 0;
    }
    if (!g_dry) g_kmsg = (int)sc(SYS_openat, AT_FDCWD, "/dev/kmsg", O_WRONLY | O_CLOEXEC);
    put("starting (root "), put(root), put(g_baseline ? ", built-in table only)" : ")"), flush(6, 1);

    for (u32 i = 0; i < N_BASE_MAPS && g_nmaps < MAX_MAPS; i++) {
        const struct base_map *b = &k_base_maps[i];
        struct map *m = &g_maps[g_nmaps++];
        memset(m, 0, sizeof(*m));
        m->dir = b->dir;
        m->in_base = 1;
        memcpy(m->name, b->name, slen(b->name) + 1);
        m->type = b->type, m->key = b->key, m->value = b->value, m->max = b->max, m->flags = b->flags;
        m->uid = b->uid, m->gid = b->gid, m->mode = b->mode;
    }
    if (!g_baseline)
        for (u32 i = 0; i < sizeof(k_objs) / sizeof(k_objs[0]); i++) load_object(apexdir, &k_objs[i]);

    if (!g_dry)
        for (u32 i = 0; i < N_DIRS; i++) {
            char path[256];
            mkpath(path, sizeof(path), root, k_dirs[i], 0);
            sc(SYS_mkdirat, AT_FDCWD, path, 01777);
            set_perm(path, 0, 0, 01777);
        }

    create_maps(root);
    create_progs(root);

    if (!g_dry) {
        char path[256];
        mkpath(path, sizeof(path), root, "netd_shared/mainline_done", 0);
        set_perm(path, MAINLINE_DONE_UID, MAINLINE_DONE_GID, MAINLINE_DONE_MODE);
    }
    put("done: "), putu(g_made_maps), put(" maps, "), putu(g_made_progs), put(" programs pinned; "),
        putu(g_mod_maps), put(" module maps read ("), putu(g_mod_changed), put(" changed, "),
        putu(g_mod_added), put(" added); "), putu(g_skipped), put(" skipped, "), putu(g_failed),
        put(" failed");
    flush(6, 1);
    return 0;
}

__asm__(".text\n.global _start\n_start:\n"
        "  mov x0, sp\n"
        "  and sp, x0, #~15\n"
        "  bl cmain_entry\n"
        "  mov x8, #94\n"
        "  svc #0\n");

int cmain_entry(long *sp) { return cmain(sp); }
