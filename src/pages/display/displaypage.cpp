// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "base/i18n.h"
#include "base/locale.h"
#include "base/paths.h"
#include "base/settings.h"
#include "base/signal.h"
#include "base/timer.h"
#include "cutefish/display/night_light.h"
#include "cutefish/display/screen.h"
#include "pages/display/displaymap.h"
#include "ui/button.h"
#include "ui/cell_layout.h"
#include "ui/dialog_window.h"
#include "ui/label.h"
#include "ui/segmented_control.h"
#include "ui/slider.h"
#include "ui/switch.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/rowcombobox.h"
#include "widgets/sections.h"
#include "widgets/sliderrow.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace cutefish;
using namespace cutefish::display;
using namespace cutefish::ui;
using namespace std::chrono_literals;
using cutefish::i18n::format;
using cutefish::i18n::tr;
using cutefish::i18n::trc;
using cutefish::i18n::trn;

namespace settings {

// A time of day in the user's short time format, such as "6:00 PM".
static std::string timeOfDay(int minutes)
{
    return base::Locale::system().toString(base::ClockTime{minutes / 60, minutes % 60},
                                           base::Locale::FormatType::Short);
}

static std::string percent(double scale)
{
    // TRANSLATORS: a percentage, such as "92%".
    return format(tr("{percent}%"), {{"percent", std::to_string(int(std::lround(scale * 100)))}});
}

// A menu item marked as the best choice for the screen.
static std::string recommended(const std::string& item)
{
    return format(tr("{item} (Recommended)"), {{"item", item}});
}

namespace {

// Brightness of one display, addressed by its DRM connector name ("card0-eDP-1").
class Brightness
{
public:
    Brightness()
        : m_service(base::dbus::Connection::session(), "org.cutefish.Services", "/org/cutefish/Services/Brightness",
                    "org.cutefish.Services.Brightness")
    {
        m_matches.push_back(m_service.onSignal("displaysChanged", [this](const base::dbus::Message&) { refresh(); }));
        m_matches.push_back(
                m_service.onSignal("displayBrightnessChanged", [this](const base::dbus::Message& message) {
                    std::string display;
                    int32_t value = 0;
                    if (message.read(display, value))
                        handleValueChanged(display, value);
                }));
    }

    void setDisplay(const std::string& display)
    {
        if (m_display == display)
            return;
        m_display = display;
        refresh();
    }

    bool available() const { return m_available; }
    // 1 to 100.
    int value() const { return m_value; }

    void setValue(int value)
    {
        if (m_available)
            m_service.send("setDisplayBrightness", m_display, int32_t(value));
    }

    // available() or value() changed.
    base::Signal<> changed;

private:
    // Read at once, as the row is shown or not from the page's first frame.
    void refresh()
    {
        const auto displays = m_service.call("displays").value<std::vector<std::string>>();
        const bool available = !m_display.empty() && displays
                               && std::find(displays->begin(), displays->end(), m_display) != displays->end();
        if (available) {
            if (const auto value = m_service.call("displayBrightness", m_display).value<int32_t>())
                handleValueChanged(m_display, *value);
        }
        if (m_available != available) {
            m_available = available;
            changed.emit();
        }
    }

    void handleValueChanged(const std::string& display, int value)
    {
        if (display != m_display || value < 0 || m_value == value)
            return;
        m_value = value;
        changed.emit();
    }

    base::dbus::Proxy m_service;
    std::vector<base::dbus::Match> m_matches;
    std::string m_display;
    bool m_available = false;
    int m_value = 0;
};

class HalfRow : public ListRow
{
public:
    using ListRow::ListRow;

