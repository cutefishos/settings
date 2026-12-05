// SPDX-FileCopyrightText: 2026 Jordi Gomez <gnugomez@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/shortcuts/customcommanddialog.h"

#include "base/i18n.h"
#include "pages/shortcuts/shortcutsmodel.h"
#include "ui/dialog_window.h"
#include "ui/layout.h"
#include "ui/text_field.h"
#include "widgets/card.h"
#include "widgets/formdialog.h"
#include "widgets/listrow.h"
#include "widgets/sections.h"

using namespace cutefish::ui;
using cutefish::i18n::tr;

namespace settings {

static constexpr double kWidth = 460;
static constexpr double kFieldWidth = 280;

CustomCommandDialog::CustomCommandDialog(SettingsWindow& window, ShortcutsModel& model)
    : m_window(window)
    , m_model(model)
{
}

CustomCommandDialog::~CustomCommandDialog() = default;

void CustomCommandDialog::show(const std::string& action)
{
    if (isOpen())
        return;
    m_action = action;
    build();
    if (const ShortcutsModel::Action* existing = action.empty() ? nullptr : m_model.action(action)) {
        m_name->setText(existing->description);
        m_command->setText(existing->command);
    }
    update();
    m_dialog->show();
    m_name->setFocus();
}

void CustomCommandDialog::close()
{
    if (m_dialog)
        m_dialog->close();
}

bool CustomCommandDialog::isOpen() const
{
    return m_dialog && m_dialog->isOpen();
}

void CustomCommandDialog::build()
{
    m_dialog = std::make_unique<FormDialog>(m_window,
                                            m_action.empty() ? tr("Add Custom Shortcut") : tr("Edit Custom Shortcut"),
                                            kWidth);
    ColumnLayout* content = m_dialog->content();

    Card* form = content->addChild<Card>(Card::Style::List);
    TextFieldRow* nameRow = form->addChild<TextFieldRow>(tr("Name"), kFieldWidth);
    m_name = nameRow->field();
    m_name->setName("customshortcut:name");
    m_name->setPlaceholder(tr("e.g. Launcher"));
    m_name->onTextChanged = [this] { update(); };
    m_name->onAccepted = [this] { save(); };

    TextFieldRow* commandRow = form->addChild<TextFieldRow>(tr("Command"), kFieldWidth);
    m_command = commandRow->field();
    m_command->setName("customshortcut:command");
    m_command->setPlaceholder(tr("Required"));
    m_command->onTextChanged = [this] { update(); };
    m_command->onAccepted = [this] { save(); };

    content->addChild<Footnote>(tr("The command runs through the shell, as if typed in a terminal. "
                                   "After saving, choose the keys that run it."));
    m_message = content->addChild<Footnote>();
    m_message->setName("customshortcut:message");
    m_message->setVisible(false);

    RowLayout* buttons = m_dialog->addButtonRow();
    DialogButton* cancel = buttons->addChild<DialogButton>(tr("Cancel"));
    cancel->setName("customshortcut:cancel");
    cancel->onClicked = [this] { m_dialog->requestClose(); };
    m_save = buttons->addChild<DialogButton>(m_action.empty() ? tr("Add") : tr("Save"), true);
    m_save->setName("customshortcut:save");
    m_save->onClicked = [this] { save(); };
}

void CustomCommandDialog::update()
{
    if (!m_dialog)
        return;
    m_save->setEnabled(m_command->text().find_first_not_of(" \t") != std::string::npos);
}

void CustomCommandDialog::save()
{
    if (!m_dialog || !m_save->isEnabled())
        return;
    const ShortcutsModel::Result result = m_model.setCustomCommand(m_action, m_name->text(), m_command->text());
    if (result.result != "success") {
        m_message->setText(result.message);
        m_message->setVisible(true);
        return;
    }
    const bool created = m_action.empty();
    const std::string action = result.action;
    close();
    if (onSaved)
        onSaved(action, created);
}

} // namespace settings
