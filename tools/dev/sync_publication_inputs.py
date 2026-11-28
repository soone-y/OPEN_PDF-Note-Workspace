#!/usr/bin/env python3
"""Synchronize only GitHub Pages source inputs into an isolated worktree.

The allowlist is the single definition of the documentation portal inputs.
This tool is deliberately separate from the Cloudflare introduction site.
"""

from __future__ import annotations

import argparse
import json
import shutil
from collections.abc import Iterable
from pathlib import Path


FORBIDDEN_PUBLIC_REFERENCES = (
    "DEV_PDF-Note-Workspace",
    "github.com/soone-y/DEV_PDF-Note-Workspace",
)
TEXT_EXTENSIONS = {".html", ".json", ".md", ".py", ".txt", ".xml", ".yaml", ".yml"}
# Release sets generate these statistics inside the public snapshot
# (make_release_set.ps1). The development copy is only the history seed and
# is never written back, so a Pages update must not replace published ones.
RELEASE_OWNED_PATHS = frozenset({
    "STATISTICS.md",
    "docs/statistics/metrics.json",
    "docs/statistics/HISTORY.md",
})
def child_path(root: Path, relative: str, *, label: str) -> Path:
    if not isinstance(relative, str) or not relative or Path(relative).is_absolute():
        raise ValueError(f"{label} must be a non-empty relative path")
    resolved_root = root.resolve()
    candidate = (resolved_root / relative).resolve()
    if candidate == resolved_root or resolved_root not in candidate.parents:
        raise ValueError(f"{label} escapes its root: {relative}")
    return candidate


def load_allowlist(source_root: Path) -> dict:
    path = source_root / "site" / "github" / "documentation_portal_allowlist.json"
    try:
        payload = json.loads(path.read_text(encoding="utf-8-sig"))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as error:
        raise ValueError(f"Invalid GitHub Pages allowlist: {error}") from error
    if payload.get("schema_version") != 1:
        raise ValueError("Unsupported GitHub Pages allowlist schema_version")
    if not isinstance(payload.get("documentation_portal"), dict):
        raise ValueError("GitHub Pages documentation_portal is missing")
    if not isinstance(payload.get("pages_submission"), dict):
        raise ValueError("GitHub Pages pages_submission is missing")
    return payload


def copy_file(source_root: Path, destination_root: Path, entry: dict) -> Path:
    source = child_path(source_root, entry.get("source", ""), label="allowlist source")
    destination = child_path(destination_root, entry.get("destination", ""), label="allowlist destination")
    if not source.is_file():
        raise FileNotFoundError(f"Required publication input is missing: {source}")
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, destination)
    return destination


def clear_destination(destination: Path) -> None:
    if destination.is_dir():
        shutil.rmtree(destination)
    elif destination.exists():
        destination.unlink()


def copy_tree(source_root: Path, destination_root: Path, entry: dict) -> Path:
    source = child_path(source_root, entry.get("source", ""), label="allowlist tree source")
    destination = child_path(destination_root, entry.get("destination", ""), label="allowlist tree destination")
    if not source.is_dir():
        raise FileNotFoundError(f"Required publication tree is missing: {source}")
    excluded = tuple(entry.get("exclude_prefixes", []))
    if not all(isinstance(prefix, str) and prefix for prefix in excluded):
        raise ValueError("tree exclude_prefixes must contain non-empty strings")
    clear_destination(destination)
    for source_file in source.rglob("*"):
        if not source_file.is_file():
            continue
        relative = source_file.relative_to(source).as_posix()
        if any(relative.startswith(prefix) for prefix in excluded):
            continue
        target = destination / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source_file, target)
    return destination


def copy_document_markdown(source_root: Path, destination_root: Path, rule: dict) -> Path:
    source = child_path(source_root, rule.get("source", ""), label="document source")
    destination = child_path(destination_root, rule.get("destination", ""), label="document destination")
    if not source.is_dir():
        raise FileNotFoundError(f"Required documentation directory is missing: {source}")
    excluded = set(rule.get("exclude", []))
    if not all(isinstance(name, str) and name for name in excluded):
        raise ValueError("document exclude must contain non-empty strings")
    clear_destination(destination)
    destination.mkdir(parents=True, exist_ok=True)
    for markdown_file in source.glob("*.md"):
        if markdown_file.name not in excluded:
            shutil.copy2(markdown_file, destination / markdown_file.name)
    return destination


