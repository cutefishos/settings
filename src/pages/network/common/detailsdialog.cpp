// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/network/common/detailsdialog.h"

#include <functional>
#include <vector>

#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/strings.h"
#include "cutefish/networkmanager/connections.h"
#include "cutefish/networkmanager/handler.h"
#include "cutefish/networkmanager/ip_utils.h"
#include "pages/network/common/networklist.h"
#include "ui/cell_layout.h"
#include "ui/dialog_window.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "widgets/card.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/rowcombobox.h"
#include "widgets/sections.h"
#include "window/settingswindow.h"

using namespace cutefish::ui;
using cutefish::i18n::format;
using cutefish::i18n::tr;
namespace nm = cutefish::networkmanager;

namespace settings::network {

static constexpr double kWidth = 400;
static constexpr double kFieldWidth = 200;

static int indexOfMethod(const std::vector<nm::ip::Method>& methods, const std::string& value)
{
    for (size_t i = 0; i < methods.size(); ++i) {
        if (methods[i].value == value)
            return int(i);
    }
    return 0;
}

static std::vector<std::string> methodLabels(const std::vector<nm::ip::Method>& methods)
{
    std::vector<std::string> labels;
    for (const nm::ip::Method& method : methods)
        labels.push_back(method.label);
    return labels;
}

static std::string currentValue(const RowComboBox* box, const std::vector<nm::ip::Method>& methods)
{
    const int index = box->currentIndex();
    return index >= 0 && size_t(index) < methods.size() ? methods[size_t(index)].value : std::string();
}

namespace {

// How a saved network gets its addresses and name servers, shown in place of
// its details. Save writes the profile and applies it to the connection at
// once; onFinished follows a save.
class IpSettingsView : public ColumnLayout
{
public:
    IpSettingsView(nm::Handler& handler, std::string connectionPath)
        : m_handler(handler)
        , m_connectionPath(std::move(connectionPath))
    {
        setSpacing(metrics::dialogSpacing);
        setLayoutHints({.fillWidth = true});

        m_subscriptions.push_back(m_handler.ipSaved.connect([this](const std::string& connection) {
            if (connection != m_connectionPath || !m_saving)
                return;
            m_saving = false;
            if (onFinished)
                onFinished();
        }));
        m_subscriptions.push_back(
            m_handler.ipSaveFailed.connect([this](const std::string& connection, const std::string& message) {
                if (connection != m_connectionPath || !m_saving)
                    return;
                m_saving = false;
                m_error = message;
                update();
            }));

        m_ipv4 = addFamily(tr("Configure IPv4"), tr("Subnet Mask"), "255.255.255.0", true);
        m_ipv6 = addFamily(tr("Configure IPv6"), tr("Prefix Length"), "64", false);

        Card* dns = addChild<Card>(Card::Style::List);
        m_automaticDns = dns->addChild<SwitchRow>(tr("Automatic DNS"));
        m_automaticDns->onToggled = [this](bool) { update(); };
        m_dns = addField(dns, tr("DNS Servers"), {})->field();

        m_message = addChild<Footnote>();

        RowLayout* buttons = addChild<RowLayout>();
        buttons->setSpacing(metrics::dialogButtonSpacing);
        buttons->setLayoutHints({.horizontalAlignment = Alignment::End});
        m_cancelButton = buttons->addChild<DialogButton>(tr("Cancel"));
        m_cancelButton->onClicked = [this] {
            if (!m_saving && onFinished)
                onFinished();
        };
        m_saveButton = buttons->addChild<DialogButton>(tr("Save"), true);
        m_saveButton->onClicked = [this] { save(); };

        load();
    }

    std::function<void()> onFinished;

private:
    struct FamilyFields
    {
        RowComboBox* method = nullptr;
        TextFieldRow* address = nullptr;
        TextFieldRow* mask = nullptr;
        TextFieldRow* gateway = nullptr;

        void setManual(bool manual)
        {
            for (TextFieldRow* row : {address, mask, gateway})
                row->setVisible(manual);
        }
    };

    FamilyFields addFamily(const std::string& methodLabel, const std::string& maskLabel,
                           const std::string& maskPlaceholder, bool v4)
    {
        Card* card = addChild<Card>(Card::Style::List);
        FamilyFields fields;
        fields.method = card->addChild<ComboRow>(methodLabel)->control();
        fields.method->onActivated = [this, v4](int) {
            const auto& methods = v4 ? m_form.ipv4Methods : m_form.ipv6Methods;
            const FamilyFields& family = v4 ? m_ipv4 : m_ipv6;
            if (currentValue(family.method, methods) == "manual")
                fillFromCurrent(v4);
            update();
        };
        fields.address = addField(card, tr("IP Address"), tr("Required"));
        fields.mask = addField(card, maskLabel, maskPlaceholder);
        fields.gateway = addField(card, tr("Router"), tr("Optional"));
        return fields;
    }

