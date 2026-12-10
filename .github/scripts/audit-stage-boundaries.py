#!/usr/bin/env python3
"""Enforced audit of forbidden dependencies between implementation stages."""

from __future__ import annotations

import json
import posixpath
import re
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
STAGE_PATTERN = re.compile(r"(?:^|/)(?:stages|gui)/(s\d{2})-", re.IGNORECASE)
SOURCE_SUFFIXES = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx"}
TARGET_DEFINITION = re.compile(
    r"\b(?:add_library|add_executable|qt_add_library|qt_add_executable)\s*\(\s*([A-Za-z0-9_.:+-]+)",
    re.IGNORECASE,
)
LINK_CALL = re.compile(
    r"\btarget_link_libraries\s*\(\s*([A-Za-z0-9_.:+-]+)\s+([^)]*)\)",
    re.IGNORECASE | re.DOTALL,
)
ADD_SUBDIRECTORY = re.compile(
    r'\badd_subdirectory\s*\(\s*"?([^"\s)]+)',
    re.IGNORECASE,
)
INCLUDE_DIRECTIVE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.MULTILINE)


def stage_number(path: str) -> int | None:
    match = STAGE_PATTERN.search(path.replace("\\", "/"))
    return int(match.group(1)[1:]) if match else None


def read_tracked_paths() -> list[str]:
    result = subprocess.run(
        ["git", "ls-files", "-z"],
        cwd=ROOT,
        check=True,
        stdout=subprocess.PIPE,
    )
    return [item.decode("utf-8", errors="replace") for item in result.stdout.split(b"\0") if item]


