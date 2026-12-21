// SPDX-FileCopyrightText: 2026 OpenAI
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include "cutefish/display/output_model.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"

namespace settings {

class DisplayMap : public cutefish::ui::View
{
    using Model = cutefish::display::OutputModel;
    using Rect = cutefish::ui::RectF;
    using Point = cutefish::ui::PointF;
    using Event = cutefish::ui::PointerEvent;

    struct Tile
    {
        int row;
        Rect bounds;
    };

public:
    cutefish::ui::SizeF sizeHint() const override { return {0, 172}; }
    bool acceptsPointer() const override { return true; }

    std::function<void(int)> onSelected;
    std::function<void(int, Model::Point)> onMoved;

    bool refresh(const Model& model, int selected)
    {
        m_pressed = -1;
        m_selected = selected;
        m_tiles.clear();
        for (auto* label : m_labels)
            label->setVisible(false);

        const auto requests = model.requests();
        for (int row = 0; row < model.count(); ++row) {
            if (!model.isEnabled(row) || model.replicationSourceIndex(row) > 0)
                continue;
            const auto id = model.id(row);
            const auto it = std::find_if(requests.begin(), requests.end(),
                                         [&](const auto& request) { return request.id == id; });
            if (it == requests.end() || it->mode.width <= 0 || it->mode.height <= 0 || !it->scale120)
                continue;

            const auto position = model.position(row);
            Rect bounds{double(position.x), double(position.y), std::round(it->mode.width * 120.0 / it->scale120),
                        std::round(it->mode.height * 120.0 / it->scale120)};
            if (model.rotation(row) == Model::Left || model.rotation(row) == Model::Right)
                std::swap(bounds.width, bounds.height);
            m_tiles.push_back({row, bounds});
            if (m_labels.size() < m_tiles.size())
                m_labels.push_back(addChild<cutefish::ui::Label>());
            auto* label = m_labels[m_tiles.size() - 1];
            label->setText(std::to_string(row + 1));
            label->setName("display:monitor:" + std::to_string(row + 1));
            label->setColor(cutefish::ui::Color::rgb(0xffffff));
        }
        requestLayout();
        requestPaint();
        return m_tiles.size() > 1;
    }

private:
    Rect project(Rect rect) const
    {
        return {m_origin.x + rect.x * m_scale, m_origin.y + rect.y * m_scale,
                rect.width * m_scale, rect.height * m_scale};
    }

protected:
    void layout() override
    {
        if (m_tiles.empty())
            return;
        const Rect first = m_pressed == 0 ? m_target : m_tiles.front().bounds;
        double left = first.x, top = first.y, right = first.right(), bottom = first.bottom();
        for (int i = 1; i < int(m_tiles.size()); ++i) {
            const Rect box = i == m_pressed ? m_target : m_tiles[i].bounds;
            left = std::min(left, box.x);
            top = std::min(top, box.y);
            right = std::max(right, box.right());
            bottom = std::max(bottom, box.bottom());
        }
        m_scale = std::max(0.001, std::min((geometry().width - 48) / (right - left),
                                           (geometry().height - 40) / (bottom - top)));
        m_origin = {(geometry().width - (left + right) * m_scale) / 2,
                    (geometry().height - (top + bottom) * m_scale) / 2};
        for (size_t i = 0; i < m_tiles.size(); ++i) {
            auto* label = m_labels[i];
            const auto size = label->sizeHint();
            const Rect box = project(int(i) == m_pressed ? m_target : m_tiles[i].bounds);
            label->setVisible(box.width > size.width + 16 && box.height > size.height + 20);
            label->setGeometry({box.x + (box.width - size.width) / 2, box.y + (box.height - size.height) / 2,
                                size.width, size.height});
        }
    }

