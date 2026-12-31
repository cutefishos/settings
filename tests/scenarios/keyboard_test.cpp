// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <atomic>
#include <string>
#include <vector>

#include "pages/keyboard/keyboard.h"
#include "service_thread.h"
#include "scenario.h"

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

TEST(KeyboardLayoutPage, FindsAPhysicalModelById)
{
    if (keyboardModels().empty())
        GTEST_SKIP() << "no xkb rules file";
    Scenario scenario("keyboard", "keyboardmodel");
    TestDriver& driver = scenario.driver;
    driver.setKeyboardFocus(true);
    driver.click("keyboardmodel:search");
    driver.typeText("pc105");
    EXPECT_TRUE(driver.shows("keyboardmodel:entry:pc105"));
    EXPECT_FALSE(driver.shows("keyboardmodel:entry:pc104"));
}

TEST(KeyboardPage, ActivatesAnEnabledLayout)
{
    if (!settings::testing::hasSessionBus())
        GTEST_SKIP() << "no session bus";
    namespace dbus = cutefish::base::dbus;
    std::atomic<bool> selected{false};
    settings::testing::ServiceThread service("org.cutefish.Keyboard1", [&](dbus::Connection& bus) {
        auto object = std::make_shared<dbus::Object>(&bus, "/org/cutefish/Keyboard1", "org.cutefish.Keyboard1");
        object->addProperty("model", [] { return std::string("pc105"); });
        object->addProperty("layout", [] { return std::string("ru"); });
        object->addProperty("layouts", [] { return std::vector<std::string>{"ru", "de"}; });
        object->addMethod("setLayout", [&](const std::string& id) {
            selected = id == "de";
            return selected.load();
        });
        object->publish();
        return object;
    });
    ASSERT_TRUE(service.start());
    Scenario scenario("keyboard");
    EXPECT_TRUE(scenario.driver.shows("keyboard:model"));
    EXPECT_TRUE(scenario.driver.shows("keyboard:active:ru"));
    ASSERT_TRUE(scenario.driver.click("keyboard:active:de"));
    EXPECT_TRUE(TestDriver::waitFor([&] { return selected.load(); }));
}
