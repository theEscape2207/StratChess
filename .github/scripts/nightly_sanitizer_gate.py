#!/usr/bin/env python3
"""Refuse a strength-lab run that measures a commit main's Nightly sanitizers flagged.

ASan, UBSan and libstdc++ debug mode run only in nightly.yml's sanitize-extended
job. A fault they catch is silent in the lab's Release build: a wrong evaluation,
credited to whatever change the run measures.

A red verdict at R makes every commit after the previous green verdict G, up to R,
a suspect: the fault entered somewhere in that range. A measured commit (the
candidate or the reference) is blocked when it contains a suspect and does not
contain F, the first green verdict after R, which carries the fix. So the run
clears once its commits include a green Nightly newer than the red: merge the fix,
dispatch nightly.yml, and rebase a branch that forked inside the range.

Cancelled and skipped jobs carry no verdict and are passed over. No verdict at all,
or an API failure, warns rather than blocks: the gate stops a known fault, it does
not make the lab depend on Nightly's health.

Usage:
    nightly_sanitizer_gate.py check --repo OWNER/REPO SHA [SHA ...]
    nightly_sanitizer_gate.py --self-test
"""

import argparse
import json
import subprocess
import sys

JOB = "sanitize-extended"
WINDOW = 20  # completed Nightly runs examined, newest first
RED = ("failure", "timed_out")


class Git:
    """The two history queries the decision needs, against the checkout."""

    def is_ancestor(self, ancestor, commit):
        result = subprocess.run(["git", "merge-base", "--is-ancestor", ancestor, commit], capture_output=True)
        if result.returncode not in (0, 1):  # 128: an object missing from the checkout
            raise RuntimeError(f"git merge-base --is-ancestor {ancestor} {commit}: {result.stderr.decode().strip()}")
        return result.returncode == 0

    def merge_bases(self, a, b):
        result = subprocess.run(["git", "merge-base", "--all", a, b], capture_output=True, text=True)
        if result.returncode not in (0, 1):  # 1: no common history
            raise RuntimeError(f"git merge-base --all {a} {b}: {result.stderr.strip()}")
        return result.stdout.split()


def contains_suspect(git, measured, red, green_before):
    """True when measured holds a commit that is in red's history but not in green_before's.
    Such a commit is a common ancestor of measured and red, so some merge base sits at or
    above it -- outside green_before's history. With no earlier green, all of red's history
    is suspect."""
    bases = git.merge_bases(measured, red)
    if green_before is None:
        return bool(bases)
    return any(not git.is_ancestor(base, green_before) for base in bases)


def decide(verdicts, measured, git):
    """verdicts: newest-first (sha, conclusion, url). Returns (outcome, message), outcome
    'block', 'pass' or 'none'."""
    decisive = [v for v in verdicts if v[1] == "success" or v[1] in RED]
    if not decisive:
        return "none", f"No {JOB} verdict in main's last {WINDOW} completed Nightly runs; not blocking."
    for i, (red, conclusion, url) in enumerate(decisive):
        if conclusion not in RED:
            continue
        newer_green = next((v[0] for v in reversed(decisive[:i]) if v[1] == "success"), None)
        older_green = next((v[0] for v in decisive[i + 1:] if v[1] == "success"), None)
        for sha in measured:
            if newer_green and git.is_ancestor(newer_green, sha):
                continue
            if contains_suspect(git, sha, red, older_green):
                clear = (f"rebase onto main at or after {newer_green[:12]}, whose Nightly is green" if newer_green
                         else "merge the fix to main, dispatch nightly.yml, and measure commits that contain its green run")
                return "block", (f"Nightly {JOB} is red at {red[:12]} ({url}), and {sha[:12]} contains a commit "
                                 f"from the range it flagged. A sanitizer fault is silent in this Release build. "
                                 f"To clear: {clear}.")
    head, conclusion, _ = decisive[0]
    if conclusion == "success":
        return "pass", f"Nightly {JOB} is green at {head[:12]}."
    return "pass", f"Nightly {JOB} is red at {head[:12]}, but no measured commit contains a commit from its range."


def gh_json(path):
    out = subprocess.run(["gh", "api", path], check=True, capture_output=True, text=True).stdout
    return json.loads(out)


