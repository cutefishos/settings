// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

#include "base/i18n.h"
#include "cutefish/appearance/appearance.h"
#include "ui/icon.h"
#include "ui/layout.h"
#include "ui/cell_layout.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/imageselectionitem.h"
#include "widgets/listrow.h"
#include "widgets/rowcombobox.h"
#include "widgets/metrics.h"
#include "widgets/picture.h"
#include "widgets/rowicon.h"
#include "widgets/sections.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace cutefish::ui;
using cutefish::appearance::Appearance;
using cutefish::i18n::tr;

namespace settings {

namespace {

constexpr std::array<Color, 7> kAccentColors = {accent::blue, accent::red, accent::green, accent::purple,
                                                accent::pink, accent::orange, accent::grey};

// Children at their preferred sizes, left to right, with as much of the
// spacing as the width leaves, down to the minimum.
class FittingRow : public View
{
public:
    FittingRow(double spacing, double minimumSpacing)
        : m_spacing(spacing)
        , m_minimumSpacing(minimumSpacing)
    {
    }

    SizeF sizeHint() const override { return {childrenWidth() + gaps() * m_spacing, childrenHeight()}; }
    double heightForWidth(double) const override { return childrenHeight(); }
    double minimumWidth() const { return childrenWidth() + gaps() * m_minimumSpacing; }

protected:
    void layout() override
    {
        const double fitted = gaps() > 0 ? (geometry().width - childrenWidth()) / gaps() : 0;
        const double spacing = std::clamp(fitted, m_minimumSpacing, m_spacing);
        double x = 0;
        for (const auto& child : children()) {
            const SizeF size = child->sizeHint();
            child->setGeometry({std::round(x), 0, size.width, size.height});
            x += size.width + spacing;
        }
    }

private:
    double childrenWidth() const
    {
        double width = 0;
        for (const auto& child : children())
            width += child->sizeHint().width;
        return width;
    }

    double childrenHeight() const
    {
        double height = 0;
        for (const auto& child : children())
            height = std::max(height, child->sizeHint().height);
        return height;
    }

    double gaps() const { return children().empty() ? 0 : double(children().size() - 1); }

    double m_spacing;
    double m_minimumSpacing;
};

// One accent colour: a dot, ringed in its own colour while chosen or pressed.
// The dot is a parallel curve of the ring, so both snap to the same circle
// and the gap is even all round.
class AccentSwatch : public View
{
public:
    explicit AccentSwatch(Color color)
        : m_color(color)
    {
        m_check = addChild<Icon>("check");
    }

    void setChecked(bool checked)
    {
        if (checked == m_checked)
            return;
        m_checked = checked;
        requestLayout();
        requestPaint();
    }

    // The ring sits smallSpacing inside the cell, the dot as much inside the ring.
    SizeF sizeHint() const override
    {
        const double side = 30 + Theme::current().largeSpacing * 2;
        return {side, side};
    }
    bool acceptsPointer() const override { return true; }

    std::function<void()> onClicked;

protected:
    void layout() override
    {
        const Theme& theme = Theme::current();
        const RectF dot = localRect().shrunk(Margins::all(2 * theme.smallSpacing));
        const double size = dot.height * 0.6;
        m_check->setSize(size);
        m_check->setColor(theme.highlightedText);
        m_check->setVisible(m_checked);
        m_check->setGeometry({dot.x + (dot.width - size) / 2, dot.y + (dot.height - size) / 2, size, size});
    }

    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const RectF ring = localRect().shrunk(Margins::all(theme.smallSpacing));
        const RoundedShape circle{ring.width / 2, 0, Corners::Circular};
        if (m_checked || m_pressed)
            painter.drawRoundedRect(ring, circle, Color{0, 0, 0, 0}, 3, m_color.withAlpha(m_pressed ? 0.6 : 0.4));
        painter.drawRoundedRect(ring.shrunk(Margins::all(theme.smallSpacing)),
                                {circle.radius, theme.smallSpacing, Corners::Circular}, m_color);
    }

