// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <algorithm>
#include <chrono>
#include <optional>

#include "base/i18n.h"
#include "base/timer.h"
#include "cutefish/networkmanager/connections.h"
#include "cutefish/networkmanager/handler.h"
#include "cutefish/networkmanager/hotspot.h"
#include "pages/network/common/availability.h"
#include "pages/network/common/detailsdialog.h"
#include "pages/network/common/networklist.h"
#include "pages/network/common/rows.h"
#include "pages/network/wlan/newnetworkdialog.h"
#include "ui/cell_layout.h"
#include "ui/icon.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/progress_bar.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/iconbutton.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/sections.h"
#include "window/options.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace cutefish::ui;
using namespace std::chrono_literals;
using cutefish::i18n::tr;
namespace nm = cutefish::networkmanager;

namespace settings::network {

namespace {

// Joined with a user name, which the join window asks for.
bool isEnterprise(nm::SecurityType type)
{
    return type == nm::SecurityType::WpaEap || type == nm::SecurityType::Wpa2Eap
           || type == nm::SecurityType::Wpa3SuiteB192;
}

// One wireless network. Clicking connects; the current connection is managed
// from the info dialog.
class WifiRow : public ListRow
{
public:
    WifiRow()
    {
        m_icon = setLeading<Icon>("network-wireless-connected-00", 18);
        m_busy = addContent<BusyIndicator>();
        m_busy->setLayoutHints({.preferredWidth = 18, .preferredHeight = 18});
        m_check = addContent<Icon>("check", 16);
        m_lock = addContent<Icon>("lock", 16);
        m_info = addContent<IconButton>("info", 20);
        m_info->onClicked = [this] {
            if (onInfo)
                onInfo(this);
        };
    }

    // `displayed` is the state the row shows, which may lag behind NetworkManager's.
    void setItem(const nm::NetworkItem& item, nm::ConnectionStatus displayed)
    {
        m_item = item;
        m_displayed = displayed;
        setName("wifi:" + item.name);
        setText(item.uniqueName);
        m_icon->setIconName(item.icon);
        const bool busy =
                displayed == nm::ConnectionStatus::Activating || displayed == nm::ConnectionStatus::Deactivating;
        m_busy->setVisible(busy);
        m_busy->setRunning(busy);
        m_check->setVisible(item.connectionState == nm::ConnectionStatus::Activated);
        m_lock->setVisible(item.securityType != nm::SecurityType::Unknown && item.securityType != nm::SecurityType::None);
    }

    const nm::NetworkItem& item() const { return m_item; }
    nm::ConnectionStatus displayedState() const { return m_displayed; }

