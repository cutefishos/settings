// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "base/dbus.h"
#include "base/event_loop.h"
#include "cutefish/display/display_types.h"
#include "scenario.h"
#include "ui/keys.h"
#include "ui/test_input.h"
#include "widgets/rowcombobox.h"

using namespace cutefish;
using namespace cutefish::base;
using namespace cutefish::display;
using namespace cutefish::ui;
using namespace settings;
using namespace std::chrono_literals;

namespace {

// A DRM card node that exists, for the brightness row's connector name.
std::string cardDevice()
{
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator("/dev/dri", error)) {
        if (entry.path().filename().string().starts_with("card"))
            return entry.path().string();
    }
    return {};
}

using Request = std::tuple<std::string, bool, RequestedMode, uint32_t, uint32_t>;

// The compositor's display service, the night light and brightness of
// cutefish-services, on a thread of their own: the page reads brightness
// with blocking calls.
class FakeServices
{
public:
    FakeServices()
    {
        std::promise<void> ready;
        m_thread = std::thread([this, &ready] { run(ready); });
        ready.get_future().get();
    }

    ~FakeServices()
    {
        m_handle.post([this] { m_loop->quit(); });
        m_thread.join();
    }

    // False when another connection owns a name: the page would talk to that
    // service instead.
    bool owned() const { return m_owned; }
    std::vector<std::vector<Request>> requests() const { return locked(m_requests); }
    std::vector<bool> previews() const { return locked(m_previews); }
    std::vector<std::string> confirmed() const { return locked(m_confirmed); }
    std::vector<Placement> placements() const { return locked(m_placements); }
    enum class Monitor { Extended, Mirrored, Disabled, Disconnected };

    void connectMonitor(Monitor state = Monitor::Extended)
    {
        m_handle.post([this, state] { m_connectMonitor(state); });
    }

    void setDisplayServiceAvailable(bool available)
    {
        m_handle.post([this, available] { m_serviceAvailable(available); });
    }

    int32_t schedule() const { return locked(m_schedule); }
    std::vector<std::string> brightnessDisplays() const { return locked(m_brightnessDisplays); }

private:
    template<typename T>
    T locked(const T& value) const
    {
        std::lock_guard lock(m_mutex);
        return value;
    }

