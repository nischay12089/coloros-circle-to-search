# Real Android init integration

The reversible default module uses `cts-launcher` to consume `module/cts.rc`
and select the enforcing `u:r:cts_redirect:s0` domain before executing the native
watcher. That launcher is not Android init. The connected KernelSU Next 1.0.5
does not provide an `initrc` command and cannot be assumed to inject module RCs.

`init.cts_redirect.rc` is the optional genuine PID 1 service definition. Prepare
it only with a root solution that supports early RC injection. No scripts here
flash, replace or alter a boot image automatically.

## KernelSU versions with module RC injection

Verify both the installed userspace and kernel support the documented feature,
and that the root solution is not running in late-load mode. Place the file at
`/data/adb/modules/coloros_cts_redirect/initrc/init.cts_redirect.rc`, run
`ksud initrc refresh`, and reboot. Keep the normal module policy and labels.
Create the root-owned marker file
`/data/adb/modules/coloros_cts_redirect/use-native-init` to opt in. The module's
`service.sh` then uses `setprop sys.cts_redirect.ready 1` after preparing and
labeling `state/target-uid`, and refuses to start if PID 1 has no such service.
Do not run both launch paths.
The property must be set through Android property service, not a direct property
area write, so that init receives the trigger.

## Magisk ramdisk integration

Use a backup of the exact active boot or init_boot image appropriate to the
device. In the Magisk-patched ramdisk place this file at
`overlay.d/init.cts_redirect.rc`. Magisk's `magiskinit` concatenates overlay RCs
while setting up init, before the ordinary module overlay is mounted. The service
binary remains at its module path because the service starts only after data and
the module are ready. Build/repack and verify the image with the root solution's
documented tools. Flashing requires an explicit device-specific review and is
intentionally outside the module installer.

After provisioning, create the same `use-native-init` marker instead of
launching `cts-launcher`. Include transition allowances from `magisk`
in policy only if required by the installed root solution; the PID 1 daemon
transition itself is `init -> cts_redirect` and is already declared.

## Verification

`getprop init.svc.cts_redirect` must report `running` for the genuine init path.
`ps -AZ` must show the watcher in `u:r:cts_redirect:s0`, and its log must report
the exact target package UID. The module launcher path has no `init.svc` entry.
Library injection success is separate from hook readiness: check the hook's
`CTSRedirect` logcat messages and the gesture outcome on the phone.

Sources: [Android init language](https://android.googlesource.com/platform/system/core/+/refs/heads/main/init/README.md),
[KernelSU module initrc documentation](https://github.com/tiann/KernelSU/blob/main/website/docs/guide/module.md#initrc-injection),
[Magisk root directory overlay documentation](https://topjohnwu.github.io/Magisk/guides.html#root-directory-overlay-system).
