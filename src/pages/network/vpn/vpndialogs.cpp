// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/network/vpn/vpndialogs.h"

#include <algorithm>
#include <functional>

#include "base/i18n.h"
#include "base/strings.h"
#include "pages/network/common/networklist.h"
#include "pages/network/vpn/vpneditor.h"
#include "ui/cell_layout.h"
#include "ui/dialog_window.h"
#include "ui/layout.h"
#include "ui/scroll_view.h"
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

static constexpr double kWidth = 460;
// The shared dialog's header without window controls, which the content sits below.
static constexpr double kHeaderHeight = 44;

// A long form in a dialog: as tall as the form up to a limit, then scrolling.
// It reaches `bleed` past its own sides, so the scroll bar runs along the
// container's edge rather than the fields', which keep their inset.
class FormScroll : public View
{
public:
    FormScroll(std::unique_ptr<View> form, double bleed)
        : m_bleed(bleed)
    {
        setLayoutHints({.fillWidth = true});
        m_scroll = addChild<ScrollView>();
        Column* inset = m_scroll->setContent<Column>();
        inset->setMargins({bleed, 0, bleed, 0});
        m_form = form.get();
        inset->addChild(std::move(form));
        m_form->setLayoutHints({.fillWidth = true});
    }

    void scrollToTop() { m_scroll->setScrollPosition({0, 0}); }

    // The tallest it may be; unbounded while unset.
    std::function<double()> maximumHeight;

    SizeF sizeHint() const override
    {
        return {m_form->sizeHint().width, heightForWidth(m_form->sizeHint().width)};
    }

    double heightForWidth(double width) const override
    {
        const double height = m_form->heightForWidth(width);
        return maximumHeight ? std::min(height, std::max(0.0, maximumHeight())) : height;
    }

protected:
    void layout() override
    {
        m_scroll->setGeometry({-m_bleed, 0, geometry().width + 2 * m_bleed, geometry().height});
    }

private:
    double m_bleed;
    ScrollView* m_scroll;
    View* m_form;
};

std::vector<FileChooser::Filter> vpnFileFilters(const std::string& patterns)
{
    return {// TRANSLATORS: keep the ASCII parentheses and the pattern in them unchanged.
            FileChooser::Filter::fromNameFilter(format(tr("VPN configurations ({patterns})"), {{"patterns", patterns}})),
            // TRANSLATORS: keep the ASCII parentheses and the pattern in them unchanged.
            FileChooser::Filter::fromNameFilter(tr("All files (*)"))};
}

// A long form scrolls instead of outgrowing the main window.
static std::function<double()> scrollHeightLimit(SettingsWindow& window, View* card, View* buttons, View* note)
{
    return [&window, card, buttons, note] {
        const double width = kWidth - 2 * metrics::dialogPadding;
        double height = window.window().size().height - 2 * metrics::xxl - kHeaderHeight - metrics::dialogPadding
                        - card->heightForWidth(width) - buttons->sizeHint().height - 2 * metrics::dialogSpacing;
        if (note->isVisible())
            height -= note->heightForWidth(width) + metrics::dialogSpacing;
        return height;
    };
}

// Red while it reports a failure, secondary text otherwise.
static void setMessage(Footnote* note, const std::string& text, bool problem)
{
    note->setText(text);
    note->setColor(problem ? std::optional<ColorRecipe>(accent::red) : std::nullopt);
    note->setVisible(!text.empty());
}

AddVpnDialog::AddVpnDialog(SettingsWindow& window, nm::Handler& handler)
    : m_window(window)
    , m_handler(handler)
{
    m_subscriptions.push_back(m_handler.vpnAdded.connect([this](const std::string&) {
        if (!m_adding)
            return;
        m_adding = false;
        if (m_dialog)
            m_dialog->close();
    }));
    m_subscriptions.push_back(m_handler.vpnAddFailed.connect([this](const std::string& message) {
        if (!m_adding)
            return;
        m_adding = false;
        m_error = message;
        update();
    }));
}

AddVpnDialog::~AddVpnDialog() = default;

