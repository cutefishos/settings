// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "base/dbus.h"

namespace settings {

// The dock's settings: read from the shell's file, changed through the dock,
// which owns that file.
class DockSettings
{
public:
    DockSettings();

    int iconSize() const { return m_iconSize; }
    void setIconSize(int size);

    // 0 left, 1 bottom, 2 right.
    int direction() const { return m_direction; }
    void setDirection(int direction);

    // 0 always shown, 1 always hidden, 2 smart hide.
    int visibility() const { return m_visibility; }
    void setVisibility(int visibility);

    // 0 floating, 1 docked.
    int style() const { return m_style; }
    void setStyle(int style);

    double glassTint() const { return m_glassTint; }
    void setGlassTint(double tint);

    bool minimizedArea() const { return m_minimizedArea; }
    void setMinimizedArea(bool enabled);

    // 0 scale effect, 1 genie effect.
    int minimizeEffect() const { return m_minimizeEffect; }
    void setMinimizeEffect(int effect);

    // 0 is off.
    int magnifiedIconSize() const { return m_magnifiedIconSize; }
    void setMagnifiedIconSize(int size);

private:
    cutefish::base::dbus::Proxy m_dock;
    int m_iconSize = 0;
    int m_direction = 0;
    int m_visibility = 0;
    int m_style = 0;
    double m_glassTint = 0.5;
    bool m_minimizedArea = true;
    int m_minimizeEffect = 1;
    int m_magnifiedIconSize = 0;
};

} // namespace settings
