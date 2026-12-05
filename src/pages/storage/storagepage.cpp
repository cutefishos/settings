// SPDX-FileCopyrightText: 2026 chengzhi23 <thanhtranngoc2211@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <array>
#include <atomic>
#include <chrono>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "base/desktop_entry.h"
#include "base/i18n.h"
#include "base/mime_apps.h"
#include "base/process.h"
#include "base/thread_pool.h"
#include "common/diskspace.h"
#include "pages/storage/diskname.h"
#include "pages/storage/storagescan.h"
#include "pages/storage/usagebar.h"
#include "ui/button.h"
#include "ui/cell_layout.h"
#include "ui/color_mixer.h"
#include "ui/dialog_window.h"
#include "ui/icon.h"
#include "ui/label.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/iconbutton.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/picture.h"
#include "widgets/rowicon.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace cutefish::ui;
using cutefish::i18n::format;
using cutefish::i18n::tr;
using cutefish::i18n::trNoop;

namespace settings::storage {

namespace {

struct CategoryInfo
{
    Category category;
    const char* id;
    const char* title;
    const char* glyph;
    Color tint;
};

// In Category's order.
const CategoryInfo kCategories[kCategoryCount] = {
    {Category::Applications, "applications", trNoop("Applications"), "storage-apps.svg", accent::blue},
    {Category::Documents, "documents", trNoop("Documents"), "storage-documents.svg", accent::orange},
    {Category::Downloads, "downloads", trNoop("Downloads"), "storage-downloads.svg", accent::green},
    {Category::Photos, "photos", trNoop("Photos"), "storage-photos.svg", accent::pink},
    {Category::Music, "music", trNoop("Music"), "storage-music.svg", accent::red},
    {Category::Videos, "videos", trNoop("Videos"), "storage-videos.svg", accent::purple},
    {Category::Trash, "trash", trNoop("Trash"), "storage-trash.svg", Color::rgb(0xA2845E)},
    {Category::Caches, "caches", trNoop("Caches"), "storage-caches.svg", Color::rgb(0x03B4CB)},
    {Category::OtherUsers, "otherusers", trNoop("Other Users"), "accounts.svg", Color::rgb(0xDA7C43)},
    {Category::System, "system", trNoop("System"), "general.svg", Color::rgb(0x999999)},
};

const CategoryInfo& infoOf(Category category)
{
    return kCategories[size_t(category)];
}

// The last scan, so the page opens with it while it scans again.
struct CachedUsage
{
    Usage usage;
    std::chrono::steady_clock::time_point time;
};

constexpr std::chrono::minutes kCacheLifetime{10};

std::optional<CachedUsage>& cachedUsage()
{
    static std::optional<CachedUsage> cache;
    return cache;
}

void openFolder(const std::string& folder)
{
    using namespace cutefish::base;
    std::vector<std::string> command;
    const std::string desktopFile = mimeapps::defaultApplication(mimeapps::listPaths(), "inode/directory");
    if (std::ifstream file(desktopFile); file) {
        std::stringstream contents;
        contents << file.rdbuf();
        const std::string id = desktopFile.substr(desktopFile.rfind('/') + 1);
        if (const std::optional<DesktopEntry> entry = DesktopEntry::parse(id, desktopFile, contents.str()))
            command = entry->commandForArguments({folder});
    }
    if (command.empty())
        command = {"cutefish-filemanager", folder};
    Process::startDetached(command.front(), std::vector<std::string>(command.begin() + 1, command.end()));
}

// The most folders an unfolded category lists; the rest share one line.
constexpr size_t kMaxFolderLines = 10;

// A folder in an unfolded category: its name, its size, and a button that
// shows it in the file manager, unless the line stands for several folders.
class FolderLine : public RowLayout
{
public:
    FolderLine(const std::string& name, uint64_t size, const std::string& path)
    {
        setName("storage:folder");
        setSpacing(metrics::controlSpacing);
        // Under the category's name, past its tile.
        LayoutHints hints{.fillWidth = true, .preferredHeight = kFolderLineHeight};
        hints.margins.left = kRowTile + metrics::s;
        setLayoutHints(hints);
        Label* label = addChild<Label>(name);
        label->setElide(Label::Elide::Middle);
        label->setLayoutHints({.fillWidth = true});
        m_size = addChild<Label>(formatByteSize(double(size)));
        if (path.empty()) {
            addChild<View>()->setLayoutHints({.preferredWidth = kRevealSize, .fallbackWidth = kRevealSize});
            return;
        }
        IconButton* reveal = addChild<IconButton>(dataPath("images/storage-reveal.svg"), kRevealSize);
        reveal->setName("storage:reveal");
        reveal->setColor(ColorRecipe(ColorId::DisabledText));
        reveal->setLayoutHints({.preferredWidth = kRevealSize, .preferredHeight = kRevealSize});
        reveal->onClicked = [path] { openFolder(path); };
    }

protected:
    void layout() override
    {
        m_size->setColor(Theme::current().disabledText);
        RowLayout::layout();
    }

private:
    static constexpr double kFolderLineHeight = 32;
    static constexpr double kRevealSize = 16;
    // RowIcon's width.
    static constexpr double kRowTile = 24;

