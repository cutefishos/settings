// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <algorithm>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "base/dbus.h"

namespace settings::testing {

// The compositor's org.cutefish.Keyboard1 as a stand-in. Without `multiple`
// it serves the old single-layout interface only.
struct FakeKeyboard
{
    std::mutex mutex;
    bool multiple = true;
    std::string layout = "us";
    std::vector<std::string> layouts{"us"};
    std::string layoutSwitchShortcut = "Super+Space";
    bool acceptLayouts = true;
    bool acceptShortcut = true;
    int setLayoutsCalls = 0;
    int setLayoutSwitchShortcutCalls = 0;
    std::vector<std::string> requestedLayouts;
    std::string requestedShortcut;
    // On the service thread only.
    cutefish::base::dbus::Object* object = nullptr;
};

inline std::shared_ptr<void> serveKeyboard(cutefish::base::dbus::Connection& bus, FakeKeyboard& fake)
{
    auto object = std::make_shared<cutefish::base::dbus::Object>(&bus, "/org/cutefish/Keyboard1",
                                                                 "org.cutefish.Keyboard1");
    bool multiple = false;
    {
        std::lock_guard guard(fake.mutex);
        multiple = fake.multiple;
    }
    object->addProperty("layout", [&fake] {
        std::lock_guard guard(fake.mutex);
        return fake.layout;
    });
    object->addSignal("layoutChanged", "");
    object->addMethod("setLayout", [&fake, keyboard = object.get(), multiple](std::string id) {
        bool layoutsChanged = false;
        {
            std::lock_guard guard(fake.mutex);
            if (id.empty())
                id = "us";
            if (id == fake.layout && (multiple || fake.layouts.empty()))
                return true;
            fake.layout = id;
            if (multiple && std::find(fake.layouts.begin(), fake.layouts.end(), id) == fake.layouts.end()) {
                fake.layouts = {id};
                layoutsChanged = true;
            }
        }
        keyboard->emitSignal("layoutChanged");
        if (layoutsChanged)
            keyboard->emitSignal("layoutsChanged");
        return true;
    });
    if (multiple) {
        object->addProperty("layouts", [&fake] {
            std::lock_guard guard(fake.mutex);
            return fake.layouts;
        });
        object->addSignal("layoutsChanged", "");
        object->addMethod("setLayouts", [&fake, keyboard = object.get()](std::vector<std::string> layouts) {
            bool activeChanged = false;
            {
                std::lock_guard guard(fake.mutex);
                ++fake.setLayoutsCalls;
                fake.requestedLayouts = layouts;
                if (!fake.acceptLayouts)
                    return false;
                fake.layouts = std::move(layouts);
                if (std::find(fake.layouts.begin(), fake.layouts.end(), fake.layout) == fake.layouts.end()) {
                    fake.layout = fake.layouts.empty() ? std::string() : fake.layouts.front();
                    activeChanged = !fake.layout.empty();
                }
            }
            keyboard->emitSignal("layoutsChanged");
            if (activeChanged)
                keyboard->emitSignal("layoutChanged");
            return true;
        });
        object->addProperty("layoutSwitchShortcut", [&fake] {
            std::lock_guard guard(fake.mutex);
            return fake.layoutSwitchShortcut;
        });
        object->addSignal("layoutSwitchShortcutChanged", "");
        object->addMethod("setLayoutSwitchShortcut", [&fake, keyboard = object.get()](std::string shortcut) {
            {
                std::lock_guard guard(fake.mutex);
                ++fake.setLayoutSwitchShortcutCalls;
                fake.requestedShortcut = shortcut;
                if (!fake.acceptShortcut)
                    return false;
                if (fake.layoutSwitchShortcut == shortcut)
                    return true;
                fake.layoutSwitchShortcut = shortcut;
            }
            keyboard->emitSignal("layoutSwitchShortcutChanged");
            return true;
        });
    }
    object->publish();
    fake.object = object.get();
    return object;
}

} // namespace settings::testing