    void run(std::promise<void>& ready)
    {
        EventLoop loop;
        m_loop = &loop;
        m_handle = loop.handle();
        std::unique_ptr<dbus::Connection> bus = dbus::Connection::open(dbus::Connection::Bus::Session, &loop);
        std::unique_ptr<dbus::Connection> services = dbus::Connection::open(dbus::Connection::Bus::Session, &loop);

        PhysicalDisplay panel;
        panel.sessionId = "eDP-1";
        panel.connectorName = "eDP-1";
        panel.devicePath = cardDevice();
        panel.connectionType = 1;
        panel.capabilities = ColorTransformCapability | 4;
        panel.recommendedScale120 = 180;
        for (const auto& [width, height] : {std::pair{2160, 1440}, std::pair{1920, 1280}, std::pair{1080, 720}}) {
            Mode mode;
            mode.width = width;
            mode.height = height;
            mode.refreshMilliHz = 60000;
            mode.preferred = width == 2160;
            mode.current = width == 2160;
            panel.modes.push_back(mode);
        }
        std::vector<PhysicalDisplay> physical = {panel};
        LogicalDisplay logical;
        logical.id = "eDP-1";
        logical.destinations = {"eDP-1"};
        logical.width = 1440;
        logical.height = 960;
        logical.scale120 = 180;
        logical.primary = true;
        std::vector<LogicalDisplay> logicals = {logical};
        std::vector<Placement> layout;
        uint64_t generation = 1;
        uint64_t revision = 1;
        std::string previewToken;

        dbus::Object display(bus.get(), "/org/cutefish/DisplayConfig1", "org.cutefish.DisplayConfig1");
        m_connectMonitor = [&](Monitor state) {
            physical.resize(1);
            logicals = {logical};
            layout.clear();
            if (state != Monitor::Disconnected) {
                PhysicalDisplay monitor;
                monitor.sessionId = "DP-1";
                monitor.connectorName = "DP-1";
                monitor.model = "Studio 27";
                monitor.connectionType = 2;
                monitor.capabilities = 4;
                monitor.modes.push_back({.width = 1920, .height = 1080, .refreshMilliHz = 60000,
                                         .preferred = true, .current = true});
                physical.push_back(monitor);
                LogicalDisplay external;
                external.id = monitor.sessionId;
                external.destinations = {monitor.sessionId};
                external.x = logical.width;
                external.width = 1920;
                external.height = 1080;
                if (state == Monitor::Extended) {
                    logicals.push_back(external);
                    layout.push_back({monitor.sessionId, panel.sessionId, 1, 0});
                } else if (state == Monitor::Mirrored) {
                    logicals.front().destinations.push_back(monitor.sessionId);
                }
            }
            display.emitSignal("StateChanged", ++generation, ++revision);
        };
        display.addMethod("GetState", [&] {
            return std::make_tuple(std::string("test"), std::string("seat0"), generation, revision, physical,
                                   logicals, layout, previewToken,
                                   uint64_t(previewToken.empty() ? 0 : 1));
        });
        const auto configure = [&](bool preview) {
            return [&, preview](const std::string&, uint64_t, uint64_t, const std::vector<Request>& displays,
                                const std::string&, const std::vector<Placement>& placements, const MirrorGroups&) {
                std::string token;
                {
                    std::lock_guard lock(m_mutex);
                    m_requests.push_back(displays);
                    m_placements = placements;
                    m_previews.push_back(preview);
                    token = "token-" + std::to_string(m_requests.size());
                }
                if (preview)
                    previewToken = token;
                ++revision;
                layout = placements;
                for (const auto& [id, enabled, mode, scale120, rotation] : displays) {
                    for (auto& screen : physical) {
                        if (screen.sessionId == id) {
                            for (Mode& candidate : screen.modes)
                                candidate.current = candidate.width == mode.width && candidate.height == mode.height;
                        }
                    }
                    for (auto& screen : logicals) {
                        if (screen.id == id) {
                            screen.scale120 = scale120;
                            screen.rotation = rotation;
                        }
                    }
                }
                if (logicals.size() == 2 && layout.size() == 1) {
                    auto& external = logicals[1];
                    const auto& placement = layout.front();
                    external.x = placement.edge == 1 ? logical.width
                                 : placement.edge == 3 ? -external.width : placement.offset;
                    external.y = placement.edge == 0 ? -external.height
                                 : placement.edge == 2 ? logical.height : placement.offset;
                }
                display.emitSignal("OperationFinished", token, true, false, uint32_t(0), std::string(),
                                   std::vector<std::string>(), generation, revision);
                display.emitSignal("StateChanged", generation, revision);
                return token;
            };
        };
        display.addMethod("SetConfiguration", configure(false));
        display.addMethod("ApplyConfiguration", configure(true));
        display.addMethod("ConfirmConfiguration", [&](const std::string& token) {
            {
                std::lock_guard lock(m_mutex);
                m_confirmed.push_back(token);
            }
            previewToken.clear();
            display.emitSignal("StateChanged", generation, revision);
        });
        display.addMethod("RevertConfiguration", [&](const std::string&) {
            previewToken.clear();
            display.emitSignal("StateChanged", generation, revision);
        });
        display.addSignal("StateChanged", "tt");
        display.addSignal("OperationFinished", "sbbusastt");
        display.addSignal("PreviewChanged", "sttt");
        display.publish();
        m_owned = bus->requestName("org.cutefish.DisplayConfig");
        m_serviceAvailable = [&](bool available) {
            if (available)
                bus->requestName("org.cutefish.DisplayConfig");
            else
                bus->releaseName("org.cutefish.DisplayConfig");
        };

        bool enabled = false;
        dbus::Object nightLight(services.get(), "/org/cutefish/Services/NightLight", "org.cutefish.Services.NightLight");
        nightLight.addProperty("enabled", [&] { return enabled; });
        nightLight.addProperty("temperature", [] { return 0.5; });
        nightLight.addProperty("schedule", [this] { return locked(m_schedule); });
        nightLight.addProperty("customStart", [] { return int32_t(18 * 60); });
        nightLight.addProperty("customEnd", [] { return int32_t(6 * 60); });
        nightLight.addProperty("available", [] { return true; });
        nightLight.addProperty("sunset", [] { return int32_t(18 * 60 + 30); });
        nightLight.addProperty("sunrise", [] { return int32_t(6 * 60 + 15); });
        nightLight.addMethod("setEnabled", [&](bool value) {
            enabled = value;
            nightLight.emitSignal("enabledChanged", value);
        });
        nightLight.addMethod("setSchedule", [&](int32_t value) {
            {
                std::lock_guard lock(m_mutex);
                m_schedule = value;
            }
            nightLight.emitSignal("scheduleChanged", value);
        });
        for (const char* name : {"enabledChanged", "availableChanged"})
            nightLight.addSignal(name, "b");
        for (const char* name :
             {"scheduleChanged", "customStartChanged", "customEndChanged", "sunsetChanged", "sunriseChanged"})
            nightLight.addSignal(name, "i");
        nightLight.addSignal("temperatureChanged", "d");
        nightLight.publish();

        if (!panel.devicePath.empty())
            m_brightnessDisplays = {std::filesystem::path(panel.devicePath).filename().string() + "-eDP-1"};
        dbus::Object brightness(services.get(), "/org/cutefish/Services/Brightness", "org.cutefish.Services.Brightness");
        brightness.addMethod("displays", [this] { return locked(m_brightnessDisplays); });
        brightness.addMethod("displayBrightness", [](const std::string&) { return int32_t(70); });
        brightness.addMethod("setDisplayBrightness", [](const std::string&, int32_t) {});
        brightness.addSignal("displaysChanged", "");
        brightness.addSignal("displayBrightnessChanged", "si");
        brightness.publish();
        m_owned = services->requestName("org.cutefish.Services") && m_owned;

        ready.set_value();
        loop.run();
    }

