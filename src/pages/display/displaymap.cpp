// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/display/displaymap.h"

#include <algorithm>
#include <cmath>

#include "base/i18n.h"
#include "ui/cell_layout.h"
#include "ui/dialog_window.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"

using namespace cutefish::ui;
using cutefish::i18n::tr;

namespace settings {

class DisplayMap::Tile : public View
{
public:
    Tile(DisplayMap& map, int row)
        : m_map(map)
        , m_row(row)
    {
        setName("display:screen:" + std::to_string(row));
        setTracksHover(true);
        setCursorShape(map.m_editable ? CursorShape::Grab : CursorShape::Pointer);
        m_title = addChild<Label>();
        m_title->setWeight(500);
        m_title->setElide(Label::Elide::Middle);
        m_title->setTextAlignment(Label::TextAlignment::Center);
        m_title->setVerticallyCentered(true);
    }

    void update()
    {
        const bool selected = m_map.m_selected == m_row;
        std::string name = m_map.m_model.name(m_row);
        if (name.empty())
            name = tr("Screen");
        setToolTip(name);
        m_title->setText(name);
        m_title->setColor(selected ? ColorId::HighlightedText : ColorId::Text);
        requestPaint();
    }

    bool acceptsPointer() const override { return true; }
    bool acceptsFocus() const override { return true; }

protected:
    void layout() override
    {
        const double width = geometry().width;
        const double height = geometry().height;
        const double padding = std::min(8.0, width / 8);
        m_title->setVisible(height >= 20);
        m_title->setFontSize(width >= 128 ? 13 : 12);
        m_title->setGeometry({padding, 0, width - 2 * padding, height});
    }

    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const bool selected = m_map.m_selected == m_row;
        const RectF box = localRect();
        const double radius = std::min({theme.smallRadius, box.width / 4, box.height / 4});
        const Color fill = selected ? theme.highlight : theme.text.withAlpha(isHovered() ? 0.16 : 0.09);
        const Color border = hasVisibleFocus() ? theme.highlight : theme.text.withAlpha(0.14);
        painter.drawRoundedRect(box, {radius, 0, themeCorners()}, fill, hasVisibleFocus() ? 2 : 1 / painter.scale(),
                                border);
    }

    void hoverChanged() override { requestPaint(); }

    void pointerPress(const PointerEvent& event) override
    {
        if (event.button != MouseButton::Left)
            return;
        setFocus(FocusReason::Mouse);
        m_map.select(m_row);
        if (m_map.m_editable) {
            m_pressed = true;
            m_start = mapToWindow(event.position);
            setCursorShape(CursorShape::Grabbing);
        }
    }

    void pointerMove(const PointerEvent& event) override
    {
        if (m_pressed)
            m_map.drag(m_row, mapToWindow(event.position) - m_start, false);
    }

    void pointerRelease(const PointerEvent& event) override
    {
        if (!m_pressed || event.button != MouseButton::Left)
            return;
        m_pressed = false;
        setCursorShape(CursorShape::Grab);
        m_map.drag(m_row, mapToWindow(event.position) - m_start, true);
    }

    bool keyPress(const KeyEvent& event) override
    {
        if (event.modifiers != NoModifier || m_pressed)
            return false;
        if (m_map.m_editable && (event.key == key::Left || event.key == key::Right
                                 || event.key == key::Up || event.key == key::Down)) {
            m_map.select(m_row);
            m_map.moveToEdge(event.key);
            return true;
        }
        if (event.key != key::Space && event.key != key::Return)
            return false;
        m_map.select(m_row);
        return true;
    }

private:
    DisplayMap& m_map;
    int m_row;
    Label* m_title;
    bool m_pressed = false;
    PointF m_start;
};

DisplayMap::DisplayMap(const Model& model, bool editable)
    : m_model(model)
    , m_editable(editable)
{
    setName("display:map");
    setLayoutHints({.fillWidth = true, .preferredHeight = editable ? 308.0 : 144.0});
    setClipsChildren(true);
    if (editable)
        setChildClipRadius(Theme::current().bigRadius);
}