    void setControl(View* control) { m_control = control; }

protected:
    void layout() override
    {
        const double width = std::round((geometry().width - 2 * metrics::cardHorizontalPadding) / 2);
        if (m_control && m_control->layoutHints().preferredWidth != width)
            m_control->setLayoutHints({.preferredWidth = width});
        ListRow::layout();
    }

private:
    View* m_control = nullptr;
};

// The half-hour steps of a day; a time set some other way shows as the nearest.
class TimeComboBox : public RowComboBox
{
public:
    TimeComboBox()
    {
        std::vector<std::string> times;
        for (int step = 0; step < 48; ++step)
            times.push_back(timeOfDay(step * 30));
        setItems(std::move(times));
        onActivated = [this](int index) {
            if (onPicked)
                onPicked(index * 30);
        };
    }

    void setMinutes(int minutes) { setCurrentIndex(int(std::lround(minutes / 30.0)) % 48); }

    std::function<void(int minutes)> onPicked;
};

class DisplayPage : public Page
{
public:
    explicit DisplayPage(SettingsWindow& window)
        : Page(window, tr("Display"))
        , m_displayConfig(base::dbus::Connection::session(), "org.cutefish.DisplayConfig",
                          "/org/cutefish/DisplayConfig1", "org.cutefish.DisplayConfig1")
    {
        m_quickModeSection = content()->addChild<ColumnLayout>();
        m_quickModeSection->setSpacing(metrics::sectionLabelSpacing);
        m_quickModeSection->setLayoutHints({.fillWidth = true});
        m_quickModeSection->setName("display:quickmode-section");
        auto* quickLabel = m_quickModeSection->addChild<SectionLabel>();
        quickLabel->setText(tr("Display mode"));
        m_quickMode = m_quickModeSection->addChild<SegmentedControl>();
        m_quickMode->setName("display:quickmode");
        m_quickMode->setLayoutHints({.fillWidth = true});
        m_quickMode->setItems(std::vector<std::string>{tr("Extend"), tr("Mirror"), tr("External Only"),
                                                       tr("Internal Only")});
        m_quickMode->onCurrentChanged = [this](int index) {
            if (m_syncingQuickMode)
                return;
            static const char* const kModes[] = {"extend", "mirror", "external-only", "internal-only"};
            if (index >= 0 && index < 4 && m_displayConfig.isValid())
                m_displayConfig.send("SetDisplayMode", std::string(kModes[index]));
        };

        m_screens = content()->addChild<ColumnLayout>();
        m_screens->setLayoutHints({.fillWidth = true});
        m_screenName = m_screens->addChild<SectionLabel>();
        m_screenName->setName("display:name");
        m_picker = m_screens->addChild<Card>();
        m_picker->setName("display:picker");
        m_map = m_picker->addChild<DisplayMap>(outputs());
        m_map->onSelected = [this](int row) { selectScreen(row); };
        auto* controls = m_picker->addChild<RowLayout>();
        controls->setLayoutHints({.fillWidth = true});
        controls->setSpacing(metrics::controlSpacing);
        m_selector = controls->addChild<RowComboBox>();
        m_selector->setName("display:selector");
        m_selector->onActivated = [this](int row) { selectScreen(row); };
        controls->addChild<View>()->setLayoutHints({.fillWidth = true});
        m_arrange = controls->addChild<Button>(tr("Arrange…"));
        m_arrange->setName("display:arrange");
        m_arrange->onClicked = [this] {
            m_dialog = std::make_unique<ArrangeDialog>(settingsWindow(), outputs(), currentRow());
            m_dialog->show();
        };

        m_screenPage = m_screens->addChild<ColumnLayout>();
        m_screenPage->setSpacing(metrics::cardSpacing);
        m_screenPage->setLayoutHints({.fillWidth = true});
        buildModes();
        buildArrangement();

        m_errorCard = content()->addChild<Card>();
        m_errorCard->setName("display:error");
        m_error = m_errorCard->addChild<Label>();
        m_error->setWrap(true);
        m_error->setLayoutHints({.fillWidth = true});

        buildNightLight();

        m_brightnessTimer.setSingleShot(true);
        m_brightnessTimer.setInterval(100ms);
        m_brightnessTimer.onTimeout = [this] {
            m_brightness.setValue(int(std::lround(m_brightnessSlider->slider()->value())));
        };
        m_temperatureTimer.setSingleShot(true);
        m_temperatureTimer.setInterval(100ms);
        m_temperatureTimer.onTimeout = [this] { m_nightLight.setTemperature(m_pendingTemperature); };

        m_subscriptions.push_back(m_screen.stateChanged.connect([this] { updateScreens(); }));
        m_subscriptions.push_back(m_screen.outputModel().rowsChanged.connect([this] { updateScreens(); }));
        m_subscriptions.push_back(m_screen.outputModel().changed.connect([this] { updateScreens(); }));
        m_subscriptions.push_back(m_brightness.changed.connect([this] { updateBrightness(); }));
        m_subscriptions.push_back(m_nightLight.changed.connect([this] { updateNightLight(); }));
        updateScreens();
        updateNightLight();
    }

