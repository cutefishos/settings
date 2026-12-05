// SPDX-FileCopyrightText: 2026 Jordi Gomez <gnugomez@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <memory>
#include <string>

namespace cutefish::ui {
class DialogButton;
class TextField;
}

namespace settings {

class FormDialog;
class Footnote;
class SettingsWindow;
class ShortcutsModel;

// Asks for a custom shortcut's name and command, then saves it in the compositor.
class CustomCommandDialog
{
public:
    CustomCommandDialog(SettingsWindow& window, ShortcutsModel& model);
    ~CustomCommandDialog();

    // `action` empty adds a new custom shortcut; otherwise edits that one.
    void show(const std::string& action = {});
    void close();
    bool isOpen() const;

    // After a save; the custom shortcut's action name.
    std::function<void(const std::string& action, bool created)> onSaved;

private:
    void build();
    void update();
    void save();

    SettingsWindow& m_window;
    ShortcutsModel& m_model;
    std::string m_action;
    std::unique_ptr<FormDialog> m_dialog;
    cutefish::ui::TextField* m_name = nullptr;
    cutefish::ui::TextField* m_command = nullptr;
    Footnote* m_message = nullptr;
    cutefish::ui::DialogButton* m_save = nullptr;
};

} // namespace settings
