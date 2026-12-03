#!/usr/bin/env python3
"""Refuse a strength-lab run while main's Nightly sanitizer job is red (#1038).

ASan, UBSan and libstdc++ debug mode run only in nightly.yml's sanitize-extended
job. A fault they catch is silent in the lab's Release build: a wrong evaluation,
credited to whatever change the run measures. So a red verdict blocks every run
whose candidate or reference contains the failing commit, until a later Nightly
on main is green -- after the fix merges, dispatch nightly.yml to clear it.

The newest sanitize-extended verdict on main decides; cancelled and skipped jobs
carry no verdict and are passed over. No verdict in the window is a warning, not a
block: the gate exists to stop a known fault, not to depend on Nightly's health.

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


def decide(verdicts, contains):
    """verdicts: newest-first (sha, conclusion, url). contains(sha) -> True when a measured
    commit has sha as an ancestor. Returns (outcome, message), outcome 'block', 'pass' or 'none'."""
    for sha, conclusion, url in verdicts:
        if conclusion == "success":
            return "pass", f"Nightly {JOB} is green at {sha[:12]}."
        if conclusion in ("failure", "timed_out"):
            if contains(sha):
                return "block", (f"Nightly {JOB} is red at {sha[:12]} ({url}), and this run measures a commit "
                              "containing it: the binaries may carry a fault the sanitizers caught, which "
                              "is silent in Release. Fix it on main, then dispatch nightly.yml; the lab "
                              "unblocks once that run is green.")
            return "pass", (f"Nightly {JOB} is red at {sha[:12]} ({url}), but no measured commit contains it.")
    return "none", f"No {JOB} verdict in main's last {WINDOW} completed Nightly runs; not blocking."


def gh_json(path):
    out = subprocess.run(["gh", "api", path], check=True, capture_output=True, text=True).stdout
    return json.loads(out)


def verdicts(repo):
    runs = gh_json(f"repos/{repo}/actions/workflows/nightly.yml/runs"
                   f"?branch=main&status=completed&per_page={WINDOW}")["workflow_runs"]
    for run in runs:  # the API returns newest first
        jobs = gh_json(f"repos/{repo}/actions/runs/{run['id']}/attempts/{run['run_attempt']}/jobs?per_page=100")
        for job in jobs["jobs"]:
            if job["name"] == JOB:
                yield run["head_sha"], job["conclusion"], run["html_url"]


def is_ancestor(ancestor, commit):
    result = subprocess.run(["git", "merge-base", "--is-ancestor", ancestor, commit], capture_output=True)
    if result.returncode not in (0, 1):  # 128: an object missing from the checkout
        raise SystemExit(f"git merge-base failed for {ancestor} / {commit}: {result.stderr.decode().strip()}")
    return result.returncode == 0


def check(repo, shas):
    outcome, message = decide(verdicts(repo), lambda red: any(is_ancestor(red, sha) for sha in shas))
    print({"block": "::error::", "none": "::warning::"}.get(outcome, "") + message)
    return 1 if outcome == "block" else 0


def self_test():
    green = ("a" * 40, "success", "u1")
    red = ("b" * 40, "failure", "u2")
    timed_out = ("b" * 40, "timed_out", "u2")
    cancelled = ("c" * 40, "cancelled", "u3")
    skipped = ("d" * 40, "skipped", "u4")
    yes, no = (lambda sha: True), (lambda sha: False)
    cases = [
        ("green newest passes", [green, red], yes, False),
        ("red newest blocks a run containing it", [red, green], yes, True),
        ("a timed-out job counts as red", [timed_out], yes, True),
        ("red newest passes a run that predates it", [red, green], no, False),
        ("cancelled is passed over to the red beneath it", [cancelled, red], yes, True),
        ("cancelled and skipped are passed over to green", [cancelled, skipped, green], yes, False),
        ("no verdict passes", [cancelled], yes, False),
        ("empty window passes", [], yes, False),
    ]
    failures = 0
    for name, given, contains, expected in cases:
        blocked = decide(iter(given), contains)[0] == "block"
        if blocked != expected:
            print(f"FAIL: {name}: blocked={blocked}, expected {expected}")
            failures += 1
    # The decision must stop at the first verdict: a lazy source past it is never read.
    def lazy():
        yield green
        raise AssertionError("read past the newest verdict")
    decide(lazy(), yes)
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
