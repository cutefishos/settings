// SPDX-FileCopyrightText: 2026 chengzhi23 <thanhtranngoc2211@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/storage/usagebar.h"

#include <algorithm>
#include <cmath>

#include "ui/color_provider.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "widgets/metrics.h"

using namespace cutefish::ui;

namespace settings {

static constexpr double kBarHeight = 16;
static constexpr double kDot = 8;
// Between a dot and its name, and after a name before the next dot.
static constexpr double kDotSpacing = metrics::xs + metrics::xxs;
static constexpr double kEntrySpacing = metrics::l;
static constexpr double kLineSpacing = metrics::xs;

static Color trackColor()
{
    return color(ColorId::SliderTrack);
}

void UsageBar::setSegments(std::vector<Segment> segments)
{
    m_segments = std::move(segments);
    requestPaint();
}

SizeF UsageBar::sizeHint() const
{
    return {0, kBarHeight};
}

void UsageBar::paint(Painter& painter)
{
    const RectF bar = localRect();
    painter.save();
    painter.clipRoundedRect(bar, bar.height / 2);
    painter.fillRect(bar, trackColor());
    // Each edge from the running total, so the segments meet without gaps or
    // overlaps however their widths round.
    double fraction = 0;
    for (const Segment& segment : m_segments) {
        const double start = bar.x + bar.width * fraction;
        fraction = std::min(1.0, fraction + std::max(0.0, segment.fraction));
        const double end = bar.x + bar.width * fraction;
        if (end > start)
            painter.fillRect({start, bar.y, end - start, bar.height}, segment.color);
    }
    painter.restore();
}

void UsageLegend::setEntries(std::vector<Entry> entries)
{
    m_entries = std::move(entries);
    while (m_labels.size() < m_entries.size())
        m_labels.push_back(addChild<Label>());
    const double fontSize = metrics::points(std::max(Theme::current().fontPointSize - 1, 7.0));
    for (size_t i = 0; i < m_labels.size(); ++i) {
        const bool shown = i < m_entries.size();
        m_labels[i]->setVisible(shown);
        if (!shown)
            continue;
        m_labels[i]->setText(m_entries[i].text);
        m_labels[i]->setFontSize(fontSize);
        m_labels[i]->setName("storage:legend");
    }
    requestLayout();
    requestPaint();
}

double UsageLegend::lineHeight() const
{
    double height = kDot;
    for (size_t i = 0; i < m_entries.size(); ++i)
        height = std::max(height, std::ceil(m_labels[i]->sizeHint().height));
    return height;
}

std::vector<RectF> UsageLegend::place(double width) const
{
    std::vector<RectF> dots;
    const double line = lineHeight();
    double x = 0;
    double y = 0;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        const double entryWidth = kDot + kDotSpacing + std::ceil(m_labels[i]->sizeHint().width);
        if (x > 0 && x + entryWidth > width) {
            x = 0;
            y += line + kLineSpacing;
        }
        dots.push_back({x, y + std::round((line - kDot) / 2), kDot, kDot});
        x += entryWidth + kEntrySpacing;
    }
    return dots;
}

SizeF UsageLegend::sizeHint() const
{
    return {0, heightForWidth(1e6)};
}

double UsageLegend::heightForWidth(double width) const
{
    const std::vector<RectF> dots = place(width);
    if (dots.empty())
        return 0;
    const double line = lineHeight();
    return dots.back().y - std::round((line - kDot) / 2) + line;
}

void UsageLegend::layout()
{
    m_dots = place(geometry().width);
    const double line = lineHeight();
    const Color secondary = Theme::current().disabledText;
    for (size_t i = 0; i < m_dots.size(); ++i) {
        m_labels[i]->setColor(secondary);
        const double top = m_dots[i].y - std::round((line - kDot) / 2);
        const SizeF text = m_labels[i]->sizeHint();
        m_labels[i]->setGeometry({m_dots[i].x + kDot + kDotSpacing, top + std::round((line - text.height) / 2),
                                  std::ceil(text.width), text.height});
    }
}

void UsageLegend::paint(Painter& painter)
{
    for (size_t i = 0; i < m_dots.size() && i < m_entries.size(); ++i)
        painter.drawRoundedRect(m_dots[i], {.radius = kDot / 2}, m_entries[i].color.value_or(trackColor()));
}

} // namespace settings