def verdicts(repo):
    runs = gh_json(f"repos/{repo}/actions/workflows/nightly.yml/runs"
                   f"?branch=main&status=completed&per_page={WINDOW}")["workflow_runs"]
    result = []
    for run in runs:  # the API returns newest first
        jobs = gh_json(f"repos/{repo}/actions/runs/{run['id']}/attempts/{run['run_attempt']}/jobs?per_page=100")
        result += [(run["head_sha"], job["conclusion"], run["html_url"]) for job in jobs["jobs"] if job["name"] == JOB]
    return result


def check(repo, shas):
    try:
        outcome, message = decide(verdicts(repo), shas, Git())
    except (subprocess.CalledProcessError, RuntimeError, KeyError, ValueError) as error:
        outcome, message = "none", f"Could not read the Nightly {JOB} verdict ({error}); not blocking."
    print({"block": "::error::", "none": "::warning::"}.get(outcome, "") + message)
    return 1 if outcome == "block" else 0


class FakeGit:
    """A commit graph: child -> parents."""

    def __init__(self, parents):
        self.parents = parents

    def ancestors(self, commit):
        seen, stack = set(), [commit]
        while stack:
            c = stack.pop()
            if c not in seen:
                seen.add(c)
                stack += self.parents.get(c, [])
        return seen

    def is_ancestor(self, ancestor, commit):
        return ancestor in self.ancestors(commit)

    def merge_bases(self, a, b):
        common = self.ancestors(a) & self.ancestors(b)
        return [c for c in common if not any(c != d and c in self.ancestors(d) for d in common)]


def self_test():
    # main: m1 - m2 - m3 - m4 - m5 - m6; branch b2 forks at m2, b3 at m3, b5 at m5.
    # The fault enters at m3. Nightly: green m2, red m4, then (later cases) green m6.
    main = ["m1", "m2", "m3", "m4", "m5", "m6"]
    graph = {c: [p] for p, c in zip(main, main[1:])}
    graph.update({"b2": ["m2"], "b3": ["m3"], "b5": ["m5"]})
    git = FakeGit(graph)
    v = lambda sha, conclusion: (sha, conclusion, f"url-{sha}")
    red_newest = [v("m4", "failure"), v("m2", "success")]
    fixed = [v("m6", "success"), v("m4", "failure"), v("m2", "success")]
    two_reds = [v("m5", "failure"), v("m4", "failure"), v("m2", "success")]
    cases = [
        ("green newest passes", [v("m4", "success")], ["m4"], "pass"),
        ("red blocks main at the red", red_newest, ["m4"], "block"),
        ("red blocks a branch forked inside the range, before the red", red_newest, ["b3"], "block"),
        ("red passes a branch forked before the range", red_newest, ["b2"], "pass"),
        ("one blocked commit blocks the run", red_newest, ["b2", "m5"], "block"),
        ("a timed-out job counts as red", [v("m4", "timed_out"), v("m2", "success")], ["m4"], "block"),
        ("a later green clears commits that contain it", fixed, ["m6"], "pass"),
        ("a later green does not clear a branch forked inside the range", fixed, ["b5"], "block"),
        ("an older red is checked behind a newer one", two_reds, ["b3"], "block"),
        ("cancelled and skipped are passed over", [v("m5", "cancelled"), v("m4", "skipped")] + red_newest, ["m4"], "block"),
        ("red with no earlier green blocks what shares its history", [v("m4", "failure")], ["b2"], "block"),
        ("no verdict warns", [v("m4", "cancelled")], ["m4"], "none"),
        ("empty window warns", [], ["m4"], "none"),
    ]
    failures = 0
    for name, given, measured, expected in cases:
        outcome, message = decide(given, measured, git)
        if outcome != expected:
            print(f"FAIL: {name}: {outcome}, expected {expected} ({message})")
            failures += 1
    print(f"nightly_sanitizer_gate self-test: {len(cases) - failures}/{len(cases)} passed")
    return 1 if failures else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--self-test", action="store_true")
    sub = parser.add_subparsers(dest="command")
    cmd = sub.add_parser("check")
    cmd.add_argument("--repo", required=True)
    cmd.add_argument("shas", nargs="+")
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    if args.command == "check":
        return check(args.repo, args.shas)
    parser.error("give --self-test or check")


if __name__ == "__main__":
    sys.exit(main())
