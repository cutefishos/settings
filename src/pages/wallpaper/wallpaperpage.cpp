// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <filesystem>
#include <memory>
#include <unistd.h>
#include <string>
#include <vector>

#include "base/i18n.h"
#include "base/paths.h"
#include "base/process.h"
#include "base/strings.h"
#include "cutefish/appearance/appearance.h"
#include "pages/wallpaper/wallpapergrid.h"
#include "pages/wallpaper/heicdetails.h"
#include "base/dbus.h"
#include "pages/wallpaper/wallpapers.h"
#include "ui/file_chooser.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/menu.h"
#include "ui/cell_layout.h"
#include "widgets/card.h"
#include "widgets/metrics.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace cutefish;
using namespace cutefish::ui;
using cutefish::i18n::format;
using cutefish::i18n::tr;
using cutefish::i18n::trc;

namespace settings {

namespace {

class WallpaperPage : public Page
{
public:
    explicit WallpaperPage(SettingsWindow& window)
        : Page(window, tr("Wallpaper"))
    {
        Card* card = content()->addChild<Card>();
        card->setSpacing(metrics::sectionSpacing);

        m_user = card->addChild<WallpaperGrid>(tr("Your wallpapers"));
        m_user->setName("wallpaper:user");
        m_user->setLayoutHints({.fillWidth = true});
        m_user->setShowAddWallpaper(true);
        m_user->setRemovable(true);
        m_user->onSelected = [this](const std::string& path) { select(path); };
        m_user->onAddRequested = [this](PointF position) { m_addMenu.popup(&settingsWindow().window(), position); };
        m_user->onRemoveRequested = [this](const std::string& path) { m_appearance.removeUserWallpaper(path); };

        m_status = card->addChild<Label>();
        m_status->setWrap(true);
        m_status->setLayoutHints({.fillWidth = true});
        m_status->setVisible(false);
        m_details = card->addChild<ColumnLayout>();
        m_details->setName("wallpaper:detail-slot");
        m_details->setLayoutHints({.fillWidth = true});
        m_details->setVisible(false);
        m_import.setOomProtectionDropped(true);

        // Mirror the two native cards: user's pictures/details above the system
        // wallpapers and colors. An ordinary JPEG has no detail row.
        card = content()->addChild<Card>();
        card->setSpacing(metrics::sectionSpacing);
        m_system = card->addChild<WallpaperGrid>(trc("wallpaper section", "System"));
        m_system->setName("wallpaper:system");
        m_system->setLayoutHints({.fillWidth = true});
        m_system->setWallpapers(wallpapers::system());
        m_system->onSelected = [this](const std::string& path) { select(path); };

        m_folderColumn = card->addChild<ColumnLayout>();
        m_folderColumn->setSpacing(metrics::sectionSpacing);
        m_folderColumn->setLayoutHints({.fillWidth = true});

        ColumnLayout* colors = card->addChild<ColumnLayout>();
        colors->setSpacing(metrics::cardSpacing);
        colors->setLayoutHints({.fillWidth = true});
        colors->addChild<Label>(tr("Colors"));
        m_swatches = colors->addChild<ColorSwatches>();
        m_swatches->setName("wallpaper:colors");
        m_swatches->setLayoutHints({.fillWidth = true});
        m_swatches->onSelected = [this](const std::string& color) {
            ++m_selection; status({});
            m_appearance.setBackgroundType(1);
            m_appearance.setBackgroundColor(color);
        };

        m_addMenu.addItem(tr("Choose file…"), [this] { chooseFile(); });
        m_addMenu.addItem(tr("Choose folder…"), [this] { chooseFolder(); });

        m_changed = m_appearance.changed.connect([this] { update(); });
        m_folderImagesChanged = m_appearance.wallpaperFolderImagesChanged.connect([this](const std::string& folder) {
            for (size_t i = 0; i < m_folders.size(); ++i) {
                if (m_folders[i] == folder)
                    m_folderGrids[i]->setWallpapers(folderWallpapers(folder));
            }
        });
        update();
    }

private:
    std::vector<std::string> folderWallpapers(const std::string& folder) const
    {
        std::vector<std::string> images = m_appearance.wallpaperFolderImages(folder);
        wallpapers::sortByFileName(images);
        return images;
    }

    static std::string managedRoot()
    {
        return base::paths::dataHome() + "/backgrounds/cutefish/user/medusa-heic";
    }

    void status(const std::string& text)
    {
        m_status->setText(text);
        m_status->setVisible(!text.empty());
    }