    ~DisplayPage() override
    {
        m_subscriptions.clear();
    }

private:
    OutputModel& outputs() { return m_screen.outputModel(); }
    int currentRow() const { return std::max(0, m_selector->currentIndex()); }

    void selectScreen(int row)
    {
        m_selectedId = outputs().id(row);
        updateScreens();
    }

    void buildModes()
    {
        m_modes = m_screenPage->addChild<Card>(Card::Style::List);
        m_brightnessRow = m_modes->addChild<HalfRow>(tr("Brightness"));
        m_brightnessRow->setName("display:brightness");
        m_brightnessRow->setInteractive(false);
        m_brightnessRow->setMinimumRowHeight(metrics::controlRowHeight);
        m_brightnessSlider = m_brightnessRow->addContent<RowSlider>();
        m_brightnessRow->setControl(m_brightnessSlider);
        Slider* slider = m_brightnessSlider->slider();
        slider->setRange(1, 100);
        slider->setStepSize(1);
        slider->onMoved = [this](double) { m_brightnessTimer.start(); };
        slider->setValueToolTip([](double value) { return std::to_string(std::lround(value)); });

        m_resolution = m_modes->addChild<ComboRow>(tr("Resolution"))->control();
        m_resolution->setName("display:resolution");
        m_resolution->onActivated = [this](int index) { outputs().setResolutionIndex(currentRow(), index); };

        m_refreshRate = m_modes->addChild<ComboRow>(tr("Refresh rate"))->control();
        m_refreshRate->setName("display:refresh");
        m_refreshRate->onActivated = [this](int index) { outputs().setRefreshRateIndex(currentRow(), index); };

        m_scale = m_modes->addChild<ComboRow>(tr("Scale"))->control();
        m_scale->setName("display:scale");
        m_scale->onActivated = [this](int index) {
            const std::vector<double> scales = outputs().supportedScales();
            if (index >= 0 && index < int(scales.size()))
                outputs().setScale(currentRow(), scales[index]);
        };

        // Paired with the labels as the old rotation pictures were.
        m_rotation = m_modes->addChild<ComboRow>(tr("Rotation"))->control();
        m_rotation->setItems(std::vector<std::string>{trc("rotation", "Normal"), "90°", "180°", "270°"});
        m_rotation->setName("display:rotation");
        m_rotation->onActivated = [this](int index) {
            static const int rotations[] = {OutputModel::None, OutputModel::Left, OutputModel::Inverted,
                                            OutputModel::Right};
            if (index >= 0 && index < 4)
                outputs().setRotation(currentRow(), rotations[index]);
        };
    }

    // How a screen sits among the others.
    void buildArrangement()
    {
        m_arrangement = m_screenPage->addChild<Card>(Card::Style::List);
        m_arrangement->setName("display:arrangement");
        m_enabled = m_arrangement->addChild<SwitchRow>(tr("Enabled"));
        m_enabled->onToggled = [this](bool checked) {
            if (!outputs().setEnabled(currentRow(), checked))
                updateScreens();
        };
        // A screen stops being primary only when another one takes over, so
        // the switch turns on and never off.
        m_primary = m_arrangement->addChild<SwitchRow>(tr("Primary"));
        m_primary->onToggled = [this](bool) {
            if (!outputs().setPrimary(currentRow()))
                updateScreens();
        };
        m_modeRow = m_arrangement->addChild<ComboRow>(tr("Mode"));
        m_mode = m_modeRow->control();
        m_mode->setName("display:mode");
        m_mode->onActivated = [this](int index) {
            if (index >= 0 && index < int(m_sourceIndices.size()))
                outputs().setReplicationSourceIndex(currentRow(), m_sourceIndices[index]);
        };
    }