    TextFieldRow* addField(Card* card, const std::string& text, const std::string& placeholder)
    {
        TextFieldRow* row = card->addChild<TextFieldRow>(text, kFieldWidth);
        row->field()->setPlaceholder(placeholder);
        row->field()->onTextChanged = [this] { update(); };
        row->field()->onAccepted = [this] { save(); };
        return row;
    }

    void load()
    {
        m_form = m_handler.ipForm(m_connectionPath);
        m_ipv4.method->setItems(methodLabels(m_form.ipv4Methods));
        m_ipv4.method->setCurrentIndex(indexOfMethod(m_form.ipv4Methods, m_form.ipv4Method));
        m_ipv4.address->field()->setText(m_form.ipv4Address);
        m_ipv4.mask->field()->setText(m_form.ipv4Netmask);
        m_ipv4.gateway->field()->setText(m_form.ipv4Gateway);
        m_ipv6.method->setItems(methodLabels(m_form.ipv6Methods));
        m_ipv6.method->setCurrentIndex(indexOfMethod(m_form.ipv6Methods, m_form.ipv6Method));
        m_ipv6.address->field()->setText(m_form.ipv6Address);
        m_ipv6.mask->field()->setText(m_form.ipv6Prefix);
        m_ipv6.gateway->field()->setText(m_form.ipv6Gateway);
        m_automaticDns->setChecked(m_form.automaticDns);
        m_dns->setText(m_form.dns);
        update();
    }

    nm::ip::Form collect() const
    {
        nm::ip::Form form;
        form.ipv4Method = currentValue(m_ipv4.method, m_form.ipv4Methods);
        form.ipv4Address = m_ipv4.address->field()->text();
        form.ipv4Netmask = m_ipv4.mask->field()->text();
        form.ipv4Gateway = m_ipv4.gateway->field()->text();
        form.ipv6Method = currentValue(m_ipv6.method, m_form.ipv6Methods);
        form.ipv6Address = m_ipv6.address->field()->text();
        form.ipv6Prefix = m_ipv6.mask->field()->text();
        form.ipv6Gateway = m_ipv6.gateway->field()->text();
        form.automaticDns = m_automaticDns->isChecked();
        form.dns = m_dns->text();
        return form;
    }

    // A manual setup starts from the addresses the connection has now, as they
    // usually are what is to be kept.
    void fillFromCurrent(bool v4)
    {
        const nm::ip::Form current = m_handler.currentAddresses(m_connectionPath);
        const FamilyFields& fields = v4 ? m_ipv4 : m_ipv6;
        const std::string& currentAddress = v4 ? current.ipv4Address : current.ipv6Address;
        if (!fields.address->field()->text().empty() || currentAddress.empty())
            return;
        fields.address->field()->setText(currentAddress);
        fields.mask->field()->setText(v4 ? current.ipv4Netmask : current.ipv6Prefix);
        fields.gateway->field()->setText(v4 ? current.ipv4Gateway : current.ipv6Gateway);
    }

    void save()
    {
        if (m_saving || !nm::ip::check(collect()).complete)
            return;
        m_saving = true;
        m_error.clear();
        update();
        m_handler.saveIp(m_connectionPath, collect());
    }

    void update()
    {
        const nm::ip::Form form = collect();
        // Only a family that asks the network for its addresses can be told its name servers too.
        const bool automaticFamily = form.ipv4Method == "auto" || form.ipv4Method == "dhcp" || form.ipv6Method == "auto"
                                     || form.ipv6Method == "dhcp";
        m_ipv4.setManual(form.ipv4Method == "manual");
        m_ipv6.setManual(form.ipv6Method == "manual");
        m_automaticDns->setVisible(automaticFamily);
        m_dns->setPlaceholder(automaticFamily && m_automaticDns->isChecked() ? tr("Optional") : "1.1.1.1, 8.8.8.8");

        const nm::ip::Check result = nm::ip::check(form);
        const std::string problem = !m_error.empty() ? m_error : result.message;
        std::string message = problem;
        const bool hasDns = !cutefish::base::strings::trimmed(m_dns->text()).empty();
        if (message.empty() && automaticFamily && m_automaticDns->isChecked() && hasDns)
            message = tr("These servers are asked before the network's own.");
        m_message->setText(message);
        m_message->setColor(problem.empty() ? std::optional<ColorRecipe>() : accent::red);
        m_message->setVisible(!message.empty());

        m_cancelButton->setEnabled(!m_saving);
        m_saveButton->setText(m_saving ? tr("Saving…") : tr("Save"));
        m_saveButton->setEnabled(!m_saving && result.complete);
        requestLayout();
    }

