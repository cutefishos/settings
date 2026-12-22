// SPDX-FileCopyrightText: 2026 Melvin Couwez <301110918+Melvin-Cwz@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "displayarrangement.h"

#include <algorithm>
#include <climits>
#include <cmath>

#include "ui/color_id.h"
#include "ui/color_mixer.h"
#include "ui/color_provider.h"
#include "ui/event.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"

using namespace cutefish::ui;
using cutefish::display::OutputModel;

namespace settings {

// A press that moves less than this is a click, not a drag.
static constexpr double kDragThreshold = 3;
// Between the displays, so two that touch still read as two.
static constexpr double kTileGap = 2;
static constexpr double kHeight = 180;
// How near, in pixels of the view, an edge draws the dragged display to it.
static constexpr double kSnapDistance = 8;

void DisplayArrangement::setDisplays(std::vector<Display> displays, int currentRow)
{
    // A display that leaves ends its drag; one that stays keeps it.
    if (m_dragged >= 0) {
        const int row = m_displays[m_dragged].row;
        const auto kept = std::find_if(displays.begin(), displays.end(),
                                       [row](const Display& display) { return display.row == row; });
        m_dragged = kept == displays.end() ? -1 : int(kept - displays.begin());
    }
    m_displays = std::move(displays);
    m_currentRow = currentRow;

    for (std::vector<Label*>* labels : {&m_labels, &m_resolutions}) {
        while (labels->size() > m_displays.size()) {
            takeChild(labels->back());
            labels->pop_back();
        }
        while (labels->size() < m_displays.size()) {
            Label* label = addChild<Label>();
            label->setElide(Label::Elide::Right);
            label->setTextAlignment(Label::TextAlignment::Center);
            labels->push_back(label);
        }
    }
    for (size_t i = 0; i < m_displays.size(); ++i) {
        const bool current = m_displays[i].row == m_currentRow;
        m_labels[i]->setText(m_displays[i].name);
        m_labels[i]->setColor(current ? ColorId::HighlightedText : ColorId::Text);
        m_resolutions[i]->setText(m_displays[i].resolution);
        m_resolutions[i]->setFontSize(Theme::current().smallFontSize());
        m_resolutions[i]->setColor(withAlpha(current ? ColorId::HighlightedText : ColorId::Text, 0.6));
    }
    requestLayout();
    requestPaint();
}

SizeF DisplayArrangement::sizeHint() const
{
    return {0, kHeight};
}

CursorShape DisplayArrangement::cursorShape() const
{
    return m_dragged >= 0 ? CursorShape::Grabbing : CursorShape::Default;
}

void DisplayArrangement::layout()
{
    // The scale comes from where the displays are, not where one is being
    // dragged, so the others hold still under the pointer.
    int left = INT_MAX, top = INT_MAX, right = INT_MIN, bottom = INT_MIN;
    for (const Display& display : m_displays) {
        left = std::min(left, display.position.x);
        top = std::min(top, display.position.y);
        right = std::max(right, display.position.x + display.size.width);
        bottom = std::max(bottom, display.position.y + display.size.height);
    }
    if (m_displays.empty() || right <= left || bottom <= top)
        return;
    const double padding = Theme::current().largeSpacing;
    const double width = std::max(1.0, geometry().width - 2 * padding);
    const double height = std::max(1.0, geometry().height - 2 * padding);
    m_scale = std::min(width / (right - left), height / (bottom - top));
    m_topLeft = {left, top};
    m_origin = {std::round((geometry().width - (right - left) * m_scale) / 2),
                std::round((geometry().height - (bottom - top) * m_scale) / 2)};

    const double margin = Theme::current().smallSpacing;
    for (size_t i = 0; i < m_labels.size(); ++i) {
        const RectF tile = tileRect(int(i));
        const double width = std::max(0.0, tile.width - 2 * margin);
        const double nameHeight = m_labels[i]->preferredSize().height;
        // The resolution goes first when the display is too small for both.
        const bool both = !m_displays[i].resolution.empty()
                          && nameHeight + m_resolutions[i]->preferredSize().height <= tile.height - 2 * margin;
        m_resolutions[i]->setVisible(both);
        const double resolutionHeight = both ? m_resolutions[i]->preferredSize().height : 0;
        const double height = std::min(tile.height, nameHeight + resolutionHeight);
        const double top = std::round(tile.y + (tile.height - height) / 2);
        m_labels[i]->setGeometry({tile.x + margin, top, width, std::min(tile.height, nameHeight)});
        m_resolutions[i]->setGeometry({tile.x + margin, top + nameHeight, width, resolutionHeight});
    }
}

RectF DisplayArrangement::tileRect(int index) const
{
    const Display& display = m_displays[index];
    const OutputModel::Point position = index == m_dragged ? draggedPosition() : display.position;
    RectF rect{m_origin.x + (position.x - m_topLeft.x) * m_scale, m_origin.y + (position.y - m_topLeft.y) * m_scale,
               display.size.width * m_scale, display.size.height * m_scale};
    return {std::round(rect.x + kTileGap / 2), std::round(rect.y + kTileGap / 2), std::round(rect.width - kTileGap),
            std::round(rect.height - kTileGap)};
}

OutputModel::Point DisplayArrangement::draggedPosition() const
{
    const Display& dragged = m_displays[m_dragged];
    OutputModel::Point position{dragged.position.x + int(std::lround(m_dragOffset.x / m_scale)),
                                dragged.position.y + int(std::lround(m_dragOffset.y / m_scale))};
    // Each axis goes to the nearest edge or centre in reach: beside another
    // display, flush with its sides, or centred on it.
    const auto snap = [this](int& value, int length, auto start, auto extent) {
        int best = value;
        double distance = kSnapDistance / m_scale;
        for (int i = 0; i < int(m_displays.size()); ++i) {
            if (i == m_dragged)
                continue;
            const int from = start(m_displays[i]), to = from + extent(m_displays[i]);
            for (int candidate : {to, from - length, from, to - length, from + (to - from - length) / 2}) {
                if (std::abs(candidate - value) < distance) {
                    distance = std::abs(candidate - value);
                    best = candidate;
                }
            }
        }
        value = best;
    };
    snap(position.x, dragged.size.width, [](const Display& d) { return d.position.x; },
         [](const Display& d) { return d.size.width; });
    snap(position.y, dragged.size.height, [](const Display& d) { return d.position.y; },
         [](const Display& d) { return d.size.height; });
    return position;
}

int DisplayArrangement::tileAt(PointF point) const
{
    // The dragged display is drawn last, so it is on top.
    if (m_dragged >= 0 && tileRect(m_dragged).contains(point))
        return m_dragged;
    for (int i = int(m_displays.size()) - 1; i >= 0; --i) {
        if (tileRect(i).contains(point))
            return i;
    }
    return -1;
}

void DisplayArrangement::paint(Painter& painter)
{
    const Theme& theme = Theme::current();
    const ColorProvider& colors = ColorProvider::current();
    std::vector<int> order;
    for (int i = 0; i < int(m_displays.size()); ++i) {
        if (i != m_dragged)
            order.push_back(i);
    }
    if (m_dragged >= 0)
        order.push_back(m_dragged);
    for (int i : order) {
        const bool current = m_displays[i].row == m_currentRow;
        const RectF tile = tileRect(i);
        painter.fillRoundedRect(tile, theme.smallRadius,
                                colors.get(current ? ColorId::Highlight : ColorId::ButtonBackground));
        if (m_displays[i].primary) {
            painter.save();
            painter.clipRoundedRect(tile, theme.smallRadius);
            const double height = std::max(3.0, std::round(tile.height / 16));
            painter.fillRect({tile.x, tile.y, tile.width, height},
                             colors.get(current ? ColorId::HighlightedText : ColorId::Text).withAlpha(0.5));
            painter.restore();
        }
    }
}

void DisplayArrangement::pointerPress(const PointerEvent& event)
{
    const int index = tileAt(event.position);
    if (index < 0)
        return;
    m_dragged = index;
    m_pressPoint = event.position;
    m_dragOffset = {};
    raiseChild(m_labels[index]);
    raiseChild(m_resolutions[index]);
    if (onSelected)
        onSelected(m_displays[index].row);
}

void DisplayArrangement::pointerMove(const PointerEvent& event)
{
    if (m_dragged < 0)
        return;
    m_dragOffset = {event.position.x - m_pressPoint.x, event.position.y - m_pressPoint.y};
    requestLayout();
    requestPaint();
}

void DisplayArrangement::pointerRelease(const PointerEvent& event)
{
    if (m_dragged < 0)
        return;
    pointerMove(event);
    Display& display = m_displays[m_dragged];
    const bool moved = std::hypot(m_dragOffset.x, m_dragOffset.y) >= kDragThreshold;
    const OutputModel::Point position = draggedPosition();
    const int row = display.row;
    // Where it was let go until the compositor answers with where it fits.
    if (moved)
        display.position = position;
    m_dragged = -1;
    m_dragOffset = {};
    requestLayout();
    requestPaint();
    if (moved && onMoved)
        onMoved(row, position);
}

} // namespace settings
