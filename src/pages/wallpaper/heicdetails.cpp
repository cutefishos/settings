// SPDX-License-Identifier: BSD-3-Clause
#include "heicdetails.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <optional>

#include "base/i18n.h"
#include "base/paths.h"
#include "base/settings.h"
#include "ui/image_view.h"
#include "ui/label.h"
#include "ui/scroll_view.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "widgets/standardbutton.h"
#include "widgets/metrics.h"

using cutefish::i18n::format;
using cutefish::i18n::tr;
using namespace cutefish;
using namespace cutefish::ui;
namespace settings {
namespace {
std::string timeOfDay(double fraction)
{
    // Never round the last instant of the day into tomorrow. Preserve seconds
    // for irregular schedules, while exact minutes look like the native clock.
    const int seconds = std::clamp(int(std::lround(fraction * 86400)), 0, 86399);
    char time[16];
    if (seconds % 60)
        std::snprintf(time, sizeof(time), "%02d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else
        std::snprintf(time, sizeof(time), "%02d:%02d", seconds / 3600, seconds / 60 % 60);
    return time;
}
std::string angle(double d)
{
    char buf[64];
    auto [p, e] = std::to_chars(buf, buf + sizeof(buf), d, std::chars_format::general, 5);
    return e == std::errc{} ? std::string(buf, p) : std::string();
}
std::optional<double> coord(const std::string& s, double limit)
{
    if (s.empty()) return {};
    auto begin = s.data(), end = begin + s.size();
    if (*begin == '+') {
        if (++begin == end || *begin == '-') return {};
    }
    double d = 0;
    auto [p, e] = std::from_chars(begin, end, d, std::chars_format::fixed);
    return e == std::errc{} && p == end && std::isfinite(d) && std::abs(d) <= limit ? std::optional(d) : std::nullopt;
}

void addSolarEditor(ColumnLayout* holder)
{
    auto* toggle = holder->addChild<StandardButton>(tr("Solar location…"));
    toggle->setName("heic:location");
    auto* form = holder->addChild<ColumnLayout>();
    form->setLayoutHints({.fillWidth = true});
    form->setVisible(false);
    auto* hint = form->addChild<Label>(tr("Enter decimal degrees. Leave both fields blank to remove the location. Coordinates stay on this device."));
    hint->setWrap(true); hint->setLayoutHints({.fillWidth = true});
    form->addChild<Label>(tr("Latitude (−90 to 90)"));
    auto* lat = form->addChild<TextField>(); lat->setMaximumLength(32);
    form->addChild<Label>(tr("Longitude (−180 to 180)"));
    auto* lon = form->addChild<TextField>(); lon->setMaximumLength(32);
    auto* save = form->addChild<StandardButton>(tr("Save coordinates"));
    auto* error = form->addChild<Label>();
    error->setWrap(true); error->setVisible(false);
    toggle->onClicked = [form, lat, lon, error] {
        if (!form->isVisible()) {
            base::Settings cfg(base::paths::cutefishConfig("wallpaper"));
            lat->setText(cfg.stringValue("WallpaperSolar/Latitude"));
            lon->setText(cfg.stringValue("WallpaperSolar/Longitude"));
            error->setVisible(false);
        }
        form->setVisible(!form->isVisible());
    };
    save->onClicked = [form, lat, lon, error] {
        base::Settings cfg(base::paths::cutefishConfig("wallpaper"));
        if (lat->text().empty() && lon->text().empty()) {
            cfg.remove("WallpaperSolar/Latitude");
            cfg.remove("WallpaperSolar/Longitude");
        }
        else {
            auto a = coord(lat->text(), 90), b = coord(lon->text(), 180);
            if (!a || !b) {
                error->setText(tr("Enter both coordinates using a decimal point and the ranges shown."));
                error->setVisible(true); return;
            }
            cfg.setValue("WallpaperSolar/Latitude", *a);
            cfg.setValue("WallpaperSolar/Longitude", *b);
        }
        if (!cfg.sync()) { error->setText(tr("Could not save the coordinates.")); error->setVisible(true); return; }
        form->setVisible(false);
    };
}
}

void presentHeicSelection(ColumnLayout& slot, const std::string& selected, const std::string& managedRoot)
{
    auto metadata = cutefish::wallpaper::Asset::load(selected, managedRoot);
    while (!slot.children().empty())
        slot.takeChild(slot.children().back().get());
    if (metadata) slot.addChild<HeicDetails>(*metadata);
    slot.setVisible(metadata.has_value());
}

HeicDetails::HeicDetails(const cutefish::wallpaper::Asset& a)
{
    setName("wallpaper:heic-details");
    setLayoutHints({.fillWidth = true});
    setSpacing(metrics::s);
    auto* name = addChild<Label>(a.name);
    name->setName("heic:name"); name->setWeight(600); name->setLayoutHints({.fillWidth = true});
    const bool solar = !a.solar.empty(), timed = !a.times.empty();
    auto* rule = addChild<Label>(solar ? tr("Changes with the position of the sun")
                    : timed ? tr("Changes with the time of day")
                    : (a.light || a.dark) ? tr("Follows the light or dark appearance") : tr("Still image"));
    rule->setName("heic:rule"); rule->setOpacity(0.72);
    auto makeStrip = [this](const std::string& id) {
        auto* viewport = addChild<ScrollView>();
        viewport->setName(id);
        viewport->setScrollDirections(true, false);
        viewport->setLayoutHints({.fillWidth = true, .preferredHeight = 134, .minimumWidth = 0});
        auto* strip = viewport->setContent<RowLayout>();
        strip->setSpacing(metrics::s);
        return strip;
    };
    RowLayout* strip = nullptr;
    const auto frame = [&](int index, const std::string& caption) {
        const auto p = a.posters.find(index);
        if (p == a.posters.end()) return;
        auto* col = strip->addChild<ColumnLayout>();
        col->setSpacing(metrics::xs);
        col->setLayoutHints({.preferredWidth = 160, .minimumWidth = 160, .maximumWidth = 160});
        auto* picture = col->addChild<ImageView>();
        picture->setName("heic:frame:" + std::to_string(index));
        picture->setLayoutHints({.fillWidth = true, .preferredHeight = 100});
        picture->setThumbnail(true);
        picture->setFillMode(ImageView::FillMode::PreserveAspectCrop);
        picture->setSourceSize({160,100});
        picture->setCornerRadius(Theme::current().bigRadius);
        picture->setSource(p->second);
        auto* label = col->addChild<Label>(caption);
        label->setLayoutHints({.fillWidth = true});
        label->setTextAlignment(Label::TextAlignment::Center);
    };
    if (solar) {
        strip = makeStrip("heic:frames");
        for (const auto& s : a.solar)
            frame(s.index, format(tr("Alt {alt}° · Az {az}°"), {{"alt", angle(s.altitude)}, {"az", angle(s.azimuth)}}));
        addSolarEditor(this);
    }
    if (timed) {
        if (solar) addChild<Label>(tr("Time schedule used without a location"));
        strip = makeStrip(solar ? "heic:fallback-frames" : "heic:frames");
        // The shared reader returns anchors in selection order, including ties.
        for (const auto& [t, i] : a.times) frame(i, timeOfDay(t));
    }
    if (!timed && (a.light || a.dark)) {
        if (solar) addChild<Label>(tr("Appearance used without a location"));
        strip = makeStrip(solar ? "heic:fallback-frames" : "heic:frames");
        if (a.light) frame(*a.light, tr("Light"));
        if (a.dark) frame(*a.dark, tr("Dark"));
    }
}
}
