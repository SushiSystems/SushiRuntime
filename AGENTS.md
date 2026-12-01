# Agent instructions

Standard: sushiskills
Company layer: sushisystems

SushiRuntime is a SYCL 2020 runtime. [`docs/CONTRIBUTING.md`](docs/CONTRIBUTING.md) holds the
rules of a change here; read it first, then the page or module README your task touches.

`sr` is the project's CLI. Every build, test and program run goes through it (`sr build`,
`sr test --label small`, `sr build --type asan`); cmake, ninja and ctest are never called directly.

Check before reporting work as finished:

```
python -m sushicore.tools check .
```

<!-- agent-block:begin -->
## Backlog and design

1. Session start, when the owner gave no task: `sr backlog next`. Take what it gives. A task
   from the owner comes first.
2. A defect or limitation turns up: `sr backlog add issue ...` or `sr backlog add work ...`
   at once.
3. Before changing a module: `sr design owner <path>`, and `sr backlog here <path>` for
   the open entries on it.
4. Finishing: `sr backlog close <ID>` in the same commit, and the changelog line it prints.
   The commit message ends with `Backlog: <ID>`, or `Backlog: none (<reason>)`; an open entry on a
   changed file is closed or named there.
5. Once per clone: `python -m sushicore.tools install-hooks .`.

State is read with these commands. It is never read from a markdown file or the git log.

## Skills

Load `sushiskills` and `sushisystems-specific` before any work. With each doctrine skill a task
loads, load the Sushi skill that `sushisystems-specific` names beside it.
<!-- agent-block:end -->
