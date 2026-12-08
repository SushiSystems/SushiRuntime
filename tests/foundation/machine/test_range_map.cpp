/**************************************************************************/
/* test_range_map.cpp                                                     */
/**************************************************************************/
/*                          This file is part of:                         */
/*                              SushiRuntime                              */
/*              https://github.com/SushiSystems/SushiRuntime              */
/*                         https://sushisystems.io                        */
/**************************************************************************/
/* Copyright (c) 2026-present Mustafa Garip & Sushi Systems               */
/*                                                                        */
/* Licensed under the Apache License, Version 2.0 (the "License"); you    */
/* may not use this file except in compliance with the License. You may   */
/* obtain a copy of the License at                                        */
/*                                                                        */
/*     https://www.apache.org/licenses/LICENSE-2.0                        */
/*                                                                        */
/* Unless required by applicable law or agreed to in writing, software    */
/* distributed under the License is distributed on an "AS IS" BASIS,      */
/* WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or        */
/* implied. See the License for the specific language governing           */
/* permissions and limitations under the License.                         */
/**************************************************************************/

/**
 * @file test_range_map.cpp
 * @brief Tests RangeMap and its forms: the bytes each gives a part at the edges of the axis.
 * @see tests/foundation/machine/README.md
 * @author Mustafa Garip
 */

#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/machine/byte_runs.hpp>
#include <SushiRuntime/machine/operand_map.hpp>
#include <SushiRuntime/machine/range_map.hpp>
#include <SushiRuntime/machine/split_part.hpp>

using namespace SushiRuntime;

namespace
{
    /** @brief Names one map, one part and the bytes the map must give it, worked out by hand. */
    struct RegionRow
    {
        const char* name;   /**< What the row checks. */
        RangeMap map;       /**< The map under test. */
        SplitPart part;     /**< The part asked for. */
        ByteRuns expected;  /**< The runs written out by hand. */
    };

    /**
     * @brief Returns rows over an axis of 12 units cut at grain 4: the first part, the last part
     *        and a grain-aligned middle part, for each form; the panel cuts the 8 columns at grain 2.
     */
    std::vector<RegionRow> region_rows()
    {
        // A 12 x 8 matrix of 4-byte elements, rows 32 bytes apart, starting at byte 64.
        const RangeMap whole{WholeMap{384}};
        const RangeMap band{BandMap{64, 32}};
        const RangeMap window{WindowedBandMap{64 + 8, 32, 12}};
        // Columns of the same matrix: a part is a column panel of rows 2 to 5.
        const RangeMap panel{PanelMap{64 + 2 * 32, 4, 32, 4}};
        // The same rows with the operand ending 20 bytes into row 11: the last part is short.
        const RangeMap bounded{BoundedBandMap{64, 32, 64 + 11 * 32 + 20}};
        return {
            {"whole, first part", whole, SplitPart{0, 0, 4, 0, 3}, ByteRuns{0, 384, 384, 1}},
            {"whole, last part", whole, SplitPart{0, 8, 12, 2, 3}, ByteRuns{0, 384, 384, 1}},
            {"band, first part", band, SplitPart{0, 0, 4, 0, 3}, ByteRuns{64, 128, 128, 1}},
            {"band, grain-aligned middle part", band, SplitPart{0, 4, 8, 1, 3}, ByteRuns{192, 128, 128, 1}},
            {"band, last part", band, SplitPart{0, 8, 12, 2, 3}, ByteRuns{320, 128, 128, 1}},
            {"window, first part", window, SplitPart{0, 0, 4, 0, 3}, ByteRuns{72, 12, 32, 4}},
            {"window, grain-aligned middle part", window, SplitPart{0, 4, 8, 1, 3}, ByteRuns{200, 12, 32, 4}},
            {"window, last part", window, SplitPart{0, 8, 12, 2, 3}, ByteRuns{328, 12, 32, 4}},
            {"panel, first part", panel, SplitPart{0, 0, 2, 0, 4}, ByteRuns{128, 8, 32, 4}},
            {"panel, grain-aligned middle part", panel, SplitPart{0, 2, 4, 1, 4}, ByteRuns{136, 8, 32, 4}},
            {"panel, last part", panel, SplitPart{0, 6, 8, 3, 4}, ByteRuns{152, 8, 32, 4}},
            {"bounded band, first part", bounded, SplitPart{0, 0, 4, 0, 3}, ByteRuns{64, 128, 128, 1}},
            {"bounded band, grain-aligned middle part", bounded, SplitPart{0, 4, 8, 1, 3}, ByteRuns{192, 128, 128, 1}},
            {"bounded band, last part cut at the end", bounded, SplitPart{0, 8, 12, 2, 3}, ByteRuns{320, 116, 116, 1}},
        };
    }
} // namespace