    std::thread m_thread;
    EventLoop* m_loop = nullptr;
    LoopHandle m_handle;
    bool m_owned = false;
    mutable std::mutex m_mutex;
    std::vector<std::vector<Request>> m_requests;
    std::vector<bool> m_previews;
    std::function<void(Monitor)> m_connectMonitor;
    std::function<void(bool)> m_serviceAvailable;
    std::vector<Placement> m_placements;
    std::vector<std::string> m_confirmed;
    int32_t m_schedule = 0;
    std::vector<std::string> m_brightnessDisplays;
};

// Five seconds, as the services answer on a thread of their own.
bool waitFor(const std::function<bool()>& condition)
{
    return TestDriver::waitFor(condition, 5s);
}

struct DisplayPageTest : ::testing::Test
{
    void SetUp() override
    {
        services = std::make_unique<FakeServices>();
        ASSERT_TRUE(services->owned());
        scenario.emplace("display");
        ASSERT_TRUE(waitFor([this] { return driver().shows("display:name"); }));
    }

    void TearDown() override
    {
        scenario.reset();
        services.reset();
    }

    TestDriver& driver() { return scenario->driver; }
    std::string currentText(const std::string& name)
    {
        const auto* box = driver().find<settings::RowComboBox>(name);
        return box ? box->currentText() : std::string();
    }
    // The row of the combo box's drop-down chosen, as the user picks it.
    void choose(const std::string& name, const std::string& item)
    {
        scrollTo(driver(), "page:display", name);
        driver().click(name);
        driver().choosePopupItem(item);
    }

    void extend()
    {
        services->connectMonitor();
        ASSERT_TRUE(waitFor([this] { return driver().shows("display:screen:1"); }));
        driver().layout();
        ASSERT_TRUE(driver().click("display:screen:1"));
    }

    std::unique_ptr<FakeServices> services;
    std::optional<Scenario> scenario;
};

} // namespace