def remove_retired_paths(destination_root: Path, retired_paths: object) -> None:
    if not isinstance(retired_paths, list):
        raise ValueError("pages_submission.retired_paths must be an array")
    for relative in retired_paths:
        target = child_path(destination_root, relative, label="retired publication path")
        clear_destination(target)


def validate_publication_inputs(destination_root: Path, paths: Iterable[Path] | None = None) -> None:
    """Reject private development-repository references in managed Pages inputs."""
    roots = [destination_root] if paths is None else list(paths)
    candidates: set[Path] = set()
    for root in roots:
        if root.is_file():
            candidates.add(root)
        elif root.is_dir():
            candidates.update(path for path in root.rglob("*") if path.is_file())

    for path in candidates:
        if not path.is_file() or ".git" in path.relative_to(destination_root).parts:
            continue
        if path.suffix.lower() not in TEXT_EXTENSIONS:
            continue
        try:
            text = path.read_text(encoding="utf-8-sig")
        except UnicodeDecodeError as error:
            raise ValueError(f"Public publication input is not valid UTF-8: {path.relative_to(destination_root)}") from error
        if text.startswith("\ufeff"):
            raise ValueError(
                f"Public publication input has a duplicate UTF-8 BOM: {path.relative_to(destination_root)}"
            )
        if any(reference in text for reference in FORBIDDEN_PUBLIC_REFERENCES):
            raise ValueError(
                f"Public publication input contains a private development reference: {path.relative_to(destination_root)}"
            )


def sync_publication_inputs(source_root: Path, destination_root: Path) -> None:
    source_root = source_root.resolve()
    destination_root = destination_root.resolve()
    if not source_root.is_dir() or not destination_root.is_dir():
        raise ValueError("source-root and destination-root must be existing directories")
    allowlist = load_allowlist(source_root)
    portal = allowlist["documentation_portal"]
    submission = allowlist["pages_submission"]
    managed_paths: list[Path] = []
    for entry in portal.get("files", []):
        destination = child_path(destination_root, entry.get("destination", ""), label="allowlist destination")
        if entry.get("destination") in RELEASE_OWNED_PATHS and destination.is_file():
            continue  # keep the statistics of the latest published release
        managed_paths.append(copy_file(source_root, destination_root, entry))
    for entry in portal.get("trees", []):
        managed_paths.append(copy_tree(source_root, destination_root, entry))
    document_rule = portal.get("document_markdown")
    if document_rule is not None:
        managed_paths.append(copy_document_markdown(source_root, destination_root, document_rule))
    for entry in submission.get("files", []):
        managed_paths.append(copy_file(source_root, destination_root, entry))
    for entry in submission.get("trees", []):
        managed_paths.append(copy_tree(source_root, destination_root, entry))
    retired_paths = submission.get("retired_paths")
    if not isinstance(retired_paths, list):
        raise ValueError("pages_submission.retired_paths must be an array")
    # Pages updates may replace only their explicitly managed inputs.  The
    # public repository also contains the release snapshot source tree, so
    # deleting every file absent from this smaller Pages allowlist would erase
    # published source code.  Retired Pages paths remain explicit and scoped.
    remove_retired_paths(destination_root, retired_paths)
    validate_publication_inputs(destination_root, managed_paths)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-root", type=Path, required=True)
    parser.add_argument("--destination-root", type=Path, required=True)
    args = parser.parse_args(argv)
    try:
        sync_publication_inputs(args.source_root, args.destination_root)
    except (OSError, ValueError) as error:
        print(f"GitHub Pages input synchronization failed: {error}")
        return 1
    print(f"GitHub Pages publication inputs synchronized: {args.destination_root}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
