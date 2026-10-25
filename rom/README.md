# Standalone /system structure for firmware repacking

This is a genuine Android init deployment. It requires no KernelSU, Magisk,
module loader, `su` binary, runtime policy patcher or helper boot shell script.
SystemUI/Settings are hooked in memory; their APKs and the launcher APK remain
unchanged. Breeno Touch can remain uninstalled.

```text
system/
  bin/
    cts-daemon                 # ROM build, not the module daemon
    cts-injector
  lib64/libcts_hook.so
  etc/
    init/cts_redirect.rc       # genuine PID 1 service
    selinux/cts_redirect.cil   # must also be merged into platform CIL
    cts_redirect/licenses/...
policy/file_contexts.append
fs_config.append
tools/patch_policy.py
```

The daemon gets application UIDs from `/data/system/packages.list` and writes
logs/lock/status only under `/data/misc/cts_redirect`. PID 1 creates that directory
and starts the service after `sys.boot_completed=1`, with explicit capabilities
and the enforcing `cts_redirect` domain. A crashed service is restarted by init.
There are no `/data/adb` paths in the ROM daemon.

## Repacking workflow

Use the verified PHY110 ColorOS 16 build. Other firmware must first be checked
for the same hook classes, Binder ABI, cgroup layout and app SELinux domains.
The folder supplied here is an overlay, not a flashable image or recovery ZIP.

1. Extract your matching ROM partitions into sibling `system`, `system_ext`,
   `product`, `vendor`, and `odm` directories. A nested `system/system` layout
   is also supported by the patcher.
2. On Linux/WSL, install `secilc` and run the read-only validation:

   ```sh
   python3 tools/patch_policy.py --rom-root /path/to/extracted --policy-version 33
   ```

3. Apply to that extracted tree after validation succeeds:

   ```sh
   python3 tools/patch_policy.py --rom-root /path/to/extracted --policy-version 33 \
     --apply --backup-dir /path/to/separate-original-backup
   ```

   The script backs up originals, copies the overlay, merges CTS CIL into
   `system/etc/selinux/plat_sepolicy.cil`, extends `plat_file_contexts`, and updates
   the platform policy hash marker. The hash change makes Android init reject
   the old vendor/odm precompiled-policy cache and compile the updated split CIL.
   No vendor/odm image changes are needed for this route. Copying a new standalone
   CIL file without this merge does **not** load it.

4. Merge `fs_config.append` and `policy/file_contexts.append` into your ROM
   kitchen's **image-building metadata** as well. New binaries must be root-owned,
   executable and labeled `cts_redirect_exec`; the library must have its supplied
   label. Updating text contexts inside the image alone does not label new EROFS
   or ext4 inodes. The patcher cannot guess your kitchen's metadata paths.
5. Rebuild/repack the system image with your usual tools and handle AVB/signing
   through your existing ROM workflow. Disable/remove the earlier CTS module
   before booting this ROM so two daemons do not compete for the same socket.

The patcher mirrors Android init's runtime `secilc` flags. Its validation is not
a source-tree neverallow/CTS/VTS check. If your ROM uses a debug platform policy,
extra genfs CIL inputs, or a different policy version, adapt and validate those
inputs before using it. It never edits a connected phone or flashes an image.

## Verify after you flash your repack

```sh
getprop init.svc.cts_redirect
ps -AZ | grep cts-daemon
getenforce
cat /data/misc/cts_redirect/daemon.log
logcat -d -s CTSRedirect
pm path com.coloros.colordirectservice
```

Expect `running`, `u:r:cts_redirect:s0`, Enforcing, and both hook readiness
messages and `business-refreshed: navigation long-press listener registered`.
Open System navigation: the existing toggle remains available without
Breeno and launches Google Circle to Search. Its stock label may mention Breeno.

## Validation and limits

The ROM-specific native target compiles successfully and its split policy was
compiled with the connected device's matching policy inputs. Its compiled policy
contains the required process, Binder, package-list and state-file permissions.
The user's repacked ROM boots and starts the standalone init service. Version
0.3.1 fixes a missing listener after late injection, verified on that ROM with
SELinux Enforcing by temporarily mounting the updated library and restarting
SystemUI. The actual Google selection overlay was visible. The updated library
must be included in the repacked image for persistence; a full reboot of a
repacked 0.3.1 image has not yet been tested.

The disappearing-option regression in that older deployment was traced to a
saved custom xattr being interpreted as `unlabeled` before dynamic policy types
were loaded. The module bootstrap now forces a stock label before custom labels.
The ROM variant defines its types in boot policy before those files are accessed.

References: [Android init language](https://android.googlesource.com/platform/system/core/+/refs/heads/main/init/README.md),
[Android split-policy loading and cache selection](https://android.googlesource.com/platform/system/core/+/refs/heads/main/init/selinux.cpp).