    void pointerPress(const PointerEvent& event) override
    {
        if (event.button != MouseButton::Left)
            return;
        m_pressed = true;
        requestPaint();
    }

    void pointerRelease(const PointerEvent& event) override
    {
        if (!m_pressed)
            return;
        m_pressed = false;
        requestPaint();
        if (localRect().contains(event.position) && onClicked)
            onClicked();
    }

private:
    Color m_color;
    Icon* m_check;
    bool m_checked = false;
    bool m_pressed = false;
};

class AppearancePage : public Page
{
public:
    explicit AppearancePage(SettingsWindow& window)
        : Page(window, tr("Appearance"))
    {
        Section* modes = content()->addChild<Section>(tr("Appearance"));
        Card* modeCard = modes->addChild<Card>();
        FittingRow* tiles = modeCard->addChild<FittingRow>(metrics::tileSpacing, metrics::xxs);
        // The 100x68 artwork at its own size inside the 4px inset.
        const SizeF preview{108, 76};
        m_light = tiles->addChild<ImageSelectionItem>(dataPath("images/light_mode.svg"), tr("Light"), preview);
        m_light->onClicked = [this] { chooseDarkMode(false); };
        m_dark = tiles->addChild<ImageSelectionItem>(dataPath("images/dark_mode.svg"), tr("Dark"), preview);
        m_dark->onClicked = [this] { chooseDarkMode(true); };
        m_auto = tiles->addChild<ImageSelectionItem>(dataPath("images/auto_mode.svg"), tr("Auto"), preview);
        m_auto->onClicked = [this] { m_appearance.setDarkModeSchedule(Appearance::SunsetToSunrise); };

        Section* accents = content()->addChild<Section>(tr("Accent color"));
        Card* accentCard = accents->addChild<Card>();
        // The ring sits smallSpacing inside its cell; it, like a preview's
        // selection ring, starts on the text column, and the last one ends
        // on it at the narrowest, the cells overlapping in their margins.
        const double ringMargin = Theme::current().smallSpacing;
        FittingRow* swatches = accentCard->addChild<FittingRow>(0, -ringMargin);
        for (size_t i = 0; i < kAccentColors.size(); ++i) {
            AccentSwatch* swatch = swatches->addChild<AccentSwatch>(kAccentColors[i]);
            swatch->onClicked = [this, i] { m_appearance.setAccentColor(int(i)); };
            m_swatches.push_back(swatch);
        }
        LayoutHints swatchHints{.fillWidth = true, .minimumWidth = swatches->minimumWidth()};
        swatchHints.margins.left = -ringMargin;
        swatchHints.margins.right = -ringMargin;
        swatches->setLayoutHints(swatchHints);
        tiles->setLayoutHints({.fillWidth = true, .minimumWidth = tiles->minimumWidth()});

        Card* transparency = content()->addChild<Card>(Card::Style::List);
        m_reduceTransparency = transparency->addChild<SwitchRow>(tr("Reduce Transparency"));
        m_reduceTransparency->onToggled = [this](bool checked) { m_appearance.setReduceTransparency(checked); };
        m_disableGlass = transparency->addChild<SwitchRow>(tr("Disable Glass Effect"));
        m_disableGlass->onToggled = [this](bool checked) { m_appearance.setDisableGlass(checked); };
        m_forceFocusNewWindow = transparency->addChild<SwitchRow>(tr("Force Focus New Window"));
        m_forceFocusNewWindow->onToggled = [this](bool checked) { m_appearance.setForceFocusNewWindow(checked); };
        m_reduceMotion = transparency->addChild<SwitchRow>(tr("Reduce Motion"));
        m_reduceMotion->onToggled = [this](bool checked) { m_appearance.setReduceMotion(checked); };
        m_coloredWindowControls = transparency->addChild<SwitchRow>(tr("Colored Window Buttons"));
        m_coloredWindowControls->onToggled = [this](bool checked) { m_appearance.setColoredWindowControls(checked); };
        // How much of the desktop effects to keep: the compositor decides by how
        // long frames take, all of them at full quality, or the cheap forms always.
        ListRow* effects = transparency->addChild<ListRow>(tr("Desktop Effects"));
        effects->setInteractive(false);
        m_effectLevel = effects->addContent<RowComboBox>(
                std::vector<std::string>{tr("Automatic"), tr("Full quality"), tr("Best performance")});
        m_effectLevel->onActivated = [this](int index) { m_appearance.setEffectLevel(index); };

        Card* links = content()->addChild<Card>(Card::Style::List);
        const std::array<std::tuple<const char*, const char*, Color, const char*>, 3> pages = {
                std::tuple{tr("Fonts"), "fonts.svg", Color::rgb(0xFE8433), "fonts"},
                {tr("Icon Theme"), "icontheme.svg", Color::rgb(0x2EC347), "icontheme"},
                {tr("Cursor Style"), "cursor.svg", Color::rgb(0x3385FF), "cursortheme"}};
        for (const auto& [title, icon, tint, id] : pages) {
            NavigationItem* item = links->addChild<NavigationItem>(title);
            item->setLeading<RowIcon>(icon, tint);
            const std::string page = id;
            item->onClicked = [&window, page] { window.pushPage(page); };
        }

        m_subscription = m_appearance.changed.connect([this] { update(); });
        update();
    }

protected:
    void layout() override
    {
        // The theme follows the service too; its colours decide the checks.
        update();
        Page::layout();
    }

private:
    bool autoDarkMode() const { return m_appearance.darkModeSchedule() == Appearance::SunsetToSunrise; }