TEST_F(DisplayPageTest, NamesTheOnlyScreen)
{
    EXPECT_EQ(driver().texts("display:name"), std::vector<std::string>{"Built-in Display"});
    EXPECT_FALSE(driver().shows("display:picker"));
    EXPECT_FALSE(driver().shows("display:arrange"));
    EXPECT_FALSE(driver().shows("display:arrangement"));
    EXPECT_FALSE(driver().shows("display:error"));
    EXPECT_EQ(currentText("display:resolution"), "2160 × 1440 (Recommended)");
    const auto* resolution = driver().find<settings::RowComboBox>("display:resolution");
    ASSERT_NE(resolution, nullptr);
    EXPECT_EQ(resolution->count(), 3);
    EXPECT_EQ(currentText("display:refresh"), "60.00 Hz");
    EXPECT_EQ(currentText("display:scale"), "150% (Recommended)");
    EXPECT_EQ(currentText("display:rotation"), "Normal");
    EXPECT_EQ(driver().shows("display:brightness"), !services->brightnessDisplays().empty());
}

TEST_F(DisplayPageTest, ScaleAppliesAtOnce)
{
    choose("display:scale", "125%");
    ASSERT_TRUE(waitFor([this] { return services->requests().size() == 1; }));
    EXPECT_FALSE(services->previews().front());
    EXPECT_EQ(std::get<3>(services->requests().front().front()), 150u);
    ASSERT_TRUE(waitFor([this] { return currentText("display:scale") == "125%"; }));
}

TEST_F(DisplayPageTest, ResolutionWaitsForConfirmation)
{
    choose("display:resolution", "1920 × 1280");
    ASSERT_TRUE(waitFor([this] { return services->requests().size() == 1; }));
    EXPECT_TRUE(services->previews().front());
    EXPECT_EQ(std::get<2>(services->requests().front().front()).width, 1920);
    // The confirmation opens over the window; Return keeps the mode.
    ASSERT_TRUE(waitFor([this] { return driver().dialog() != nullptr; }));
    auto confirmation = scenario->dialog();
    ASSERT_TRUE(confirmation);
    confirmation->typeKey(key::Return);
    ASSERT_TRUE(waitFor([this] { return services->confirmed().size() == 1; }));
    EXPECT_EQ(services->confirmed().front(), "token-1");
    confirmation.reset();
    ASSERT_TRUE(waitFor([this] { return driver().dialog() == nullptr; }));
    EXPECT_EQ(currentText("display:resolution"), "1920 × 1280");
}

TEST_F(DisplayPageTest, NightLightScheduleRows)
{
    ASSERT_TRUE(waitFor([this] { return driver().shows("display:nightlight"); }));
    EXPECT_FALSE(driver().shows("display:sunset"));
    EXPECT_FALSE(driver().shows("display:from"));
    choose("display:schedule", "Sunset to sunrise");
    ASSERT_TRUE(waitFor([this] { return services->schedule() == 1 && driver().shows("display:sunset"); }));
    // Sunset 18:30 in the session's short time format.
    const std::vector<std::string> sunset = driver().texts("display:sunset");
    EXPECT_TRUE(std::any_of(sunset.begin(), sunset.end(),
                            [](const std::string& text) { return text.find("30") != std::string::npos; }));
    choose("display:schedule", "Custom");
    ASSERT_TRUE(waitFor([this] { return driver().shows("display:from") && !driver().shows("display:sunset"); }));
}