    void buildNightLight()
    {
        m_nightCard = content()->addChild<Card>(Card::Style::List);
        m_nightCard->setName("display:nightlight");
        m_nightSwitch = m_nightCard->addChild<SwitchRow>(tr("Night Light"));
        m_nightSwitch->onToggled = [this](bool checked) { m_nightLight.setEnabled(checked); };

        m_temperature = m_nightCard->addChild<SliderRow>(tr("Color temperature"));
        m_temperature->setCaptions(tr("Less warm"), tr("More warm"));
        m_temperature->setRange(0, 1);
        m_temperature->onMoved = [this](double value) {
            m_pendingTemperature = value;
            m_temperatureTimer.start();
        };
        m_temperature->onPressedChanged = [this] {
            const bool pressed = m_temperature->isPressed();
            // The last move goes out before the preview ends, or it would only be saved.
            if (!pressed && m_temperatureTimer.isActive()) {
                m_temperatureTimer.stop();
                m_nightLight.setTemperature(m_pendingTemperature);
            }
            m_nightLight.setPreview(pressed);
        };

        m_schedule = m_nightCard->addChild<ComboRow>(tr("Schedule"))->control();
        m_schedule->setItems(std::vector<std::string>{tr("Never"), tr("Sunset to sunrise"), tr("Custom")});
        m_schedule->setName("display:schedule");
        m_schedule->onActivated = [this](int index) { m_nightLight.setSchedule(index); };

        m_sunsetRow = m_nightCard->addChild<ListRow>(tr("Sunset"));
        m_sunsetRow->setName("display:sunset");
        m_sunsetRow->setInteractive(false);
        m_sunset = m_sunsetRow->addContent<SecondaryLabel>();
        m_sunriseRow = m_nightCard->addChild<ListRow>(tr("Sunrise"));
        m_sunriseRow->setInteractive(false);
        m_sunrise = m_sunriseRow->addContent<SecondaryLabel>();

        m_fromRow = m_nightCard->addChild<ListRow>(tr("From"));
        m_fromRow->setName("display:from");
        m_fromRow->setInteractive(false);
        m_from = m_fromRow->addContent<TimeComboBox>();
        m_from->onPicked = [this](int minutes) { m_nightLight.setCustomStart(minutes); };
        m_toRow = m_nightCard->addChild<ListRow>(tr("To"));
        m_toRow->setInteractive(false);
        m_to = m_toRow->addContent<TimeComboBox>();
        m_to->onPicked = [this](int minutes) { m_nightLight.setCustomEnd(minutes); };

        Card* cornersCard = content()->addChild<Card>(Card::Style::List);
        m_roundedCornersSwitch = cornersCard->addChild<SwitchRow>(tr("Rounded screen corners"));
        m_roundedCornersSwitch->setName("display:roundedCorners");
        bool rounded = base::Settings(base::paths::cutefishConfig("shell"))
                               .boolValue("Display/RoundedCorners", false);
        if (m_displayConfig.isValid()) {
            if (const auto value = m_displayConfig.call("RoundedCorners").value<bool>())
                rounded = *value;
        }
        m_roundedCornersSwitch->setChecked(rounded);
        m_roundedCornersSwitch->onToggled = [this](bool checked) {
            if (m_displayConfig.isValid())
                m_displayConfig.send("SetRoundedCorners", checked);
        };
    }

