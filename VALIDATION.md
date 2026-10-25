# Device validation

Tested on 25 October 2026, PHY110_16.0.10.500(CN01), Android 16 / API 36,
KernelSU Next 1.0.5, with SELinux **Enforcing**.

- Built all native components with NDK 29, CMake/Ninja and pinned dependencies.
  The complete `tools/build.ps1` build also passed.
- The watcher ran as root in `u:r:cts_redirect:s0` and injected the library
  while remaining in that domain. Its successful automatic reinjection took
  approximately 67 ms on the measured app restart.
- The app remained in its existing `untrusted_app` domain. Logcat confirmed
  both JNI/ART hooks and `hook-ready`.
- A real bottom-bar long press matched the verified intent, suppressed OEM
  preload and dispatched contextual search to Google. The Circle to Search
  overlay and bottom-bar onboarding were visually verified on the phone.
- Repeated real gestures produced the expected Google overlay. Automatic
  reinjection and successful redirection were verified after reopening the OEM
  app with a new PID. An intentionally force-stopped OEM app must first be
  reopened; the module does not override Android's stopped-package semantics.
- SystemUI SHA-256 remained identical to the APK pulled before development:
  `084cfa61bf9bbaac0bbf8bf88c182c46c06169eb9b62f628f0bab54cac2f9c6b`.
  Neither SystemUI nor launcher APKs are written or replaced by this project.
- The original OEM APK had been removed from the phone between sessions. Its
  exact, unmodified previously pulled APK was reinstalled with the user's
  approval of the phone's installation prompt. The recognition gesture was
  enabled for testing. No proprietary APK is included in the repository or ZIP.

The early-boot PID 1 variant is prepared and documented separately; it has not
been installed or tested. Current KernelSU Next 1.0.5 uses the native RC launcher.
The final ZIP was installed through KernelSU's module installer and the phone
was rebooted. KernelSU reported version 0.1.0 enabled with no pending update.
The daemon started automatically in `cts_redirect`, resolved the reinstalled
OEM app's UID, and injected the library (approximately 164 ms in the observed
post-boot injection). Real navigation long presses again displayed the Google
Circle to Search overlay with SELinux Enforcing. No desktop-side launch or
policy patch was needed after reboot.

KernelSU Next 1.0.5 does not resolve the `self` alias in these live policy rules;
explicit domain names are used. Its policy parser accepting a rule is not proof
that the kernel applied it. Runtime enforcing behavior was checked independently.
The watcher enumerates only the target UID's cgroup v2 PID directories, avoiding
the audit traffic caused by scanning unrelated `/proc` tasks.