void DisplayMap::refresh(int selected)
{
    while (int(m_tiles.size()) < m_model.count())
        m_tiles.push_back(addChild<Tile>(*this, int(m_tiles.size())));
    m_rows.clear();
    m_positions.clear();
    for (int row = 0; row < int(m_tiles.size()); ++row) {
        const bool visible = m_model.isEnabled(row) && !m_model.replicationSourceIndex(row);
        m_tiles[row]->setVisible(visible);
        if (visible)
            m_rows.push_back(row);
        if (row < m_model.count())
            m_positions.push_back(m_model.position(row));
    }
    if (m_editable && !m_rows.empty() && std::find(m_rows.begin(), m_rows.end(), selected) == m_rows.end())
        selected = m_rows.front();
    m_selected = selected;
    for (int row : m_rows)
        m_tiles[row]->update();
    requestLayout();
}

void DisplayMap::select(int row)
{
    if (!m_preview.empty())
        return;
    m_selected = row;
    for (int index : m_rows)
        m_tiles[index]->update();
    if (onSelected)
        onSelected(row);
}

RectF DisplayMap::frame(int row, Model::Point position) const
{
    const auto size = m_model.logicalSize(row);
    const double width = size.width * m_scale;
    const double height = size.height * m_scale;
    const double inset = std::min({2.0, width / 8, height / 8});
    return {m_origin.x + position.x * m_scale + inset, m_origin.y + position.y * m_scale + inset,
            width - 2 * inset, height - 2 * inset};
}

void DisplayMap::layout()
{
    if (m_rows.empty())
        return;
    int left = m_positions[m_rows.front()].x;
    int top = m_positions[m_rows.front()].y;
    int right = left + 1;
    int bottom = top + 1;
    for (int row : m_rows) {
        const auto size = m_model.logicalSize(row);
        const auto position = m_positions[row];
        left = std::min(left, position.x);
        top = std::min(top, position.y);
        right = std::max(right, position.x + size.width);
        bottom = std::max(bottom, position.y + size.height);
    }
    const double width = geometry().width;
    const double height = geometry().height;
    const double usableWidth = m_editable ? width * 0.66 : width - 16;
    const double usableHeight = m_editable ? height - 48 : height - 16;
    m_scale = std::min(std::max(1.0, usableWidth) / (right - left),
                       std::max(1.0, usableHeight) / (bottom - top));
    m_origin = {(width - (left + right) * m_scale) / 2, (height - (top + bottom) * m_scale) / 2};
    // Pan only when a dragged tile reaches the margin, keeping the drag scale fixed.
    if (!m_preview.empty()) {
        const RectF moving = frame(m_selected, m_positions[m_selected]);
        const RectF area = localRect().shrunk(Margins::all(12));
        const auto shift = [](double start, double end, double low, double high) {
            return std::max(0.0, low - start) - std::max(0.0, end - high);
        };
        double dx = shift(moving.x + m_delta.x, moving.right() + m_delta.x, area.x, area.right());
        double dy = shift(moving.y + m_delta.y, moving.bottom() + m_delta.y, area.y, area.bottom());
        for (int row : m_rows) {
            if (row == m_selected)
                continue;
            const RectF fixed = frame(row, m_preview[row]);
            dx = std::clamp(dx, std::min(0.0, area.x - fixed.x), std::max(0.0, area.right() - fixed.right()));
            dy = std::clamp(dy, std::min(0.0, area.y - fixed.y), std::max(0.0, area.bottom() - fixed.bottom()));
        }
        m_origin += PointF{dx, dy};
    }
    for (int row : m_rows) {
        const bool preview = !m_preview.empty() && row != m_selected;
        RectF box = frame(row, preview ? m_preview[row] : m_positions[row]);
        if (row == m_selected) {
            box.x += m_delta.x;
            box.y += m_delta.y;
        }
        m_tiles[row]->setGeometry(box);
    }
}

