// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <vector>

#include "cutefish/display/output_model.h"
#include "ui/view.h"
#include "widgets/formdialog.h"

namespace settings {

class DisplayMap : public cutefish::ui::View
{
public:
    using Model = cutefish::display::OutputModel;
    explicit DisplayMap(const Model& model, bool editable = false);

    void refresh(int selected);
    int screenCount() const { return int(m_rows.size()); }
    const std::vector<Model::Point>& positions() const { return m_positions; }

    std::function<void(int)> onSelected;

protected:
    void layout() override;
    void paint(cutefish::ui::Painter& painter) override;

private:
    class Tile;
    void select(int row);
    void moveToEdge(uint32_t key);
    void drag(int row, cutefish::ui::PointF delta, bool finished);
    cutefish::ui::RectF frame(int row, Model::Point position) const;

    const Model& m_model;
    bool m_editable;
    std::vector<int> m_rows;
    std::vector<Tile*> m_tiles;
    std::vector<Model::Point> m_positions;
    int m_selected = -1;
    double m_scale = 1;
    cutefish::ui::PointF m_origin;
    cutefish::ui::PointF m_delta;
    std::vector<Model::Point> m_preview;
};

class ArrangeDialog : public FormDialog
{
public:
    ArrangeDialog(SettingsWindow& parent, DisplayMap::Model& model, int selected);
    bool matches(const DisplayMap::Model& model) const;

private:
    struct Screen
    {
        std::string id;
        DisplayMap::Model::Point position;
        DisplayMap::Model::Size size;
        bool primary;
        bool active;

        bool operator==(const Screen&) const = default;
    };

    static std::vector<Screen> screens(const DisplayMap::Model& model);
    std::vector<Screen> m_screens;
};

} // namespace settings