    void picked(const std::string& path)
    {
        if (path.empty() || !std::filesystem::path(path).is_absolute()) return;
        const auto ext = base::strings::toAsciiLower(std::filesystem::path(path).extension().string());
        if (ext != ".heic" && ext != ".heif") {
            status({});
            select(path);
            return;
        }
        if (m_import.isRunning()) {
            status(tr("A HEIC wallpaper is already being imported."));
            return;
        }
        if (access(CUTEFISH_HEIC_IMPORTER, X_OK) != 0) {
            status(tr("The native HEIC importer is not installed."));
            return;
        }
        status(tr("Reading HEIC wallpaper…"));
        const auto request = ++m_selection;
        m_import.onFinished = [this, request](int code, bool crashed) {
            const bool superseded = m_selection != request;
            if (code || crashed) {
                if (superseded) return;
                auto why = m_import.standardError();
                why = why.substr(0, why.find_first_of("\r\n"));
                if (why.size() > 500) why.clear();
                for (char& c : why) if (static_cast<unsigned char>(c) < 32 || c == 127) c = ' ';
                status(why.empty() ? tr("Could not import this HEIC wallpaper.")
                      : format(tr("Could not import HEIC: {reason}"), {{"reason", why}}));
                return;
            }
            auto out = m_import.standardOutput();
            if (!out.empty() && out.back() == '\n') out.pop_back();
            if (out.empty() || out.size() > 4096 || out.find_first_of("\r\n") != std::string::npos ||
                out.find('\0') != std::string::npos || !cutefish::wallpaper::Asset::load(out, managedRoot())) {
                if (!superseded) status(tr("The importer did not return a valid HEIC wallpaper."));
                return;
            }
            if (superseded) {
                base::dbus::Proxy(base::dbus::Connection::session(), "org.cutefish.Services",
                                  "/org/cutefish/Services/Appearance", "org.cutefish.Services.Appearance")
                        .send("registerUserWallpaper", out);
                return;
            }
            status({});
            select(out);
        };
        if (!m_import.start(CUTEFISH_HEIC_IMPORTER, {path}))
            status(tr("Could not start the native HEIC importer."));
    }

    void chooseFile()
    {
        m_chooser = std::make_unique<FileChooser>(&settingsWindow().window());
        m_chooser->setTitle(tr("Add wallpaper"));
        m_chooser->setFilters({FileChooser::Filter::fromNameFilter(
                // TRANSLATORS: keep the ASCII parentheses and the pattern in them unchanged.
                format(tr("Image files ({patterns})"),
                       {{"patterns", "*.jpg *.jpeg *.png *.webp *.bmp *.tif *.tiff *.avif *.heic *.HEIC *.heif *.HEIF"}}))});
        m_chooser->onAccepted = [this](const std::vector<std::string>& paths, const std::string&) {
            if (!paths.empty())
                picked(paths.front());
        };
        m_chooser->open();
    }

    void chooseFolder()
    {
        m_chooser = std::make_unique<FileChooser>(&settingsWindow().window());
        m_chooser->setMode(FileChooser::Mode::OpenFolder);
        m_chooser->setTitle(tr("Add Wallpaper Folder"));
        m_chooser->onAccepted = [this](const std::vector<std::string>& paths, const std::string&) {
            if (!paths.empty())
                m_appearance.addWallpaperFolder(paths.front());
        };
        m_chooser->open();
    }

    void select(const std::string& path)
    {
        ++m_selection; status({});
        m_appearance.setBackgroundType(0);
        m_appearance.setWallpaper(path);
    }

    void update()
    {
        m_user->setUserLibrary(m_appearance.userWallpapers(), managedRoot());

        const std::vector<std::string> folders = m_appearance.wallpaperFolders();
        if (folders != m_folders) {
            while (!m_folderColumn->children().empty())
                m_folderColumn->takeChild(m_folderColumn->children().back().get());
            m_folderGrids.clear();
            for (const std::string& folder : folders) {
                WallpaperGrid* grid = m_folderColumn->addChild<WallpaperGrid>(wallpapers::folderTitle(folder), "folder");
                grid->setLayoutHints({.fillWidth = true});
                grid->setClosable(true);
                grid->setWallpapers(folderWallpapers(folder));
                grid->onSelected = [this](const std::string& path) { select(path); };
                grid->onCloseRequested = [this, folder] { m_appearance.removeWallpaperFolder(folder); };
                m_folderGrids.push_back(grid);
            }
            m_folders = folders;
            m_folderColumn->setVisible(!folders.empty());
        }

        const bool imageSelected = m_appearance.backgroundType() == 0;
        const std::string current = m_appearance.wallpaper();
        m_user->setCurrent(current, imageSelected);
        const std::string selected = imageSelected ? current : std::string();
        if (selected != m_displayed) {
            m_displayed = selected;
            presentHeicSelection(*m_details, selected, managedRoot());
        }
        m_system->setCurrent(current, imageSelected);
        for (WallpaperGrid* grid : m_folderGrids)
            grid->setCurrent(current, imageSelected);
        m_swatches->setCurrent(m_appearance.backgroundColor(), m_appearance.backgroundType() == 1);
    }

    appearance::Appearance m_appearance;
    base::Subscription m_changed;
    base::Subscription m_folderImagesChanged;
    WallpaperGrid* m_user;
    WallpaperGrid* m_system;
    ColumnLayout* m_folderColumn;
    std::vector<std::string> m_folders;
    std::vector<WallpaperGrid*> m_folderGrids;
    ColorSwatches* m_swatches;
    Menu m_addMenu;
    std::unique_ptr<FileChooser> m_chooser;
    Label* m_status;
    ColumnLayout* m_details;
    std::string m_displayed;
    uint64_t m_selection = 0;
    base::Process m_import;
};

} // namespace

static const PageRegistration registration("background", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<WallpaperPage>(window);
});

} // namespace settings
