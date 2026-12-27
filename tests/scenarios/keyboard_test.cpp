// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "pages/keyboard/keyboard.h"
#include "scenario.h"
#include "service_thread.h"
#include "widgets/listrow.h"
#include "widgets/rowcombobox.h"

using namespace cutefish::base;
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

namespace {

struct KeyboardPageTest : ::testing::Test
{
    void SetUp() override
    {
        if (!settings::testing::hasSessionBus())
            GTEST_SKIP() << "no session bus";
    }

    void TearDown() override
    {
        service.stop();
        if (settings::testing::hasSessionBus())
            settings::testing::waitForNameGone("org.cutefish.Keyboard1");
    }

    std::shared_ptr<dbus::Object> serve(dbus::Connection& bus)
    {
        auto object = std::make_shared<dbus::Object>(&bus, "/org/cutefish/Keyboard1", "org.cutefish.Keyboard1");
        object->addProperty("layout", [this] { return active; });
        object->addSignal("layoutChanged", "");
        object->addMethod("setLayout", [this, keyboard = object.get()](std::string id) {
            active = id;
            keyboard->emitSignal("layoutChanged");
            return true;
        });
        if (multiple) {
            object->addProperty("layouts", [this] { return layouts; });
            object->addSignal("layoutsChanged", "");
            object->addMethod("setLayouts", [this, keyboard = object.get()](std::vector<std::string> ids) {
                layouts = ids;
                if (std::find(ids.begin(), ids.end(), active) == ids.end())
                    active = ids.at(0);
                keyboard->emitSignal("layoutsChanged");
                return true;
            });
            object->addProperty("layoutSwitchShortcut", [this] { return shortcut; });
            object->addSignal("layoutSwitchShortcutChanged", "");
            object->addMethod("setLayoutSwitchShortcut", [this, keyboard = object.get()](std::string keys) {
                shortcut = keys;
                keyboard->emitSignal("layoutSwitchShortcutChanged");
                return true;
            });
        }
        object->publish();
        return object;
    }

    bool multiple = true;
    std::string active = "us";
    std::vector<std::string> layouts{"us"};
    std::string shortcut = "Super+Space";
    settings::testing::ServiceThread service{"org.cutefish.Keyboard1", [this](dbus::Connection& bus) {
                                                return serve(bus);
                                            }};
};

} // namespace

TEST_F(KeyboardPageTest, AddsActivatesMovesAndRemovesWithinTheLayoutLimits)
{
    const auto& catalog = keyboardLayouts();
    if (catalog.size() < 5)
        GTEST_SKIP() << "need five xkb layouts";
    active = catalog[0].id;
    layouts = {active};
    ASSERT_TRUE(service.start());
    Scenario scenario("keyboard", "keyboardlayout");
    TestDriver& driver = scenario.driver;
    Keyboard observer;
    const auto* first = driver.find<ListRow>("keyboardlayout:choice:0");
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(first->text(), catalog[0].name);
    const auto* remove = driver.find("keyboardlayout:remove:0");
    const auto* up = driver.find("keyboardlayout:up:0");
    ASSERT_NE(remove, nullptr);
    ASSERT_NE(up, nullptr);
    EXPECT_FALSE(remove->isEnabled());
    EXPECT_FALSE(up->isEnabled());
    for (size_t i = 1; i <= 3; ++i) {
        driver.click("keyboardlayout:layout:" + catalog[i].id);
        ASSERT_TRUE(TestDriver::waitFor([&] {
            driver.layout();
            return driver.shows("keyboardlayout:choice:" + std::to_string(i));
        }));
    }
    const auto* down = driver.find("keyboardlayout:down:3");
    const auto* fifth = driver.find("keyboardlayout:layout:" + catalog[4].id);
    ASSERT_NE(down, nullptr);
    ASSERT_NE(fifth, nullptr);
    EXPECT_FALSE(down->isEnabled());
    EXPECT_FALSE(fifth->isEnabled());
    driver.click("keyboardlayout:choice:1");
    ASSERT_TRUE(TestDriver::waitFor([&] { return observer.layout() == catalog[1].id; }));
    driver.click("keyboardlayout:up:1");
    ASSERT_TRUE(TestDriver::waitFor([&] { return first->text() == catalog[1].name; }));
    driver.click("keyboardlayout:down:0");
    ASSERT_TRUE(TestDriver::waitFor([&] { return first->text() == catalog[0].name; }));
    driver.click("keyboardlayout:remove:1");
    ASSERT_TRUE(TestDriver::waitFor([&] {
        driver.layout();
        return driver.shows("keyboardlayout:layout:" + catalog[1].id);
    }));
    const auto* removed = driver.find("keyboardlayout:layout:" + catalog[1].id);
    ASSERT_NE(removed, nullptr);
    EXPECT_TRUE(removed->isEnabled());
}

TEST_F(KeyboardPageTest, ChoosesTheLayoutSwitchShortcut)
{
    ASSERT_TRUE(service.start());
    Scenario scenario("keyboard");
    TestDriver& driver = scenario.driver;
    Keyboard observer;
    const auto* box = driver.find<settings::RowComboBox>("keyboard:layoutShortcut");
    ASSERT_NE(box, nullptr);
    EXPECT_EQ(box->currentText(), "Super+Space");
    for (const char* keys : {"Alt+Shift", "Ctrl+Shift", "Super+Space"}) {
        driver.click("keyboard:layoutShortcut");
        driver.choosePopupItem(keys);
        ASSERT_TRUE(TestDriver::waitFor([&] { return observer.layoutSwitchShortcut() == keys; }));
        EXPECT_EQ(box->currentText(), keys);
    }
}

TEST_F(KeyboardPageTest, SingleLayoutCompositorStillSelectsDirectly)
{
    const auto& catalog = keyboardLayouts();
    if (catalog.size() < 2)
        GTEST_SKIP() << "need two xkb layouts";
    multiple = false;
    active = catalog[0].id;
    ASSERT_TRUE(service.start());
    Scenario scenario("keyboard");
    TestDriver& driver = scenario.driver;
    Keyboard observer;
    EXPECT_FALSE(driver.shows("keyboard:layoutShortcut"));
    driver.click("keyboard:layout");
    driver.layout();
    EXPECT_FALSE(driver.shows("keyboardlayout:selected"));
    driver.click("keyboardlayout:layout:" + catalog[1].id);
    EXPECT_TRUE(TestDriver::waitFor([&] { return observer.layout() == catalog[1].id; }));
}