    void chooseDarkMode(bool dark)
    {
        m_appearance.setDarkModeSchedule(Appearance::Never);
        m_appearance.setDarkMode(dark);
    }

    void update()
    {
        const Theme& theme = Theme::current();
        const bool automatic = autoDarkMode();
        m_light->setChecked(!automatic && !theme.darkMode);
        m_dark->setChecked(!automatic && theme.darkMode);
        m_auto->setChecked(automatic);
        for (size_t i = 0; i < m_swatches.size(); ++i)
            m_swatches[i]->setChecked(theme.highlight == kAccentColors[i]);
        m_reduceTransparency->setChecked(m_appearance.reduceTransparency());
        // Reduce Transparency already leaves nothing to see through, so it
        // takes the glass with it: the switch shows that and cannot be turned off.
        const bool reduced = m_appearance.reduceTransparency();
        m_disableGlass->setChecked(reduced || m_appearance.disableGlass());
        m_disableGlass->setEnabled(!reduced);
        m_forceFocusNewWindow->setChecked(m_appearance.forceFocusNewWindow());
        m_reduceMotion->setChecked(m_appearance.reduceMotion());
        m_coloredWindowControls->setChecked(m_appearance.coloredWindowControls());
        m_effectLevel->setCurrentIndex(std::clamp(m_appearance.effectLevel(), 0, m_effectLevel->count() - 1));
    }

    Appearance m_appearance;
    cutefish::base::Subscription m_subscription;
    ImageSelectionItem* m_light;
    ImageSelectionItem* m_dark;
    ImageSelectionItem* m_auto;
    std::vector<AccentSwatch*> m_swatches;
    SwitchRow* m_reduceTransparency;
    SwitchRow* m_disableGlass;
    SwitchRow* m_forceFocusNewWindow;
    SwitchRow* m_reduceMotion;
    SwitchRow* m_coloredWindowControls;
    RowComboBox* m_effectLevel;
};

} // namespace

static const PageRegistration registration("appearance", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<AppearancePage>(window);
});

} // namespace settings
