# Api quality control

| ID | Pri | State | Title | Done when | Blocked by | Source | Origin | Opened |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| B-27 | P1 | open | Record a failed event before its successors run | a node whose status query throws releases no successor before the failure is recorded, with a test (QC-18) |  |  |  | 2026-10-19 |
| B-28 | P1 | open | Keep a late `cancel()` from reaching the next run | a `cancel()` racing the end of its run cannot cancel the next one (QC-12) |  |  |  | 2026-10-19 |
