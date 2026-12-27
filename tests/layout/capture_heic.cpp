// SPDX-License-Identifier: BSD-3-Clause
// Busless visual/integration harness. Nothing here is installed. Only the
// service's library/selection data are provided; the window, page, descriptor
// loader, thumbnails, caption layout and selection presentation are production.
#include <chrono>
#include <clocale>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <libintl.h>
#include <thread>

#include "base/i18n.h"
#include "base/event_loop.h"
#include "ui/application.h"
#include "ui/image_view.h"
#include "widgets/picture.h"
#include "window/settingswindow.h"
#include "pagetest.h"
#include "pages/wallpaper/heicdetails.h"
#include "pages/wallpaper/wallpapergrid.h"

using namespace cutefish::ui;
using settings::testing::findView;
int main(int argc, char** argv)
{
    if (argc < 5) {
        std::cerr << "usage: settings-heic-capture MANAGED_ROOT IMPORTED_COVER OTHER_PHOTO OUTPUT_PNG [SYSTEM_PHOTO ...]\n";
        return 2;
    }
    auto a = cutefish::wallpaper::Asset::load(argv[2], argv[1]);
    if (!a) { std::cerr << "invalid imported fixture\n"; return 1; }
    Application app(argc, argv, Application::Platform::Headless);
    std::setlocale(LC_ALL, "");
    cutefish::i18n::setDomain("cutefish-settings");
    if (const char* loc = std::getenv("SETTINGS_TEST_LOCALEDIR"))
        bindtextdomain("cutefish-settings", loc);
    settings::setDataDirectory(SETTINGS_SOURCE_DIR);
    settings::SettingsWindow win;
    auto& window = win.window();
    window.setScale(1.25); window.resize({1060,720});
    win.switchToPage("background"); win.reveal(); window.grab();
    auto* grid = findView<settings::WallpaperGrid>(window.contentView(), "wallpaper:user");
    auto* sys = findView<settings::WallpaperGrid>(window.contentView(), "wallpaper:system");
    auto* slot = findView<ColumnLayout>(window.contentView(), "wallpaper:detail-slot");
    if (!grid || !slot || !sys) { std::cerr << "missing native widgets\n"; return 1; }
    std::vector<std::string> system;
    for (int i=5; i<argc; ++i) system.emplace_back(argv[i]);
    if (!system.empty()) sys->setWallpapers(system);
    grid->setUserLibrary({argv[2], argv[3]}, argv[1]);
    grid->setCurrent(argv[2], true);
    settings::presentHeicSelection(*slot, argv[2], argv[1]);
    auto* details = findView<settings::HeicDetails>(slot, "wallpaper:heic-details");
    auto* badge = findView(grid, "wallpaper:heic-badge");
    if (!details || !slot->isVisible() || !badge || !badge->isVisible()) return 1;
    const auto ready = [&](auto&& self, View* v) -> bool {
        if (auto* img = dynamic_cast<ImageView*>(v); img && img->status() == ImageView::Status::Loading) return false;
        for (const auto& child : v->children()) if (!self(self, child.get())) return false;
        return true;
    };
    for (int i=0; i<250; ++i) {
        cutefish::base::EventLoop::current()->dispatch();
        window.grab();
        if (ready(ready, slot) && ready(ready, grid) && ready(ready, sys)) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    const auto imagesOk = [&](auto&& self, View* v) -> bool {
        if (auto* img = dynamic_cast<ImageView*>(v); img && img->status() != ImageView::Status::Ready) return false;
        for (const auto& child : v->children()) if (!self(self, child.get())) return false;
        return true;
    };
    if (!imagesOk(imagesOk, slot) || !imagesOk(imagesOk, grid) || !window.grab().savePng(argv[4])) {
        std::cerr << "native thumbnails or capture failed\n"; return 1;
    }
    grid->setCurrent(argv[3], true);
    settings::presentHeicSelection(*slot, argv[3], argv[1]); window.grab();
    if (slot->isVisible() || !badge->isVisible() || !slot->children().empty()) {
        std::cerr << "static selection retained details or removed a neighboring HEIC badge\n"; return 1;
    }
    return 0;
}
