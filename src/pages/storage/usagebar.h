// SPDX-FileCopyrightText: 2026 chengzhi23 <thanhtranngoc2211@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <optional>
#include <string>
#include <vector>

#include "ui/view.h"

namespace cutefish::ui {
class Label;
}

namespace settings {

// A pill split into coloured segments, one per share of a whole, on a track
// that stands for the rest. Without segments it is the track alone.
class UsageBar : public cutefish::ui::View
{
public:
    struct Segment
    {
        // Of the whole, 0 to 1.
        double fraction = 0;
        cutefish::ui::Color color;
    };

    UsageBar() = default;

    void setSegments(std::vector<Segment> segments);

    cutefish::ui::SizeF sizeHint() const override;

protected:
    void paint(cutefish::ui::Painter& painter) override;

private:
    std::vector<Segment> m_segments;
};

// A dot and a name per entry, wrapped onto as many lines as the width needs.
// An entry without a colour shows the track's.
class UsageLegend : public cutefish::ui::View
{
public:
    struct Entry
    {
        std::string text;
        std::optional<cutefish::ui::Color> color;
    };

    UsageLegend() = default;

    void setEntries(std::vector<Entry> entries);

    cutefish::ui::SizeF sizeHint() const override;
    double heightForWidth(double width) const override;

protected:
    void layout() override;
    void paint(cutefish::ui::Painter& painter) override;

private:
    // Each entry's dot rect, its label laid out after it.
    std::vector<cutefish::ui::RectF> place(double width) const;
    double lineHeight() const;

    std::vector<Entry> m_entries;
    std::vector<cutefish::ui::Label*> m_labels;
    std::vector<cutefish::ui::RectF> m_dots;
};

} // namespace settings
