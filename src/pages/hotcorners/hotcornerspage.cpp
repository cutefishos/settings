// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "base/i18n.h"
#include "pages/input/compositorservice.h"
#include "widgets/card.h"
#include "widgets/listrow.h"
#include "widgets/rowcombobox.h"
#include "widgets/sections.h"
#include "window/page.h"
#include "window/pagelist.h"

using namespace cutefish::base;
using namespace cutefish::ui;
using cutefish::i18n::format;
using cutefish::i18n::tr;
using cutefish::i18n::trc;
using cutefish::i18n::trNoop;

namespace settings {

namespace {

// The compositor's modifier bits, as in the shortcuts service.
constexpr int kShiftDown = 1 << 0;
constexpr int kControlDown = 1 << 1;
constexpr int kAltDown = 1 << 2;
constexpr int kMetaDown = 1 << 3;

// The compositor's action names, "" for none, and what the menu calls them.
const std::array<const char*, 5> kActions = {"", "toggle-overview", "toggle-show-desktop", "toggle-app-list",
                                             "lock-screen"};
const std::array<const char*, 5> kActionNames = {trNoop("None"), trNoop("Show All Windows"), trNoop("Show Desktop"),
                                                 trNoop("Apps"), trNoop("Lock Screen")};

// topLeft, topLeftModifiers and so on.
std::string propertyName(const std::string& corner, const char* suffix = "")
{
    std::string name;
    bool upper = false;
    for (const char c : corner) {
        if (c == '-') {
            upper = true;
            continue;
        }
        name += upper ? char(c - 'a' + 'A') : c;
        upper = false;
    }
    return name + suffix;
}

std::string modifierText(int modifiers, bool commandKeys)
{
    // Under the Command convention Meta is the Command key, Alt is Option.
    std::string text;
    const auto add = [&text](const char* part) {
        if (!text.empty())
            text += " + ";
        text += part;
    };
    if (modifiers & kControlDown)
        add(commandKeys ? trc("key", "Control") : trc("key", "Ctrl"));
    if (modifiers & kAltDown)
        add(commandKeys ? trc("key", "Option") : trc("key", "Alt"));
    if (modifiers & kShiftDown)
        add(trc("key", "Shift"));
    if (modifiers & kMetaDown)
        add(commandKeys ? trc("key", "Command") : trc("key", "Meta"));
    return text;
}

class HotCornersPage : public Page
{
public:
    explicit HotCornersPage(SettingsWindow& window)
        : Page(window, tr("Hot Corners"))
        , m_corners("org.cutefish.HotCorners1")
    {
        if (dbus::Connection* bus = m_corners.proxy().connection()) {
            const dbus::Proxy shortcuts(bus, "org.cutefish.Shortcuts1", "/org/cutefish/Shortcuts1",
                                        "org.cutefish.Shortcuts1");
            m_commandKeys = shortcuts.property<std::string>("shortcutConvention").value_or(std::string()) == "command";
        }

        m_unavailable = content()->addChild<NoteCard>(
                tr("Hot corners are managed by the Cutefish compositor, which is not running."));
        m_unavailable->setName("hotcorners:unavailable");

        m_list = content()->addChild<Card>(Card::Style::List);
        const std::array<std::pair<const char*, const char*>, 4> corners = {
                std::pair{tr("Top left"), "top-left"}, {tr("Top right"), "top-right"},
                {tr("Bottom left"), "bottom-left"}, {tr("Bottom right"), "bottom-right"}};
        std::vector<std::string> actionNames;
        for (const char* name : kActionNames)
            actionNames.push_back(tr(name));
        for (const auto& [text, corner] : corners) {
            ComboRow* row = m_list->addChild<ComboRow>(text);
            RowComboBox* box = row->control();
            box->setItems(actionNames);
            box->setName("hotcorners:corner");
            const std::string name = corner;
            // Keys held while choosing are the ones the corner will ask for.
            box->onActivated = [this, name](int index) {
                const int modifiers = index > 0 && m_corners.isAvailable()
                                              ? m_corners.proxy().call("heldModifiers").value<int32_t>().value_or(0)
                                              : 0;
                m_corners.call("setCorner", name, std::string(kActions[size_t(index)]), int32_t(modifiers));
            };
            m_boxes.push_back({name, box});
        }
        m_note = content()->addChild<Footnote>(
                tr("Move the pointer into a corner of the screen to run its action. Hold modifier keys while "
                   "choosing an action to make the corner work only while they are held."));
        m_note->setName("hotcorners:note");
        m_subscription = m_corners.changed.connect([this] { update(); });
        update();
    }

private:
    void update()
    {
        const bool available = m_corners.isAvailable();
        m_unavailable->setVisible(!available);
        m_list->setVisible(available);
        m_note->setVisible(available);
        for (const auto& [corner, box] : m_boxes) {
            const std::string action = m_corners.stringValue(propertyName(corner));
            const auto it = std::find(kActions.begin(), kActions.end(), action);
            const int index = it == kActions.end() ? 0 : int(it - kActions.begin());
            box->setCurrentIndex(index);
            const int modifiers = m_corners.intValue(propertyName(corner, "Modifiers"), 0);
            if (modifiers != 0 && index > 0)
                // TRANSLATORS: the keys a hot corner needs held and its action, such as "Ctrl + Alt – Lock Screen".
                box->setDisplayText(format(tr("{keys} – {action}"),
                                           {{"keys", modifierText(modifiers, m_commandKeys)},
                                            {"action", tr(kActionNames[size_t(index)])}}));
            else
                box->setDisplayText(std::nullopt);
        }
    }

    CompositorService m_corners;
    bool m_commandKeys = false;
    Subscription m_subscription;
    NoteCard* m_unavailable;
    Card* m_list;
    Footnote* m_note;
    std::vector<std::pair<std::string, RowComboBox*>> m_boxes;
};

} // namespace

static const PageRegistration registration("hotcorners", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<HotCornersPage>(window);
});

} // namespace settings