    Label* m_size;
};

// A category's row: its tile, its name and its size, the button that clears
// it when it can be cleared, and its folders, which a click unfolds.
class CategoryRow : public ListRow
{
public:
    CategoryRow(const CategoryInfo& info, std::string clearText)
        : ListRow(tr(info.title))
    {
        setName(std::string("storage:") + info.id);
        setLeading<RowIcon>(info.glyph, info.tint);
        setContentSpacing(metrics::controlSpacing);
        m_size = addContent<Label>();
        m_size->setName("storage:size");
        m_size->setTextAlignment(Label::TextAlignment::Right);
        if (!clearText.empty()) {
            m_button = addContent<Button>(std::move(clearText));
            m_button->setName(std::string("storage:") + info.id + ":clear");
        }
        m_chevron = addContent<TrailingIcon>("chevron-right", 16);
        m_chevron->setLayoutHints({.preferredWidth = 16, .preferredHeight = 16});
        m_chevron->icon()->setOpacity(0.6);
        onClicked = [this] { setUnfolded(!isExpanded()); };
    }

    void setSize(uint64_t size) { m_size->setText(formatByteSize(double(size))); }

    // Largest first. The home folder's own entry stands for the files right
    // inside it, and goes with the rest when they share a line.
    void setFolders(const std::vector<FolderUsage>& folders, const std::string& home)
    {
        ColumnLayout* list = details();
        while (!list->children().empty())
            list->takeChild(list->children().back().get());
        const bool shareLine = folders.size() > kMaxFolderLines;
        uint64_t rest = 0;
        bool restInHome = false;
        size_t lines = 0;
        for (const FolderUsage& folder : folders) {
            const bool own = folder.path == home;
            if (shareLine && (own || lines == kMaxFolderLines - 1)) {
                rest += folder.size;
                restInHome = restInHome || own || folder.path.starts_with(home + "/");
                continue;
            }
            std::string name = folder.path;
            if (own)
                name = tr("Other files in your home folder");
            else if (folder.path.starts_with(home + "/"))
                name = "~" + folder.path.substr(home.size());
            list->addChild<FolderLine>(name, folder.size, folder.path);
            ++lines;
        }
        if (shareLine)
            list->addChild<FolderLine>(restInHome ? tr("Other items in your home folder") : tr("Other items"), rest,
                                       restInHome ? home : std::string());
        setInteractive(!folders.empty());
        m_chevron->setVisible(!folders.empty());
        if (folders.empty())
            setUnfolded(false);
    }

    Button* button() const { return m_button; }

protected:
    void layout() override
    {
        m_size->setColor(Theme::current().disabledText);
        ListRow::layout();
    }

private:
    void setUnfolded(bool unfolded)
    {
        setExpanded(unfolded);
        m_chevron->icon()->setIconName(unfolded ? "chevron-down" : "chevron-right");
    }

    Label* m_size;
    Button* m_button = nullptr;
    TrailingIcon* m_chevron;
};

class StoragePage : public Page
{
public:
    explicit StoragePage(SettingsWindow& window)
        : Page(window, tr("Storage"))
        , m_locations(systemLocations())
    {
        Card* header = content()->addChild<Card>();
        header->setName("storage:header");
        header->setSpacing(metrics::s);
        RowLayout* title = header->addChild<RowLayout>();
        title->setSpacing(metrics::controlSpacing);
        const std::string disk = diskName("/");
        m_disk = title->addChild<Label>(disk.empty() ? tr("Internal Storage") : disk);
        m_disk->setName("storage:disk");
        m_disk->setWeight(600);
        m_disk->setLayoutHints({.fillWidth = true});
        m_used = title->addChild<Label>();
        m_used->setName("storage:used");
        m_bar = header->addChild<UsageBar>();
        m_bar->setName("storage:bar");
        m_bar->setLayoutHints({.fillWidth = true});
        m_legend = header->addChild<UsageLegend>();
        m_legend->setName("storage:legendbox");
        m_legend->setLayoutHints({.fillWidth = true});

        m_list = content()->addChild<Card>(Card::Style::List);
        m_list->setName("storage:list");
        for (const CategoryInfo& info : kCategories) {
            const Category category = info.category;
            std::string clearText;
            if (category == Category::Trash)
                clearText = tr("Empty Trash…");
            else if (category == Category::Caches)
                clearText = tr("Clear…");
            CategoryRow* row = m_list->addChild<CategoryRow>(info, std::move(clearText));
            if (row->button())
                row->button()->onClicked = [this, category] { confirmClear(category); };
            m_rows[size_t(category)] = row;
        }

        const std::optional<CachedUsage>& cache = cachedUsage();
        if (cache && std::chrono::steady_clock::now() - cache->time < kCacheLifetime)
            showUsage(cache->usage);
        else
            showCalculating();
        startScan();
    }