void AddVpnDialog::show()
{
    if (m_dialog && m_dialog->isOpen())
        return;
    m_adding = false;
    m_error.clear();
    m_dialog = std::make_unique<FormDialog>(m_window, tr("Add VPN"), kWidth);
    ColumnLayout* content = m_dialog->content();

    Card* kindCard = content->addChild<Card>(Card::Style::List);
    m_kinds = m_handler.vpnKinds();
    std::vector<std::string> labels;
    for (const nm::vpn::Kind& kind : m_kinds)
        labels.push_back(kind.installed ? kind.label : format(tr("{type} (Not Installed)"), {{"type", kind.label}}));
    m_kindBox = kindCard->addChild<ComboRow>(tr("Type"))->control();
    m_kindBox->setItems(labels);
    m_kindBox->setCurrentIndex(0);
    m_kindBox->onActivated = [this](int) { loadKind(); };

    auto editor = std::make_unique<VpnEditor>();
    m_editor = editor.get();
    m_editor->onAccepted = [this] { add(); };
    m_editor->onChanged = [this] { update(); };
    m_scroll = content->addChild<FormScroll>(std::move(editor), metrics::dialogPadding);

    m_errorLabel = content->addChild<Footnote>();
    RowLayout* buttons = m_dialog->addButtonRow();
    m_cancelButton = buttons->addChild<DialogButton>(tr("Cancel"));
    m_cancelButton->onClicked = [this] { m_dialog->requestClose(); };
    m_addButton = buttons->addChild<DialogButton>(tr("Add"), true);
    m_addButton->onClicked = [this] { add(); };
    m_scroll->maximumHeight = scrollHeightLimit(m_window, kindCard, buttons, m_errorLabel);
    m_dialog->canClose = [this] { return !m_adding; };

    loadKind();
    m_dialog->show();
    if (m_editor->installed())
        m_editor->focusFirst();
}

void AddVpnDialog::loadKind()
{
    const int index = m_kindBox->currentIndex();
    if (index < 0 || size_t(index) >= m_kinds.size())
        return;
    m_editor->load(m_handler.vpnForm(m_kinds[size_t(index)].kind, {}));
    m_scroll->scrollToTop();
    m_error.clear();
    update();
    if (m_editor->installed() && m_dialog->isOpen())
        m_editor->focusFirst();
}

void AddVpnDialog::add()
{
    if (m_adding || !m_editor->complete())
        return;
    m_adding = true;
    m_error.clear();
    update();
    m_handler.saveVpn({}, m_editor->collect());
}

void AddVpnDialog::update()
{
    if (!m_dialog || !m_editor)
        return;
    setMessage(m_errorLabel, m_error, true);
    m_cancelButton->setEnabled(!m_adding);
    m_addButton->setEnabled(!m_adding && m_editor->complete());
    m_scroll->requestLayout();
}