    void updateScreens()
    {
        OutputModel& model = outputs();
        const int count = model.count();
        int selected = -1;
        int primary = 0;
        int enabled = 0;
        std::vector<std::string> names;
        for (int index = 0; index < count; ++index) {
            if (model.id(index) == m_selectedId)
                selected = index;
            if (model.isPrimary(index))
                primary = index;
            if (model.isEnabled(index))
                ++enabled;
            std::string name = model.name(index);
            if (name.empty())
                name = tr("Screen");
            if (!model.isEnabled(index))
                name = format(tr("{name} (Off)"), {{"name", name}});
            else if (model.replicationSourceIndex(index))
                name = format(tr("{name} (Mirroring)"), {{"name", name}});
            names.push_back(name);
        }
        const int row = selected < 0 ? primary : selected;
        m_selectedId = model.id(row);
        setItems(m_selector, names);
        m_selector->setCurrentIndex(count ? row : -1);
        m_selector->setLayoutHints({.fillWidth = true, .maximumWidth = std::ceil(m_selector->sizeHint().width),
                                    .margins = {-Theme::current().largeSpacing, 0, 0, 0}});
        m_screens->setVisible(count > 0);
        m_screens->setSpacing(count > 1 ? metrics::cardSpacing : metrics::sectionLabelSpacing);
        m_screenName->setVisible(count == 1);
        m_screenName->setText(model.name(row).empty() ? tr("Screen") : model.name(row));
        m_picker->setVisible(count > 1);
        m_map->refresh(row);
        const bool editable = m_screen.available() && !m_screen.busy() && !m_screen.pendingConfirmation();
        m_arrange->setEnabled(editable && m_map->screenCount() > 1);
        m_screenPage->setEnabled(editable);
        if (m_dialog && m_dialog->isOpen() && (!editable || !m_dialog->matches(model)))
            m_dialog->close();
        updateQuickMode();

        if (count > 0) {
            const std::vector<std::string> resolutions = model.resolutions(row);
            std::vector<std::string> resolutionItems;
            for (int i = 0; i < int(resolutions.size()); ++i) {
                // "Recommended" is only a hint while choosing.
                resolutionItems.push_back(i == model.recommendedResolutionIndex(row) ? recommended(resolutions[i])
                                                                                     : resolutions[i]);
            }
            setItems(m_resolution, resolutionItems);
            m_resolution->setCurrentIndex(model.resolutionIndex(row));
            const int resolution = m_resolution->currentIndex();
            m_resolution->setDisplayText(resolution >= 0 && resolution < int(resolutions.size())
                                             ? resolutions[resolution]
                                             : std::string());

            setItems(m_refreshRate, model.refreshRates(row));
            m_refreshRate->setCurrentIndex(std::max(0, model.refreshRateIndex(row)));

            const std::vector<double> scales = model.supportedScales();
            std::vector<std::string> scaleItems;
            int nearest = 0;
            for (int i = 0; i < int(scales.size()); ++i) {
                const bool recommendedScale = std::abs(scales[i] - model.recommendedScale(row)) < 0.001;
                scaleItems.push_back(recommendedScale ? recommended(percent(scales[i])) : percent(scales[i]));
                // The nearest step, for a scale set some other way.
                if (std::abs(scales[i] - model.scale(row)) < std::abs(scales[nearest] - model.scale(row)))
                    nearest = i;
            }
            setItems(m_scale, scaleItems);
            m_scale->setCurrentIndex(nearest);
            m_scale->setDisplayText(percent(scales[nearest]));

            static const int rotations[] = {OutputModel::None, OutputModel::Left, OutputModel::Inverted,
                                            OutputModel::Right};
            const auto rotation = std::find(std::begin(rotations), std::end(rotations), model.rotation(row));
            m_rotation->setCurrentIndex(rotation == std::end(rotations) ? 0 : int(rotation - std::begin(rotations)));

            m_modes->setVisible(model.isEnabled(row));
            m_arrangement->setVisible(count > 1);
            m_enabled->setChecked(model.isEnabled(row));
            m_enabled->control()->setEnabled(!model.isEnabled(row) || enabled > 1);
            m_primary->setChecked(model.isPrimary(row));
            m_primary->control()->setEnabled(model.isEnabled(row) && !model.isPrimary(row)
                                             && !model.replicationSourceIndex(row));
            updateMode(row);
        }
        const auto connector = model.drmConnector(row);
        if (connector != m_connector) {
            if (m_brightnessTimer.isActive()) {
                m_brightnessTimer.stop();
                m_brightness.setValue(int(std::lround(m_brightnessSlider->slider()->value())));
            }
            m_connector = connector;
            m_brightness.setDisplay(connector);
        }
        updateBrightness();

        m_errorCard->setVisible(m_screen.loaded() && (!m_screen.available() || !m_screen.error().empty()));
        m_error->setText(m_screen.available() ? m_screen.error()
                                              : tr("Display configuration is unavailable in this session."));
        updateConfirmation();
    }

