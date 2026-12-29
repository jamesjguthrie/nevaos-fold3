# 13 — NevaOS `SamsungPropsHooks` can't change `Build.MODEL` for the Samsung Camera (static final field)

**Severity:** Low. NevaOS's per-app spoofing doesn't take effect for the camera app: it sees model SM-F946B (not
SM-F926B) and `SEM_FIRST_SDK_INT` 30 (not 35). Tested on the device: the camera opens, previews and switches to video
normally, and nothing crashes. The visible effects are the EXIF model tag and which version-gated options the app
offers. With the HAL this phone has, the failure may even be the better outcome (see "Effect on the camera").

## Symptom / evidence
Each time `com.sec.android.app.camera` starts (both the main process and `:QrTileService`), it logs:
```
E SamsungPropsHooks: Failed to spoof Build.MODEL
E SamsungPropsHooks: java.lang.IllegalAccessException: Cannot set public static final field
   java.lang.String android.os.Build.MODEL of class java.lang.Class<android.os.Build>
E SamsungPropsHooks:   at java.lang.reflect.Field.set(Native Method)
E SamsungPropsHooks:   at io.nevaos.neva.SamsungPropsHooks.setBuildField(SamsungPropsHooks.java:45)
E SamsungPropsHooks:   at io.nevaos.neva.SamsungPropsHooks.init(SamsungPropsHooks.java:285)
E SamsungPropsHooks:   at android.app.Instrumentation.newApplication(Instrumentation.java:1366)
E SamsungPropsHooks: Failed to spoof Build.VERSION.SEM_FIRST_SDK_INT
E SamsungPropsHooks: java.lang.IllegalAccessException: Cannot set public static final field
   int android.os.Build$VERSION.SEM_FIRST_SDK_INT of class java.lang.Class<android.os.Build$VERSION>
```
Other hooked apps that ran in the same boot (Good Lock, Smart View `:smartview`) logged **no** error.

The failure isn't new. Photos taken on 2026-12-09 (before the Play system update replaced ART on 2026-12-13) and on
2026-12-13 both have EXIF `Make: samsung`, `Model: SM-F946B`.

## Root cause
`io.nevaos.neva.SamsungPropsHooks` is in `/system/framework/framework.jar` (classes6.dex). It is called from
`Instrumentation.newApplication` and, per package, uses reflection to rewrite `Build` fields:

| Package | Change |
|---|---|
| `com.sec.android.app.camera`, `com.samsung.android.cameraxservice`, `com.samsung.android.app.galaxyraw`, `com.samsung.android.aremoji` | `Build.MODEL` = `ro.boot.em.model` (SM-F926B); `SEM_FIRST_SDK_INT` raised to 35 |
| `com.sec.android.app.fm` | `SEM_FIRST_SDK_INT` raised to 31 |
| `com.samsung.android.goodlock` | `Build.MODEL` = SM-S938B |
| `com.google.android.apps.photos` | Pixel XL identity (`persist.sys.neva.gphotos`, default on) |
| `com.samsung.android.smartmirroring` | `Build.TYPE` = userdebug |
| `com.samsung.android.singletake.service` | `ro.product.model` via `onSystemPropertiesGet` (no reflection) |

