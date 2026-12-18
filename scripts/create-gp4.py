#!/usr/bin/env python3
"""Generate a GP4 manifest with an explicit, complete directory tree.

OpenOrbis create-gp4's directory-tree builder is not reliable for the very
large, deeply nested CPython standard library. This writes the GP4 XML directly.
"""
from __future__ import annotations

import argparse
import datetime as dt
import pathlib
from xml.sax.saxutils import quoteattr


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--content-id", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--files", nargs="+", required=True)
    parser.add_argument("--include-dir", action="append", default=[])
    args = parser.parse_args()

    files: set[pathlib.PurePosixPath] = set()
    for raw in args.files:
        path = pathlib.Path(raw)
        if not path.is_file():
            raise SystemExit(f"Required package file is missing: {raw}")
        files.add(pathlib.PurePosixPath(path.as_posix()))

    for raw_dir in args.include_dir:
        directory = pathlib.Path(raw_dir)
        if not directory.is_dir():
            raise SystemExit(f"Required package directory is missing: {raw_dir}")
        for path in directory.rglob("*"):
            if path.is_file():
                files.add(pathlib.PurePosixPath(path.as_posix()))

    directories: set[pathlib.PurePosixPath] = set()
    for file_path in files:
        for parent in file_path.parents:\n            if parent != pathlib.PurePosixPath("."):\n                directories.add(parent)

    tree: dict[str, dict] = {}
    for directory in sorted(directories, key=lambda p: (len(p.parts), p.as_posix())):
        node = tree
        for part in directory.parts:
            node = node.setdefault(part, {})

    def render_dirs(node: dict[str, dict], depth: int = 2) -> list[str]:
        result: list[str] = []
        for name in sorted(node):
            indent = "\t" * depth
            children = node[name]
            if children:
                result.append(f"{indent}<dir targ_name={quoteattr(name)}>")
                result.extend(render_dirs(children, depth + 1))
                result.append(f"{indent}</dir>")
            else:
                result.append(f"{indent}<dir targ_name={quoteattr(name)} />")
        return result

    timestamp = dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%d %H:%M:%S")
    lines = [
        '<?xml version="1.0"?>',
        '<psproject xmlns:xsd="http://www.w3.org/2001/XMLSchema" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" fmt="gp4" version="1000">',
        "\t<volume>",
        "\t\t<volume_type>pkg_ps4_app</volume_type>",
        "\t\t<volume_id>PS4VOLUME</volume_id>",
        f"\t\t<volume_ts>{timestamp}</volume_ts>",
        f"\t\t<package content_id={quoteattr(args.content_id)} passcode=\"00000000000000000000000000000000\"",
        '\t\t\tstorage_type="digital50" app_type="full" />',
        '\t\t<chunk_info chunk_count="1" scenario_count="1">',
        "\t\t\t<chunks>",
        '\t\t\t\t<chunk id="0" layer_no="0" label="Chunk #0" />',
        "\t\t\t</chunks>",
        '\t\t\t<scenarios default_id="0">',
        '\t\t\t\t<scenario id="0" type="sp" initial_chunk_count="1" label="Scenario #0">0</scenario>',
        "\t\t\t</scenarios>",
        "\t\t</chunk_info>",
        "\t</volume>",
        '\t<files img_no="0">',
    ]
    for file_path in sorted(files, key=lambda p: p.as_posix()):
        value = quoteattr(file_path.as_posix())
        lines.append(f"\t\t<file targ_path={value} orig_path={value} />")
    lines.extend(["\t</files>", "\t<rootdir>", *render_dirs(tree), "\t</rootdir>", "</psproject>", ""])
    pathlib.Path(args.output).write_text("\n".join(lines), encoding="utf-8")

    # Sanity checks: every file's complete parent chain must be represented.
    for file_path in files:
        for parent in file_path.parents:
            if parent != pathlib.PurePosixPath(".") and parent.as_posix() not in {
                p.as_posix() for p in directories
            }:
                raise SystemExit(f"GP4 directory tree is incomplete for {file_path}")


if __name__ == "__main__":
    main()