def main() -> int:
    paths = read_tracked_paths()
    cmake_paths = [p for p in paths if p.lower().endswith(("cmakelists.txt", ".cmake"))]
    text_by_path: dict[str, str] = {}
    target_owner: dict[str, tuple[int, str]] = {}
    header_index: dict[str, list[str]] = defaultdict(list)

    for path in paths:
        if Path(path).suffix.lower() in SOURCE_SUFFIXES:
            header_index[Path(path).name].append(path)

    for path in cmake_paths:
        try:
            text = (ROOT / path).read_text(encoding="utf-8-sig", errors="replace")
        except OSError:
            continue
        text_by_path[path] = text
        owner = stage_number(path)
        if owner is None:
            continue
        for match in TARGET_DEFINITION.finditer(text):
            target_owner[match.group(1)] = (owner, path)

    edges: list[dict[str, object]] = []

    for path, text in text_by_path.items():
        owner = stage_number(path)
        if owner is None:
            continue
        parent = posixpath.dirname(path)

        for match in ADD_SUBDIRECTORY.finditer(text):
            raw = match.group(1).replace("\\", "/")
            raw = raw.replace("${CMAKE_CURRENT_SOURCE_DIR}", parent)
            raw = raw.replace("${CMAKE_CURRENT_LIST_DIR}", parent)
            if "${" in raw or raw.startswith("/"):
                continue
            resolved = posixpath.normpath(raw if raw.startswith(parent + "/") else posixpath.join(parent, raw))
            dependency = stage_number(resolved + "/CMakeLists.txt")
            if dependency is not None and dependency != owner:
                edges.append({
                    "kind": "add_subdirectory",
                    "source_file": path,
                    "from_stage": owner,
                    "to_stage": dependency,
                    "reference": raw,
                })

        for match in LINK_CALL.finditer(text):
            source_target = match.group(1)
            source_info = target_owner.get(source_target)
            if source_info is None:
                continue
            body = re.sub(r"#.*", "", match.group(2))
            for token in re.split(r"\s+", body.strip()):
                token = token.strip(",")
                target_info = target_owner.get(token)
                if target_info is None:
                    continue
                target_stage, _ = target_info
                if target_stage != source_info[0]:
                    edges.append({
                        "kind": "target_link_libraries",
                        "source_file": path,
                        "from_stage": source_info[0],
                        "to_stage": target_stage,
                        "from_target": source_target,
                        "to_target": token,
                    })

    for path in paths:
        source_stage = stage_number(path)
        if source_stage is None or Path(path).suffix.lower() not in SOURCE_SUFFIXES:
            continue
        try:
            text = (ROOT / path).read_text(encoding="utf-8-sig", errors="replace")
        except OSError:
            continue
        for match in INCLUDE_DIRECTIVE.finditer(text):
            include = match.group(1).replace("\\", "/")
            candidates: list[str] = []
            if include.startswith(("stages/", "gui/", "comfile/")):
                resolved = posixpath.normpath(include)
                if resolved in paths:
                    candidates = [resolved]
            else:
                matches = header_index.get(posixpath.basename(include), [])
                if len(matches) == 1:
                    candidates = matches
            for candidate in candidates:
                target_stage = stage_number(candidate)
                if target_stage is not None and target_stage != source_stage:
                    edges.append({
                        "kind": "cross_stage_include",
                        "source_file": path,
                        "to_file": candidate,
                        "from_stage": source_stage,
                        "to_stage": target_stage,
                        "include": include,
                    })

    # Deduplicate identical edges while retaining stable order.
    unique_edges: list[dict[str, object]] = []
    seen: set[str] = set()
    for edge in edges:
        key = json.dumps(edge, sort_keys=True)
        if key not in seen:
            seen.add(key)
            unique_edges.append(edge)

    non_adjacent = [
        edge for edge in unique_edges
        if abs(int(edge["from_stage"]) - int(edge["to_stage"])) > 1
    ]

    adjacent = [
        edge for edge in unique_edges
        if abs(int(edge["from_stage"]) - int(edge["to_stage"])) == 1
    ]
    # S01 must publish the acquired-frame contract; it must not compile or link
    # against S02 implementation/UI types. These edges are adjacent by number,
    # but still violate the intended ownership boundary.
    s01_to_s02_implementation = [
        edge for edge in unique_edges
        if int(edge["from_stage"]) == 1
        and int(edge["to_stage"]) == 2
        and edge["kind"] in {
            "add_subdirectory",
            "target_link_libraries",
            "cross_stage_include",
        }
    ]
    report = {
        "schemaVersion": 1,
        "branch": subprocess.run(
            ["git", "branch", "--show-current"], cwd=ROOT, check=True,
            capture_output=True, text=True
        ).stdout.strip(),
        "trackedFileCount": len(paths),
        "cmakeFileCount": len(cmake_paths),
        "stageDependencyRule": "Only adjacent stages may have direct dependencies.",
        "edgeCount": len(unique_edges),
        "adjacentDependencyCount": len(adjacent),
        "nonAdjacentDependencyCount": len(non_adjacent),
        "s01ToS02ImplementationCouplingCount": len(s01_to_s02_implementation),
        "forbiddenDependencyCount": len(non_adjacent) + len(s01_to_s02_implementation),
        "stageBoundaryAssessment": (
            "fail" if non_adjacent or s01_to_s02_implementation else "pass"
        ),
        "result": "warning" if non_adjacent or s01_to_s02_implementation else "pass",
        "reportOnly": False,
        "edges": unique_edges,
        "adjacentDependencies": adjacent,
        "nonAdjacentDependencies": non_adjacent,
        "s01ToS02ImplementationCoupling": s01_to_s02_implementation,
    }

    output = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "stage-boundary-report.json"
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    print(f"Tracked files: {len(paths)}")
    print(f"CMake files scanned: {len(cmake_paths)}")
    print(f"Cross-stage dependency edges: {len(unique_edges)}")
    print(f"Adjacent dependency edges: {len(adjacent)}")
    print(f"Non-adjacent dependency edges: {len(non_adjacent)}")
    print(
        "S01-to-S02 implementation-coupling edges: "
        f"{len(s01_to_s02_implementation)}"
    )
    for edge in non_adjacent:
        print(
            "WARNING: "
            f"S{edge['from_stage']:02d} -> S{edge['to_stage']:02d} "
            f"({edge['kind']}) in {edge['source_file']}"
        )
    for edge in s01_to_s02_implementation:
        print(
            "BOUNDARY WARNING: S01 must not depend on S02 implementation: "
            f"{edge['kind']} in {edge['source_file']}"
        )
    print(f"Report: {output}")
    if non_adjacent or s01_to_s02_implementation:
        print("FAIL: forbidden Stage implementation dependencies were detected.")
        return 1
    print("PASS: no forbidden Stage implementation dependencies were detected.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
