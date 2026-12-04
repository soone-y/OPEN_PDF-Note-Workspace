#!/usr/bin/env python3
"""Bind a release set's public snapshot and ZIPs to immutable file manifests."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
import zipfile
from pathlib import Path, PurePosixPath

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools.release_checks import public_snapshot_inventory as snapshot_inventory


SNAPSHOT_MANIFEST_NAME = "public_snapshot_manifest.json"
SCHEMA_VERSION = 2


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def child_path(root: Path, value: object, *, label: str) -> Path:
    if not isinstance(value, str) or not value:
        raise ValueError(f"release-set manifest is missing {label}")
    candidate = (root / value).resolve()
    if root.resolve() not in candidate.parents:
        raise ValueError(f"release-set manifest {label} escapes the release set: {value}")
    return candidate


def file_records(root: Path, *, exclude_git_metadata: bool = False) -> list[dict[str, object]]:
    return snapshot_inventory.file_records(root, exclude_git_metadata=exclude_git_metadata)


def snapshot_link_errors(root: Path) -> list[str]:
    errors: list[str] = []
    for path in root.rglob("*"):
        is_junction = getattr(path, "is_junction", lambda: False)
        if path.is_symlink() or is_junction():
            errors.append(f"public snapshot contains a symbolic link or junction: {path.relative_to(root).as_posix()}")
    return errors


def tree_sha256(records: list[dict[str, object]]) -> str:
    return snapshot_inventory.tree_sha256(records)


def load_release_components(release_set: Path) -> tuple[dict[str, object], Path]:
    manifest_path = release_set / "release_set_manifest.json"
    try:
        manifest = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
        components = manifest["components"]
    except (OSError, UnicodeDecodeError, json.JSONDecodeError, KeyError, TypeError) as error:
        raise ValueError(f"invalid release-set manifest: {manifest_path} ({error})") from error
    if not isinstance(components, dict):
        raise ValueError(f"release-set manifest has invalid components: {manifest_path}")
    return components, manifest_path


def write_snapshot_manifest(release_set: Path, allowlist: Path, artifact_manifest: Path | None = None) -> Path:
    components, _ = load_release_components(release_set)
    snapshot = child_path(release_set, components.get("public_snapshot"), label="public_snapshot")
    if not snapshot.is_dir():
        raise ValueError(f"public snapshot directory does not exist: {snapshot}")
    if not allowlist.is_file():
        raise ValueError(f"public snapshot allowlist does not exist: {allowlist}")
    link_errors = snapshot_link_errors(snapshot)
    if link_errors:
        raise ValueError(link_errors[0])
    records = file_records(snapshot)
    if not records:
        raise ValueError(f"public snapshot is empty: {snapshot}")
    output = release_set / SNAPSHOT_MANIFEST_NAME
    payload = {
        "schema_version": SCHEMA_VERSION,
        "allowlist_name": allowlist.name,
        "allowlist_sha256": sha256_file(allowlist),
        "artifact_manifest_name": artifact_manifest.name if artifact_manifest is not None else None,
        "artifact_manifest_sha256": sha256_file(artifact_manifest) if artifact_manifest is not None else None,
        "snapshot_tree_sha256": tree_sha256(records),
        "files": records,
    }
    output.write_text(json.dumps(payload, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return output


def validate_snapshot_manifest(release_set: Path, components: dict[str, object]) -> list[str]:
    errors: list[str] = []
    manifest_path = release_set / SNAPSHOT_MANIFEST_NAME
    try:
        payload = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as error:
        return [f"invalid or missing public snapshot manifest: {manifest_path} ({error})"]
    if payload.get("schema_version") != SCHEMA_VERSION:
        return [f"unsupported public snapshot manifest schema: {manifest_path}"]
    records = payload.get("files")
    if not isinstance(records, list) or not records:
        return [f"public snapshot manifest has no files: {manifest_path}"]
    if not isinstance(payload.get("allowlist_sha256"), str) or not re.fullmatch(r"[0-9a-f]{64}", payload["allowlist_sha256"]):
        errors.append(f"public snapshot manifest has invalid allowlist hash: {manifest_path}")
    if not isinstance(payload.get("artifact_manifest_name"), str) or not payload["artifact_manifest_name"]:
        errors.append(f"public snapshot manifest has no artifact manifest name: {manifest_path}")
    if not isinstance(payload.get("artifact_manifest_sha256"), str) or not re.fullmatch(r"[0-9a-f]{64}", payload["artifact_manifest_sha256"]):
        errors.append(f"public snapshot manifest has invalid artifact manifest hash: {manifest_path}")
    try:
        snapshot = child_path(release_set, components.get("public_snapshot"), label="public_snapshot")
    except ValueError as error:
        return [str(error)]
    if not snapshot.is_dir():
        return [f"public snapshot directory does not exist: {snapshot}"]
    errors.extend(snapshot_link_errors(snapshot))
    if errors:
        return errors
    actual = file_records(snapshot)
    if records != actual:
        errors.append("public snapshot files differ from the recorded allowlist snapshot manifest")
    if payload.get("snapshot_tree_sha256") != tree_sha256(actual):
        errors.append("public snapshot tree hash differs from the recorded snapshot manifest")
    return errors


def validate_external_snapshot(release_set: Path, snapshot_root: Path) -> list[str]:
    """Validate a copied snapshot against the frozen release-set manifest.

    A Git worktree adds a root-level .git file or directory. That transport
    metadata is the only content excluded from this comparison.
    """
    manifest_path = release_set / SNAPSHOT_MANIFEST_NAME
    try:
        payload = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as error:
        return [f"invalid or missing public snapshot manifest: {manifest_path} ({error})"]
    if payload.get("schema_version") != SCHEMA_VERSION:
        return [f"unsupported public snapshot manifest schema: {manifest_path}"]
    expected = payload.get("files")
    if not isinstance(expected, list) or not expected:
        return [f"public snapshot manifest has no files: {manifest_path}"]
    if not snapshot_root.is_dir():
        return [f"copied public snapshot directory does not exist: {snapshot_root}"]
    link_errors = snapshot_link_errors(snapshot_root)
    if link_errors:
        return link_errors
    actual = file_records(snapshot_root, exclude_git_metadata=True)
    errors: list[str] = []
    if expected != actual:
        errors.append("copied public snapshot files differ from the recorded snapshot manifest")
    if payload.get("snapshot_tree_sha256") != tree_sha256(actual):
        errors.append("copied public snapshot tree hash differs from the recorded snapshot manifest")
    return errors


def validate_release_zip(release_dir: Path, zip_path: Path, archive_root: str | None = None) -> list[str]:
    errors: list[str] = []
    if not release_dir.is_dir():
        return [f"release directory does not exist: {release_dir}"]
    if not zip_path.is_file():
        return [f"release ZIP does not exist: {zip_path}"]
    expected = {record["path"]: record for record in file_records(release_dir)}
    expected_bytes = sum(int(record["size"]) for record in expected.values())
    archive_overhead_limit = max(16 * 1024 * 1024, len(expected) * 4096)
    if zip_path.stat().st_size > expected_bytes + archive_overhead_limit:
        return [f"release ZIP is too large for the unpacked release: {zip_path}"]
    try:
        with zipfile.ZipFile(zip_path) as archive:
            seen: set[str] = set()
            unexpected: set[str] = set()
            changed: set[str] = set()
            prefix = f"{archive_root or release_dir.name}/"
            for info in archive.infolist():
                member = PurePosixPath(info.filename)
                if member.is_absolute() or ".." in member.parts:
                    errors.append(f"release ZIP contains an unsafe entry: {info.filename}")
                    continue
                if info.is_dir():
                    continue
                if not info.filename.startswith(prefix):
                    errors.append(f"release ZIP entry is outside the release root: {info.filename}")
                    continue
                relative = info.filename[len(prefix):]
                if not relative or "/" not in info.filename:
                    errors.append(f"release ZIP has invalid file entry: {info.filename}")
                    continue
                if relative in seen:
                    errors.append(f"release ZIP has duplicate file entry: {relative}")
                    continue
                seen.add(relative)
                expected_record = expected.get(relative)
                if expected_record is None:
                    unexpected.add(relative)
                    continue
                expected_size = expected_record["size"]
                if info.file_size != expected_size:
                    changed.add(relative)
                    continue
                digest = hashlib.sha256()
                extracted_size = 0
                with archive.open(info) as member:
                    for chunk in iter(lambda: member.read(1024 * 1024), b""):
                        extracted_size += len(chunk)
                        if extracted_size > expected_size:
                            raise ValueError(f"release ZIP entry expands beyond its expected size: {relative}")
                        digest.update(chunk)
                if extracted_size != expected_size or digest.hexdigest() != expected_record["sha256"]:
                    changed.add(relative)
    except (OSError, RuntimeError, ValueError, zipfile.BadZipFile) as error:
        return [f"invalid release ZIP: {zip_path} ({error})"]
    if seen != set(expected) or unexpected or changed:
        missing = sorted(set(expected) - seen)
        if missing:
            errors.append(f"release ZIP is missing files: {', '.join(missing[:5])}")
        if unexpected:
            errors.append(f"release ZIP has unexpected files: {', '.join(sorted(unexpected)[:5])}")
        if changed:
            errors.append(f"release ZIP has changed files: {', '.join(sorted(changed)[:5])}")
        errors.append(
            "release directory differs from its frozen ZIP; do not run or edit the "
            "unpacked release inside a release set. Test only a separately extracted "
            "ZIP copy, then create a new release set."
        )
    return errors


def parse_build_info(path: Path) -> dict[str, str]:
    values: dict[str, str] = {}
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        parts = line.split("\t")
        if parts[0] == "ui_automation":
            # A release must carry exactly one explicit profile. Treat an
            # ambiguous or malformed declaration as an unsupported profile.
            values["ui_automation"] = parts[1] if len(parts) == 2 and "ui_automation" not in values else ""
        elif len(parts) >= 2:
            values[parts[0] if parts[0] != "artifact" else f"artifact:{parts[1]}"] = parts[-1]
    return values


def validate_build_info_artifacts(release_dir: Path, fields: dict[str, str], label: str, primary_name: str) -> list[str]:
    errors: list[str] = []
    for key, expected_hash in fields.items():
        if not key.startswith("artifact:"):
            continue
        name = key.removeprefix("artifact:")
        if name == primary_name:
            continue
        math_resources = {
            "resources/math/xits/XITSMath-Regular.clm2",
            "licenses/microtex/LICENSE.txt", "licenses/xits/OFL.txt",
            "licenses/xits/FONTLOG.txt", "licenses/xits/README.txt",
        }
        if not name or name in (".", "..") or "\\" in name or ":" in name or (
            "/" in name and name not in math_resources
        ):
            errors.append(f"{label}: invalid build-info artifact name: {name}")
            continue
        path = release_dir / name
        if not re.fullmatch(r"[0-9a-f]{64}", expected_hash) or not path.is_file() or sha256_file(path) != expected_hash:
            errors.append(f"{label}: {name} does not match its build-info hash")
    return errors


def validate_release_metadata(release_set: Path, components: dict[str, object], zip_roots: dict[str, object]) -> list[str]:
    errors: list[str] = []
    try:
        release_manifest = json.loads((release_set / "release_set_manifest.json").read_text(encoding="utf-8-sig"))
        version = release_manifest["app_version"]
        locale = release_manifest["locale"]
    except (OSError, UnicodeDecodeError, json.JSONDecodeError, KeyError, TypeError) as error:
        return [f"unable to read release-set version: {error}"]
    if not isinstance(version, str) or not version:
        return ["release-set app_version is empty"]
    if locale not in ("ja", "en"):
        return ["release-set locale must be ja or en"]
    expected_archive_root = f"PDF-Note-Workspace-{version}"
    for root_key in ("release_zip", "release_lite_zip"):
        archive_root = zip_roots.get(root_key)
        if archive_root is not None and archive_root != expected_archive_root:
            errors.append(
                f"release-set ZIP root for {root_key} must be {expected_archive_root!r} for app_version {version!r}"
            )
    for label, directory_key, expected_edition in (("full", "release", "full"), ("Lite", "release_lite", "lite")):
        try:
            release_dir = child_path(release_set, components.get(directory_key), label=f"{label} directory")
        except ValueError as error:
            errors.append(str(error))
            continue
        build_info = release_dir / "pdf_note_workspace.exe.buildinfo.txt"
        if not build_info.is_file():
            errors.append(f"{label}: missing application build-info file")
            continue
        try:
            fields = parse_build_info(build_info)
        except (OSError, UnicodeDecodeError) as error:
            errors.append(f"{label}: invalid application build-info file ({error})")
            continue
        if fields.get("version") != version:
            errors.append(f"{label}: application build-info version does not match release-set app_version")
        if fields.get("edition") != expected_edition:
            errors.append(f"{label}: application build-info edition is not {expected_edition}")
        if fields.get("ui_automation") != "0":
            errors.append(f"{label}: release requires an application build with UI automation explicitly disabled")
        if fields.get("locale") != locale:
            errors.append(f"{label}: application build-info locale does not match release-set locale")
        executable = release_dir / "pdf_note_workspace.exe"
        if not executable.is_file() or fields.get("artifact:pdf_note_workspace.exe") != sha256_file(executable):
            errors.append(f"{label}: application executable does not match its build-info hash")
        errors.extend(validate_build_info_artifacts(release_dir, fields, label, "pdf_note_workspace.exe"))
        viewer_info = release_dir / "readonly_viewer.exe.buildinfo.txt"
        if not viewer_info.is_file():
            errors.append(f"{label}: missing read-only viewer build-info file")
            continue
        try:
            viewer_fields = parse_build_info(viewer_info)
        except (OSError, UnicodeDecodeError) as error:
            errors.append(f"{label}: invalid read-only viewer build-info file ({error})")
            continue
        if viewer_fields.get("version") != version:
            errors.append(f"{label}: read-only viewer build-info version does not match release-set app_version")
        if viewer_fields.get("locale") != locale:
            errors.append(f"{label}: read-only viewer build-info locale does not match release-set locale")
        viewer = release_dir / "readonly_viewer.exe"
        if not viewer.is_file() or viewer_fields.get("artifact:readonly_viewer.exe") != sha256_file(viewer):
            errors.append(f"{label}: read-only viewer executable does not match its build-info hash")
        errors.extend(validate_build_info_artifacts(release_dir, viewer_fields, label, "readonly_viewer.exe"))
    try:
        full_dir = child_path(release_set, components.get("release"), label="full directory")
        lite_dir = child_path(release_set, components.get("release_lite"), label="Lite directory")
    except ValueError as error:
        return errors + [str(error)]
    short_runtime_dir = full_dir / "lo"
    legacy_runtime_dir = full_dir / "libreoffice" / "custom_runtime" / "instdir"
    if not short_runtime_dir.is_dir() and not legacy_runtime_dir.is_dir():
        errors.append("full: LibreOffice runtime directory is missing (expected lo for new releases)")
    if (lite_dir / "lo").exists() or (lite_dir / "libreoffice" / "custom_runtime").exists():
        errors.append("Lite: LibreOffice runtime directory (lo) must not be included")
    return errors


def validate_release_set(release_set: Path) -> list[str]:
    try:
        components, _ = load_release_components(release_set)
    except ValueError as error:
        return [str(error)]
    try:
        manifest = json.loads((release_set / "release_set_manifest.json").read_text(encoding="utf-8-sig"))
        zip_roots = manifest.get("zip_roots", {})
    except (OSError, UnicodeDecodeError, json.JSONDecodeError, TypeError) as error:
        return [f"invalid release-set ZIP root metadata: {error}"]
    if not isinstance(zip_roots, dict):
        return ["release-set manifest has invalid ZIP root metadata"]
    errors = validate_snapshot_manifest(release_set, components)
    errors.extend(validate_release_metadata(release_set, components, zip_roots))
    for label, directory_key, zip_key in (("full", "release", "release_zip"), ("Lite", "release_lite", "release_lite_zip")):
        directory_value = components.get(directory_key)
        zip_value = components.get(zip_key)
        if directory_value is None and zip_value is None:
            continue
        try:
            release_dir = child_path(release_set, directory_value, label=f"{label} directory")
            zip_path = child_path(release_set, zip_value, label=f"{label} ZIP")
        except ValueError as error:
            errors.append(str(error))
            continue
        archive_root = zip_roots.get(zip_key)
        if archive_root is not None and not isinstance(archive_root, str):
            errors.append(f"{label}: release-set manifest has an invalid ZIP root")
            continue
        errors.extend(f"{label}: {error}" for error in validate_release_zip(release_dir, zip_path, archive_root))
    from tools.release_checks.public_statistics_gate import validate_set as validate_statistics
    errors.extend(validate_statistics(release_set))
    return errors


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--release-set", type=Path, required=True)
    operation = parser.add_mutually_exclusive_group()
    operation.add_argument("--write-snapshot-manifest", action="store_true")
    operation.add_argument("--snapshot-root", type=Path)
    parser.add_argument("--allowlist", type=Path)
    parser.add_argument("--artifact-manifest", type=Path)
    parser.add_argument("--skip-validation-after-write", action="store_true")
    args = parser.parse_args(argv)
    try:
        if args.skip_validation_after_write and not args.write_snapshot_manifest:
            raise ValueError("--skip-validation-after-write requires --write-snapshot-manifest")
        if args.allowlist is not None and not args.write_snapshot_manifest:
            raise ValueError("--allowlist requires --write-snapshot-manifest")
        if args.artifact_manifest is not None and not args.write_snapshot_manifest:
            raise ValueError("--artifact-manifest requires --write-snapshot-manifest")
        if args.write_snapshot_manifest:
            if args.allowlist is None:
                raise ValueError("--allowlist is required with --write-snapshot-manifest")
            if args.artifact_manifest is None:
                raise ValueError("--artifact-manifest is required with --write-snapshot-manifest")
            written = write_snapshot_manifest(
                args.release_set.resolve(), args.allowlist.resolve(), args.artifact_manifest.resolve()
            )
            print(f"Public snapshot manifest written: {written}")
            if args.skip_validation_after_write:
                return 0
        if args.snapshot_root is not None:
            errors = validate_external_snapshot(args.release_set.resolve(), args.snapshot_root.resolve())
        else:
            errors = validate_release_set(args.release_set.resolve())
    except (OSError, ValueError) as error:
        errors = [str(error)]
    if errors:
        print("Release set integrity gate failed:", file=sys.stderr)
        for error in errors:
            print(f"- {error}", file=sys.stderr)
        return 1
    print(f"Release set integrity gate passed: {args.release_set}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