    std::function<void(WifiRow* row)> onInfo;

protected:
    void layout() override
    {
        const Color highlight = Theme::current().highlight;
        m_check->setColor(highlight);
        m_info->setColor(highlight);
        ListRow::layout();
    }

private:
    nm::NetworkItem m_item;
    nm::ConnectionStatus m_displayed = nm::ConnectionStatus::Deactivated;
    Icon* m_icon;
    BusyIndicator* m_busy;
    Icon* m_check;
    Icon* m_lock;
    IconButton* m_info;
};

// A titled card of the networks a section takes; hidden while it has none.
struct WifiSection
{
    Section* section = nullptr;
    Card* card = nullptr;
    std::unique_ptr<KeyedRows<WifiRow>> rows;
    // A last row that is always there, for joining a hidden network.
    ListRow* footer = nullptr;
};

class WlanPage : public Page
{
public:
    explicit WlanPage(SettingsWindow& window)
        : Page(window, tr("Wi-Fi"))
        , m_newNetwork(window)
    {
        content()->setSpacing(metrics::sectionSpacing);
        m_newNetwork.onConnect = [this](const std::string& ssid, const std::string& userName,
                                        const std::string& password, const std::string& type) {
            if (!m_list.isMock())
                m_handler.addOtherConnection(ssid, userName, password, type);
        };
        m_newNetwork.onJoinNetwork = [this](const std::string& device, const std::string& accessPoint,
                                            const std::string& userName, const std::string& password) {
            if (!m_list.isMock())
                m_handler.addAndActivateEnterprise(device, accessPoint, userName, password);
        };

        // The switch and the network in use share the first card; the rest
        // is split into the networks with a saved connection and the others.
        m_view = content()->addChild<ColumnLayout>();
        m_view->setSpacing(metrics::sectionSpacing);
        m_view->setLayoutHints({.fillWidth = true});
        m_mainCard = m_view->addChild<Card>(Card::Style::List);
        m_switch = m_mainCard->addChild<SwitchRow>(tr("Wi-Fi"));
        m_switch->setName("wlan:switch");
        m_switch->onToggled = [this](bool checked) { wirelessToggled(checked); };
        m_currentRows = std::make_unique<KeyedRows<WifiRow>>([this](View* parent) { return makeRow(parent); });

        // The adapter serves the hotspot instead of joining networks, so there is nothing to list.
        m_hotspotRow = m_mainCard->addChild<ListRow>();
        m_hotspotRow->setName("wlan:hotspot");
        m_hotspotRow->setLeading<Icon>("network-wireless-hotspot", 18);
        m_hotspotLabel = m_hotspotRow->addContent<Label>(tr("Hotspot"));
        m_hotspotChevron = m_hotspotRow->addContent<TrailingIcon>("chevron-right", 16);
        m_hotspotRow->onClicked = [this] { settingsWindow().switchToPage("hotspot"); };

        m_known = addSection(tr("Known networks"), false);
        m_known.section->setName("wlan:known");
        m_other = addSection(tr("Other networks"), true);
        m_other.section->setName("wlan:other");
        m_other.footer->setName("wlan:addOther");

        m_subscriptions.push_back(m_list.changed.connect([this] { update(); }));
        m_subscriptions.push_back(m_enabled.changed.connect([this] {
            settleWireless();
            update();
            joinRequestedNetwork();
        }));
        m_subscriptions.push_back(m_handler.hotspotActiveChanged.connect([this] { update(); }));
        m_subscriptions.push_back(
            nm::HotspotConfiguration::instance()->changed.connect([this] { update(); }));
        m_subscriptions.push_back(window.wifiJoinRequested.connect([this] { joinRequestedNetwork(); }));
        m_subscriptions.push_back(window.revealedChanged.connect([this] { joinRequestedNetwork(); }));

        if (!m_list.isMock()) {
            m_handler.requestScan();
            m_scanTimer.onTimeout = [this] { m_handler.requestScan(); };
            m_scanTimer.start(10200ms);
        }
        update();
        joinRequestedNetwork();
    }

protected:
    void layout() override
    {
        const Color disabled = Theme::current().disabledText;
        m_hotspotLabel->setColor(disabled);
        m_hotspotChevron->icon()->setColor(disabled);
        Page::layout();
    }

private:
    WifiSection addSection(const std::string& title, bool footer)
    {
        WifiSection section;
        section.section = m_view->addChild<Section>(title);
        section.section->setLayoutHints({.fillWidth = true});
        section.card = section.section->addChild<Card>(Card::Style::List);
        section.rows = std::make_unique<KeyedRows<WifiRow>>([this](View* parent) { return makeRow(parent); });
        if (footer) {
            section.footer = section.card->addChild<ListRow>(tr("Add other…"));
            // Lines the text up with the network names beside their icons.
            View* spacer = section.footer->setLeading<View>();
            spacer->setLayoutHints({.preferredWidth = 18, .preferredHeight = 18});
            section.footer->onClicked = [this] { m_newNetwork.show(); };
        }
        return section;
    }

    WifiRow* makeRow(View* parent)
    {
        WifiRow* row = parent->addChild<WifiRow>();
        row->onClicked = [this, row] {
            if (row->displayedState() == nm::ConnectionStatus::Deactivated)
                connectNetwork(row->item());
            else
                showDetails(row->item());
        };
        row->onInfo = [this](WifiRow* row) { showDetails(row->item()); };
        return row;
    }

    void connectNetwork(const nm::NetworkItem& item)
    {
        if (!item.uuid.empty()) {
            if (!m_list.isMock())
                m_handler.activateConnection(item.connectionPath, item.devicePath, item.specificPath);
        } else if (isEnterprise(item.securityType)) {
            m_newNetwork.openNetwork(item.specificPath, m_list.isMock() ? std::nullopt
                                                                         : m_handler.wirelessNetwork(item.specificPath));
        } else if (!m_list.isMock()) {
            m_handler.addAndActivateConnection(item.devicePath, item.specificPath);
        }
    }

    void showDetails(const nm::NetworkItem& item)
    {
        m_details = std::make_unique<DetailsDialog>(settingsWindow(), m_list, DetailsDialog::Kind::Wireless, item);
        m_details->show();
    }

    // The switch shows the requested state until NetworkManager reports it,
    // so that a list refresh in between does not flip it back.
    void wirelessToggled(bool checked)
    {
        if (m_list.isMock() || checked == wirelessEnabled())
            return;
        m_requestedWireless = checked;
        ++m_wirelessRequests;
        m_handler.enableWireless(checked, [this](const cutefish::base::dbus::Reply& reply) {
            --m_wirelessRequests;
            if (reply.isError())
                m_requestedWireless.reset();
            settleWireless();
            update();
        });
        if (checked)
            m_handler.requestScan();
        update();
    }

    bool wirelessEnabled() const { return m_requestedWireless.value_or(m_enabled.isWirelessEnabled()); }

    void settleWireless()
    {
        if (m_wirelessRequests == 0 && m_requestedWireless == m_enabled.isWirelessEnabled())
            m_requestedWireless.reset();
    }

