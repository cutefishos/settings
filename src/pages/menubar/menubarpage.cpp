// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <memory>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "base/i18n.h"
#include "base/paths.h"
#include "base/settings.h"
#include "ui/check_box.h"
#include "ui/layout.h"
#include "ui/cell_layout.h"
#include "ui/switch.h"
#include "widgets/card.h"
#include "widgets/imageselectionitem.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/picture.h"
#include "widgets/rowicon.h"
#include "widgets/sections.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace cutefish::base;
using namespace cutefish::ui;
using cutefish::i18n::tr;

namespace settings {

namespace {

// Which controls the menu bar shows and whether it has a background: read
// from the shell's file, changed through the menu bar, which owns that file.
class MenuBarSettings
{
public:
    // The names org.cutefish.MenuBar takes.
    static constexpr const char* kWiFi = "wifi";
    static constexpr const char* kBattery = "battery";
    static constexpr const char* kSound = "sound";
    static constexpr const char* kBluetooth = "bluetooth";

    MenuBarSettings()
        : m_menuBar(dbus::Connection::session(), "org.cutefish.MenuBar", "/MenuBar", "org.cutefish.MenuBar")
    {
        const Settings shell(paths::cutefishConfig("shell"));
        m_wifi = shell.boolValue("MenuBar/ShowWiFi", true);
        m_battery = shell.boolValue("MenuBar/ShowBattery", true);
        m_sound = shell.boolValue("MenuBar/ShowSound", true);
        m_bluetooth = shell.boolValue("MenuBar/ShowBluetooth", false);
        m_background = shell.boolValue("MenuBar/ShowBackground", false);
        m_desktopGradient = shell.boolValue("MenuBar/DesktopGradient", false);
        const std::string controlCenterStyle = shell.stringValue("ControlCenter/Style", "macos");
        m_cutefishControlCenter =
                controlCenterStyle == "cutefish" || controlCenterStyle == "stock" || controlCenterStyle == "grouped";
    }

    bool isControlShown(const std::string& control) const
    {
        if (control == kWiFi)
            return m_wifi;
        if (control == kBattery)
            return m_battery;
        if (control == kSound)
            return m_sound;
        if (control == kBluetooth)
            return m_bluetooth;
        return false;
    }

    void setControlShown(const std::string& control, bool shown)
    {
        bool* value = control == kWiFi        ? &m_wifi
                      : control == kBattery   ? &m_battery
                      : control == kSound     ? &m_sound
                      : control == kBluetooth ? &m_bluetooth
                                              : nullptr;
        if (!value || *value == shown)
            return;
        m_menuBar.send("setControlShown", control, shown);
        *value = shown;
    }

    bool isBackgroundShown() const { return m_background; }
    void setBackgroundShown(bool shown)
    {
        if (m_background == shown)
            return;
        m_menuBar.send("setBackgroundShown", shown);
        m_background = shown;
    }

    bool isDesktopGradient() const { return m_desktopGradient; }
    void setDesktopGradient(bool enabled)
    {
        if (m_desktopGradient == enabled)
            return;
        m_menuBar.send("setDesktopGradient", enabled);
        m_desktopGradient = enabled;
    }

    bool isCutefishControlCenter() const { return m_cutefishControlCenter; }
    void setCutefishControlCenter(bool cutefish)
    {
        if (m_cutefishControlCenter == cutefish)
            return;
        m_menuBar.send("setControlCenterStyle", std::string(cutefish ? "cutefish" : "macos"));
        m_cutefishControlCenter = cutefish;
    }

private:
    dbus::Proxy m_menuBar;
    bool m_wifi = true;
    bool m_battery = true;
    bool m_sound = true;
    bool m_bluetooth = false;
    bool m_background = false;
    bool m_desktopGradient = false;
    bool m_cutefishControlCenter = false;
};

// A check box, the control's tile and its name; a click anywhere on the row
// turns the control on or off.
class ControlRow : public ListRow
{
public:
    ControlRow(std::string text, std::string glyph, Color tint)
        : ListRow(std::move(text))
    {
        RowLayout* leading = setLeading<RowLayout>();
        leading->setSpacing(12);
        m_checkBox = leading->addChild<CheckBox>();
        m_checkBox->setName("menubar:check");
        m_checkBox->setPadding({});
        m_checkBox->onToggled = [this](bool checked) {
            if (onToggled)
                onToggled(checked);
        };
        m_icon = leading->addChild<RowIcon>(std::move(glyph), tint);
        onClicked = [this] {
            m_checkBox->setChecked(!m_checkBox->isChecked());
            if (onToggled)
                onToggled(m_checkBox->isChecked());
        };
    }

    void setChecked(bool checked) { m_checkBox->setChecked(checked); }

