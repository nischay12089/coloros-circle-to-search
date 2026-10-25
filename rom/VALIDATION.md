# Standalone ROM validation

- `cts-rom-daemon`, the shared JNI hook and injector compile for arm64 with the
  pinned NDK 29 toolchain. Normal module-daemon compilation also still passes.
- The ROM daemon binary contains the `/data/misc/cts_redirect` state path and
  `/data/system/packages.list` discovery path, and no `/data/adb` path.
- The custom CIL was compiled with the connected PHY110 firmware's platform,
  system_ext, product, vendor, ODM and 202404 mapping inputs, policy version 33,
  using the runtime flags used by Android init. Compilation succeeded.
- SETools confirmed `init -> cts_redirect` process transition and the needed
  app ptrace, package-list read and Binder permissions in the compiled result.
  `cts_redirect` is not a permissive domain.
- The offline patcher was tested on a separate working copy of the extracted
  policy tree: check-only passed without modifying it; apply created backups,
  copied the system overlay and merged policy/contexts/hash; a second check
  passed without duplicate CTS declarations.
- No ROM images or original phone policy files are included in this repository.
  No system partition was flashed by the agent during this policy validation.

This verifies compilation and the repacking preparation workflow, not CTS/VTS
compliance. The user's later repacked ROM boots the standalone service. The
0.3.1 library was verified on that ROM through a temporary bind mount, with
SELinux Enforcing and automatic injection after a SystemUI restart. The repaired
listener opened the visible Google Circle to Search overlay with Breeno absent.
A full reboot of an image repacked with 0.3.1 remains untested.
