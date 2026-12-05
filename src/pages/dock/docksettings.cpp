// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/dock/docksettings.h"

#include <algorithm>
#include <cstdint>

#include "base/paths.h"
#include "base/settings.h"

using namespace cutefish::base;

namespace settings {

DockSettings::DockSettings()
    : m_dock(dbus::Connection::session(), "org.cutefish.Dock", "/Dock", "org.cutefish.Dock")
{
    const Settings shell(paths::cutefishConfig("shell"));
    m_iconSize = int(shell.intValue("Dock/IconSize"));
    m_direction = int(shell.intValue("Dock/Direction"));
    m_visibility = int(shell.intValue("Dock/Visibility"));
    m_style = shell.intValue("Dock/Style", 0) == 1 ? 1 : 0;
    m_glassTint = std::clamp(shell.doubleValue("Dock/GlassTint", 0.5), 0.0, 1.0);
    m_minimizedArea = shell.boolValue("Dock/MinimizedArea", true);
    m_minimizeEffect = shell.intValue("Dock/MinimizeEffect", 1) == 0 ? 0 : 1;
    m_magnifiedIconSize = int(shell.intValue("Dock/MagnifiedIconSize", 0));
}

// Called on every slider move; none of these waits for the dock.
void DockSettings::setIconSize(int size)
{
    if (size == m_iconSize)
        return;
    m_dock.send("setIconSize", int32_t(size));
    m_iconSize = size;
}

void DockSettings::setDirection(int direction)
{
    if (direction == m_direction)
        return;
    m_dock.send("setDirection", int32_t(direction));
    m_direction = direction;
}

void DockSettings::setVisibility(int visibility)
{
    if (visibility == m_visibility)
        return;
    m_dock.send("setVisibility", int32_t(visibility));
    m_visibility = visibility;
}

void DockSettings::setStyle(int style)
{
    style = style == 1 ? 1 : 0;
    if (style == m_style)
        return;
    m_dock.send("setStyle", int32_t(style));
    m_style = style;
}

void DockSettings::setGlassTint(double tint)
{
    tint = std::clamp(tint, 0.0, 1.0);
    if (tint == m_glassTint)
        return;
    m_dock.send("setGlassTint", tint);
    m_glassTint = tint;
}

void DockSettings::setMinimizedArea(bool enabled)
{
    if (enabled == m_minimizedArea)
        return;
    m_dock.send("setMinimizedArea", enabled);
    m_minimizedArea = enabled;
}

void DockSettings::setMinimizeEffect(int effect)
{
    effect = effect == 0 ? 0 : 1;
    if (effect == m_minimizeEffect)
        return;
    m_dock.send("setMinimizeEffect", int32_t(effect));
    m_minimizeEffect = effect;
}

void DockSettings::setMagnifiedIconSize(int size)
{
    if (size == m_magnifiedIconSize)
        return;
    m_dock.send("setMagnifiedIconSize", int32_t(size));
    m_magnifiedIconSize = size;
}

} // namespace settings
