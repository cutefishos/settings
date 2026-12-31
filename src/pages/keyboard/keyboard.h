// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>
#include <vector>

#include "base/signal.h"
#include "pages/input/compositorservice.h"

namespace settings {

struct KeyboardLayout
{
    // A model id, "layout" or "layout-variant", as xkeyboard-config names them.
    std::string id;
    std::string name;
};

// Every layout and variant in the xkb rules file, sorted by name. Read on
// first use.
const std::vector<KeyboardLayout>& keyboardLayouts();
// Reads a rules file such as /usr/share/X11/xkb/rules/evdev.xml.
std::vector<KeyboardLayout> readKeyboardLayouts(const std::string& path);

const std::vector<KeyboardLayout>& keyboardModels();
std::vector<KeyboardLayout> readKeyboardModels(const std::string& path);
std::string keyboardEntryName(const std::vector<KeyboardLayout>& entries, const std::string& id);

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
    // Older compositors expose only the current layout.
    std::vector<std::string> layouts() const;
    std::string model() const;
    void selectLayout(const std::string& id);
    void addLayout(const std::string& id);
    void removeLayout(const std::string& id);
    void selectModel(const std::string& id);
    bool selectionFailed() const { return m_selectionFailed; }

    // "pc", or "command" for the key next to the space bar working as Command.
    std::string shortcutConvention() const;
    void setShortcutConvention(const std::string& convention);

    cutefish::base::Signal<>& changed() { return m_service.changed; }

private:
    void change(const std::string& method, const std::string& id);
    CompositorService m_service;
    bool m_selectionFailed = false;
};

} // namespace settings
