# Candidate replay baseline

These files are test data only. They are read by `QiQiCandidateReplayTest`
and are not copied into QiQiIME executables, installers, or release ZIP files.
Their dictionary text is generated from the bundled dictionaries; retain the
repository's third-party attribution and license notices with this data.

## Files

- `manifest.json`: baseline format/generator versions, query configuration,
  source dictionary/index SHA-256 values, per-file record counts, sizes and
  result SHA-256 values. Approved thresholds are currently zero differences.
- `jidian.jsonl`: every valid prefix from the Jidian primary and optional extra
  dictionaries.
- `haifeng.jsonl`: every valid prefix from the Haifeng primary dictionary.
- `rules.jsonl`: isolated pinning, blocking, phrase-frequency promotion,
  short-code completion and single-character ordering scenarios.

Each JSONL line is one deterministic query. `original` is always present.
`submitted` is omitted when it equals `original`; `display` is omitted when it
equals `submitted`. Records are sorted by scenario and code.

## Check and update

From the repository root:

```powershell
cmake --build --preset x64-release --target qiqi_candidate_replay_test
.\build\x64\Release\qiqi_candidate_replay_test.exe --check .\data .\tests\ime\replay\baseline
```

Only after reviewing an intentional sorting or dictionary change:

```powershell
cmake --build --preset x64-release --target qiqi_update_candidate_replay_baseline
```

Normal CTest runs use `--check`. They never overwrite these files. A source
fingerprint, configuration, record-count or candidate change fails the test
and prints first-choice, candidate-set, visible-set and position-movement
statistics plus a bounded list of concrete differences. Update the baseline
only in a dedicated, reviewable commit.
