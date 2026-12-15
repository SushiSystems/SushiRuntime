# contenders common tests

## test_contender_catalog.cpp

The file tests `ContenderCatalog` with factories that keep the row they were given, so it needs
no CUDA.

| Test | What it proves |
| --- | --- |
| `AStreamPathHasNoRebuildRow` | A path that offers no rebuild variant gives no rebuild row. |
| `ARowBuildsItsRunnerWithItsShape` | A row's runner comes from its own path's factory, given the row's call shape and size. |
| `TheDeviceIsWhatItsReaderNames` | `device()` returns what the reader passed to the constructor names. |