    // The menu bar sends enterprise networks here. The window and
    // NetworkManager's objects may not be there yet when the request arrives.
    void joinRequestedNetwork()
    {
        SettingsWindow& window = settingsWindow();
        if (!window.isRevealed() || !m_enabled.isReady())
            return;
        const std::string accessPoint = window.takePendingWifiJoin();
        if (accessPoint.empty())
            return;
        m_newNetwork.openNetwork(accessPoint, m_handler.wirelessNetwork(accessPoint));
    }

    void update()
    {
        const bool mock = m_list.isMock();
        content()->setVisible(m_enabled.isWirelessHwEnabled() || mock);
        m_switch->setChecked(mock || wirelessEnabled());

        const std::vector<nm::NetworkItem> items = m_list.rows(nm::ConnectionType::Wireless);
        // Switching networks leaves the old one Deactivating until the new one
        // is up; show it as already gone so only the network being joined spins.
        const bool activating = std::any_of(items.begin(), items.end(), [](const nm::NetworkItem& item) {
            return item.connectionState == nm::ConnectionStatus::Activating;
        });
        const auto displayed = [activating](const nm::NetworkItem& item) {
            if (item.connectionState == nm::ConnectionStatus::Deactivating && activating)
                return nm::ConnectionStatus::Deactivated;
            return item.connectionState;
        };

        std::vector<const nm::NetworkItem*> current;
        std::vector<const nm::NetworkItem*> known;
        std::vector<const nm::NetworkItem*> other;
        for (const nm::NetworkItem& item : items) {
            if (displayed(item) != nm::ConnectionStatus::Deactivated)
                current.push_back(&item);
            else if (!item.uuid.empty())
                known.push_back(&item);
            else
                other.push_back(&item);
        }

        const auto syncSection = [&displayed](KeyedRows<WifiRow>& rows, Card* card,
                                              const std::vector<const nm::NetworkItem*>& list,
                                              std::initializer_list<View*> before = {},
                                              std::initializer_list<View*> after = {}) {
            rows.sync(
                    card, list, [](const nm::NetworkItem* item) -> const std::string& { return item->key; },
                    [&displayed](WifiRow* row, const nm::NetworkItem* item) { row->setItem(*item, displayed(*item)); },
                    before, after);
        };

        syncSection(*m_currentRows, m_mainCard, current, {m_switch}, {m_hotspotRow});

        const bool hotspot = m_handler.hotspotActive();
        m_hotspotRow->setVisible(hotspot);
        m_hotspotRow->setText(nm::HotspotConfiguration::instance()->name());

        syncSection(*m_known.rows, m_known.card, known);
        m_known.section->setVisible(!hotspot && !known.empty());

        syncSection(*m_other.rows, m_other.card, other, {}, {m_other.footer});
        m_other.footer->setVisible(m_switch->isChecked());
        m_other.section->setVisible(!hotspot && (!other.empty() || m_switch->isChecked()));
        requestLayout();
    }

    NetworkList m_list;
    nm::EnabledConnections m_enabled;
    nm::Handler m_handler;
    cutefish::base::Timer m_scanTimer;
    std::vector<cutefish::base::Subscription> m_subscriptions;
    NewNetworkDialog m_newNetwork;
    std::unique_ptr<DetailsDialog> m_details;
    std::optional<bool> m_requestedWireless;
    int m_wirelessRequests = 0;

    ColumnLayout* m_view;
    Card* m_mainCard;
    SwitchRow* m_switch;
    std::unique_ptr<KeyedRows<WifiRow>> m_currentRows;
    ListRow* m_hotspotRow;
    Label* m_hotspotLabel;
    TrailingIcon* m_hotspotChevron;
    WifiSection m_known;
    WifiSection m_other;
};

} // namespace

static const PageRegistration registration(
    "wlan", [](SettingsWindow& window) -> std::unique_ptr<Page> { return std::make_unique<WlanPage>(window); },
    [](SettingsWindow&, AvailabilityCallback callback) -> std::unique_ptr<AvailabilityWatch> {
        // The sample networks show the page whatever the hardware.
        if (options().mockNetwork) {
            callback(true);
            return std::make_unique<AvailabilityWatch>();
        }
        // Once NetworkManager has been read, Wi-Fi leaves the sidebar if no adapter is there.
        return makeAvailabilityWatch<nm::EnabledConnections>(
                std::move(callback),
                [](const nm::EnabledConnections& enabled) -> std::optional<bool> {
                    return enabled.isReady() ? std::optional<bool>(enabled.isWirelessHwEnabled()) : std::nullopt;
                },
                [](nm::EnabledConnections& enabled, std::function<void()> report, auto& subscriptions) {
                    subscriptions.push_back(enabled.changed.connect(std::move(report)));
                });
    });

} // namespace settings::network
