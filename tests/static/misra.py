#!/usr/bin/env python3
# Copyright (C) 2026 RadianceX
# SPDX-License-Identifier: 0BSD
"""Check our C code against MISRA C:2012 with cppcheck's addon.

Prints every finding that the table in docs/MISRA.md does not accept (-v: also the accepted ones,
counted) and exits with 1 if there is one. Needs cppcheck, the ModusToolbox GCC and a finished
`make build` in pong-062/, because the code is analysed exactly as it is compiled for the board.
"""

import collections
import concurrent.futures
import glob
import hashlib
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile

ROOT = os.path.realpath(os.path.join(os.path.dirname(__file__), "..", ".."))
APP = os.path.join(ROOT, "pong-062")
OURS = (os.path.join(ROOT, "game") + "/", os.path.join(APP, "source") + "/")
ADDON = (glob.glob("/usr/lib/*/cppcheck/addons/misra.py") + glob.glob("/usr/share/cppcheck/addons/misra.py"))[0]
CPU = "-mcpu=cortex-m4 -mthumb -mfloat-abi=softfp -mfpu=fpv4-sp-d16 -std=gnu11".split()


def accepted_findings():
    """Rows of docs/MISRA.md: | D-01 | rules | `file pattern` | `code pattern` | reason |"""
    rows = []
    with open(os.path.join(ROOT, "docs", "MISRA.md"), encoding="utf-8") as text:
        for line in text:
            found = re.match(r"^\| (D-\d+|F-\d+) \| ([\d., ]+) \| `([^`]*)` \| `([^`]*)` \|", line)
            if found:
                name, rules, files, code = found.groups()
                rows += [(name, rule.strip(), files.replace("\\|", "|"), code.replace("\\|", "|")) for rule in rules.split(",")]
    return rows


def compile_commands():
    """The compile database's entries for our own files."""
    entries = []
    with open(os.path.join(APP, "build", "compile_commands.json"), encoding="utf-8") as database:
        for entry in json.load(database):
            path = os.path.realpath(os.path.join(entry["directory"], entry["file"]))
            if path.startswith(OURS):
                command = entry.get("command") or shlex.join(entry["arguments"])
                entries.append({"directory": entry["directory"], "file": path, "command": f"{command} {path}"})
    return entries


def run_addon(files):
    """JSON lines the addon prints for dumps, or for summaries of the whole program."""
    result = subprocess.run([sys.executable, ADDON, "--cli", *files], capture_output=True, text=True, check=False)
    if "Traceback" in result.stderr:
        sys.exit(f"misra.py failed on {files}:\n{result.stderr}")
    return [json.loads(line) for line in result.stdout.splitlines() if line.startswith("{")]


def fingerprint(entry):
    """Changes with anything that can change the result: the code, all headers, macros and tools."""
    command = [word for word in shlex.split(entry["command"]) if word not in ("-c", "-MMD", "-MP")]
    for option in ("-o", "-MF", "-MT"):
        if option in command:
            del command[command.index(option):command.index(option) + 2]
    seen = subprocess.run(command + ["-E", "-dD"], cwd=entry["directory"], capture_output=True, check=True).stdout
    for path in (entry["file"], __file__, ADDON):
        with open(path, "rb") as text:
            seen += text.read()
    seen += subprocess.run(["cppcheck", "--version"], capture_output=True, check=True).stdout
    return hashlib.sha256(seen).hexdigest()


def check(entry, header, out):
    """Findings within one file, cached in the build directory while nothing it sees changes."""
    cache = os.path.join(APP, "build", "misra", os.path.basename(entry["file"]) + "-" + fingerprint(entry))
    if os.path.exists(cache):
        with open(cache, encoding="utf-8") as stored:
            lines = json.load(stored)
    else:
        lines = analyse(entry, header, out)
        os.makedirs(os.path.dirname(cache), exist_ok=True)
        with open(cache, "w", encoding="utf-8") as stored:
            json.dump(lines, stored)
    with open(os.path.join(out, os.path.basename(entry["file"]) + ".ctu-info"), "w", encoding="utf-8") as summaries:
        summaries.writelines(json.dumps(line) + "\n" for line in lines if "summary" in line)
    return lines


def analyse(entry, header, out):
    """What the addon prints for one file."""
    base = os.path.join(out, os.path.basename(entry["file"]))
    dump = entry["file"] + ".dump"
    with open(base + ".json", "w", encoding="utf-8") as database:
        json.dump([entry], database)
    try:
        result = subprocess.run(["cppcheck", f"--project={base}.json", f"--include={header}", "--dump", "-q",
                                 "--platform=arm32-wchar_t4", "--std=c11"], capture_output=True, text=True, check=False)
        problem = re.search(r".*(syntaxError|preprocessorErrorDirective|internalError|unknownMacro).*", result.stderr)
        if result.returncode != 0 or problem or not os.path.exists(dump):
            sys.exit(f"cppcheck failed on {entry['file']}:\n{result.stderr}")
        lines = run_addon([dump])
    finally:
        for leftover in (dump, entry["file"] + ".ctu-info"):
            if os.path.exists(leftover):
                os.remove(leftover)
    return lines


def main():
    entries = compile_commands()
    compiler = shlex.split(entries[0]["command"])[0]
    with tempfile.TemporaryDirectory() as out:
        header = os.path.join(out, "gcc.h")
        with open(header, "w", encoding="utf-8") as macros:
            subprocess.run([compiler, *CPU, "-dM", "-E", "-x", "c", os.devnull], stdout=macros, check=True)
        with concurrent.futures.ThreadPoolExecutor(os.cpu_count()) as pool:
            batches = list(pool.map(lambda entry: check(entry, header, out), entries))
        batches.append(run_addon(sorted(glob.glob(out + "/*.ctu-info"))))

    findings = set()
    for finding in (line for batch in batches for line in batch if "errorId" in line):
        where = finding["loc"][-1] if finding.get("loc") else finding
        if finding["errorId"] == "logChecker":
            continue  # the addon naming a rule it ran
        if "file" not in where:
            sys.exit(f"finding without a location: {finding}")
        path = os.path.realpath(os.path.join(APP, where["file"]))
        rule = re.search(r"(\d+\.\d+)$", finding["errorId"])
        if path.startswith(OURS) and rule:
            findings.add((os.path.relpath(path, ROOT), int(where["linenr"]), rule.group(1)))

    rows, counts, left = accepted_findings(), collections.Counter(), 0
    for path, line, rule in sorted(findings):
        with open(os.path.join(ROOT, path), encoding="utf-8") as source:
            code = source.read().splitlines()[line - 1].strip()
        names = [n for n, r, files, pattern in rows if r == rule and re.search(files, path) and re.search(pattern, code)]
        if names:
            counts[(names[0], rule)] += 1
        else:
            left += 1
            print(f"{path}:{line}: rule {rule}: {code}")
    if "-v" in sys.argv[1:]:
        for (name, rule), count in sorted(counts.items()):
            print(f"accepted {name} rule {rule}: {count}")
    print(f"{len(entries)} files checked, {left} open findings, {sum(counts.values())} accepted")
    return 1 if left else 0


if __name__ == "__main__":
    sys.exit(main())