    void updateQuickMode()
    {
        OutputModel& model = outputs();
        const int count = model.count();
        bool hasInternal = false;
        bool hasExternal = false;
        bool anyInternalEnabled = false;
        bool anyExternalEnabled = false;
        bool allEnabledMirrored = true;
        int enabledCount = 0;
        for (int row = 0; row < count; ++row) {
            const bool internal = model.isInternal(row);
            hasInternal |= internal;
            hasExternal |= !internal;
            if (!model.isEnabled(row))
                continue;
            ++enabledCount;
            if (internal)
                anyInternalEnabled = true;
            else
                anyExternalEnabled = true;
            if (model.replicationSourceIndex(row) == 0 && !model.isPrimary(row))
                allEnabledMirrored = false;
        }
        const bool showQuickMode = hasInternal && hasExternal && m_screen.available();
        m_quickModeSection->setVisible(showQuickMode);
        m_quickModeSection->setEnabled(!m_screen.busy() && !m_screen.pendingConfirmation());
        if (!showQuickMode)
            return;

        int modeIndex = -1;
        if (anyInternalEnabled && !anyExternalEnabled)
            modeIndex = 3; // Internal Only
        else if (!anyInternalEnabled && anyExternalEnabled)
            modeIndex = 2; // External Only
        else if (anyInternalEnabled && anyExternalEnabled)
            modeIndex = (enabledCount > 1 && allEnabledMirrored) ? 1 : 0; // Mirror : Extend

        m_syncingQuickMode = true;
        if (modeIndex >= 0)
            m_quickMode->setCurrentIndex(modeIndex);
        m_syncingQuickMode = false;
    }

    void updateMode(int row)
    {
        const auto& model = outputs();
        const int count = model.count();
        m_modeRow->setVisible((model.capabilities(row) & 4) != 0);
        m_modeRow->setEnabled(model.isEnabled(row));
        const auto sources = model.replicationSources(row);
        std::vector<std::string> choices{sources.front()};
        m_sourceIndices = {0};
        for (int other = 0; other < count; ++other) {
            if (other == row || !model.isEnabled(other) || !(model.capabilities(other) & 4))
                continue;
            const int index = other < row ? other + 1 : other;
            const int mirror = model.replicationSourceIndex(other);
            if (mirror && mirror != (row < other ? row + 1 : row))
                continue;
            choices.push_back(sources[index]);
            m_sourceIndices.push_back(index);
        }
        setItems(m_mode, choices);
        const auto source = std::find(m_sourceIndices.begin(), m_sourceIndices.end(),
                                      model.replicationSourceIndex(row));
        m_mode->setCurrentIndex(int(source - m_sourceIndices.begin()));
    }

    void updateBrightness()
    {
        m_brightnessRow->setVisible(m_brightness.available());
        if (!m_brightnessSlider->slider()->isPressed() && !m_brightnessTimer.isActive())
            m_brightnessSlider->slider()->setValue(m_brightness.value());
    }

    // Only when they change, so an open menu stays as it is.
    void setItems(RowComboBox* box, const std::vector<std::string>& items)
    {
        std::vector<std::string>& shown = m_items[box];
        if (shown == items)
            return;
        shown = items;
        box->setItems(items);
    }