**Origin: UN1CA.** The class is UN1CA's framework patch
[`0002-Introduce-SamsungPropsHooks.patch`](https://github.com/salvogiangri/UN1CA/blob/HEAD/unica/mods/settings/smali/system/framework/framework.jar/0002-Introduce-SamsungPropsHooks.patch)
(`io.mesalabs.unica.SamsungPropsHooks`, Salvo Giangreco, 2025-10-24). It was renamed to `io.nevaos.neva`, and
`persist.sys.unica.gphotos` to `persist.sys.neva.gphotos`. Everything else matches: the package list, the spoofed
values, the log messages and its place in `smali_classes6`. Other UN1CA-based ROMs carry the same patch (for example
ArtisanROM, MintOS and ExtremeROM), so they probably hit the same failure with apps that target SDK 37.

`setBuildField` / `setVersionField` do `getDeclaredField(...)`, `setAccessible(true)`, `Field.set(null, value)`. The
fields are `public static final`, and the runtime refuses the write with `IllegalAccessException`. The hook catches
the exception and logs it, so the app runs with the real values. `SEM_FIRST_SDK_INT` comes from
`ro.product.first_api_level`, which is 30 on the Fold3.

**Why only the camera?** This part is unconfirmed. The only difference I found between the failing and the silent
apps is their target SDK:

| Package | targetSdk | Error logged |
|---|---|---|
| `com.sec.android.app.camera` | 37 | yes |
| `com.samsung.android.goodlock` | 36 | no |
| `com.samsung.android.smartmirroring` | 36 | no |

That fits a target-SDK-gated runtime change that blocks writes to static final fields for apps targeting SDK 37. I
couldn't find the change ID in `dumpsys platform_compat`. It isn't caused by the Play ART update: the EXIF above
shows the spoof already failed before that update.

## Effect on the camera
Checked by decompiling `SamsungCamera.apk` 17.0.01.8 and running it on the device.

**Shooting modes and lenses don't depend on it.** They come from `/system/cameradata/camera-feature.xml` and the
camera HAL. The app showed the Fold3's lenses (0.5 / 1× / 2) and the usual modes, the photo and video previews worked,
and there was no crash or `AndroidRuntime` error.

**`Build.MODEL` is used for:**
- the EXIF `Model` tag. With `SEM_FIRST_SDK_INT` < 33, `JpegUtils.getDeviceName` and the EXIF writer use `Build.MODEL`,
  so photos are tagged **SM-F946B (Fold5)**. With 35 they'd use the HAL's `brandName` tag (which this HAL doesn't
  have) or the CSC brand name.
- the Galaxy Store update check and diagnostics (`stubUpdateCheck.as`). The camera asks for updates as a Fold5. That
  matches the Fold5 camera APK the ROM ships, so it's arguably correct.

**`SEM_FIRST_SDK_INT` = 30 instead of 35 changes these options** (feature flags in `h5/f.java`):

| Feature | At 30 (actual) | At 35 (intended) |
|---|---|---|
| Back video beauty, Live focus video beauty | offered (both `true` in camera-feature.xml) | hidden |
| Detail Enhancer button | shown | hidden |
| Portrait video multi-effect | on | off |
| Super Steady HDR10 recording, multi-lens auto framing | allowed (One UI 9) | off |
| Scene optimizer default | on | off |
| Motion photo default | off | depends on config |
| Keep high picture resolution | off | depends on config |
| Video face rect update, video lens info saving | off | on |
| Maker note in JPEG/DNG, zoom and lens type in video metadata | old vendor tags (`cameraType`, `zoomRatio`) | new vendor tags |

The last row matters most. The Fold3 camera HAL defines `samsung.android.control.cameraType` and
`samsung.android.scaler.zoomRatio`, which the SDK-30 code reads. It does **not** define `jpeg.makerNote`,
`lens.info.generalLensType`, `lens.info.originalFocalLengthIn35mmFilm`, `scaler.digitalZoomRatio` or
`control.brandName`, which the SDK-35 code reads. So, for metadata, the failed spoof keeps the app on the code path
that matches this HAL. If the spoof worked, video metadata would get lens type 0 and the EXIF model would fall back.

Not tested: actually recording with the extra options the SDK-30 value turns on (video beauty, Super Steady HDR10,
multi-lens auto framing), to see whether the Fold3 HAL supports them.

Errors seen during the test that are **not** caused by the spoof: the Fold5 app sets vendor tags the Fold3 HAL doesn't
have (`displayFlipHint`, `touchAfRectInfo`, `colorSpaceMode`, `afSpeed`, `adaptivePixelMode`, …;
`VendorTagDescriptor: lookupTag: Tag name '…' does not exist`), and CamX logs `SetTag() Cannot set 80d… max 0` many
times a second during preview. These come from pairing the Fold5 camera app with the Fold3 HAL. They'd happen with
either `SEM_FIRST_SDK_INT` value.

## Local fix
None. Fixing it needs a change to `framework.jar` or a runtime hooking framework (for example LSPosed). Given the
analysis above, it isn't clear the spoof should be fixed for the camera at all.

## Suggested fix in the ROM
The hook is UN1CA code, so the static-final failure is also worth reporting upstream to UN1CA. The question of
whether the camera should get `SEM_FIRST_SDK_INT` 35 is specific to the Fold3 port.

- Decide whether the camera should get `SEM_FIRST_SDK_INT` 35 at all. On the Fold3 HAL, 35 switches the app to vendor
  tags the HAL doesn't provide. Keeping 30 (or dropping the camera from the hook) may be the better choice. Fixing only
  the EXIF model can be done without touching `SEM_FIRST_SDK_INT`.
- If the spoof should work: write the fields with `sun.misc.Unsafe` (`staticFieldBase` / `staticFieldOffset` /
  `putObject` / `putInt`), which isn't subject to the reflection final-field check, and test with an app that targets
  the newest SDK.
