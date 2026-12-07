#!/usr/bin/env python3
"""Print the release tag for the given main-branch commit."""

import argparse
import re
import subprocess
import sys


VERSION = re.compile(
    r"v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)"
    r"(-[0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*)?"
)
HEADER = re.compile(r"^([a-z]+)(?:\([^)]+\))?(!)?:[ \t]", re.IGNORECASE)
BREAKING = re.compile(r"^BREAKING[ -]CHANGE:[ \t]+\S", re.MULTILINE)


def git(*args):
    return subprocess.check_output(("git", *args), text=True, encoding="utf-8")


def latest_tag(*selection, stable_only=False):
    tags = git("-c", "versionsort.suffix=-", "tag", "--sort=-version:refname", *selection, "--list", "v*")
    for tag in tags.splitlines():
        version = VERSION.fullmatch(tag)
        if version and (not stable_only or version[4] is None):
            return tag
    return None


def next_tag(ref):
    commit = git("rev-parse", "--verify", "--end-of-options", f"{ref}^{{commit}}").strip()
    existing = latest_tag("--points-at", commit, stable_only=True)
    if existing:
        # A failed upload or rerun must use the tag already assigned to this commit.
        return existing
    if latest_tag("--contains", commit, stable_only=True):
        # A delayed retry must never publish older code as a newer release.
        print(f"Skipping {commit}: a descendant already has a release tag.", file=sys.stderr)
        return None

    previous = latest_tag("--merged", commit, stable_only=True) or latest_tag("--merged", commit)
    if previous is None:
        return "v0.1.0"

    version = VERSION.fullmatch(previous)
    major, minor, patch = map(int, version.groups()[:3])
    # BoatKit selects the strongest Conventional Commit. Fall back to a patch
    # for maintenance-only pushes so each new main revision can ship.
    bump = "patch"
    for message in git("log", "-z", "--format=%B", f"{previous}..{commit}").split("\0"):
        subject, _, body = message.partition("\n")
        header = HEADER.match(subject)
        if BREAKING.search(body) or (header and header[2]):
            bump = "major"
            break
        if header and header[1].lower() == "feat":
            bump = "minor"

    if bump == "major":
        major, minor, patch = major + 1, 0, 0
    elif bump == "minor":
        minor, patch = minor + 1, 0
    else:
        patch += 1

    return f"v{major}.{minor}.{patch}"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("commit", nargs="?", default="HEAD")
    tag = next_tag(parser.parse_args().commit)
    if tag:
        print(tag)
