// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "ui/label.h"
#include "ui/segmented_control.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"

namespace settings {

// A segmented control over the right half of the row, as a SliderRow puts its
// slider, or under the label across the row once half the row leaves its
// labels too little room.
class SegmentedRow : public ListRow
{
public:
    SegmentedRow(std::string text, std::vector<std::string> items)
        : ListRow(std::move(text))
    {
        setInteractive(false);
        setMinimumRowHeight(kTallRowHeight);
        m_control = addChild<cutefish::ui::SegmentedControl>(std::move(items));
        m_control->setContentHeight(32);
    }

    cutefish::ui::SegmentedControl* control() const { return m_control; }

    double heightForWidth(double width) const override
    {
        const double content = contentWidth(width);
        if (isStacked(content))
            return labelRowHeight(content, metrics::rowHeight) + m_control->sizeHint().height
                   + metrics::cardVerticalPadding;
        return labelRowHeight(content - inlineWidth(content) - metrics::rowSpacing, kTallRowHeight);
    }

protected:
    void layout() override
    {
        const double content = contentWidth(geometry().width);
        const bool stacked = isStacked(content);
        const double width = stacked ? content : inlineWidth(content);
        cutefish::ui::LayoutHints hints = label()->layoutHints();
        hints.margins.right = stacked ? 0 : width + metrics::rowSpacing;
        if (!(hints.margins == label()->layoutHints().margins))
            label()->setLayoutHints(hints);
        if (stacked != m_stacked) {
            m_stacked = stacked;
            setMinimumRowHeight(stacked ? metrics::rowHeight : kTallRowHeight);
        }
        ListRow::layout();

        const double height = m_control->sizeHint().height;
        const double row = rowHeight();
        const double x = metrics::cardHorizontalPadding + content - width;
        const double y = stacked ? row : std::round((row - height) / 2);
        m_control->setGeometry({x, y, width, height});
    }

private:
    static constexpr double kTallRowHeight = 64;
    static constexpr double kSegmentPadding = 8;

    static double contentWidth(double width) { return std::max(0.0, width - 2 * metrics::cardHorizontalPadding); }
    static double inlineWidth(double content) { return std::round(content / 2); }

    // The buttons share the width equally, so each needs the widest label.
    bool isStacked(double content) const
    {
        double widest = 0;
        for (size_t i = 0; i < m_control->count(); ++i)
            widest = std::max(widest, m_control->implicitItemWidth(i));
        return m_control->count() * (widest + 2 * kSegmentPadding) + 2 * m_control->padding() > inlineWidth(content);
    }

    double labelRowHeight(double labelWidth, double minimum) const
    {
        return std::max(minimum, label()->heightForWidth(std::max(0.0, labelWidth)) + metrics::cardVerticalPadding);
    }

    cutefish::ui::SegmentedControl* m_control;
    bool m_stacked = false;
};

} // namespace settings
