// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/accounts/userdetailsdialog.h"

#include "base/i18n.h"
#include "ui/cell_layout.h"
#include "ui/dialog_window.h"
#include "widgets/card.h"
#include "widgets/listrow.h"

using namespace cutefish;
using namespace cutefish::ui;
using cutefish::i18n::tr;

namespace settings {

static constexpr double kWidth = 400;

UserDetailsDialog::UserDetailsDialog(SettingsWindow& window, std::shared_ptr<accounts::UserAccount> account,
                                     int64_t loggedInUid)
    : FormDialog(window, account->userName(), kWidth)
    , m_account(std::move(account))
    , m_loggedInUid(loggedInUid)
{
    Card* card = content()->addChild<Card>(Card::Style::List);
    m_type = card->addChild<InfoRow>(tr("Account type"));
    m_password = card->addChild<ListRow>(tr("Change password…"));
    m_password->setName("user:changePassword");
    m_password->onClicked = [this] {
        close();
        if (onChangePassword)
            onChangePassword();
    };

    RowLayout* buttons = addButtonRow();
    buttons->setLayoutHints({.fillWidth = true});
    m_delete = buttons->addChild<DialogButton>(tr("Delete this user"), true);
    m_delete->setName("user:delete");
    m_delete->setDestructive(true);
    m_delete->onClicked = [this] {
        close();
        if (onDelete)
            onDelete();
    };
    buttons->addChild<View>()->setLayoutHints({.fillWidth = true});
    DialogButton* done = buttons->addChild<DialogButton>(tr("Done"));
    done->onClicked = [this] { requestClose(); };

    m_changed = m_account->changed.connect([this] { update(); });
    update();
}

void UserDetailsDialog::update()
{
    if (!isOpen())
        return;
    setTitle(m_account->userName());
    m_type->setValue(m_account->accountType() == accounts::UserAccount::Standard ? tr("Standard")
                                                                                 : tr("Administrator"));
    m_delete->setEnabled(m_account->userId() != m_loggedInUid);
}

} // namespace settings