    nm::Handler& m_handler;
    std::string m_connectionPath;
    std::vector<cutefish::base::Subscription> m_subscriptions;
    nm::ip::Form m_form;
    bool m_saving = false;
    std::string m_error;

    FamilyFields m_ipv4;
    FamilyFields m_ipv6;
    SwitchRow* m_automaticDns = nullptr;
    TextField* m_dns = nullptr;
    Footnote* m_message = nullptr;
    DialogButton* m_cancelButton = nullptr;
    DialogButton* m_saveButton = nullptr;
};

// A list row that acts on the network and says so in the destructive colour.
class DestructiveRow : public ListRow
{
public:
    explicit DestructiveRow(std::string text)
        : ListRow(std::move(text))
    {
    }

protected:
    // After the row's own layout, which gives the label the text colour.
    void layout() override
    {
        ListRow::layout();
        label()->setColor(ColorId::DestructiveAction);
    }
};

} // namespace

DetailsDialog::DetailsDialog(SettingsWindow& window, NetworkList& list, Kind kind, const nm::NetworkItem& item)
    : m_list(list)
    , m_kind(kind)
    , m_connectionPath(item.connectionPath)
    , m_ssid(item.connectionPath.empty() ? item.ssid : std::string())
    , m_handler(std::make_unique<nm::Handler>())
    , m_dialog(std::make_unique<DialogWindow>(&window.window(), item.uniqueName, kWidth))
{
    auto content = std::make_unique<ColumnLayout>();
    m_content = content.get();

    m_details = m_content->addChild<ColumnLayout>();
    m_details->setSpacing(metrics::dialogSpacing);
    m_details->setLayoutHints({.fillWidth = true});

    m_savedCard = m_details->addChild<Card>(Card::Style::List);
    m_autoConnect =
            m_savedCard->addChild<SwitchRow>(kind == Kind::Wireless ? tr("Auto-Join") : tr("Connect Automatically"));
    m_autoConnect->onToggled = [this](bool checked) {
        if (!m_list.isMock() && m_settings)
            m_settings->setAutoConnect(checked);
    };
    NavigationItem* ipSettings = m_savedCard->addChild<NavigationItem>(tr("IP Settings"));
    ipSettings->setEnabled(!m_list.isMock());
    ipSettings->onClicked = [this] { showIpSettings(true); };

    m_addressCard = m_details->addChild<Card>(Card::Style::List);
    if (kind == Kind::Wireless) {
        m_wifiType = m_addressCard->addChild<InfoRow>(tr("Wi-Fi type"));
        m_security = m_addressCard->addChild<InfoRow>(tr("Security"));
        m_signal = m_addressCard->addChild<InfoRow>(tr("Signal"));
    }
    m_ipv4 = m_addressCard->addChild<InfoRow>(tr("IPv4 address"));
    m_ipv6 = m_addressCard->addChild<InfoRow>(tr("IPv6 address"));
    m_mac = m_addressCard->addChild<InfoRow>(tr("MAC address"));
    m_gateway = m_addressCard->addChild<InfoRow>(tr("Gateway"));
    m_dns = m_addressCard->addChild<InfoRow>(tr("DNS"));
    if (kind == Kind::Wireless) {
        m_forget = m_addressCard->addChild<DestructiveRow>(tr("Forget this network"));
        m_forget->onClicked = [this] {
            if (!m_list.isMock())
                m_handler->removeConnection(m_row.connectionPath);
            close();
        };
    }

    RowLayout* buttons = m_details->addChild<RowLayout>();
    buttons->setSpacing(metrics::dialogButtonSpacing);
    buttons->setLayoutHints({.fillWidth = true});
    m_disconnect = buttons->addChild<DialogButton>(tr("Disconnect"));
    m_disconnect->onClicked = [this] {
        if (!m_list.isMock())
            m_handler->deactivateConnection(m_row.connectionPath, m_row.devicePath);
        close();
    };
    buttons->addChild<View>()->setLayoutHints({.fillWidth = true});
    DialogButton* done = buttons->addChild<DialogButton>(tr("Done"));
    done->onClicked = [this] { close(); };

    m_dialog->setCloseVisible(false);
    m_dialog->setContentView(std::move(content));
    m_dialog->onBack = [this] { showIpSettings(false); };
    m_dialog->onClosed = [this] { m_subscription.reset(); };
    m_dialog->window()->addShortcut(NoModifier, key::Escape, [this] {
        if (m_ipSettingsShown)
            showIpSettings(false);
        else
            close();
    });

    // The wired dialog knows its profile from the start; Wi-Fi only once it is saved.
    if (kind == Kind::Wired) {
        if (!m_list.isMock())
            m_settings = std::make_unique<nm::ConnectionSettings>(m_connectionPath);
        m_autoConnect->setChecked(m_list.isMock() || (m_settings && m_settings->autoConnect()));
    }

    m_subscription = m_list.changed.connect([this] { update(); });
    update();
}

DetailsDialog::~DetailsDialog() = default;

void DetailsDialog::show()
{
    m_dialog->show();
}

std::optional<nm::NetworkItem> DetailsDialog::find() const
{
    // In the list's order, as the first row with that connection or name.
    for (const nm::NetworkItem& item :
         m_list.rows(m_kind == Kind::Wireless ? nm::ConnectionType::Wireless : nm::ConnectionType::Wired)) {
        if (!m_connectionPath.empty() ? item.connectionPath == m_connectionPath : item.ssid == m_ssid)
            return item;
    }
    return std::nullopt;
}

void DetailsDialog::update()
{
    const std::optional<nm::NetworkItem> row = find();
    if (!row) {
        if (m_found)
            close();
        return;
    }
    m_found = true;
    m_row = *row;

    if (m_kind == Kind::Wireless) {
        setSaved(!m_row.connectionPath.empty());
        m_wifiType->setValue(m_row.wifiType);
        m_security->setValue(m_row.securityTypeString);
        // TRANSLATORS: a percentage, such as "92%".
        m_signal->setValue(format(tr("{percent}%"), {{"percent", std::to_string(m_row.signal)}}));
    } else {
        // Only a connection that is up has addresses.
        m_addressCard->setVisible(!m_row.ipV4Address.empty() || !m_row.ipV6Address.empty());
    }
    m_ipv4->setValue(m_row.ipV4Address);
    m_ipv6->setValue(m_row.ipV6Address);
    m_mac->setValue(m_row.macAddress);
    m_gateway->setValue(m_row.gateway);
    m_dns->setValue(m_row.nameServer);
    m_disconnect->setVisible(!m_row.connectionPath.empty()
                             && m_row.connectionState != nm::ConnectionStatus::Deactivated);
    if (!m_ipSettingsShown)
        m_dialog->setTitle(m_row.uniqueName);
}

// Only a saved network has settings to auto-join with or forget.
void DetailsDialog::setSaved(bool saved)
{
    m_savedCard->setVisible(saved);
    m_forget->setVisible(saved);
    if (saved == m_saved)
        return;
    m_saved = saved;
    if (!saved)
        return;
    // The sample networks have no NetworkManager connection behind them.
    if (!m_list.isMock())
        m_settings = std::make_unique<nm::ConnectionSettings>(m_row.connectionPath);
    m_autoConnect->setChecked(m_list.isMock() || (m_settings && m_settings->autoConnect()));
}

void DetailsDialog::showIpSettings(bool shown)
{
    if (shown == m_ipSettingsShown)
        return;
    m_ipSettingsShown = shown;
    m_details->setVisible(!shown);
    if (shown) {
        // Made each time it is shown, so it starts from the saved profile.
        IpSettingsView* view = m_content->addChild<IpSettingsView>(*m_handler, m_row.connectionPath);
        view->onFinished = [this] { showIpSettings(false); };
        m_ipSettings = view;
    } else if (m_ipSettings) {
        // Not destroyed from inside its own callback.
        std::shared_ptr<View> gone = m_content->takeChild(m_ipSettings);
        m_ipSettings = nullptr;
        cutefish::base::EventLoop::current()->post([gone] {});
    }
    m_dialog->setBackVisible(shown);
    m_dialog->setTitle(shown ? std::string(tr("IP Settings")) : m_row.uniqueName);
}

void DetailsDialog::close()
{
    if (!m_dialog->window())
        return;
    m_dialog->close();
}

} // namespace settings::network
