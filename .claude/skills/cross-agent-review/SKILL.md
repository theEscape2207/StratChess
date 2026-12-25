---
name: cross-agent-review
description: Review a design doc, plan, spec, issue or PR another agent wrote, or answer the review of your own. Use when asked to review or cross-review such an artifact, or to address a `*.review.md` file or review comment.
---

# Cross-agent review

A second agent reviews an artifact before work or merge; the user decides what is sent, and the
hand-off goes through Herdr (skill `herdr`). Why, what is worth sending, and how this splits from
`search-reviewer` / `eval-reviewer`: `Docs/Workflow.md` → Cross-agent review.

## The channel

- **A design doc, plan or PR**: the review is a file in `StratChessSupport\DesignRecords\`, beside
  the main checkout, so it outlives the worktree and both agents reach one path. Name it by
  `Docs/Workflow.md` → Design records; one review covering several files takes the primary file's
  name. Reviewing a doc, also copy the doc as reviewed beside the review, so the review keeps its
  target.
- **An issue**: a comment, through `--body-file`.

Either way, the artifact's author edits the artifact; the reviewer edits only the review.

## Ranks

| Rank | Meaning |
|---|---|
| **Blocking** | Proceeding without it risks a wrong or unverifiable result |
| **Add** | A real gap worth closing, but the artifact is sound without it |
| **Clarify** | Wording or framing, no behaviour at stake |

## Reviewer

You own the soundness of the whole proposal: problem fit, alternatives, contract coverage,
evidence, validation and proportion.

1. Read the artifact, its originating issue with comments, and every source file, script and doc it
   cites. Read the artifact and anything it adds or changes at the **reviewed revision** — the
   author's worktree or the issue body — and existing code at the **baseline**, `origin/main` or the
   commit the artifact names. Note the main risks you see **before** opening a specialist's
   `.domain-review.md`, so your read stays independent; then use that review to focus verification.
   Cover every bullet of the design doc's Review focus, every entry of its "Assumptions I cannot
   verify from the code", and every number: re-derive it, find who measured it, or cite the domain
   review's check of it. Re-open its analysis only with a concrete reason — an unsupported premise,
   conflicting evidence, or consequences that warrant it.
2. Look for **provenance** (a number nobody measured, a default that has since changed) and **logical
   form** (a dichotomy that does not hold, a gate that cannot fail). Also look for **proportion**: a
   plan heavier than its diff, or a check that is true by construction.
3. Write the review: a header (reviewer model, date, reviewed revision, baseline commit, scope), one
   line naming what you verified as correct, then numbered findings under the three ranks. Each
   finding cites `file:line` evidence and proposes a concrete change.
4. Report to the user: the review's path or comment URL, and the count per rank.

Done when every cited claim is verified, refuted, cited to the domain review or marked unverified,
and every finding is ranked with evidence.

## Author

1. **Adjudicate** each finding on its merits. The reviewer is strong on provenance and logic, weaker
   on what is worth changing, so push back with reasoning where a point does not hold.
2. Under each finding write `**Disposition:** accepted — <what changed>`, `rejected — <reason>` or
   `deferred — <where tracked>`. A Blocking finding is closed with evidence proportionate to the
   claim: source, a specification, a focused test or explicit reasoning where it settles the
   question, and a measurement when the claim is about runtime or external behaviour.
3. Edit the artifact, then report to the user: counts per disposition, and any rejected Blocking
   finding by name.

Done when every finding carries a disposition. For a design doc or plan with no Blocking finding
left open, execution is next: load skill `exec-plan` before the first edit.

## Lifecycle

**One round per artifact.** A second round happens only for a disputed or newly found Blocking
finding, and covers only those. When the artifact lands, carry each rejected finding and its reason
into the PR body so the exchange stays auditable. The review file stays in `DesignRecords\` as the local
record.
