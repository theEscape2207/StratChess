# Linux CI — anchor measurements

Reference is a fixed tag, so these rows **are** comparable with each other and show cumulative
progress. `elo-reference-v2` is the current anchor; `elo-reference-v1` is deliberately preserved for
the epic-scale before/after (#180).

Reach for this when the question is "how much stronger are we than we were", not "what was this
change worth" — a run has to be dispatched with the tag explicitly, since the default is the merge
base.

| Date | Candidate | Anchor | Games | TC | Elo +/- err | Verdict |
|---|---|---|---|---|---|---|
| 2026-12-16 | ec64b6dc, `main` after the #1010 selectivity work, search-only (#1018; run `49671176129`) | 14632cf9 (`main` of 2026-11-29) | 6660 | 10+0.1 | **+185.40 +/- 7.32** | gain; first #1018 checkpoint, not the predeclared final batch |

## Row detail

### 2026-12-16 -- ec64b6dc, `main` against the #1018 baseline (#1018) (6660 games)

Ptnml [35, 167, 814, 1140, 1174], interval [+178.08, +192.71]. Run at opening offset 0, so it is not the independent final batch on a fresh opening range that #1018 asks for before claiming +100. The 18 per-change rows shipped since the baseline sum to about +224, and this run measures about 80% of it.
