# 03 — After a Tethering update, system_server crashes: netd's DNS resolver is pinned in /system

**Severity:** Critical. Same symptom as 02 (bootloop, then apexd rollback). It shows up once 02 is fixed.

## Evidence (last_kmsg / logcat crash buffer)
Attempt 1, with the old resolver:
```
FATAL EXCEPTION IN SYSTEM PROCESS: main
Failed to create service com.android.server.ConnectivityServiceInitializer
Caused by: java.lang.IllegalStateException: Failed to initialize IDnsResolverUnstable
    at ...connectivity.dns.BaseDnsConfigService.initializeDnsResolverUnstable(BaseDnsConfigService.java:72)
Caused by: android.os.RemoteException: Unimplemented
```
Attempt 2, with the module's resolver loaded but not its DoH library (netd aborts, system_server gets DeadObjectException):
```
F DEBUG: pid: ..., name: binder:..  >>> /system/bin/netd <<<
F DEBUG: Abort message: 'Failed to load libresolvrs_doh_ffi.so: dlopen failed: library "libresolvrs_doh_ffi.so" not found'
    #04 /system/lib64/libnetd_resolv.so (loadDohLib(char const*)+800)
    #05 /system/lib64/libnetd_resolv.so (android::net::DnsResolverUnstableService::initialize(...)+...)
```

## Root cause
On current Android the DNS resolver (`libnetd_resolv.so`) ships inside the **Tethering** module (the Resolv module is
now only a manifest). Stock `netd` loads it from the active module.

NevaOS has a copy at `/system/lib64/libnetd_resolv.so`, and `netd` loads that instead (confirmed via
`/proc/<netd>/maps`). The copy is **byte-identical** to the resolver in the ROM's built-in
`/system/apex/com.google.android.tethering_compressed.apex`. After a Tethering update, system_server's new Java code
calls `IDnsResolverUnstable`, which the old copy doesn't implement.

The new resolver also `dlopen`s `libresolvrs_doh_ffi.so` (DNS-over-HTTPS) by name. That library only exists inside
the module, so from the /system namespace it's not found.

`/system/lib64/libcom.android.tethering.connectivity_native.so` is pinned the same way (also identical to the built-in
module). It's only loaded by apps through a stable interface, so it hasn't caused a crash.
`/system/lib64/libnetd_updatable.so` differs from the module's copy (a NevaOS build) and was left alone.

## Fix (tested)
Bind-mount the active module's files over the /system paths before netd starts (`attachments/neva-fixes.rc`):
```
on load-bpf-programs
    mount none /apex/com.android.tethering/lib64/libnetd_resolv.so /system/lib64/libnetd_resolv.so bind
    mount none /apex/com.android.tethering/lib64/libresolvrs_doh_ffi.so /system/lib64/libresolvrs_doh_ffi.so bind
    mount none /apex/com.android.tethering/lib64/libresolvrs_doh_ffi_q24.so /system/lib64/libresolvrs_doh_ffi_q24.so bind
```
- The action is placed in init.rc, which is parsed before `/system/etc/init/netbpfload.rc`. That puts it ahead of
  NevaOS's `start netd` (log: mount at 56.693 s, `starting service 'netd'` at 56.714 s).
- The DoH targets don't exist in /system. Module `nevaos-nevabpf-v1.1.zip` provides empty placeholders for them.
  On the original module the DoH sources don't exist, so those mounts fail harmlessly and nothing loads the
  placeholders.
- I checked symbols offline: all 406 undefined symbols of the new resolver, and all symbols of both DoH variants,
  resolve against the ROM's /system libraries, except 3 weak ones (the same 3 as the old resolver).
  Both resolvers export the same 3 functions netd calls (`resolv_init`, `resolv_has_nameservers`,
  `resolv_gethostbyaddr_from_cache`).

Result: on Tethering 373511120, netd maps the module's `libnetd_resolv.so` and `libresolvrs_doh_ffi.so`. DNS works,
and Android's post-update health checks pass for NetworkStack and Tethering.

## Suggested ROM fix
Remove the pinned `/system/lib64/libnetd_resolv.so` and let netd resolve it from the Tethering module as stock does
(linkerconfig `provideNativeLibs`). If netd must keep loading from /system, ship the same bind mounts plus
placeholder files.
