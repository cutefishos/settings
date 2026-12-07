// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "base/signal.h"
#include "cutefish/networkmanager/handler.h"
#include "ui/file_chooser.h"
#include "widgets/formdialog.h"

namespace cutefish::ui {
class ColumnLayout;
class DialogButton;
class RowComboBox;
}

namespace settings {
class Footnote;
class InfoRow;
class ListRow;
class SettingsWindow;
}

namespace settings::network {

class FormScroll;
class NetworkList;
class VpnEditor;

// File chooser filters for VPN configurations, given space-separated glob patterns.
std::vector<cutefish::ui::FileChooser::Filter> vpnFileFilters(const std::string& patterns);

// Sets up a VPN from what the provider or the network's administrator hands
// out: the server and how to sign in. A password left empty is asked for when
// connecting.
class AddVpnDialog
{
public:
    AddVpnDialog(SettingsWindow& window, cutefish::networkmanager::Handler& handler);
    ~AddVpnDialog();

    void show();

private:
    void loadKind();
    void add();
    void update();

    SettingsWindow& m_window;
    cutefish::networkmanager::Handler& m_handler;
    std::unique_ptr<FormDialog> m_dialog;
    std::vector<cutefish::base::Subscription> m_subscriptions;
    // Read again each time the dialog opens, so a plugin installed meanwhile shows up.
    std::vector<cutefish::networkmanager::vpn::Kind> m_kinds;
    bool m_adding = false;
    std::string m_error;
    cutefish::ui::RowComboBox* m_kindBox = nullptr;
    FormScroll* m_scroll = nullptr;
    VpnEditor* m_editor = nullptr;
    Footnote* m_errorLabel = nullptr;
    cutefish::ui::DialogButton* m_cancelButton = nullptr;
    cutefish::ui::DialogButton* m_addButton = nullptr;
};

// One VPN's settings, state, and the ways to export or remove it. Changes are
// kept with Save; a password shown empty is one that is asked for when
// connecting.
class VpnDetailsDialog : public FormDialog
{
public:
    VpnDetailsDialog(SettingsWindow& window, NetworkList& list, cutefish::networkmanager::Handler& handler,
                     std::string connectionPath);
    ~VpnDetailsDialog() override;

private:
    void update();
    void save();

    NetworkList& m_list;
    cutefish::networkmanager::Handler& m_handler;
    std::string m_connectionPath;
    std::unique_ptr<cutefish::ui::FileChooser> m_exportChooser;
    std::vector<cutefish::base::Subscription> m_subscriptions;
    bool m_found = false;
    bool m_saving = false;
    std::string m_error;
    FormScroll* m_scroll = nullptr;
    VpnEditor* m_editor = nullptr;
    cutefish::ui::ColumnLayout* m_statusCard = nullptr;
    InfoRow* m_type = nullptr;
    InfoRow* m_status = nullptr;
    InfoRow* m_address = nullptr;
    ListRow* m_export = nullptr;
    Footnote* m_message = nullptr;
    cutefish::ui::DialogButton* m_cancelButton = nullptr;
    cutefish::ui::DialogButton* m_saveButton = nullptr;
};

} // namespace settings::network
