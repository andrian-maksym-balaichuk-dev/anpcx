#!/usr/bin/env python3
"""Screens candidate project names against public registries. Sends only the name.

usage: tools/compliance/screen_names.py out.json name...
A hit means "exists"; a miss means only "not found by this query on this date".
"""
import datetime
import json
import shutil
import subprocess
import sys
import time
import urllib.parse

AGENT = "name-screening-script"


def fetch(url):
    """Returns (status, body). Status 0 means the check did not run."""
    command = ["curl", "-sSL", "-g", "-m", "20", "-A", AGENT, "-w", "\n%{http_code}", "--", url]
    reply = subprocess.run(command, capture_output=True, check=False)
    if reply.returncode != 0:
        return 0, b""
    body, _, status = reply.stdout.rpartition(b"\n")
    return int(status), body


def exists(url):
    status, _ = fetch(url)
    return {200: True, 404: False}.get(status)  # None = could not check


def github(name):
    """Uses the signed-in `gh` CLI: anonymous repository search is throttled too hard."""
    query = urllib.parse.quote(f"{name} in:name")
    path = f"search/repositories?q={query}&sort=stars&per_page=5"
    for _ in range(3):
        reply = subprocess.run(["gh", "api", path], capture_output=True, text=True, timeout=30, check=False)
        time.sleep(2.1)  # the signed-in limit is 30 searches a minute
        if reply.returncode == 0:
            data = json.loads(reply.stdout)
            top = [
                {"repo": r["full_name"], "stars": r["stargazers_count"], "language": r["language"],
                 "description": (r["description"] or "")[:120]}
                for r in data["items"]
                if r["name"].lower() == name
            ]
            return {"total": data["total_count"], "exact": top}
        time.sleep(30)
    return None


def screen(name):
    result = {
        "local_command": shutil.which(name) is not None,
        "brew_formula": exists(f"https://formulae.brew.sh/api/formula/{name}.json"),
        "brew_cask": exists(f"https://formulae.brew.sh/api/cask/{name}.json"),
        "pypi": exists(f"https://pypi.org/pypi/{name}/json"),
        "npm": exists(f"https://registry.npmjs.org/{name}"),
        "crates": exists(f"https://crates.io/api/v1/crates/{name}"),
        "vcpkg": exists(f"https://raw.githubusercontent.com/microsoft/vcpkg/master/ports/{name}/vcpkg.json"),
        "conan_center": exists(
            f"https://raw.githubusercontent.com/conan-io/conan-center-index/master/recipes/{name}/config.yml"),
        "domain_dev_registered": exists(f"https://rdap.org/domain/{name}.dev"),
        "domain_com_registered": exists(f"https://rdap.org/domain/{name}.com"),
    }
    status, body = fetch(f"https://aur.archlinux.org/rpc/v5/info?arg[]={name}")
    result["aur"] = json.loads(body)["resultcount"] > 0 if status == 200 else None
    status, body = fetch(f"https://sources.debian.org/api/src/{name}/")
    result["debian"] = b'"error"' not in body if status == 200 else (False if status == 404 else None)
    result["github"] = github(name)
    return result


def main():
    out, names = sys.argv[1], sys.argv[2:]
    report = {"date": datetime.date.today().isoformat(), "names": {}}
    for name in names:
        report["names"][name] = screen(name)
        with open(out, "w", encoding="utf-8") as file:
            json.dump(report, file, indent=1)
        print(name, flush=True)


if __name__ == "__main__":
    main()
