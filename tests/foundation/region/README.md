# region tests

The tests of the `region` module, mirroring `modules/foundation/region/`.
`tests/foundation/region/CMakeLists.txt` builds them into `sr_region_test_objects`, linked into `sr_foundation_tests`. `sr test` runs them
with the rest; `sr run sr_foundation_tests -- --gtest_filter='<pattern>'` runs one program alone.

A section is named after a test file, and a subsection after the test, helper or topic it describes.

## test_buffer_region.cpp

The file covers the overlap and containment queries of `BufferRegion`. Two integers stand in for two
allocations, `first_allocation` and `second_allocation`. Only their addresses are used. Each query test passes a
table of region pairs, with the expected answer, to one helper.

### `ADefaultRegionOverlapsNothing`

A default region is not valid and overlaps no region, itself included. Two regions with a null base,
of 8 bytes at offsets 0 and 4, do not overlap.

### `ADefaultRegionContainsNothing`, `ADefaultRegionIsContainedByNothing`

A default region contains neither another default region nor a region of an allocation. The whole
allocation does not contain a default region.

### `RegionsOfOneAllocationOverlapWhenTheirIntervalsIntersect`

The whole allocation overlaps every region of it. `[0, 8)` overlaps `[4, 12)`, and `[4, 12)` overlaps
`[8, 16)` and the tail from offset 12 to the end.

### `TouchingRegionsShareNoByte`

The intervals are half-open, so `[0, 8)` overlaps neither `[8, 16)` nor the tail from offset 12.

### `RegionsOfDifferentAllocationsNeverOverlap`

Regions of two different allocations neither overlap nor contain each other.

### `ARegionContainsWhatLiesEntirelyInside`

The whole allocation contains itself and `[0, 8)`. `[0, 8)` contains itself and `[2, 6)`. `[0, 8)`
contains neither the whole allocation nor `[4, 12)`, and `[2, 6)` does not contain `[0, 8)`.

### `ARegionWhoseEndOverflowsOverlapsARegionInsideIt`

A region from 16 of length `K_WHOLE - 8` ends past the largest size, so `end()` saturates it. It
overlaps and contains `[20, 24)`; an unsaturated sum wrapped to 7 and found no overlap.

## test_liveness.cpp

The file tests the liveness token: an observer sees it alive, then expired.

| Test | What it proves |
| --- | --- |
| `AnObserverExpiresWithItsToken` | An observer locks while the token lives and expires when it goes. |
| `EachTokenIsItsOwn` | Each call makes a distinct token. |
