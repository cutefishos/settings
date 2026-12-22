// SPDX-FileCopyrightText: 2026 Melvin Couwez <301110918+Melvin-Cwz@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "pages/display/displayarrangement.h"
#include "ui/event.h"
#include "ui/window.h"

using namespace cutefish::ui;
using cutefish::display::OutputModel;
using settings::DisplayArrangement;

namespace {

struct DisplayArrangementTest : ::testing::Test
{
    void SetUp() override
    {
        window.setScale(1.5);
        window.resize({500, 180});
        auto view = std::make_unique<DisplayArrangement>();
        arrangement = view.get();
        // A laptop with a monitor twice its width on its right.
        arrangement->setDisplays({{0, "Built-in Display", {0, 0}, {1000, 600}, "2000 × 1200", true},
                                  {2, "Monitor", {1000, 0}, {2000, 1200}, "3840 × 2160"}},
                                 0);
        arrangement->onSelected = [this](int row) { selected.push_back(row); };
        arrangement->onMoved = [this](int row, OutputModel::Point position) {
            moved.push_back(row);
            positions.push_back(position);
        };
        window.setContentView(std::move(view));
        window.show();
        window.grab();
    }

    void drag(PointF from, PointF to)
    {
        arrangement->pointerPress({.position = from});
        arrangement->pointerMove({.position = to});
        arrangement->pointerRelease({.position = to});
    }

    Window window;
    DisplayArrangement* arrangement = nullptr;
    std::vector<int> selected;
    std::vector<int> moved;
    std::vector<OutputModel::Point> positions;
};

} // namespace

TEST_F(DisplayArrangementTest, ClickChoosesWithoutMoving)
{
    // 3000 × 1200 fit into 476 × 156: 0.13 per pixel, centred.
    drag({250, 90}, {251, 90});
    EXPECT_EQ(selected, std::vector<int>{2});
    EXPECT_TRUE(moved.empty());
}

TEST_F(DisplayArrangementTest, DragMovesByTheScale)
{
    // The built-in display, dragged 13 pixels down: 100 logical pixels.
    drag({100, 50}, {100, 63});
    EXPECT_EQ(selected, std::vector<int>{0});
    ASSERT_EQ(moved, std::vector<int>{0});
    EXPECT_EQ(positions.front(), (OutputModel::Point{0, 100}));
}

TEST_F(DisplayArrangementTest, DragSnapsToANearEdge)
{
    // Let go 569 logical pixels down: the bottoms, 31 apart, line up.
    drag({100, 50}, {100, 124});
    ASSERT_EQ(moved, std::vector<int>{0});
    EXPECT_EQ(positions.front(), (OutputModel::Point{0, 600}));
}

TEST_F(DisplayArrangementTest, PressOutsideTheDisplaysDoesNothing)
{
    drag({5, 5}, {50, 50});
    EXPECT_TRUE(selected.empty());
    EXPECT_TRUE(moved.empty());
}
