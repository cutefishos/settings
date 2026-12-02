// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "base/signal.h"
#include "pages/shortcuts/shortcutsmodel.h"
#include "widgets/formdialog.h"

namespace cutefish::ui {
class DialogButton;
class Label;
struct KeyEvent;
}

namespace settings {

class Card;
class Footnote;
class ShortcutRecorder;
class TextFieldRow;

// Edits the shortcuts of one action: remove any of them, add another by
// pressing it, or go back to the defaults. Adding is confirm-by-repeat, as in
// the ChromeOS Shortcuts app: a conflict or a warning is shown once, and
// pressing the same combination again applies it anyway. For a custom
// shortcut it also edits the name and the command, saved as the dialog
// closes, and has one key at most.
class ShortcutEditDialog : public FormDialog
{
public:
    ShortcutEditDialog(SettingsWindow& parent, ShortcutsModel& model, std::string action);
    ~ShortcutEditDialog() override;

    // What the recorder does with a key, from the keyboard or a test.
    void keyPressed(const cutefish::ui::KeyEvent& event);
    void keyReleased(const cutefish::ui::KeyEvent& event);
    void startRecording(std::optional<ShortcutsModel::Accelerator> replacing);
    void stopRecording();
    bool isRecording() const { return m_recording; }
    const std::string& message() const { return m_message; }

    // A custom shortcut just made goes away again if it is closed with
    // neither a command nor a key.
    void setDiscardIfEmpty(bool discard) { m_discardIfEmpty = discard; }

    // After the dialog closed.
    std::function<void()> onFinished;

private:
    void refresh();
    void update();
    void submit(uint32_t keycode, uint32_t keysym, uint32_t modifiers, std::vector<std::string> parts);
    void saveCustom();

    ShortcutsModel& m_model;
    std::string m_action;
    bool m_custom = false;
    bool m_discardIfEmpty = false;
    bool m_deleted = false;
    cutefish::base::Subscription m_modelChanged;
    std::vector<ShortcutsModel::Accelerator> m_accelerators;
    bool m_isDefault = true;
    bool m_recording = false;
    // The shortcut being replaced while recording; empty when adding.
    std::optional<ShortcutsModel::Accelerator> m_replacing;
    std::vector<std::string> m_pendingParts;
    std::string m_message;
    bool m_messageIsWarning = false;
    // Meta went down alone and nothing else has been pressed since: releasing
    // it records the Meta tap, which is how the launchpad key is bound.
    bool m_metaTapCandidate = false;

    TextFieldRow* m_nameRow = nullptr;
    TextFieldRow* m_commandRow = nullptr;
    Card* m_empty;
    cutefish::ui::Label* m_noShortcut;
    Card* m_list;
    ShortcutRecorder* m_recorder;
    Footnote* m_messageLabel;
    cutefish::ui::DialogButton* m_add;
    cutefish::ui::DialogButton* m_restore;
    cutefish::ui::DialogButton* m_delete = nullptr;
};

} // namespace settings
