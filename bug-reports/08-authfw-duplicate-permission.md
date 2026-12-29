# 08 — AuthFramework can't install: Settings declares Samsung Pass permission (-112)

**Severity:** Low–Medium. Samsung Pass prompts to install the Authentication Framework, and the install always fails.

## Evidence
```
PackageInstallerSession: result of session: -112 ... INSTALL_FAILED_DUPLICATE_PERMISSION:
  Package com.samsung.android.authfw attempting to redeclare permission
  com.samsung.android.pass.permissions.USE_PASS_SERVICE already owned by com.android.settings
```

## Root cause
`com.samsung.android.authfw` (Samsung AuthFramework) isn't in the ROM. NevaOS's `com.android.settings` declares
`com.samsung.android.pass.permissions.USE_PASS_SERVICE`, which AuthFramework normally owns. A Galaxy Store install of
AuthFramework is signed differently from Settings, so Android refuses the duplicate permission.

## Workaround (tested)
Put AuthFramework in `/system/priv-app/AuthFramework` with a matching privapp-permissions XML.
The ROM enforces the allowlist (`ro.control_privapp_permissions=enforce`). As a system app it installs, and it owns
`org.fidoalliance.uaf.permissions.FIDO_CLIENT`.

Two follow-ups:
- Apps installed **before** AuthFramework (Pass, Pass Autofill, Wallet) must be reinstalled (`adb install -r`) to be
  granted `FIDO_CLIENT`. Android doesn't grant a normal permission retroactively.
- On a Knox-tripped device, Pass and Wallet still can't authenticate (Samsung Attestation Key fails with
  `SECURE_HW_ACCESS_DENIED`, and authfw reports "this device is tampered"). This is expected and not a ROM bug.
  The user later removed the workaround for that reason.

## Suggested ROM fix
Either include AuthFramework as a priv-app (with its privapp permissions), or remove the
`USE_PASS_SERVICE` declaration from Settings so a store install can succeed.
