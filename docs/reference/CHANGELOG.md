# Changelog

## Unreleased

## v0.14.0 — 2027-01-01

- 2026-12-31 — cli: Changed the default SYCL toolchain from `intel-llvm` to `sushisycl`, which `sr setup` installs; `sr toolchain intel-llvm` keeps the former one (`sushistack.deps.toml`).
- 2026-12-31 — cli: Changed the name of a build tree from `default-<type>` to `<toolchain>-<type>` and its flags, such as `sushisycl-release-asan`; a tree with the old name is used on (`build_trees.py`).
