#!/usr/bin/env python3
"""Validate, then merge CTS into an extracted split-policy Android ROM.

Default is a read-only validation. --apply requires an external backup directory.
Run under Linux/WSL with secilc; no device access, live patching or flashing.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


def sha(data):
    return hashlib.sha256(data).hexdigest()


def merge_block(original, addition, begin, end):
    text = original.decode("utf-8")
    block = begin + "\n" + addition.decode("utf-8").strip() + "\n" + end + "\n"
    if text.count(begin) != text.count(end) or text.count(begin) > 1:
        raise ValueError("Invalid existing CTS patch markers")
    if begin in text:
        return re.sub(re.escape(begin) + r".*?" + re.escape(end) + r"\n?",
                      lambda _: block, text, flags=re.S).encode()
    return (text.rstrip() + "\n\n" + block).encode()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom-root", required=True, type=Path,
                        help="Folder containing extracted system, system_ext, product, vendor and odm")
    parser.add_argument("--secilc", default="secilc")
    parser.add_argument("--policy-version", type=int, default=33)
    parser.add_argument("--apply", action="store_true")
    parser.add_argument("--backup-dir", type=Path)
    args = parser.parse_args()
    root = args.rom_root.resolve(strict=True)
    bundle = Path(__file__).resolve().parents[1]
    system = root / "system"
    if not (system / "etc/selinux/plat_sepolicy.cil").is_file():
        system = root / "system/system"
    plat_dir = system / "etc/selinux"
    plat = plat_dir / "plat_sepolicy.cil"
    contexts = plat_dir / "plat_file_contexts"
    if not plat.is_file() or not contexts.is_file():
        parser.error("Missing platform CIL/file_contexts in system[/system]/etc/selinux")
    version = (root / "vendor/etc/selinux/plat_sepolicy_vers.txt").read_text().strip()
    if not re.fullmatch(r"[0-9]+(?:\.[0-9]+)?", version):
        parser.error("Invalid vendor policy mapping version")
    sources = [plat_dir / "mapping" / (version + ".cil")]
    if not sources[0].is_file():
        parser.error("Missing required platform mapping " + str(sources[0]))
    for candidate in [
        plat_dir / "mapping" / (version + ".compat.cil"),
        root / "system_ext/etc/selinux/system_ext_sepolicy.cil",
        root / "system_ext/etc/selinux/mapping" / (version + ".cil"),
        root / "system_ext/etc/selinux/mapping" / (version + ".compat.cil"),
        root / "product/etc/selinux/product_sepolicy.cil",
        root / "product/etc/selinux/mapping" / (version + ".cil"),
        root / "vendor/etc/selinux/plat_pub_versioned.cil",
        root / "vendor/etc/selinux/vendor_sepolicy.cil",
        root / "odm/etc/selinux/odm_sepolicy.cil",
    ]:
        if candidate.is_file():
            sources.append(candidate)
    if not (root / "vendor/etc/selinux/vendor_sepolicy.cil").is_file():
        parser.error("Missing vendor CIL; cannot validate a split ROM policy")
    extra = (bundle / "system/etc/selinux/cts_redirect.cil").read_bytes()
    old_plat = plat.read_bytes()
    if b"(type cts_redirect)" in old_plat and b"; CTS_ROM_BEGIN" not in old_plat:
        parser.error("Existing unmarked CTS declarations; merge manually")
    new_plat = merge_block(old_plat, extra, "; CTS_ROM_BEGIN", "; CTS_ROM_END")
    new_contexts = merge_block(contexts.read_bytes(),
                               (bundle / "policy/file_contexts.append").read_bytes(),
                               "# CTS_ROM_BEGIN", "# CTS_ROM_END")
    with tempfile.TemporaryDirectory(prefix="cts-rom-policy-") as temporary:
        staging = Path(temporary)
        staged_plat = staging / "plat_sepolicy.cil"
        staged_plat.write_bytes(new_plat)
        compiled = staging / "policy"
        # These are Android init's runtime split-policy flags, including -N.
        # This does not claim source-tree neverallow or CTS/VTS compliance.
        command = [args.secilc, "-m", "-M", "true", "-G", "-N", "-c", str(args.policy_version),
                   str(staged_plat), *map(str, sources), "-o", str(compiled),
                   "-f", str(staging / "contexts")]
        subprocess.run(command, check=True)
        compiled_hash = sha(compiled.read_bytes())
    # Init compares this text with the vendor/odm precompiled-policy hash marker.
    # Changing it makes stock cached policy ineligible, so init compiles the new CIL.
    digest = hashlib.sha256(new_plat)
    for item in sources:
        if item.parent == plat_dir / "mapping":
            digest.update(item.read_bytes())
    cache_marker = (digest.hexdigest() + "\n").encode()
    changes = {
        plat: new_plat,
        contexts: new_contexts,
        plat_dir / "plat_sepolicy_and_mapping.sha256": cache_marker,
    }
    for item in (bundle / "system").rglob("*"):
        if item.is_file():
            changes[system / item.relative_to(bundle / "system")] = item.read_bytes()
    for required in [system / "bin/cts-daemon", system / "bin/cts-injector", system / "lib64/libcts_hook.so"]:
        if required not in changes:
            parser.error("ROM binaries missing from bundle: run tools/build.ps1 first")
    for destination in changes:
        if destination.is_symlink() or not destination.resolve().is_relative_to(root):
            parser.error("Refusing an output symlink or path outside the extracted ROM")
    manifest = {
        "mode": "apply" if args.apply else "check-only",
        "vendor_mapping": version,
        "policy_version": args.policy_version,
        "validated_compiled_policy_sha256": compiled_hash,
        "inputs": {str(p.relative_to(root)): sha(p.read_bytes()) for p in [plat, contexts, *sources]},
        "outputs": {str(p.relative_to(root)): sha(data) for p, data in changes.items()},
    }
    if args.apply:
        if not args.backup_dir:
            parser.error("--apply requires --backup-dir outside the extracted ROM")
        backup = args.backup_dir.resolve()
        if backup.is_relative_to(root) or root.is_relative_to(backup):
            parser.error("Backup directory must be separate from the ROM tree")
        backup.mkdir(parents=True, exist_ok=True)
        for destination, data in changes.items():
            if destination.exists():
                saved = backup / destination.relative_to(root)
                if saved.exists():
                    parser.error("Backup already exists; use a new backup directory: " + str(saved))
        for destination, data in changes.items():
            if destination.exists():
                saved = backup / destination.relative_to(root)
                saved.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(destination, saved)
            destination.parent.mkdir(parents=True, exist_ok=True)
            temp = destination.with_name(destination.name + ".cts-new")
            temp.write_bytes(data)
            temp.chmod(0o755 if destination.parent == system / "bin" else 0o644)
            os.replace(temp, destination)
        (backup / "cts-rom-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(json.dumps(manifest, indent=2))
    print("Validated and applied. Merge fs_config/file_contexts metadata before repacking."
          if args.apply else "Validation passed; ROM files unchanged. Use --apply with an external backup directory.")


if __name__ == "__main__":
    main()
