// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <memory>

#include "base/signal.h"
#include "cutefish/accounts/user_account.h"
#include "widgets/formdialog.h"

namespace cutefish::ui {
class DialogButton;
}

namespace settings {

class InfoRow;
class ListRow;

// An account's details: its type, the way to a new password, and deleting
// it, which the account logged in cannot do to itself. Either action closes
// the details first.
class UserDetailsDialog : public FormDialog
{
public:
    UserDetailsDialog(SettingsWindow& window, std::shared_ptr<cutefish::accounts::UserAccount> account,
                      int64_t loggedInUid);

    const std::shared_ptr<cutefish::accounts::UserAccount>& account() const { return m_account; }
    const FormDialog* dialog() const { return this; }

    std::function<void()> onChangePassword;
    std::function<void()> onDelete;

private:
    void update();

    std::shared_ptr<cutefish::accounts::UserAccount> m_account;
    int64_t m_loggedInUid;
    cutefish::base::Subscription m_changed;
    InfoRow* m_type = nullptr;
    ListRow* m_password = nullptr;
    cutefish::ui::DialogButton* m_delete = nullptr;
};

} // namespace settings
