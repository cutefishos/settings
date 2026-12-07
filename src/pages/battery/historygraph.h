// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ui/path.h"
#include "ui/view.h"

namespace cutefish::ui {
class Animation;
class Label;
}

namespace settings {

// Plots history samples over the `duration` seconds up to `end` as a smooth
// curve, coloured by whether the computer was plugged in, with a legend, a
// value axis on the right and a time axis below. The pointer reads the curve
// off: a marker on it, and the value and time in place of the legend.
class HistoryGraph : public cutefish::ui::View
{
public:
    struct Point
    {
        // Unix seconds.
        double time = 0;
        double value = 0;
        // UPower's device state when the sample was taken.
        uint32_t state = 0;
    };

    HistoryGraph();
    ~HistoryGraph() override;

    void setPoints(std::vector<Point> points);
    // Unix seconds at the right edge.
    void setEnd(double end);
    // Seconds; a change draws the curve in again.
    void setDuration(double duration);

protected:
    void layout() override;
    void paint(cutefish::ui::Painter& painter) override;
    void hoverMove(const cutefish::ui::PointerEvent& event) override;
    void hoverChanged() override;

private:
    class Legend;
    class Readout;

    struct Curve
    {
        std::vector<double> xs;
        std::vector<double> ys;
        std::vector<double> tangents;
        std::vector<uint32_t> states;
        cutefish::ui::Path batteryLine;
        cutefish::ui::Path powerLine;
        cutefish::ui::Path batteryArea;
        cutefish::ui::Path powerArea;
    };

    struct ProbePoint
    {
        double x = 0;
        double y = 0;
        uint32_t state = 0;
    };

    struct Ticks
    {
        double step = 0;
        double first = 0;
        int count = 0;
    };

    void dataChanged();
    void buildCurve();
    Ticks computeTicks() const;
    std::optional<ProbePoint> pointAt(double x) const;
    double xFor(double time) const;
    double yFor(double value) const;
    void startReveal();
    void setHoverX(std::optional<double> x);
    cutefish::ui::Color batteryColor() const;
    double labelFontSize() const;
    cutefish::ui::Label* addAxisLabel();

    std::vector<Point> m_points;
    double m_end = 0;
    double m_duration = 86400;

    Curve m_curve;
    bool m_curveDirty = true;
    double m_reveal = 0;
    std::unique_ptr<cutefish::ui::Animation> m_revealAnimation;

    // Where the plot sits in the graph, from the last layout.
    cutefish::ui::RectF m_plot;
    double m_headerHeight = 0;
    double m_textBaseline = 0;
    Ticks m_ticks;

    std::optional<double> m_hoverX;
    std::optional<ProbePoint> m_probe;

    Legend* m_legend;
    cutefish::ui::View* m_plotArea;
    Readout* m_readout;
    std::vector<cutefish::ui::Label*> m_valueLabels;
    std::vector<cutefish::ui::Label*> m_tickLabels;
    // For measuring only, never shown.
    cutefish::ui::Label* m_digits;
    cutefish::ui::Label* m_maximumLabel;
    cutefish::ui::Label* m_timeLabel;
    cutefish::ui::Label* m_dayLabel;
};

} // namespace settings
