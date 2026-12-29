---
name: read-run-log
description: Read a log from the console and say what holds the title back, with numbers. Use when a user drops a .log, kernel log, frame CSV or sample file, or asks how a test run went or whether a change helped.
---

# Read a run's log

Logs are large. Never read one from top to bottom: summarise with a tool, then read the 50 lines that matter. The formats are in docs/13-testing.md section 13.3.

## Steps
1. **First line:** version, commit, driver, translator stamp, changed settings. Is it the build and are they the settings the user thinks? If not, say so first.
2. `python3 tools/analysis/run_summary.py <log>`; with an older run beside it, give both. Another log format: copy `tools/analysis/patterns.json`, adapt the expressions, `--patterns`.
3. Per-frame table: `python3 tools/analysis/frame_times.py <csv> --by reason`.
4. Samples: `tools/analysis/samples.py` and `tools/analysis/timeline.py` with the ELF of exactly that build.
5. Go through this list and stop where it hurts:
   - Trouble lines (refused, failed, emergency, watchdog, outside its windows).
   - The lowest draw bucket under the target. Who is longer there, replay or GPU? Neither near 16.7 ms: the game's own threads or a wait.
   - Slow frames by reason; those at loads and menus are expected.
   - Free memory: lowest, and the trend from minute 10 on.
   - A line that should be there and is not (a switch that never said "on").

## Compare honestly
- Same draw buckets, never averages of two walks. Under ten windows in a bucket: say that it is thin.
- Two changes in one build cannot be told apart.
- A difference under 3 % is noise unless many runs show it.

## Answer
Three to six sentences: what holds back what, the numbers with their counts, what changed since the last run, the one next step. Then at most a small table. Mark what is measured, what is concluded, what is guessed.
If the log cannot answer the question, say which line would have, and add it to the next build.
