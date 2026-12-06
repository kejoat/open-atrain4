#!/usr/bin/env python3
"""Release notes from Conventional Commits (docs/release.md).

Reads the commits between the previous release tag and a ref (default: the newest tag before --to, else the first
commit) and prints Markdown grouped by type: breaking changes first, then features, fixes, performance and
documentation; build/CI/test/style/chore commits only with --all. Commits that do not follow the convention are
listed under "Other changes" so nothing is lost silently.

    py -3 -I scripts/release/changelog.py --to v1.0.0 --version 1.0.0 --output notes.md
    python3 -I scripts/release/changelog.py            # unreleased changes since the last tag
"""

from __future__ import annotations

import argparse
import logging
import re
import subprocess
import sys
from dataclasses import dataclass, field

log = logging.getLogger("changelog")

# type -> section title; order = order in the notes
SECTIONS: list[tuple[str, str]] = [
    ("feat", "Features"),
    ("fix", "Fixes"),
    ("perf", "Performance"),
    ("docs", "Documentation"),
    ("refactor", "Refactoring"),
    ("build", "Build"),
    ("ci", "Continuous integration"),
    ("test", "Tests"),
    ("style", "Style"),
    ("chore", "Chores"),
]
DEFAULT_TYPES = {"feat", "fix", "perf", "docs"}
HEADER = re.compile(r"^(?P<type>[a-z]+)(?:\((?P<scope>[^()]*)\))?(?P<bang>!)?: (?P<desc>\S.*)$")
BREAKING_FOOTER = re.compile(r"^BREAKING[ -]CHANGE: (?P<text>.+)$", re.MULTILINE)
FIELD, RECORD = "\x1f", "\x1e"


@dataclass
class Commit:
    sha: str
    subject: str
    body: str
    type: str | None = None
    scope: str | None = None
    desc: str = ""
    breaking: list[str] = field(default_factory=list)


def git(*args: str) -> str:
    """Runs git and returns stdout; raises RuntimeError with git's message on failure."""
    log.debug("git %s", " ".join(args))
    result = subprocess.run(["git", *args], capture_output=True, text=True, encoding="utf-8", check=False)
    if result.returncode != 0:
        raise RuntimeError(f"git {' '.join(args)} failed ({result.returncode}): {result.stderr.strip()}")
    return result.stdout


def previous_tag(ref: str) -> str | None:
    """The newest v* tag reachable from ref's parent (so tagging HEAD and passing --to HEAD works too)."""
    try:
        return git("describe", "--tags", "--abbrev=0", "--match", "v[0-9]*", f"{ref}^").strip() or None
    except RuntimeError as err:
        log.debug("no earlier tag: %s", err)
        return None


def read_commits(start: str | None, end: str) -> list[Commit]:
    span = f"{start}..{end}" if start else end
    out = git("log", "--no-merges", f"--format=%H{FIELD}%s{FIELD}%b{RECORD}", span)
    commits = []
    for record in out.split(RECORD):
        record = record.strip("\n")
        if not record:
            continue
        sha, subject, body = (record.split(FIELD) + ["", ""])[:3]
        commits.append(parse(Commit(sha=sha, subject=subject.strip(), body=body)))
    return commits


def parse(commit: Commit) -> Commit:
    match = HEADER.match(commit.subject)
    if match:
        commit.type = match["type"]
        commit.scope = match["scope"] or None
        commit.desc = match["desc"].strip()
        if match["bang"]:
            commit.breaking.append(commit.desc)
    else:
        commit.desc = commit.subject
    commit.breaking += [m["text"].strip() for m in BREAKING_FOOTER.finditer(commit.body)]
    return commit


def line(commit: Commit, text: str | None = None) -> str:
    scope = f"**{commit.scope}:** " if commit.scope else ""
    return f"- {scope}{text or commit.desc} ({commit.sha[:7]})"


def render(commits: list[Commit], version: str | None, start: str | None, include_all: bool) -> str:
    types = {t for t, _ in SECTIONS} if include_all else DEFAULT_TYPES
    known = {t for t, _ in SECTIONS}
    title = f"OpenA4 {version}" if version else "Unreleased changes"
    since = f"since {start}" if start else "since the start of the project"
    parts = [f"## {title}", "", f"{len(commits)} commits {since}.", ""]

    breaking = [line(c, text) for c in commits for text in c.breaking]
    if breaking:
        parts += ["### Breaking changes", "", *breaking, ""]
    for type_, heading in SECTIONS:
        entries = [line(c) for c in commits if c.type == type_]
        if type_ in types and entries:
            parts += [f"### {heading}", "", *entries, ""]
    other = [line(c) for c in commits if c.type not in known]
    if other:
        parts += ["### Other changes", "", *other, ""]
    return "\n".join(parts).rstrip() + "\n"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--to", default="HEAD", help="last commit of the release (tag or ref, default HEAD)")
    parser.add_argument("--from", dest="start", help="previous release (default: newest v* tag before --to)")
    parser.add_argument("--version", help="version for the heading (default: 'Unreleased changes')")
    parser.add_argument("--all", action="store_true", help="also list build, ci, test, style, chore, refactor")
    parser.add_argument("--output", help="write to this file instead of stdout")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.WARNING, format="%(name)s: %(message)s")

    try:
        start = args.start or previous_tag(args.to)
        commits = read_commits(start, args.to)
    except RuntimeError as err:
        log.error("%s", err)
        return 2
    log.info("%d commits from %s to %s", len(commits), start or "the first commit", args.to)
    text = render(commits, args.version, start, args.all)
    if args.output:
        with open(args.output, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    else:
        sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