    std::function<void(bool checked)> onToggled;

protected:
    void enabledChanged() override
    {
        m_icon->setOpacity(isEnabled() ? 1 : 0.4);
        ListRow::enabledChanged();
    }

private:
    CheckBox* m_checkBox;
    RowIcon* m_icon;
};

class MenuBarPage : public Page
{
public:
    explicit MenuBarPage(SettingsWindow& window)
        : Page(window, tr("Menu Bar"))
    {
        const SizeF preview{108, 76};
        Section* controlCenterSection = content()->addChild<Section>(tr("Control Center"));
        Card* controlCenterCard = controlCenterSection->addChild<Card>();
        RowLayout* controlCenterTiles = controlCenterCard->addChild<RowLayout>();
        controlCenterTiles->setSpacing(metrics::tileSpacing);
        m_macOSControlCenter = controlCenterTiles->addChild<ImageSelectionItem>(
                dataPath("images/controlcenter_macos.svg"), tr("macOS"), preview);
        m_macOSControlCenter->setName("menubar:controlCenterMacOS");
        m_macOSControlCenter->onClicked = [this] {
            m_settings.setCutefishControlCenter(false);
            updateControlCenterModes();
        };
        m_cutefishControlCenter = controlCenterTiles->addChild<ImageSelectionItem>(
                dataPath("images/controlcenter_cutefish.svg"), tr("Cutefish"), preview);
        m_cutefishControlCenter->setName("menubar:controlCenterCutefish");
        m_cutefishControlCenter->onClicked = [this] {
            m_settings.setCutefishControlCenter(true);
            updateControlCenterModes();
        };
        updateControlCenterModes();

        Section* gradientSection = content()->addChild<Section>(tr("Desktop Gradient"));
        Card* gradientCard = gradientSection->addChild<Card>();
        m_gradientTiles = gradientCard->addChild<RowLayout>();
        m_gradientTiles->setSpacing(metrics::tileSpacing);
        m_standardMode = m_gradientTiles->addChild<ImageSelectionItem>(
                dataPath("images/menubar_standard.svg"), tr("Off"), preview);
        m_standardMode->setName("menubar:gradientOff");
        m_standardMode->onClicked = [this] {
            m_settings.setDesktopGradient(false);
            updateGradientModes();
        };
        m_gradientMode = m_gradientTiles->addChild<ImageSelectionItem>(
                dataPath("images/menubar_gradient.svg"), tr("Dark Gradient"), preview);
        m_gradientMode->setName("menubar:gradientOn");
        m_gradientMode->onClicked = [this] {
            m_settings.setDesktopGradient(true);
            updateGradientModes();
        };

        Card* appearance = content()->addChild<Card>(Card::Style::List);
        SwitchRow* background = appearance->addChild<SwitchRow>(tr("Show menu bar background"));
        background->setName("menubar:background");
        background->control()->setName("menubar:backgroundSwitch");
        background->setChecked(m_settings.isBackgroundShown());
        background->onToggled = [this](bool checked) {
            m_settings.setBackgroundShown(checked);
            updateGradientModes();
        };
        updateGradientModes();

        Section* controls = content()->addChild<Section>(tr("Menu Bar Controls"));
        Card* list = controls->addChild<Card>(Card::Style::List);
        addControl(window, list, MenuBarSettings::kWiFi, "wlan");
        addControl(window, list, MenuBarSettings::kBluetooth, "bluetooth");
        addControl(window, list, MenuBarSettings::kBattery, "battery");
        addControl(window, list, MenuBarSettings::kSound, "sound");
    }

private:
    void addControl(SettingsWindow& window, Card* list, const char* control, const std::string& pageId)
    {
        const PageInfo* page = findPage(pageId);
        if (!page)
            return;
        ControlRow* row = list->addChild<ControlRow>(tr(page->title.c_str()), page->icon, page->iconColor);
        row->setName(std::string("menubar:") + control);
        row->setChecked(m_settings.isControlShown(control));
        row->onToggled = [this, control](bool checked) { m_settings.setControlShown(control, checked); };
        if (!page->watchAvailability)
            return;
        row->setEnabled(page->initiallyAvailable);
        m_watches.push_back(page->watchAvailability(window, [row](bool available) { row->setEnabled(available); }));
    }

    void updateControlCenterModes()
    {
        const bool cutefish = m_settings.isCutefishControlCenter();
        m_macOSControlCenter->setChecked(!cutefish);
        m_cutefishControlCenter->setChecked(cutefish);
    }

    void updateGradientModes()
    {
        const bool enabled = m_settings.isDesktopGradient();
        m_standardMode->setChecked(!enabled);
        m_gradientMode->setChecked(enabled);
        m_gradientTiles->setEnabled(!m_settings.isBackgroundShown());
    }

    MenuBarSettings m_settings;
    ImageSelectionItem* m_macOSControlCenter = nullptr;
    ImageSelectionItem* m_cutefishControlCenter = nullptr;
    RowLayout* m_gradientTiles = nullptr;
    ImageSelectionItem* m_standardMode = nullptr;
    ImageSelectionItem* m_gradientMode = nullptr;
    std::vector<std::unique_ptr<AvailabilityWatch>> m_watches;
};

} // namespace

static const PageRegistration registration("menubar", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<MenuBarPage>(window);
});

} // namespace settings
