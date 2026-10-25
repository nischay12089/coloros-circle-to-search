# Validation

## v0.3.1 late-injection listener repair

Verified on 26 October 2026 on the connected PHY110 running the user's repacked
ROM, with Breeno absent, no KernelSU module installed and SELinux Enforcing.
The standalone PID 1 service was already running in `cts_redirect` and the
original hooks were loaded, but a JNI diagnostic reported metadata=true,
isEnableOcrScreen=true and GestureHomeHandleEventController.hasListeners=false.
OtherBusinessManager had selected its fallback before late injection. Merely
writing both metadata cache flags did not notify it to replace that selection.

The new C++ callback posts to the Android main looper and invokes the existing
OEM metadata-change receiver after installing all hooks. That path releases the
previous business, creates the OCR business, and registers its gesture listener.
Logcat confirmed listener registration. A bottom-bar hold dispatched the Google
request and a screenshot confirmed the actual Circle to Search selection UI.
With the navigation toggle disabled, a hold did not open Google. Re-enabling it
and restarting SystemUI let the standalone daemon inject the updated library
and recover the listener automatically; another hold opened Google again.
The actual System navigation page also retained its enabled touch-and-hold
option without Breeno installed; its stock label still mentions Breeno Touch.

The updated library was tested through a temporary bind mount on the existing
ROM, without flashing an image. The mount ends on reboot; a repacked 0.3.1 image
still needs its own full reboot validation. No APK was patched.

## v0.3.0 startup repair and standalone ROM preparation

A subsequent module boot exposed a persisted-label failure: the daemon entrypoint
was `unlabeled` even though its raw xattr named `cts_redirect_exec`. The bootstrap
now forces a stock label before assigning custom labels, including existing
state files. After installing 0.3.0 and rebooting with those persisted files,
the daemon started automatically in its enforcing custom domain, injected both
targets and dispatched Google contextual search. This repairs the reported
disappearing-option startup failure. The JNI hooks themselves are unchanged.

The separate [standalone ROM structure](rom/README.md) and its policy/patcher
validation are documented in [rom/VALIDATION.md](rom/VALIDATION.md). No ROM image
was flashed by this agent during that earlier validation.

## Earlier app-free hook validation

Verified on 25 October 2026, OPPO PHY110_16.0.10.500(CN01), Android 16 API36,
KernelSU Next 1.0.5, with SELinux Enforcing.

- The complete pinned-dependency PowerShell build passed for all C++ binaries.
- The native watcher entered `u:r:cts_redirect:s0` and injected the running
  SystemUI (`platform_app`) and main Settings (`system_app`) processes.
- Logcat confirmed the Settings metadata hook, SystemUI metadata getter hook,
  and all three navigation handler hooks, with both process readiness markers.
- Breeno Touch was uninstalled: `pm path com.coloros.colordirectservice` printed
  no package path. No replacement package was installed under that name.
- The actual System navigation page still displayed the enabled touch-and-hold
  toggle. The UI hierarchy recorded the original ColorOS toggle label.
- A real bottom-bar long press dispatched contextual search from SystemUI to
  Google, with SELinux Enforcing.
- The packaged 0.2.0 module was installed through KernelSU and the phone was
  rebooted with Breeno absent. The daemon started automatically in its custom
  domain and injected both allowlisted processes. KernelSU reported 0.2.0
  enabled with no pending update. The actual Settings UI hierarchy again
  contained the navigation toggle. The user explicitly confirmed that Google
  Circle to Search opens and stays open after the reboot.

SystemUI APK SHA256 before development:
`084cfa61bf9bbaac0bbf8bf88c182c46c06169eb9b62f628f0bab54cac2f9c6b`.
Neither Settings, SystemUI nor launcher APKs are written by the implementation.

The genuine PID 1 RC variant remains prepared but untested. The installed
variant uses KernelSU's boot script and the explicit native RC launcher.
The original v0.1.0 validation remains available in its Git tag and release;
its requirement to keep the OEM app installed does not apply to v0.2.0.
