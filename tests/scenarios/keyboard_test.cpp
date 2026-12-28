// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <atomic>
#include <gtest/gtest.h>

#include "pages/keyboard/keyboard.h"
#include "scenario.h"
#include "service_thread.h"
#include "widgets/rowcombobox.h"

using namespace cutefish::ui;
using namespace settings;

TEST(KeyboardLayoutPage, FiltersByNameOrIdAndSaysWhenNothingMatches)
{
    if (keyboardLayouts().empty())
        GTEST_SKIP() << "no xkb rules file";
    Scenario scenario("keyboard", "keyboardlayout");
    TestDriver& driver = scenario.driver;
    const View* empty = driver.find("keyboardlayout:empty");
    ASSERT_NE(empty, nullptr);
    EXPECT_FALSE(empty->isVisible());

    driver.setKeyboardFocus(true);
    driver.click("keyboardlayout:search");
    driver.typeText("zzzz");
    EXPECT_TRUE(driver.shows("keyboardlayout:empty"));
}

TEST(KeyboardLayoutPage, AddsRemovesAndSwitchesWithTheCompositor)
{
    namespace dbus = cutefish::base::dbus;
    std::atomic<int> changes = 0;
    std::string layouts = "us,ru";
    std::string shortcut = "grp:lctrl_lshift_toggle";
    settings::testing::ServiceThread service("org.cutefish.Keyboard1", [&](dbus::Connection& bus) {
        auto object = std::make_shared<dbus::Object>(&bus, "/org/cutefish/Keyboard1", "org.cutefish.Keyboard1");
        object->addProperty("layout", [&] { return layouts; });
        object->addProperty("layoutSwitch", [&] { return shortcut; });
        object->addSignal("layoutChanged", "");
        object->addMethod("setLayouts", [&, server = object.get()](const std::string& ids, const std::string& key) {
            layouts = ids;
            shortcut = key;
            ++changes;
            server->emitSignal("layoutChanged");
            return true;
        });
        object->publish();
        return object;
    });
    ASSERT_TRUE(service.start());
    Scenario scenario("keyboard");
    auto& driver = scenario.driver;
    const auto* combo = driver.find<RowComboBox>("keyboard:layoutSwitch");
    ASSERT_NE(combo, nullptr);
    EXPECT_EQ(combo->currentText(), "Left Ctrl + Left Shift");
    driver.click("keyboard:layoutSwitch");
    driver.choosePopupItem("Alt + Shift");
    ASSERT_TRUE(TestDriver::waitFor([&] { return combo->currentText() == "Alt + Shift"; }));
    driver.click("keyboard:remove:ru");
    ASSERT_TRUE(TestDriver::waitFor([&] { return !combo->isEnabled(); }));
    ASSERT_FALSE(driver.find("keyboard:remove:us")->isEnabled());
    driver.click("keyboard:addLayout");
    driver.setKeyboardFocus(true);
    driver.click("keyboardlayout:search");
    driver.typeText(Keyboard::layoutName("ru"));
    ASSERT_TRUE(driver.shows("keyboardlayout:ru"));
    driver.click("keyboardlayout:ru");
    ASSERT_TRUE(TestDriver::waitFor([&] { return changes.load() == 3; }));
    service.stop();
    EXPECT_EQ(layouts, "us,ru");
    EXPECT_EQ(shortcut, "grp:alt_shift_toggle");
}
