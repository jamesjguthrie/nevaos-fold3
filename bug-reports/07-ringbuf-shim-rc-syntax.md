# 07 — neva_apex_ringbuf_shim.rc: init rejects `$?`, debug step never runs

**Severity:** Low. The shim mount itself works; only the diagnostic `exec` fails.

## Evidence
```
init: Command 'exec - root root -- /system/bin/sh -c mkdir -p /cache/neva; cp ...; cmp -s ...; echo $? > /cache/neva/shim-cmp.txt'
  ... took 0ms and failed: using deprecated syntax for specifying property '? > /cache/neva/shim-cmp.txt', use ${name} instead
```
`/cache/neva/shim-cmp.txt` is never written.

## Root cause
init expands `$name` in `.rc` commands as a **property reference** before the shell runs. So it reads `$?` as a
property named `? > ...` and rejects the whole command.

## Suggested fix
Move the diagnostic into a shell script and `exec` that script. Or avoid `$` in the inline command, e.g.
`... && echo 0 > /cache/neva/shim-cmp.txt || echo 1 > /cache/neva/shim-cmp.txt`.
Alternatively, drop it from release builds.