    ~StoragePage() override { m_stop->store(true); }

private:
    void showSpace(DiskSpace space)
    {
        // TRANSLATORS: the space used on the system disk and its size, such as "40 GB of 256 GB used".
        m_used->setText(format(tr("{used} of {total} used"), {{"used", formatByteSize(double(space.used))},
                                                               {"total", formatByteSize(double(space.total))}}));
    }

    void showCalculating()
    {
        showSpace(diskSpace(m_locations.disk));
        m_bar->setSegments({});
        m_legend->setEntries({{tr("Calculating…"), std::nullopt}});
        m_list->setVisible(false);
    }

    void showUsage(const Usage& usage)
    {
        showSpace(usage.space);
        const std::vector<Category> categories = bySize(usage);
        std::vector<UsageBar::Segment> segments;
        std::vector<UsageLegend::Entry> entries;
        for (Category category : categories) {
            const CategoryInfo& info = infoOf(category);
            if (usage.space.total > 0)
                segments.push_back({double(usage.size(category)) / double(usage.space.total), info.tint});
            entries.push_back({tr(info.title), info.tint});
        }
        entries.push_back({tr("Free"), std::nullopt});
        m_bar->setSegments(std::move(segments));
        m_legend->setEntries(std::move(entries));

        for (CategoryRow* row : m_rows)
            row->setVisible(false);
        // Moved to the end in turn, so the card lists them largest first.
        for (Category category : categories) {
            CategoryRow* row = m_rows[size_t(category)];
            m_list->addChild(m_list->takeChild(row));
            row->setSize(usage.size(category));
            row->setFolders(foldersOf(usage, category), m_locations.home);
            row->setVisible(true);
        }
        m_list->setVisible(!categories.empty());
        m_usage = usage;
        updateButtons();
    }

    void updateButtons()
    {
        for (CategoryRow* row : m_rows) {
            if (row->button())
                row->button()->setEnabled(!m_clearing);
        }
    }

    void startScan()
    {
        // A scan still running gives way to this one.
        m_stop->store(true);
        m_stop = std::make_shared<std::atomic<bool>>(false);
        m_scan = cutefish::base::runInThread(
                [locations = m_locations, stop = m_stop] {
                    return scan(locations, diskSpace(locations.disk), stop.get());
                },
                [this](Usage usage) {
                    cachedUsage() = CachedUsage{usage, std::chrono::steady_clock::now()};
                    showUsage(usage);
                });
    }

    // Every destructive action of the page comes through here, and asks first.
    void confirmClear(Category category)
    {
        const std::string size = formatByteSize(m_usage ? double(m_usage->size(category)) : 0);
        std::string title;
        std::string text;
        std::string confirm;
        if (category == Category::Trash) {
            title = tr("Empty the Trash?");
            text = format(tr("The {size} of items in the Trash will be deleted permanently. This cannot be undone."),
                          {{"size", size}});
            confirm = tr("Empty Trash");
        } else if (category == Category::Caches) {
            title = tr("Clear caches?");
            text = format(tr("The {size} of cached files in your home folder will be deleted. Applications "
                             "create them again as needed, and may start more slowly at first."),
                          {{"size", size}});
            confirm = tr("Clear");
        } else {
            return;
        }
        m_confirm = std::make_unique<ConfirmDialog>(&settingsWindow().window(), title, text);
        m_confirm->setCancelText(tr("Cancel"));
        m_confirm->setConfirmText(confirm);
        m_confirm->setDestructive(true);
        m_confirm->onAccepted = [this, category] {
            m_clearing = true;
            updateButtons();
            m_clear = cutefish::base::runInThread([locations = m_locations, category] { return clear(category, locations); },
                                                  [this](bool) {
                                                      m_clearing = false;
                                                      updateButtons();
                                                      startScan();
                                                  });
        };
        m_confirm->show();
    }

    const Locations m_locations;
    Label* m_disk;
    Label* m_used;
    UsageBar* m_bar;
    UsageLegend* m_legend;
    Card* m_list;
    std::array<CategoryRow*, kCategoryCount> m_rows{};
    std::optional<Usage> m_usage;
    bool m_clearing = false;
    std::shared_ptr<std::atomic<bool>> m_stop = std::make_shared<std::atomic<bool>>(false);
    cutefish::base::Job m_scan;
    cutefish::base::Job m_clear;
    std::unique_ptr<ConfirmDialog> m_confirm;
};

} // namespace

static const PageRegistration registration("storage", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<StoragePage>(window);
});

} // namespace settings::storage