    void paint(cutefish::ui::Painter& painter) override
    {
        using namespace cutefish::ui;
        const auto& theme = Theme::current();
        painter.save();
        painter.clip(localRect());
        for (int i = 0; i < int(m_tiles.size()); ++i) {
            const auto& tile = m_tiles[i];
            const bool selected = tile.row == m_selected || i == m_pressed;
            const Rect box = project(i == m_pressed ? m_target : tile.bounds);
            if (box.width < 12 || box.height < 12)
                continue;
            const Rect frame = box.shrunk(Margins::all(2));
            painter.drawRoundedRect(frame, {9}, selected ? theme.highlight : theme.text.withAlpha(0.25));
            const Rect screen = frame.shrunk(Margins::all(3));
            const Color sky = selected ? Color::rgb(0x36bde8) : Color::rgb(0x7795b6);
            const Color base = selected ? Color::rgb(0x4432ac) : Color::rgb(0x384668);
            painter.fillRoundedRect(screen, 6, LinearGradient::vertical(screen, sky, base));
        }
        painter.restore();
    }

    void pointerPress(const Event& event) override
    {
        if (event.button != cutefish::ui::MouseButton::Left)
            return;
        for (int i = int(m_tiles.size()) - 1; i >= 0; --i) {
            if (project(m_tiles[i].bounds).contains(event.position)) {
                m_pressed = i;
                m_start = event.position;
                m_dragScale = m_scale;
                m_target = m_tiles[i].bounds;
                requestPaint();
                return;
            }
        }
    }

    void pointerMove(const Event& event) override
    {
        if (m_pressed < 0)
            return;
        const Rect original = m_tiles[m_pressed].bounds;
        const double dx = event.position.x - m_start.x;
        const double dy = event.position.y - m_start.y;
        if (std::hypot(dx, dy) < 12 || !localRect().contains(event.position))
            m_target = original;
        else
            snap(original, original.x + dx / m_dragScale, original.y + dy / m_dragScale);
        requestLayout();
        requestPaint();
    }

private:
    void snap(Rect moving, double x, double y)
    {
        const Rect previous = m_target;
        double best = INFINITY;
        auto consider = [&](double left, double top, bool sameEdge) {
            moving.x = left;
            moving.y = top;
            for (const auto& tile : m_tiles) {
                const Rect other = tile.bounds;
                if (tile.row != m_tiles[m_pressed].row && left < other.right() && moving.right() > other.x
                    && top < other.bottom() && moving.bottom() > other.y)
                    return;
            }
            // Keep the current edge until another is clearly closer.
            const double distance = std::hypot(left - x, top - y) * m_dragScale + (sameEdge ? 0 : 14);
            if (distance < best) {
                best = distance;
                m_target = moving;
            }
        };
        auto align = [&](double value, double start, double length, double size) {
            const double overlap = std::min(length, size) / 4;
            double result = std::clamp(std::round(value), start - size + overlap, start + length - overlap);
            for (double fraction : {0.0, 0.5, 1.0}) {
                const double line = std::round(start + fraction * (length - size));
                if (std::abs(value - line) * m_dragScale < 10)
                    return line;
            }
            return std::round(result);
        };
        for (const auto& tile : m_tiles) {
            if (tile.row == m_tiles[m_pressed].row)
                continue;
            const Rect other = tile.bounds;
            const double horizontal = align(x, other.x, other.width, moving.width);
            const double vertical = align(y, other.y, other.height, moving.height);
            consider(other.right(), vertical, previous.x == other.right());
            consider(other.x - moving.width, vertical, previous.right() == other.x);
            consider(horizontal, other.bottom(), previous.y == other.bottom());
            consider(horizontal, other.y - moving.height, previous.bottom() == other.y);
        }
    }

protected:
    void pointerRelease(const Event& event) override
    {
        if (m_pressed < 0)
            return;
        pointerMove(event);
        const Tile tile = m_tiles[m_pressed];
        const Rect target = m_target;
        m_pressed = -1;
        if (!localRect().contains(event.position))
            return;
        onSelected(tile.row);
        if (target.x != tile.bounds.x || target.y != tile.bounds.y)
            onMoved(tile.row, {int(target.x), int(target.y)});
    }

private:
    std::vector<Tile> m_tiles;
    std::vector<cutefish::ui::Label*> m_labels;
    int m_selected = -1;
    int m_pressed = -1;
    Point m_start;
    Point m_origin;
    Rect m_target;
    double m_scale = 1;
    double m_dragScale = 1;
};

} // namespace settings