TEST_F(DisplayPageTest, SelectsTheDisplayAndCentersTheLayout)
{
    extend();
    EXPECT_EQ(driver().text("display:screen:0"), "Built-in Display");
    EXPECT_EQ(driver().text("display:screen:1"), "Studio 27");
    EXPECT_EQ(currentText("display:selector"), "Studio 27");
    EXPECT_EQ(currentText("display:resolution"), "1920 × 1080 (Recommended)");
    EXPECT_FALSE(driver().shows("display:brightness"));
    EXPECT_FALSE(driver().shows("display:error"));
    for (double scale : {1.0, 1.75, 2.0}) {
        driver().window().setScale(scale);
        driver().window().resize({640, 600});
        driver().layout();
        const auto area = driver().frame("display:map");
        const auto a = driver().frame("display:screen:0");
        const auto b = driver().frame("display:screen:1");
        EXPECT_NEAR(a.x - area.x, area.right() - b.right(), 1 / scale);
        EXPECT_NEAR(b.y - area.y, area.bottom() - b.bottom(), 1 / scale);
        EXPECT_NEAR(b.x - a.right(), 4, 1 / scale);
        EXPECT_NEAR((b.width + 4) / (a.width + 4), 1920.0 / 1440, 0.01);
        EXPECT_LE(driver().frame("display:arrange").right(), area.right() + 1);
    }
    ASSERT_TRUE(driver().click("display:screen:0"));
    EXPECT_EQ(currentText("display:selector"), "Built-in Display");
    EXPECT_EQ(currentText("display:resolution"), "2160 × 1440 (Recommended)");
    EXPECT_TRUE(services->requests().empty());
}

TEST_F(DisplayPageTest, SnapsDuringTheDragAndAppliesTheFinalLayoutOnce)
{
    extend();
    ASSERT_TRUE(driver().click("display:arrange"));
    auto dialog = scenario->dialog();
    ASSERT_TRUE(dialog);
    dialog->layout();
    EXPECT_EQ(dialog->text("display:screen:0"), "Built-in Display");
    EXPECT_EQ(dialog->text("display:screen:1"), "Studio 27");
    for (const char* name : {"display:left", "display:up", "display:down", "display:right"})
        EXPECT_FALSE(dialog->shows(name));

    const auto drag = [&](int x, int y) {
        const auto fixed = dialog->frame("display:screen:0");
        const auto moving = dialog->frame("display:screen:1");
        const PointF start{moving.x + moving.width / 2, moving.y + moving.height / 2};
        const PointF target{fixed.x + fixed.width / 2 + x * ((fixed.width + moving.width) / 2 + 4),
                            fixed.y + fixed.height / 2 + y * ((fixed.height + moving.height) / 2 + 4)};
        const PointF end = target + PointF{2, 2};
        TestInput::press(dialog->window(), start);
        TestInput::movePointer(dialog->window(), end);
        dialog->layout();
        const auto snapped = dialog->frame("display:screen:1");
        const auto anchor = dialog->frame("display:screen:0");
        const auto area = dialog->frame("display:map");
        EXPECT_NEAR(snapped.x + snapped.width / 2, target.x + anchor.x - fixed.x, 0.5);
        EXPECT_NEAR(snapped.y + snapped.height / 2, target.y + anchor.y - fixed.y, 0.5);
        EXPECT_GE(snapped.x, area.x);
        EXPECT_GE(snapped.y, area.y);
        EXPECT_LE(snapped.right(), area.right());
        EXPECT_LE(snapped.bottom(), area.bottom());
        EXPECT_TRUE(services->requests().empty());
        TestInput::release(dialog->window(), end);
        dialog->layout();
    };
    drag(-1, 0);
    EXPECT_LT(dialog->frame("display:screen:1").right(), dialog->frame("display:screen:0").x);
    drag(1, 0);
    EXPECT_GT(dialog->frame("display:screen:1").x, dialog->frame("display:screen:0").right());
    drag(0, 1);
    EXPECT_GT(dialog->frame("display:screen:1").y, dialog->frame("display:screen:0").bottom());
    drag(0, -1);
    const auto a = dialog->frame("display:screen:0");
    const auto b = dialog->frame("display:screen:1");
    EXPECT_LT(b.bottom(), a.y);
    EXPECT_NEAR(a.x + a.width / 2, b.x + b.width / 2, 0.5);
    EXPECT_TRUE(services->requests().empty());
    ASSERT_TRUE(dialog->clickText("Done"));
    dialog.reset();
    ASSERT_TRUE(waitFor([this] { return services->requests().size() == 1 && !driver().dialog(); }));
    const auto placements = services->placements();
    ASSERT_EQ(placements.size(), 1u);
    EXPECT_EQ(placements[0].displayId, "DP-1");
    EXPECT_EQ(placements[0].parentId, "eDP-1");
    EXPECT_EQ(placements[0].edge, 0u);
    EXPECT_EQ(placements[0].offset, -240);
    EXPECT_FALSE(services->previews().front());
    ASSERT_TRUE(waitFor([this] {
        driver().layout();
        return driver().frame("display:screen:1").bottom() < driver().frame("display:screen:0").y;
    }));
}

