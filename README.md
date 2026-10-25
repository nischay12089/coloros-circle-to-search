# ColorOS Circle to Search — module or standalone ROM

For firmware repacking without a module, use the built [rom/system structure](rom/README.md)
and `tools/package-rom.ps1`. Version 0.3.0 added a dedicated ROM daemon, real PID 1
RC, file labels and an offline split-policy patcher. It needs no module loader,
`su`, or `/data/adb` paths. Version 0.3.1 repairs late injection: after installing
the hooks it refreshes ColorOS's selected gesture business on the main looper.
Without this refresh, booting without Breeno could leave no long-press listener
even though metadata support and the navigation toggle were enabled.

The module bootstrap also fixes a later disappearing-toggle regression: it
resets persisted dynamic SELinux labels to a stock label before setting the
current custom labels, preventing an `unlabeled` entrypoint on subsequent boots.

Version 0.2.0 preserves the system-navigation long-press option with
`com.coloros.colordirectservice` **uninstalled**, and routes the gesture to
`com.google.android.googlequicksearchbox` / Google Circle to Search.

SystemUI, Settings and launcher APKs are not patched or replaced. A native C++
JNI/ART library hooks the running Settings and SystemUI processes. A C++ daemon
in the enforcing `cts_redirect` SELinux domain watches those two allowlisted
processes and dispatches the protected contextual-search Binder request.
No LSPosed or Zygisk is required.

## Verified scope

OPPO PHY110 / onyx, `PHY110_16.0.10.500(CN01)`, Android 16 API 36, arm64,
KernelSU Next 1.0.5, SELinux Enforcing. The installer rejects other firmware.
The Google app must be installed and set up. On this firmware the existing
contextual-search service already targets Google.

This code depends on the verified OEM classes and Binder ABI. Recheck these
before porting: this firmware uses transaction **2** for
`startContextualSearch(int)`, with navigation-handle entrypoint **1**. A one-way
Binder send alone does not prove that the overlay appeared.

## How the app-free version works

- Settings normally hides the toggle when the OEM package metadata is missing.
  The hook makes only `NavBarUtil.isSupportOcrMate(Context)` return true; its
  other region and taskbar checks remain intact.
- SystemUI's corresponding metadata getter and cached support flags are enabled
  in memory. Its existing gesture recognition still respects the navigation
  toggle, cancellation and haptics.
- After hook installation, the OEM metadata-change receiver rebuilds the
  previously selected gesture business on the main looper. This releases the
  fallback handler and registers the OCR listener when injection occurs late.
- `OplusOcrScreenServiceHandler.onPreLongPress()` no longer binds Breeno.
  `onLongPressed()` retains the original haptics/flags, then requests Google.
  The OEM `handleLongPressAction()` service path is suppressed.
- The abstract UNIX socket authenticates the actual SystemUI UID and exact
  process name using `SO_PEERCRED`. It accepts fixed commands only.
- The watcher discovers SystemUI through its UID cgroup and Settings through
  its exact package memory cgroup. Shared UID 1000 services are not scanned.
  It verifies UID, SELinux domain, exact process name and start time before
  attaching, with at most two injection attempts per process lifetime.

The original ColorOS toggle text may still say “Breeno Touch”; its action opens
Google. The OEM app is not required, reinstalled or bundled. This does not
implement unrelated Breeno features or its two-finger touch gesture.

## Build and install

Use PowerShell 7, Git, JDK 17+, Android SDK build-tools 36.1.0,
NDK 29.0.14206865, CMake 3.28+, and Ninja. Dependencies and checksums are pinned.

```powershell
pwsh -File tools/build.ps1 -SdkRoot C:\path\to\Android\Sdk `
  -JdkRoot C:\path\to\jdk -Cmake C:\path\to\cmake.exe `
  -Ninja C:\path\to\ninja.exe
pwsh -File tools/package.ps1
```

Install `dist/coloros-cts-redirect-0.3.1.zip` in KernelSU and reboot. Enable the
existing “Touch and hold the gesture guide bar” toggle under System navigation,
then hold the bottom gesture bar. Reopen the navigation page if it was already
open before runtime attachment.

The repository and ZIP contain no OEM/Google APKs, firmware, screenshots or
personal device logs. The installer does not uninstall apps, change the default
assistant, alter Google feature flags or spoof a device model.

## RC and SELinux

The current KernelSU Next 1.0.5 path uses the native `cts-launcher` to consume
`cts.rc`, select `u:r:cts_redirect:s0`, and execute the daemon. This limited
launcher is not Android PID 1. The application hooks retain their normal app
SELinux domains. Global SELinux remains Enforcing.

The separate [early-boot variant](early-boot/README.md) contains genuine PID 1
RC provisioning instructions. It is prepared but not installed or tested;
no boot image is flashed. Do not enable both launch paths.

## Check and remove

```sh
su -c 'getenforce; ps -AZ | grep cts-daemon'
su -c 'tail -n 40 /data/adb/modules/coloros_cts_redirect/state/daemon.log'
logcat -d -s CTSRedirect
pm path com.coloros.colordirectservice
```

The last command should print no package path when Breeno is uninstalled.
Look for `hook-ready com.android.settings`, `hook-ready com.android.systemui`,
and the Google contextual-search dispatch. `library-loaded` alone is not proof
of hook readiness or UI rendering.

Disable/remove the module in KernelSU and reboot. Live ART hooks are deliberately
not unloaded; the reboot clears them. With no OEM app or module, ColorOS will
hide its original navigation option again. No system APK needs restoration.

See [VALIDATION.md](VALIDATION.md), [LICENSE](LICENSE), and
[third-party notices](THIRD_PARTY_NOTICES.md). The earlier v0.1.0 release required
Breeno and is superseded by v0.2.0.