/** @brief Tests that each form gives the first, last and grain-aligned parts the bytes worked out by hand. */
TEST(Small_RangeMap, EachFormGivesAPartTheBytesWorkedOutByHand)
{
    for (const RegionRow& row : region_rows())
        EXPECT_EQ(row.map.region_of(row.part), row.expected) << row.name;
}

/** @brief Tests that every form gives an empty part, or a part of zero-byte units, no run at all. */
TEST(Small_RangeMap, EveryFormGivesAnEmptyPartNoRuns)
{
    const std::vector<RegionRow> rows = {
        {"whole, empty part", RangeMap{WholeMap{384}}, SplitPart{0, 4, 4, 1, 3}, ByteRuns{}},
        {"whole, no bytes", RangeMap{WholeMap{0}}, SplitPart{0, 0, 4, 0, 3}, ByteRuns{}},
        {"band, empty part", RangeMap{BandMap{64, 32}}, SplitPart{0, 12, 12, 3, 4}, ByteRuns{}},
        {"band, zero stride", RangeMap{BandMap{64, 0}}, SplitPart{0, 4, 8, 1, 3}, ByteRuns{}},
        {"window, empty part", RangeMap{WindowedBandMap{72, 32, 12}}, SplitPart{0, 4, 4, 1, 3}, ByteRuns{}},
        {"window, zero window", RangeMap{WindowedBandMap{72, 32, 0}}, SplitPart{0, 4, 8, 1, 3}, ByteRuns{}},
        {"panel, empty part", RangeMap{PanelMap{128, 4, 32, 4}}, SplitPart{0, 8, 8, 4, 5}, ByteRuns{}},
        {"panel, no rows", RangeMap{PanelMap{128, 4, 32, 0}}, SplitPart{0, 0, 2, 0, 4}, ByteRuns{}},
        {"bounded band, empty part", RangeMap{BoundedBandMap{64, 32, 448}}, SplitPart{0, 4, 4, 1, 3}, ByteRuns{}},
        {"bounded band, part past the end", RangeMap{BoundedBandMap{64, 32, 128}}, SplitPart{0, 4, 8, 1, 3}, ByteRuns{}},
    };
    for (const RegionRow& row : rows)
        EXPECT_EQ(row.map.region_of(row.part), row.expected) << row.name;
}

/** @brief Tests that the bands of a cut cover the operand's bytes once, end to end. */
TEST(Small_RangeMap, TheBandsOfACutMeetEndToEnd)
{
    const RangeMap band{BandMap{16, 4}};
    const ByteRuns first = band.region_of(SplitPart{0, 0, 5, 0, 2});
    const ByteRuns second = band.region_of(SplitPart{0, 5, 9, 1, 2});

    EXPECT_EQ(first.start + first.bytes(), second.start);
    EXPECT_EQ(first.bytes() + second.bytes(), 36u);
}

/** @brief Tests that the runs of a windowed band step by the pitch and hold only the window. */
TEST(Small_RangeMap, AWindowedBandHoldsOnlyTheWindowOfEachUnit)
{
    const ByteRuns runs = RangeMap{WindowedBandMap{8, 100, 20}}.region_of(SplitPart{0, 2, 5, 0, 1});

    EXPECT_EQ(runs.run_start(0), 208u);
    EXPECT_EQ(runs.run_start(2), 408u);
    EXPECT_EQ(runs.bytes(), 60u);
}

/** @brief Tests that maps of different forms with the same integers are not equal. */
TEST(Small_RangeMap, MapsOfDifferentFormsAreNotEqual)
{
    EXPECT_NE((RangeMap{BandMap{0, 4}}), (RangeMap{WindowedBandMap{0, 4, 0}}));
    EXPECT_EQ((RangeMap{BandMap{0, 4}}), (RangeMap{BandMap{0, 4}}));
    EXPECT_NE((RangeMap{BandMap{0, 4}}), (RangeMap{BandMap{0, 8}}));
    EXPECT_NE((RangeMap{BandMap{0, 4}}), (RangeMap{BoundedBandMap{0, 4, 64}}));
    EXPECT_NE((RangeMap{BoundedBandMap{0, 4, 64}}), (RangeMap{BoundedBandMap{0, 4, 60}}));
}

/** @brief Tests that operand maps differ when the operand or the map differs. */
TEST(Small_OperandMap, EqualityComparesTheOperandAndTheMap)
{
    const OperandMap base{1, RangeMap{BandMap{0, 4}}};

    EXPECT_EQ(base, (OperandMap{1, RangeMap{BandMap{0, 4}}}));
    EXPECT_NE(base, (OperandMap{2, RangeMap{BandMap{0, 4}}}));
    EXPECT_NE(base, (OperandMap{1, RangeMap{WholeMap{4}}}));
}
