#!/usr/bin/env python3
"""Run report-only Cppcheck analysis over every tracked C/C++ source and header."""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

SOURCE_SUFFIXES = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx"}


def git_files(root: Path) -> list[str]:
    result = subprocess.run(
        ["git", "ls-files", "-z"],
        cwd=root,
        check=True,
        stdout=subprocess.PIPE,
    )
    return [
        item.decode("utf-8", errors="replace")
        for item in result.stdout.split(b"\0")
        if item and Path(item.decode("utf-8", errors="replace")).suffix.lower() in SOURCE_SUFFIXES
    ]


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output-dir", required=True, type=Path)
    args = parser.parse_args()

    root = Path(__file__).resolve().parents[2]
    output_dir = args.output_dir.resolve()
    output_dir.mkdir(parents=True, exist_ok=True)
    files = git_files(root)
    file_list = output_dir / "cppcheck-file-list.txt"
    file_list.write_text("\n".join(files) + "\n", encoding="utf-8")

    include_dirs = sorted({
        str((root / path).parent)
        for path in files
        if Path(path).suffix.lower() in {".h", ".hh", ".hpp", ".hxx"}
    })

    command = [
        "cppcheck",
        "--enable=warning,performance,portability",
        "--language=c++",
        "--std=c++20",
        "--platform=win64",
        "--inline-suppr",
        "--suppress=missingInclude",
        "--suppress=missingIncludeSystem",
        "--xml",
        "--xml-version=2",
        "--quiet",
        "--file-list=" + str(file_list),
        "-D_WIN32",
        "-D_WIN64",
        "-DWIN32_LEAN_AND_MEAN",
        "-DNOMINMAX",
    ]
    for include_dir in include_dirs:
        command.extend(["-I", include_dir])

    completed = subprocess.run(
        command,
        cwd=root,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    xml_text = completed.stderr.strip()
    if not xml_text.startswith("<?xml"):
        raise RuntimeError(
            "Cppcheck did not return XML output. "
            f"Exit code={completed.returncode}; stderr={xml_text[-4000:]}"
        )

    xml_path = output_dir / "cppcheck-report.xml"
    xml_path.write_text(xml_text + "\n", encoding="utf-8")
    document = ET.fromstring(xml_text)
    errors = document.findall(".//errors/error")

    findings = []
    for error in errors:
        locations = []
        for location in error.findall("location"):
            locations.append({
                "file": location.attrib.get("file"),
                "line": int(location.attrib["line"]) if location.attrib.get("line", "").isdigit() else None,
                "info": location.attrib.get("info"),
            })
        primary = locations[0] if locations else {}
        findings.append({
            "severity": error.attrib.get("severity", "unknown"),
            "id": error.attrib.get("id"),
            "message": error.attrib.get("msg"),
            "verbose": error.attrib.get("verbose"),
            "file": primary.get("file"),
            "line": primary.get("line"),
            "locations": locations,
        })

    counts: dict[str, int] = {}
    for finding in findings:
        severity = str(finding["severity"])
        counts[severity] = counts.get(severity, 0) + 1

    version_result = subprocess.run(
        ["cppcheck", "--version"],
        cwd=root,
        check=True,
        capture_output=True,
        text=True,
    )
    tool_version = version_result.stdout.strip()

    report = {
        "schemaVersion": 1,
        "tool": "Cppcheck",
        "toolVersion": tool_version,
        "cppcheckXmlSchemaVersion": document.attrib.get("version"),
        "branch": subprocess.run(
            ["git", "branch", "--show-current"],
            cwd=root,
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip(),
        "trackedCppFilesAnalyzed": len(files),
        "includeDirectoriesProvided": len(include_dirs),
        "languageStandard": "C++20",
        "platformModel": "win64",
        "enabledChecks": ["warning", "performance", "portability"],
        "missingIncludesSuppressed": True,
        "findingCount": len(findings),
        "severityCounts": counts,
        "cppcheckExitCode": completed.returncode,
        "reportOnly": True,
        "limitations": [
            "This is static analysis, not a compiler or linker run.",
            "Missing third-party/system includes are suppressed; affected code paths may be only partially analyzed.",
            "Windows macros are enabled, but the analyzer is running on an Ubuntu GitHub-hosted runner.",
            "Findings require review and are not automatically classified as defects.",
            "No application or hardware input source is launched.",
        ],
        "findings": findings,
    }
    json_path = output_dir / "cppcheck-summary.json"
    json_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    print(f"Tracked C/C++ files analyzed: {len(files)}")
    print(f"Include directories supplied: {len(include_dirs)}")
    print(f"Cppcheck version: {report['toolVersion']}")
    print(f"Findings: {len(findings)}")
    for severity, count in sorted(counts.items()):
        print(f"  {severity}: {count}")
    for finding in findings:
        location = f"{finding['file']}:{finding['line']}" if finding.get("file") else "(no location)"
        print(f"FINDING [{finding['severity']}] {finding['id']} {location}: {finding['message']}")
    print(f"XML report: {xml_path}")
    print(f"JSON summary: {json_path}")
    print("Report-only: findings do not fail this workflow.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Exception as exc:
        print(f"Cppcheck audit infrastructure error: {exc}", file=sys.stderr)
        raise SystemExit(2)
