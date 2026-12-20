// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <atomic>
#include <memory>

#include "pages/privacy/deviceaccess.h"
#include "scenario.h"
#include "service_thread.h"
#include "ui/switch.h"
#include "widgets/metrics.h"

using namespace cutefish::base;
using namespace cutefish::ui;

namespace {

struct PrivacyTest : ::testing::Test
{
    void SetUp() override
    {
        if (!settings::testing::hasSessionBus())
            GTEST_SKIP() << "no session bus";
        window.resize({400, 260});
        window.setContentView(std::make_unique<settings::DeviceAccess>(dbus::Connection::session()));
        window.show();
    }

    void TearDown() override
    {
        service.stop();
        if (settings::testing::hasSessionBus())
            settings::testing::waitForNameGone("org.cutefish.Privacy");
    }

    std::atomic<bool> camera{false};
    std::atomic<bool> microphone{true};
    std::atomic<bool> deny{false};
    settings::testing::ServiceThread service{"org.cutefish.Privacy", [this](dbus::Connection& bus) {
        auto object = std::make_shared<dbus::Object>(&bus, "/org/cutefish/Privacy", "org.cutefish.Privacy");
        object->addProperty("cameraEnabled", [this] { return camera.load(); });
        object->addProperty("microphoneEnabled", [this] { return microphone.load(); });
        object->addSignal("cameraEnabledChanged", "b");
        object->addSignal("microphoneEnabledChanged", "b");
        object->addMethod("setCameraEnabled", "b", "", [this, device = object.get()](dbus::MethodCall& call) {
            if (deny) {
                call.replyError("org.freedesktop.DBus.Error.AccessDenied", "Denied");
                return;
            }
            bool enabled;
            ASSERT_TRUE(call.read(enabled));
            camera = enabled;
            device->emitSignal("cameraEnabledChanged", enabled);
            call.reply();
        });
        object->addMethod("setMicrophoneEnabled", [this, device = object.get()](bool enabled) {
            microphone = enabled;
            device->emitSignal("microphoneEnabledChanged", enabled);
        });
        object->publish();
        return object;
    }};
    Window window;
    TestDriver driver{window, scenarioFailure};
};

} // namespace

TEST_F(PrivacyTest, SwitchesFollowTheServiceAndRollBackOnDenial)
{
    ASSERT_TRUE(TestDriver::waitFor([&] { return driver.showsText("Device access settings are unavailable."); }));
    EXPECT_FALSE(driver.shows("privacy:camera"));
    ASSERT_TRUE(service.start());
    ASSERT_TRUE(TestDriver::waitFor([&] { return driver.shows("privacy:microphone"); }));
    const auto* video = driver.find<Switch>("privacy:camera");
    const auto* audio = driver.find<Switch>("privacy:microphone");
    ASSERT_NE(video, nullptr);
    ASSERT_NE(audio, nullptr);
    EXPECT_FALSE(video->isChecked());
    EXPECT_TRUE(audio->isChecked());

    driver.click("privacy:camera");
    driver.click("privacy:microphone");
    EXPECT_TRUE(video->isEnabled());
    EXPECT_TRUE(video->isChecked());
    EXPECT_TRUE(audio->isEnabled());
    EXPECT_FALSE(audio->isChecked());
    ASSERT_TRUE(TestDriver::waitFor([&] { return camera && !microphone; }));

    dbus::Proxy other(dbus::Connection::session(), "org.cutefish.Privacy", "/org/cutefish/Privacy",
                      "org.cutefish.Privacy");
    ASSERT_TRUE(other.call("setCameraEnabled", false));
    ASSERT_TRUE(other.call("setMicrophoneEnabled", true));
    ASSERT_TRUE(TestDriver::waitFor([&] { return !video->isChecked() && audio->isChecked(); }));

    deny = true;
    driver.click("privacy:camera");
    EXPECT_TRUE(video->isEnabled());
    EXPECT_TRUE(video->isChecked());
    ASSERT_TRUE(TestDriver::waitFor([&] { return !video->isChecked(); }));
    EXPECT_FALSE(camera);
}

TEST_F(PrivacyTest, IconsAndSwitchesShareRowCenters)
{
    ASSERT_TRUE(service.start());
    ASSERT_TRUE(TestDriver::waitFor([&] { return driver.shows("privacy:camera"); }));
    for (double scale : {1.0, 1.5, 1.75, 2.0}) {
        SCOPED_TRACE(scale);
        window.setScale(scale);
        window.grab();
        const RectF card = driver.frame("privacy:devices");
        EXPECT_EQ(card.height, 2 * settings::metrics::rowHeight);
        double center = card.y + card.height / 4;
        for (const std::string name : {"privacy:camera", "privacy:microphone"}) {
            const RectF icon = driver.frame(name + "Icon");
            const RectF toggle = driver.frame(name);
            EXPECT_EQ(icon.x - card.x, settings::metrics::cardHorizontalPadding);
            EXPECT_EQ(card.right() - toggle.right(), settings::metrics::cardHorizontalPadding);
            EXPECT_NEAR(icon.y + icon.height / 2, center, 0.5 / scale);
            EXPECT_NEAR(toggle.y + toggle.height / 2, center, 0.5 / scale);
            center += card.height / 2;
        }
    }
}

TEST(PrivacySearch, BothDevicesFindThePrivacyPage)
{
    Scenario scenario;
    TestDriver& driver = scenario.driver;
    driver.setKeyboardFocus(true);
    driver.typeKey(key::letter('f'), ControlModifier);
    driver.typeText("camera");
    EXPECT_TRUE(driver.shows("result:privacy"));
    replaceText(driver, "sidebar:search", "microphone");
    EXPECT_TRUE(driver.shows("result:privacy"));
    EXPECT_TRUE(driver.shows("result:sound"));
}
