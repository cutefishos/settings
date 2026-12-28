// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <optional>
#include <string>
#include <vector>

#include "base/signal.h"
#include "pages/input/compositorservice.h"

namespace settings {

struct KeyboardLayout
{
    // "layout" or "layout-variant", as xkeyboard-config names them.
    std::string id;
    std::string name;
};

// Every layout and variant in the xkb rules file, sorted by name. Read on
// first use.
const std::vector<KeyboardLayout>& keyboardLayouts();
// Reads a rules file such as /usr/share/X11/xkb/rules/evdev.xml.
std::vector<KeyboardLayout> readKeyboardLayouts(const std::string& path);

// Client of the compositor's org.cutefish.Keyboard1 service.
class Keyboard
{
public:
    Keyboard();

    bool isAvailable() const { return m_service.isAvailable(); }

    bool repeatEnabled() const;
    void setRepeatEnabled(bool enabled);
    int repeatDelay() const;
    void setRepeatDelay(int milliseconds);
    int repeatInterval() const;
    void setRepeatInterval(int milliseconds);

    std::string layout() const;
    static constexpr size_t maxLayouts = 4;
    std::vector<std::string> layouts() const;
    static std::string layoutName(const std::string& id);
    bool supportsLayouts() const;
    std::string layoutSwitch() const;
    void toggleLayout(const std::string& id);
    void setLayoutSwitch(const std::string& shortcut);
    bool layoutError() const { return m_layoutError; }

    // "pc", or "command" for the key next to the space bar working as Command.
    std::string shortcutConvention() const;
    void setShortcutConvention(const std::string& convention);

    cutefish::base::Signal<>& changed() { return m_service.changed; }

private:
    void applyLayouts(const std::vector<std::string>& ids, const std::string& shortcut);
    CompositorService m_service;
    struct Selection {
        std::string layouts;
        std::string shortcut;
    };
    std::optional<Selection> m_pending;
    uint64_t m_revision = 0;
    cutefish::base::Subscription m_reloaded;
    bool m_layoutError = false;
};

} // namespace settings
