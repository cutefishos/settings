// SPDX-FileCopyrightText: 2026 Melvin Couwez <301110918+Melvin-Cwz@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <string>
#include <vector>

#include "cutefish/display/output_model.h"
#include "ui/view.h"

namespace cutefish::ui {
class Label;
}

namespace settings {

// The extended displays drawn to scale, dragged into place with the pointer.
class DisplayArrangement : public cutefish::ui::View
{
public:
    struct Display
    {
        // The output model's row.
        int row = 0;
        std::string name;
        cutefish::display::OutputModel::Point position;
        cutefish::display::OutputModel::Size size;
        // Under the name, such as "1920 × 1080".
        std::string resolution;
        // Drawn with the menu bar along its top.
        bool primary = false;
    };

    void setDisplays(std::vector<Display> displays, int currentRow);

    // On press, so a display is chosen even when it is not moved.
    std::function<void(int row)> onSelected;
    std::function<void(int row, cutefish::display::OutputModel::Point position)> onMoved;

    cutefish::ui::SizeF sizeHint() const override;
    bool acceptsPointer() const override { return true; }
    cutefish::ui::CursorShape cursorShape() const override;

    void pointerPress(const cutefish::ui::PointerEvent& event) override;
    void pointerMove(const cutefish::ui::PointerEvent& event) override;
    void pointerRelease(const cutefish::ui::PointerEvent& event) override;

protected:
    void layout() override;
    void paint(cutefish::ui::Painter& painter) override;

private:
    // Where the display shows, its drag included.
    cutefish::ui::RectF tileRect(int index) const;
    int tileAt(cutefish::ui::PointF point) const;
    // Where the drag puts the dragged display, drawn to the edges near it.
    cutefish::display::OutputModel::Point draggedPosition() const;

    std::vector<Display> m_displays;
    std::vector<cutefish::ui::Label*> m_labels;
    std::vector<cutefish::ui::Label*> m_resolutions;
    int m_currentRow = -1;
    // Logical pixels per pixel of the view, and where the layout's corner lands.
    double m_scale = 1;
    cutefish::ui::PointF m_origin;
    cutefish::display::OutputModel::Point m_topLeft;
    int m_dragged = -1;
    cutefish::ui::PointF m_pressPoint;
    cutefish::ui::PointF m_dragOffset;
};

} // namespace settings