VpnDetailsDialog::VpnDetailsDialog(SettingsWindow& window, NetworkList& list, nm::Handler& handler,
                                   std::string connectionPath)
    : FormDialog(window, {}, kWidth)
    , m_list(list)
    , m_handler(handler)
    , m_connectionPath(std::move(connectionPath))
{
    auto editor = std::make_unique<VpnEditor>();
    m_editor = editor.get();
    m_editor->onAccepted = [this] { save(); };
    m_editor->onChanged = [this] { update(); };
    m_scroll = content()->addChild<FormScroll>(std::move(editor), metrics::dialogPadding);

    m_statusCard = content()->addChild<Card>(Card::Style::List);
    m_type = m_statusCard->addChild<InfoRow>(tr("Type"));
    m_status = m_statusCard->addChild<InfoRow>(tr("Status"));
    m_address = m_statusCard->addChild<InfoRow>(tr("IPv4 address"));
    m_export = m_statusCard->addChild<ListRow>(tr("Export to file…"));
    m_export->onClicked = [this] {
        m_exportChooser = std::make_unique<FileChooser>(this->window());
        m_exportChooser->setMode(FileChooser::Mode::SaveFile);
        m_exportChooser->setTitle(tr("Export VPN Configuration"));
        m_exportChooser->setFilters(vpnFileFilters(cutefish::base::strings::join(m_editor->form().exportPatterns, " ")));
        m_exportChooser->onAccepted = [this](const std::vector<std::string>& paths, const std::string&) {
            if (paths.empty())
                return;
            m_error.clear();
            update();
            m_handler.exportVpn(m_connectionPath, paths.front());
        };
        m_exportChooser->open();
    };

    m_message = content()->addChild<Footnote>();

    RowLayout* buttons = content()->addChild<RowLayout>();
    buttons->setSpacing(metrics::dialogButtonSpacing);
    buttons->setLayoutHints({.fillWidth = true});
    DialogButton* remove = buttons->addChild<DialogButton>(tr("Remove VPN"));
    remove->setDestructive(true);
    remove->onClicked = [this] {
        m_handler.removeConnection(m_connectionPath);
        close();
    };
    buttons->addChild<View>()->setLayoutHints({.fillWidth = true});
    m_cancelButton = buttons->addChild<DialogButton>(tr("Cancel"));
    m_cancelButton->onClicked = [this] { requestClose(); };
    m_saveButton = buttons->addChild<DialogButton>(tr("Save"), true);
    m_saveButton->onClicked = [this] { save(); };

    m_scroll->maximumHeight = scrollHeightLimit(window, m_statusCard, buttons, m_message);
    canClose = [this] { return !m_saving; };
    onClosed = [this] { m_subscriptions.clear(); };

    m_subscriptions.push_back(m_handler.vpnSecretsLoaded.connect(
        [this](const std::string& connection, const nm::VpnSecrets& secrets) {
            if (connection == m_connectionPath)
                m_editor->setSecrets(secrets);
        }));
    m_subscriptions.push_back(m_handler.vpnSaved.connect([this](const std::string& connection) {
        if (connection != m_connectionPath || !m_saving)
            return;
        m_saving = false;
        close();
    }));
    m_subscriptions.push_back(m_handler.vpnSaveFailed.connect([this](const std::string& message) {
        if (!m_saving)
            return;
        m_saving = false;
        m_error = message;
        update();
    }));
    m_subscriptions.push_back(m_handler.vpnExportFailed.connect([this](const std::string& message) {
        m_error = message;
        update();
    }));
    m_subscriptions.push_back(m_list.changed.connect([this] { update(); }));

    m_editor->load(m_handler.vpnForm({}, m_connectionPath));
    m_handler.loadVpnSecrets(m_connectionPath);
    update();
}

VpnDetailsDialog::~VpnDetailsDialog() = default;

void VpnDetailsDialog::save()
{
    if (m_saving || !m_editor->complete())
        return;
    m_saving = true;
    m_error.clear();
    update();
    m_handler.saveVpn(m_connectionPath, m_editor->collect());
}

void VpnDetailsDialog::update()
{
    std::optional<nm::NetworkItem> row;
    for (const nm::NetworkItem& item : m_list.rows(nm::ConnectionType::Vpn)) {
        if (item.connectionPath == m_connectionPath)
            row = item;
    }
    if (!row) {
        if (m_found)
            close();
        return;
    }
    m_found = true;

    setTitle(row->name);
    m_type->setValue(row->vpnType);
    m_status->setValue(row->connectionState == nm::ConnectionStatus::Activated    ? tr("Connected")
                       : row->connectionState == nm::ConnectionStatus::Activating ? tr("Connecting…")
                                                                                   : tr("Not connected"));
    m_address->setValue(row->connectionState == nm::ConnectionStatus::Activated ? row->ipV4Address : std::string());
    m_export->setVisible(m_editor->form().exportable);
    setMessage(m_message, !m_error.empty() ? m_error : row->statusMessage, !m_error.empty());
    m_cancelButton->setEnabled(!m_saving);
    m_saveButton->setText(m_saving ? tr("Saving…") : tr("Save"));
    m_saveButton->setEnabled(!m_saving && m_editor->complete());
    m_scroll->requestLayout();
}

} // namespace settings::network
