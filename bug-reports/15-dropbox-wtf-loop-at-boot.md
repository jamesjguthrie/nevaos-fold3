# 15 — system_server WTF loop at boot: error reports try to reach DropBox before DropBox starts

**Severity:** Low. It lasts about 0.85 seconds per boot: 592 error reports and about 6,000 stack-trace log lines on
one system_server thread. After that it stops.

"DropBox" here is Android's `DropBoxManagerService`, the local crash and error log store in `/data/system/dropbox/`.
It isn't Dropbox.com, and nothing leaves the phone.

## Symptom / evidence
```
21:59:26.624  E SystemServiceRegistry: Manager wrapper not available: device_policy
21:59:26.629  I am_wtf: [0,2592,system_server,-1,SystemServiceRegistry,No service published for: dropbox]
21:59:27.209  E SystemServiceRegistry: android.os.ServiceManager$ServiceNotFoundException: No service published for: dropbox
E SystemServiceRegistry:   at android.os.ServiceManager.getServiceOrThrow(ServiceManager.java:239)
E SystemServiceRegistry:   at android.app.SystemServiceRegistry$32.createService(SystemServiceRegistry.java:901)
...
E SystemServiceRegistry:   at android.content.Context.getSystemService(Context.java:4930)
E SystemServiceRegistry:   at com.android.server.am.ActivityManagerService.addErrorToDropBox(...)
E SystemServiceRegistry:   at com.android.server.am.ActivityManagerService.handleApplicationWtfInner(...)
E SystemServiceRegistry:   at com.android.server.am.ActivityManagerService$17.run(...)
...
21:59:27.475  I SystemServiceManager: Starting com.android.server.DropBoxManagerService
21:59:27.479  (last dropbox WTF)
```
WTFs between 21:59:26.6 and 21:59:27.5:

| WTF message | Count |
|---|---|
| No service published for: dropbox | 592 |
| No service published / Manager wrapper not available: device_policy, supervision, virtualdevice | 5 |

All 592 dropbox WTFs are on the ActivityManager handler thread (tid 2859).

## Root cause
1. During boot, code on the system_server main thread looks up services that aren't published yet (`device_policy`,
   `supervision`, `virtualdevice`). `SystemServiceRegistry` reports each missing service with `Log.wtf`.
2. For system_server itself, AMS posts the WTF report to its handler thread (`ActivityManagerService$17.run` →
   `handleApplicationWtfInner` → `addErrorToDropBox`).
3. `addErrorToDropBox` calls `Context.getSystemService(DropBoxManager)`. DropBox doesn't start until
   21:59:27.475, so the lookup fails and `SystemServiceRegistry` raises **another** `Log.wtf`, which is posted back to
   the same handler. That repeats until DropBox is published.

I haven't compared this with a stock Fold5 boot, so it may be upstream Samsung/AOSP behaviour that NevaOS's boot timing
makes visible, rather than a NevaOS change.

## Local fix
None needed.

## Suggested fix in the ROM
In `ActivityManagerService.addErrorToDropBox`, return early if `ServiceManager.checkService(Context.DROPBOX_SERVICE)`
is `null`, or have `SystemServiceRegistry` skip the WTF for a missing `dropbox` service. Either change breaks the loop.