TEST_F(DisplayPageTest, DragsThePrimaryAndCancelsWithoutApplying)
{
    extend();
    ASSERT_TRUE(driver().click("display:arrange"));
    auto dialog = scenario->dialog();
    ASSERT_TRUE(dialog);
    dialog->layout();
    const auto a = dialog->frame("display:screen:0");
    const auto b = dialog->frame("display:screen:1");
    const PointF start{a.x + a.width / 2, a.y + a.height / 2};
    const PointF end{b.x + b.width / 2, b.bottom() + a.height / 2};
    TestInput::press(dialog->window(), start);
    TestInput::movePointer(dialog->window(), end);
    dialog->layout();
    TestInput::release(dialog->window(), end);
    dialog->layout();
    EXPECT_GT(dialog->frame("display:screen:0").y, dialog->frame("display:screen:1").bottom());
    dialog->typeKey(key::Escape);
    dialog.reset();
    ASSERT_TRUE(waitFor([this] { return !driver().dialog(); }));
    EXPECT_TRUE(services->requests().empty());
    EXPECT_LT(driver().frame("display:screen:0").right(), driver().frame("display:screen:1").x);
}

TEST_F(DisplayPageTest, UnplugDiscardsTheArrangement)
{
    extend();
    ASSERT_TRUE(driver().click("display:arrange"));
    auto dialog = scenario->dialog();
    ASSERT_TRUE(dialog);
    ASSERT_TRUE(dialog->focus("display:screen:1"));
    dialog->typeKey(key::Down);
    EXPECT_GT(dialog->frame("display:screen:1").y, dialog->frame("display:screen:0").bottom());
    dialog.reset();
    services->connectMonitor(FakeServices::Monitor::Disconnected);
    ASSERT_TRUE(waitFor([this] { return !driver().dialog() && driver().shows("display:name"); }));
    EXPECT_FALSE(driver().shows("display:picker"));
    EXPECT_TRUE(services->requests().empty());
}

TEST_F(DisplayPageTest, MirroredAndDisabledScreensStaySelectableButHaveNoSeparatePosition)
{
    services->connectMonitor(FakeServices::Monitor::Mirrored);
    ASSERT_TRUE(waitFor([this] { return driver().shows("display:picker"); }));
    EXPECT_FALSE(driver().shows("display:screen:1"));
    EXPECT_FALSE(driver().find("display:arrange")->isEnabled());
    choose("display:selector", "Studio 27 (Mirroring)");
    EXPECT_EQ(currentText("display:mode"), "Built-in Display");
    services->connectMonitor(FakeServices::Monitor::Disabled);
    ASSERT_TRUE(waitFor([this] { return currentText("display:selector") == "Studio 27 (Off)"; }));
    EXPECT_FALSE(driver().shows("display:screen:1"));
    EXPECT_FALSE(driver().shows("display:resolution"));
    EXPECT_FALSE(driver().find("display:arrange")->isEnabled());
    EXPECT_TRUE(driver().click("display:screen:0"));
    EXPECT_TRUE(driver().shows("display:resolution"));
    EXPECT_TRUE(services->requests().empty());
}

TEST_F(DisplayPageTest, ClearsTheErrorWhenTheDisplayServiceReturns)
{
    services->setDisplayServiceAvailable(false);
    ASSERT_TRUE(waitFor([this] { return driver().shows("display:error"); }));
    services->setDisplayServiceAvailable(true);
    ASSERT_TRUE(waitFor([this] { return driver().shows("display:name") && !driver().shows("display:error"); }));
}
