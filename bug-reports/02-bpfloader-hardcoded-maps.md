# 02 — After a Tethering update, system_server crashes: bpfloader hard-codes BPF map layouts

**Severity:** Critical. Any Google Play system update that includes Tethering (almost all of them) bootloops the phone
about 4 times, until apexd reverts the whole train.

## Symptom
After a Play system update and reboot, the phone shows "Optimising apps" repeatedly, then reboots with reason
`reboot,apexd_initiated(zygote)`. The staged session reports
`APEX activation failed. Reason: Session reverted due to crashing native process: zygote`.

## Evidence (from /proc/last_kmsg, identical on all 4 attempts)
```
FATAL EXCEPTION IN SYSTEM PROCESS: main
java.lang.RuntimeException: Failed to create service com.android.server.NetworkStatsServiceInitializer
Caused by: java.lang.IllegalStateException: Cannot open ingress discard map
    at android.net.connectivity.com.android.server.BpfNetMaps.getIngressDiscardMap(BpfNetMaps.java:445)
    at android.net.connectivity.com.android.server.BpfNetMaps.initBpfMaps(BpfNetMaps.java:547)
init: process with updatable components 'zygote' exited 4 times before boot completed
apexd: Native process 'zygote' is crashing. Attempting a revert
```

## Root cause
NevaOS replaces Google's `netbpfload` with its own `/system/bin/bpfloader` (`netbpfload.rc`: "Patched for Fold 3 Linux
5.4 kernel compatibility"). I analysed that binary by running it in a CPU emulator and logging every syscall.
It's a freestanding C program (`bpfloader_arm64.c`) that:
- creates 60 BPF maps, with type, key size, value size, entry count and flags **hard-coded**;
- pins 31 stub programs (`r0 = 0; exit`) in place of Google's real BPF programs;
- skips ring-buffer maps (not supported on 5.4).

The hard-coded layout matches the Tethering module the ROM shipped with (371021120). Tethering 373511120 changed
several maps. Android's Java side checks key and value sizes when it opens a map, so a mismatch is fatal:

| Map | NevaOS creates | Tethering 373511120 expects |
|---|---|---|
| `map_netd_ingress_discard_map` | HASH 16/**8** ×100 | HASH 16/**4** ×100 — **the crash** |
| `map_netd_loopback_permission_enabled_map` | missing | ARRAY 4/1 ×1 (opened at startup, throws if missing) |
| `map_netd_require_internet_permission_map` | missing | ARRAY 4/1 ×1 (same) |
| `map_netd_l4s_conn_counter` | missing | ARRAY 4/4 ×1 |
| `map_offload_tether_error_map` | ×31 | ×32 |
| `map_netd_uid_counterset_map` | ×4000 | ×1000 |
| `map_netd_uid_permission_chunk_map` | ×400 | ×900 (current module already says 900) |

**Why NevaOS replaced the loader.** Google's `netbpfload` (in `/apex/com.android.tethering/bin/`) enforces
minimum kernels per platform release:
```
Android 25Q2 requires kernel 5.4.
Android 25Q4 requires kernel 5.10.
Android 26Q3 requires kernel 5.15.
Android 27Q2 requires kernel 6.1.
Unsupported kernel version (%07x).
```
NevaOS runs Android 17 on the Fold3's 5.4 kernel, which these rules most likely refuse. That would explain the
custom loader. (I didn't run Google's loader on the device to confirm.)

**Not inherited from UN1CA.** NevaOS's framework code is based on UN1CA (see 13), but this bug isn't from there.
UN1CA's latest release (v3.2.1, `sixteen` branch, target SDK 36) ships Google's stock `netbpfload`, which reads map
layouts from the active Tethering module, and has no BPF loader patch. It also doesn't pin `libnetd_resolv.so` in
/system (see 03). UN1CA has no Android 17 branch yet. When it gets one, its 5.4-kernel targets (for example `r9s`) will
probably run into the same kernel check. A replacement loader with a fixed map table would then bring this bug with
it; one that reads the active module's layouts, like the fix below, wouldn't.

## Fix (tested)
A replacement loader, `nevabpf` (`attachments/nevabpf/nevabpf.c`), built the same way (freestanding C, raw
syscalls, Apple clang + lld):
- It starts from NevaOS's exact table (`neva_table.h`, generated from the emulated original). That gives the same
  owners, modes, Samsung maps, stub programs, and SOCKET_FILTER fallback when a cgroup program type fails.
- At boot it reads the BTF `.maps` definitions from the **active** Tethering module's
  `/apex/com.android.tethering/etc/bpf/mainline/{clatd,dscpPolicy,netd,offload,test}.o` and uses those
  type/key/value/max/flags. New maps get default owners and modes.
- It still skips map types 5.4 can't create (RINGBUF, SK_STORAGE) and any map the kernel rejects
  (e.g. `blocked_ports_map`, MMAPABLE needs 5.5).
- It doesn't pin programs that would switch on 5.15+-only features (e.g. `prog_netd_sockops_prog`, which gates L4S
  and the TCP-metrics ring buffer).

Validation:
- In the emulator, using only the built-in table, all 290 operations are identical to the original loader.
- On the device (in a throwaway bpffs), the built-in table produces a layout identical to the live NevaOS one.
- With Tethering 373511120 it produces exactly the layout that module expects, and the update boots.

It's installed via Magisk module `nevaos-nevabpf-v1.1.zip`, which mounts over `/system/bin/bpfloader` with label
`bpfloader_exec` (Magisk post-fs-data finishes before `load-bpf-programs`).

## Suggested ROM fix
Ship `nevabpf` (or equivalent logic) as `/system/bin/bpfloader`. Any loader that sizes maps from the active module,
rather than a fixed table, will keep working across Tethering updates. That's true until Java code starts to require
kernel features 5.4 lacks. Google's newer loader already states "Android 27Q2 requires kernel 6.1".
