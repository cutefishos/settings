// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unistd.h>
#include <vector>

#include "base/file.h"
#include "keyboard_fake.h"
#include "pages/keyboard/keyboard.h"
#include "service_thread.h"

using namespace cutefish::base;
using namespace settings;
using settings::testing::FakeKeyboard;
using settings::testing::ServiceThread;
using settings::testing::hasSessionBus;
using settings::testing::serveKeyboard;
using settings::testing::waitFor;
using settings::testing::waitForNameGone;

static constexpr const char* kRules = R"(<?xml version="1.0" encoding="UTF-8"?>
<xkbConfigRegistry version="1.1">
  <modelList>
    <model><configItem><name>pc105</name><description>Generic 105-key PC</description></configItem></model>
  </modelList>
  <layoutList>
    <layout>
      <configItem><name>us</name><shortDescription>en</shortDescription><description>English (US)</description></configItem>
      <variantList>
        <variant><configItem><name>intl</name><description>English (US, intl., with dead keys)</description></configItem></variant>
      </variantList>
    </layout>
    <layout>
      <configItem><name>custom</name><description>A user-defined custom Layout</description></configItem>
    </layout>
    <layout>
      <configItem><name>de</name><description>German</description></configItem>
      <variantList>
        <variant><configItem><name>nodeadkeys</name><description>German (no dead keys)</description></configItem></variant>
      </variantList>
    </layout>
    <layout>
      <configItem><name>ad</name><description>catalan &amp; andorra</description></configItem>
    </layout>
  </layoutList>
  <optionList>
    <group><configItem><name>grp</name><description>Switching to another layout</description></configItem></group>
  </optionList>
</xkbConfigRegistry>
)";

TEST(KeyboardLayouts, ReadsLayoutsAndVariantsSortedByName)
{
    char path[] = "/tmp/settings-rules-XXXXXX";
    const int fd = mkstemp(path);
    ASSERT_GE(fd, 0);
    close(fd);
    ASSERT_TRUE(cutefish::base::file::writeAtomically(path, kRules));
    const std::vector<KeyboardLayout> layouts = readKeyboardLayouts(path);
    unlink(path);

    // The custom placeholder is left out; case does not order the names, and
    // a comma sorts before a closing parenthesis, as with QCollator.
    ASSERT_EQ(layouts.size(), 5u);
    EXPECT_EQ(layouts[0].id, "ad");
    EXPECT_EQ(layouts[0].name, "catalan & andorra");
    EXPECT_EQ(layouts[1].id, "us-intl");
    EXPECT_EQ(layouts[1].name, "English (US, intl., with dead keys)");
    EXPECT_EQ(layouts[2].id, "us");
    EXPECT_EQ(layouts[3].id, "de");
    EXPECT_EQ(layouts[4].id, "de-nodeadkeys");
}

namespace {

struct KeyboardServiceTest : ::testing::Test
{
    void SetUp() override
    {
        if (!hasSessionBus())
            GTEST_SKIP() << "no session bus";
        service.emplace("org.cutefish.Keyboard1",
                        [this](dbus::Connection& bus) { return serveKeyboard(bus, fake); });
    }

    void TearDown() override
    {
        if (!service)
            return;
        service.reset();
        waitForNameGone("org.cutefish.Keyboard1");
    }

    FakeKeyboard fake;
    std::optional<ServiceThread> service;
};

} // namespace

TEST_F(KeyboardServiceTest, OldServiceKeepsSingleLayoutAndDefaults)
{
    fake.multiple = false;
    ASSERT_TRUE(service->start());
    Keyboard keyboard;
    ASSERT_TRUE(waitFor([&] { return keyboard.isAvailable(); }));
    EXPECT_FALSE(keyboard.supportsLayouts());
    EXPECT_EQ(keyboard.layouts(), (std::vector<std::string>{"us"}));
    EXPECT_EQ(keyboard.layoutSwitchShortcut(), "Super+Space");
    EXPECT_FALSE(keyboard.setLayouts({"us", "de"}));
    EXPECT_FALSE(keyboard.setLayoutSwitchShortcut("Alt+Shift"));

    keyboard.selectLayout("de");
    ASSERT_TRUE(waitFor([&] { return keyboard.layout() == "de"; }));
    EXPECT_EQ(keyboard.layouts(), (std::vector<std::string>{"de"}));
}

TEST_F(KeyboardServiceTest, MultipleLayoutsAndSwitchShortcutFollowTheService)
{
    fake.layout = "us";
    fake.layouts = {"us", "de", "ru"};
    ASSERT_TRUE(service->start());
    Keyboard keyboard;
    ASSERT_TRUE(waitFor([&] { return keyboard.isAvailable() && keyboard.supportsLayouts(); }));
    EXPECT_EQ(keyboard.layouts(), (std::vector<std::string>{"us", "de", "ru"}));
    EXPECT_EQ(keyboard.layoutSwitchShortcut(), "Super+Space");

    EXPECT_TRUE(keyboard.setLayouts({"de", "us"}));
    ASSERT_TRUE(waitFor([&] { return keyboard.layouts() == (std::vector<std::string>{"de", "us"}); }));
    EXPECT_EQ(keyboard.layout(), "us");

    {
        std::lock_guard guard(fake.mutex);
        fake.acceptLayouts = false;
    }
    EXPECT_FALSE(keyboard.setLayouts({"ru"}));
    EXPECT_EQ(keyboard.layouts(), (std::vector<std::string>{"de", "us"}));
    {
        std::lock_guard guard(fake.mutex);
        fake.acceptLayouts = true;
    }

    EXPECT_TRUE(keyboard.setLayoutSwitchShortcut("Alt+Shift"));
    ASSERT_TRUE(waitFor([&] { return keyboard.layoutSwitchShortcut() == "Alt+Shift"; }));
    EXPECT_FALSE(keyboard.setLayoutSwitchShortcut("CapsLock"));

    {
        std::lock_guard guard(fake.mutex);
        fake.acceptShortcut = false;
    }
    EXPECT_FALSE(keyboard.setLayoutSwitchShortcut("Ctrl+Shift"));
    EXPECT_EQ(keyboard.layoutSwitchShortcut(), "Alt+Shift");
    {
        std::lock_guard guard(fake.mutex);
        fake.acceptShortcut = true;
    }
    EXPECT_TRUE(keyboard.setLayoutSwitchShortcut("Ctrl+Shift"));
    ASSERT_TRUE(waitFor([&] { return keyboard.layoutSwitchShortcut() == "Ctrl+Shift"; }));

    keyboard.selectLayout("de");
    ASSERT_TRUE(waitFor([&] { return keyboard.layout() == "de"; }));
    EXPECT_EQ(keyboard.layouts(), (std::vector<std::string>{"de", "us"}));
}
