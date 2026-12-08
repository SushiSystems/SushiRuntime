# record_blocks tests

The tests of the `record_blocks` module, mirroring `modules/foundation/record_blocks/`.
`tests/foundation/record_blocks/CMakeLists.txt` builds them into `sr_record_blocks_test_objects`, linked into `sr_foundation_tests`. `sr
test` runs them with the rest; `sr run sr_foundation_tests -- --gtest_filter='<pattern>'` runs
one program alone.

A section is named after a test file, and a subsection after the test, helper or topic it describes.

## test_record_blocks.cpp

The file covers `RecordBlocks`: the 65th record opens a second block, rewind() hands out the same
records again without a new block, and eight threads obtaining 1000 records each receive 8000
distinct records from exactly 125 blocks. for_each() visits the 70 records handed out across two
blocks in order, and after a rewind() only the records handed out since.
