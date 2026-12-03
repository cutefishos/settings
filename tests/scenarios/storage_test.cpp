// SPDX-FileCopyrightText: 2026 chengzhi23 <thanhtranngoc2211@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <chrono>

#include "scenario.h"
#include "ui/keys.h"

using namespace cutefish::ui;

TEST(StoragePage, OpensFromGeneral)
{
    Scenario scenario("general");
    TestDriver& driver = scenario.driver;
    // Between About and Software Update.
    EXPECT_LT(driver.frame("general:about").y, driver.frame("general:storage").y);
    EXPECT_LT(driver.frame("general:storage").y, driver.frame("general:softwareupdate").y);
    driver.click("general:storage");
    EXPECT_TRUE(driver.shows("page:storage"));
    EXPECT_TRUE(driver.shows("sidebar:general"));
    EXPECT_TRUE(driver.shows("storage:disk"));
    EXPECT_TRUE(driver.shows("storage:bar"));
    EXPECT_NE(driver.text("storage:used").find(" of "), std::string::npos);
}

TEST(StoragePage, ListsTheCategoriesOnceScanned)
{
    Scenario scenario("general", "storage");
    TestDriver& driver = scenario.driver;
    // The scan walks the real system.
    ASSERT_TRUE(TestDriver::waitFor([&driver] { return driver.shows("storage:list"); }, std::chrono::seconds(60)));
    driver.layout();
    EXPECT_FALSE(driver.showsText("Calculating…"));
    EXPECT_TRUE(driver.showsText("Free"));
    // Whatever else holds space, the system and its applications do.
    EXPECT_TRUE(driver.shows("storage:applications"));
    EXPECT_LT(driver.frame("storage:header").y, driver.frame("storage:list").y);

    // A category unfolds into its folders, each with a button to show it.
    EXPECT_FALSE(driver.showsText("/usr"));
    driver.click("storage:applications");
    ASSERT_TRUE(TestDriver::waitFor([&driver] {
        driver.layout();
        return driver.showsText("/usr");
    }));
    EXPECT_FALSE(driver.findAll("storage:reveal").empty());
    driver.click("storage:applications");
    EXPECT_TRUE(TestDriver::waitFor([&driver] {
        driver.layout();
        return !driver.showsText("/usr");
    }));
}

TEST(StoragePage, SearchFindsIt)
{
    Scenario scenario;
    TestDriver& driver = scenario.driver;
    driver.setKeyboardFocus(true);
    driver.typeKey(key::letter('f'), ControlModifier);
    driver.typeText("free space");
    EXPECT_TRUE(driver.shows("result:storage"));
    driver.typeKey(key::Return);
    EXPECT_TRUE(driver.shows("page:storage"));
}
