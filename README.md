# ColorOS Circle to Search runtime redirect

Redirect the Breeno Touch navigation-handle long press to
`com.google.android.googlequicksearchbox` / Google Circle to Search on the
verified China ColorOS 16 firmware. SystemUI and launcher APKs are not modified.

The implementation is native C++: a JNI/ART hook in ColorDirectService, a native
watcher and Binder dispatcher in the enforcing `cts_redirect` SELinux domain,
and an explicit `.rc` service contract. No LSPosed or Zygisk installation is
required. The small Java file declares the callback and backup fields; its
behavior is implemented through `RegisterNatives` in C++.

## Verified device and scope

| Item | Verified value |
| --- | --- |
| Device | OPPO PHY110 / onyx, arm64 |
| Firmware | `PHY110_16.0.10.500(CN01)`, Android 16 / API 36 |
| Root | KernelSU Next 1.0.5 |
| SELinux | Enforcing |
| OEM app | `com.coloros.colordirectservice`, 16.8.8 / 160808 |
| Destination | `com.google.android.googlequicksearchbox` |

This is firmware-specific code. Recheck the hook class, intent fields, app
domain, cgroup layout and contextual-search Binder ABI before using another
firmware. In this firmware, `startContextualSearch(int)` is transaction **2**;
transaction 1 is a different, synchronous method. The navigation-handle
entrypoint argument is **1**. A successful one-way Binder send alone does not
prove that Google displayed an overlay; device verification includes the UI.

## Runtime path

1. SystemUI binds the original OEM service for a navigation-handle long press.
2. The daemon discovers only the target UID's `pid_*` cgroups, verifies the exact
   process name and start time, and injects `libcts_hook.so` using a target-created
   memfd. It retries at most twice per process lifetime.
3. The library loads the app's existing class loader and installs LSPlant hooks
   on `InvokeEntranceService$onBind$3.preload()` and `.start()`.
4. Only the verified SystemUI action, origin and `full_screen_ocr` intent with
   `StartUpType` 0, 1 or 2 is intercepted. Other intents invoke the original method.
5. Preload checks dispatcher readiness without launching UI. The completed
   gesture sends one authenticated local request. The root daemon calls the
   existing contextual-search service, which launches the configured Google app.

The abstract UNIX socket has no filesystem entry. The server checks
`SO_PEERCRED`, the exact package UID and the peer's process name. It accepts only
fixed readiness/search requests, with no arbitrary intents, paths or commands.
The hook remains in the app's normal domain; only the watcher/dispatcher runs in
`u:r:cts_redirect:s0`. SELinux stays enforcing.

## Build

Use PowerShell 7, Git, JDK 17 or newer, Android SDK build-tools 36.1.0,
NDK 29.0.14206865, CMake 3.28 or newer, and Ninja. No tool is downloaded into a
system directory by the build. Dependency source commits and the Dobby AAR
checksum are pinned in `dependencies.json`.

```powershell
pwsh -File tools/build.ps1 -SdkRoot C:\path\to\Android\Sdk `
  -JdkRoot C:\path\to\jdk -Cmake C:\path\to\cmake.exe `
  -Ninja C:\path\to\ninja.exe
pwsh -File tools/package.ps1
```

The build stages stripped arm64 binaries under `module/bin` and `module/lib`.
Unstripped outputs remain under the ignored build directory. Packaging creates
`dist/coloros-cts-redirect-0.1.0.zip` and its SHA-256 file. The repository does not
contain OEM APKs, Google APKs, firmware, device screenshots or personal logs.

## Install and use

Install the built ZIP through KernelSU and reboot. The module requires the
original OEM package to exist, an enabled bottom-bar recognition gesture, a
working Google app and Google selected as the default assistant. On the verified
firmware, `config_defaultContextualSearchPackageName` already points to Google.
The installer does not change regional eligibility flags or spoof a device model.

Hold the bottom gesture bar: Google Circle to Search should appear instead of
the Breeno recognition UI. This module does not rename an installed package or
replace every Breeno feature. Sidebar, translation and unrelated OEM invocations
retain their existing behavior.

The ordinary KernelSU path uses `cts-launcher` to consume `cts.rc`, select the
custom exec domain, and launch the daemon. This launcher implements only the
shipped service contract. It is **not** Android PID 1 and does not pretend that a
late-mounted RC file is automatically imported by stock init.

The separate [early-boot instructions](early-boot/README.md) and genuine init RC
prepare the requested PID 1 option. That option needs a compatible early RC
injection mechanism. KernelSU Next 1.0.5 does not provide it. No boot image is
flashed or changed by this module, and the PID 1 variant has not been device-tested.

## Verify and remove

```sh
su -c 'getenforce; ps -AZ | grep cts-daemon'
su -c 'tail -n 40 /data/adb/modules/coloros_cts_redirect/state/daemon.log'
logcat -d -s CTSRedirect
```

Look for `hook-ready`, `matched navigation preload suppressed`, a contextual
search dispatch with status 0, and `matched navigation start redirected`.
`library-loaded` alone is not hook readiness. A cold first gesture can precede
attachment; wait for `hook-ready` and retry if necessary.

Disable or remove the module in KernelSU and reboot. Existing in-process hooks
are deliberately not unloaded from live ART; they disappear when the OEM app
exits. A missing dispatcher makes the start hook retain the OEM behavior.
The default assistant and recognition-gesture settings are not changed by the
module installer or uninstaller.

See [VALIDATION.md](VALIDATION.md) for the device validation record and
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for component licenses.
