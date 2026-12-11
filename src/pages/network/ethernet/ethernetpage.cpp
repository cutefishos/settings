// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "base/i18n.h"
#include "cutefish/networkmanager/connections.h"
#include "cutefish/networkmanager/handler.h"
#include "pages/network/common/availability.h"
#include "pages/network/common/detailsdialog.h"
#include "pages/network/common/networklist.h"
#include "pages/network/common/rows.h"
#include "ui/icon.h"
#include "ui/cell_layout.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/iconbutton.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/picture.h"
#include "window/options.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace cutefish::ui;
using cutefish::i18n::tr;
namespace nm = cutefish::networkmanager;

namespace settings::network {

namespace {

// One wired connection: a click connects it, or opens its details once it is
// connected; the info button always opens them.
class WiredRow : public ListRow
{
public:
    WiredRow()
    {
        m_icon = setLeading<Picture>();
        m_icon->setLayoutHints({.preferredWidth = 18, .preferredHeight = 18});
        m_check = addContent<Icon>("check", 16);
        m_info = addContent<IconButton>("info", 20);
        m_info->onClicked = [this] {
            if (onInfo)
                onInfo(m_item);
        };
    }

    void setItem(const nm::NetworkItem& item)
    {
        m_item = item;
        setName("wired:" + item.name);
        setText(item.uniqueName);
        m_check->setVisible(item.connectionState == nm::ConnectionStatus::Activated);
    }

    const nm::NetworkItem& item() const { return m_item; }

    std::function<void(const nm::NetworkItem& item)> onInfo;

protected:
    void layout() override
    {
        const Theme& theme = Theme::current();
        m_icon->setPath(dataPath(std::string("images/") + (theme.darkMode ? "dark/" : "light/") + "network-wired.svg"));
        m_check->setColor(theme.highlight);
        m_info->setColor(theme.highlight);
        ListRow::layout();
    }

private:
    nm::NetworkItem m_item;
    Picture* m_icon;
    Icon* m_check;
    IconButton* m_info;
};

class EthernetPage : public Page
{
public:
    explicit EthernetPage(SettingsWindow& window)
        : Page(window, tr("Ethernet"))
    {
        // The switch and the wired connections share one card.
        m_card = content()->addChild<Card>(Card::Style::List);
        m_switch = m_card->addChild<SwitchRow>(tr("Ethernet"));
        m_switch->setName("ethernet:switch");
        m_switch->onToggled = [this](bool checked) {
            if (!m_list.isMock())
                m_handler.enableWired(checked);
        };
        m_rows = std::make_unique<KeyedRows<WiredRow>>([this](View* parent) {
            WiredRow* row = parent->addChild<WiredRow>();
            row->onClicked = [this, row] {
                if (row->item().connectionState == nm::ConnectionStatus::Deactivated)
                    connect(row->item());
                else
                    showDetails(row->item());
            };
            row->onInfo = [this](const nm::NetworkItem& item) { showDetails(item); };
            return row;
        });

        m_subscriptions.push_back(m_list.changed.connect([this] { update(); }));
        m_subscriptions.push_back(m_enabled.changed.connect([this] { update(); }));
        update();
    }

private:
    void connect(const nm::NetworkItem& item)
    {
        if (!m_list.isMock())
            m_handler.activateConnection(item.connectionPath, item.devicePath, item.specificPath);
    }

    void showDetails(const nm::NetworkItem& item)
    {
        m_details = std::make_unique<DetailsDialog>(settingsWindow(), m_list, DetailsDialog::Kind::Wired, item);
        m_details->show();
    }

    void update()
    {
        const bool mock = m_list.isMock();
        m_card->setVisible(mock || m_enabled.isWiredAvailable());
        m_switch->setChecked(mock || m_enabled.isWiredEnabled());

        const bool showRows = mock || m_enabled.isWiredEnabled();
        m_rows->sync(
                m_card, m_list.rows(nm::ConnectionType::Wired),
                [](const nm::NetworkItem& item) -> const std::string& { return item.key; },
                [showRows](WiredRow* row, const nm::NetworkItem& item) {
                    row->setItem(item);
                    row->setVisible(showRows);
                },
                {m_switch});
        requestLayout();
    }

    NetworkList m_list;
    nm::EnabledConnections m_enabled;
    nm::Handler m_handler;
    std::vector<cutefish::base::Subscription> m_subscriptions;
    std::unique_ptr<DetailsDialog> m_details;
    Card* m_card;
    SwitchRow* m_switch;
    std::unique_ptr<KeyedRows<WiredRow>> m_rows;
};

} // namespace

static const PageRegistration registration(
    "ethernet", [](SettingsWindow& window) -> std::unique_ptr<Page> { return std::make_unique<EthernetPage>(window); },
    [](SettingsWindow&, AvailabilityCallback callback) -> std::unique_ptr<AvailabilityWatch> {
        // The Ethernet page lists only connections on a present wired device;
        // without one it would be blank.
        struct State
        {
            NetworkList list;
            nm::EnabledConnections enabled;
        };
        return makeAvailabilityWatch<State>(
                std::move(callback),
                [](const State& state) -> std::optional<bool> {
                    // Known only once NetworkManager has been read.
                    if (!state.list.isMock() && !state.enabled.isReady())
                        return std::nullopt;
                    return !state.list.rows(nm::ConnectionType::Wired).empty();
                },
                [](State& state, std::function<void()> report, auto& subscriptions) {
                    subscriptions.push_back(state.list.changed.connect(report));
                    subscriptions.push_back(state.enabled.changed.connect(std::move(report)));
                });
    });

} // namespace settings::network