void DisplayMap::paint(Painter& painter)
{
    if (!m_editable)
        return;
    const Theme& theme = Theme::current();
    painter.drawRoundedRect(localRect(), {theme.bigRadius, 0, themeCorners()}, theme.secondBackground);
    if (m_preview.empty())
        return;
    painter.save();
    painter.clipRoundedRect(localRect(), theme.bigRadius, themeCorners());
    const auto target = m_preview[m_selected];
    painter.drawRoundedRect(frame(m_selected, target), {theme.smallRadius, 0, themeCorners()},
                            theme.highlight.withAlpha(0.15), 2, theme.highlight);
    painter.restore();
}

void DisplayMap::drag(int row, PointF delta, bool finished)
{
    constexpr double snapDistance = 10;
    const bool moved = std::hypot(delta.x, delta.y) >= 4;
    if (moved) {
        auto draft = m_positions;
        draft[row].x += int(std::round(delta.x / m_scale));
        draft[row].y += int(std::round(delta.y / m_scale));
        m_preview = m_model.snapPositions(draft, row, int(std::round(snapDistance / m_scale)));
    }
    if (!moved || finished) {
        if (moved && !m_preview.empty())
            m_positions = m_preview;
        m_delta = {};
        m_preview.clear();
    } else if (!m_preview.empty()) {
        // Keep the stationary anchor in place until the drop recenters the map.
        int anchor = m_rows.front() == row ? m_rows[1] : m_rows.front();
        for (int index : m_rows) {
            if (index != row && m_model.isPrimary(index))
                anchor = index;
        }
        const int dx = m_positions[anchor].x - m_preview[anchor].x;
        const int dy = m_positions[anchor].y - m_preview[anchor].y;
        for (int index : m_rows) {
            m_preview[index].x += dx;
            m_preview[index].y += dy;
        }
        const PointF target = frame(row, m_preview[row]).topLeft() - frame(row, m_positions[row]).topLeft();
        m_delta.x = std::abs(target.x - delta.x) <= snapDistance ? target.x : delta.x;
        m_delta.y = std::abs(target.y - delta.y) <= snapDistance ? target.y : delta.y;
        raiseChild(m_tiles[row]);
    }
    m_tiles[row]->setOpacity(m_preview.empty() ? 1 : 0.85);
    requestLayout();
    requestPaint();
}

void DisplayMap::moveToEdge(uint32_t keyCode)
{
    if (m_rows.size() < 2 || !m_preview.empty())
        return;
    const auto snap = keyCode == key::Left ? Model::Snap::Left
                      : keyCode == key::Up ? Model::Snap::Top
                      : keyCode == key::Down ? Model::Snap::Bottom
                                             : Model::Snap::Right;
    m_positions = m_model.snapPositions(m_positions, m_selected, 0, snap);
    requestLayout();
    requestPaint();
}

ArrangeDialog::ArrangeDialog(SettingsWindow& parent, DisplayMap::Model& model, int selected)
    : FormDialog(parent, tr("Arrange Displays"), 540)
    , m_screens(screens(model))
{
    auto* hint = content()->addChild<Label>(tr("Drag the displays to match their positions on your desk."));
    hint->setWrap(true);
    hint->setLayoutHints({.fillWidth = true});

    auto* map = content()->addChild<DisplayMap>(model, true);
    map->refresh(selected);

    auto* buttons = addButtonRow();
    auto* cancel = buttons->addChild<DialogButton>(tr("Cancel"));
    cancel->onClicked = [this] { close(); };
    auto* done = buttons->addChild<DialogButton>(tr("Done"), true);
    done->onClicked = [this, map, &model] {
        const auto positions = map->positions();
        close();
        model.setPositions(positions);
    };
}

std::vector<ArrangeDialog::Screen> ArrangeDialog::screens(const DisplayMap::Model& model)
{
    std::vector<Screen> screens;
    for (int row = 0; row < model.count(); ++row)
        screens.push_back({model.id(row), model.position(row), model.logicalSize(row), model.isPrimary(row),
                           model.isEnabled(row) && !model.replicationSourceIndex(row)});
    return screens;
}

bool ArrangeDialog::matches(const DisplayMap::Model& model) const
{
    return m_screens == screens(model);
}

} // namespace settings