    // The compositor reverts the previewed mode on its own deadline; the
    // dialog only relays it and goes away with the preview.
    void updateConfirmation()
    {
        if (!m_screen.pendingConfirmation()) {
            m_confirmation.reset();
            return;
        }
        const int seconds = m_screen.confirmationSeconds();
        const std::string text = trn("The previous settings come back in {n} second.",
                                     "The previous settings come back in {n} seconds.", seconds);
        if (m_confirmation) {
            m_confirmation->setText(text);
            return;
        }
        m_confirmation = std::make_unique<ConfirmDialog>(&settingsWindow().window(),
                                                         tr("Keep these display settings?"), text);
        m_confirmation->setCancelText(tr("Revert"));
        m_confirmation->setConfirmText(tr("Keep"));
        m_confirmation->onAccepted = [this] { m_screen.keep(); };
        m_confirmation->onRejected = [this] { m_screen.revert(); };
        m_confirmation->show();
    }

    void updateNightLight()
    {
        m_nightCard->setVisible(m_nightLight.available());
        m_nightCard->setEnabled(m_nightLight.loaded());
        m_nightSwitch->setChecked(m_nightLight.enabled());
        m_temperature->setValue(m_nightLight.temperature());
        m_schedule->setCurrentIndex(m_nightLight.schedule());
        const bool sunsetToSunrise = m_nightLight.schedule() == NightLight::SunsetToSunrise;
        const bool custom = m_nightLight.schedule() == NightLight::Custom;
        m_sunsetRow->setVisible(sunsetToSunrise);
        m_sunriseRow->setVisible(sunsetToSunrise);
        m_sunset->setText(timeOfDay(m_nightLight.sunset()));
        m_sunrise->setText(timeOfDay(m_nightLight.sunrise()));
        m_fromRow->setVisible(custom);
        m_toRow->setVisible(custom);
        m_from->setMinutes(m_nightLight.customStart());
        m_to->setMinutes(m_nightLight.customEnd());
    }

    Screen m_screen;
    base::dbus::Proxy m_displayConfig;
    NightLight m_nightLight;
    Brightness m_brightness;
    base::Timer m_brightnessTimer;
    base::Timer m_temperatureTimer;
    double m_pendingTemperature = 0;
    bool m_syncingQuickMode = false;
    ColumnLayout* m_quickModeSection;
    SegmentedControl* m_quickMode;
    std::string m_selectedId;
    std::string m_connector;
    ColumnLayout* m_screens;
    SectionLabel* m_screenName;
    Card* m_picker;
    DisplayMap* m_map;
    RowComboBox* m_selector;
    Button* m_arrange;
    std::unique_ptr<ArrangeDialog> m_dialog;
    ColumnLayout* m_screenPage;
    Card* m_modes;
    HalfRow* m_brightnessRow;
    RowSlider* m_brightnessSlider;
    RowComboBox* m_resolution;
    RowComboBox* m_refreshRate;
    RowComboBox* m_scale;
    RowComboBox* m_rotation;
    Card* m_arrangement;
    SwitchRow* m_enabled;
    SwitchRow* m_primary;
    ComboRow* m_modeRow;
    RowComboBox* m_mode;
    std::vector<int> m_sourceIndices;
    Card* m_errorCard;
    Label* m_error;
    Card* m_nightCard;
    SwitchRow* m_nightSwitch;
    SliderRow* m_temperature;
    RowComboBox* m_schedule;
    ListRow* m_sunsetRow;
    Label* m_sunset;
    ListRow* m_sunriseRow;
    Label* m_sunrise;
    ListRow* m_fromRow;
    TimeComboBox* m_from;
    ListRow* m_toRow;
    TimeComboBox* m_to;
    SwitchRow* m_roundedCornersSwitch;
    std::unique_ptr<ConfirmDialog> m_confirmation;
    std::map<RowComboBox*, std::vector<std::string>> m_items;
    std::vector<base::Subscription> m_subscriptions;
};

} // namespace

static const PageRegistration registration("display", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<DisplayPage>(window);
});

} // namespace settings
