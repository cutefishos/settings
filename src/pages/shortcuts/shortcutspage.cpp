// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <memory>
#include <string>
#include <vector>

#include "base/event_loop.h"
#include "base/i18n.h"
#include "pages/shortcuts/customcommanddialog.h"
#include "pages/shortcuts/shortcuteditdialog.h"
#include "pages/shortcuts/shortcutkeys.h"
#include "pages/shortcuts/shortcutsmodel.h"
#include "ui/cell_layout.h"
#include "ui/color_provider.h"
#include "ui/dialog_window.h"
#include "ui/label.h"
#include "widgets/card.h"
#include "widgets/formdialog.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/sections.h"
#include "widgets/standardbutton.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace cutefish;
using namespace cutefish::ui;
using cutefish::i18n::tr;

namespace settings {

namespace {

// One action: what it does on the left, how to trigger it on the right.
class ShortcutRow : public ListRow
{
public:
    explicit ShortcutRow(const ShortcutsModel::Action& action)
        : ListRow(action.description)
    {
        if (action.accelerators.empty()) {
            Label* none = addContent<Label>(tr("None"));
            none->setColor(ColorId::DisabledText);
            return;
        }
        ColumnLayout* keys = addContent<ColumnLayout>();
        keys->setSpacing(metrics::xs);
        // Air above and below, so a stack of two makes the row grow.
        keys->setLayoutHints({.margins = {0, metrics::xs, 0, metrics::xs}});
        for (const ShortcutsModel::Accelerator& accelerator : action.accelerators) {
            ShortcutKeys* item = keys->addChild<ShortcutKeys>(accelerator.parts);
            item->setLayoutHints({.horizontalAlignment = Alignment::End});
        }
    }
};

class ShortcutsPage : public Page
{
public:
    explicit ShortcutsPage(SettingsWindow& window)
        : Page(window, tr("Keyboard Shortcuts"))
    {
        m_unavailable = content()->addChild<NoteCard>(
                tr("Keyboard shortcuts are managed by the Cutefish compositor, which is not running."));
        m_intro = content()->addChild<Footnote>();
        for (const std::string& category : ShortcutsModel::categories()) {
            Section* section = content()->addChild<Section>(tr(category.c_str()));
            m_sections.push_back(section);
            m_cards.push_back(section->addChild<Card>(Card::Style::List));
        }
        m_customSection = content()->addChild<Section>(tr(ShortcutsModel::customCategory().c_str()));
        m_customCard = m_customSection->addChild<Card>(Card::Style::List);
        m_addCustom = m_customSection->addChild<StandardButton>(tr("Add custom shortcut…"));
        m_addCustom->setName("shortcuts:addCustom");
        m_addCustom->setLayoutHints({.fillWidth = true});
        m_addCustom->onClicked = [this] { m_customDialog->show(); };
        m_customDialog = std::make_unique<CustomCommandDialog>(settingsWindow(), m_model);
        m_customDialog->onSaved = [this](const std::string& action, bool created) {
            // A new shortcut has no keys yet: go straight to choosing them.
            if (!created)
                return;
            base::EventLoop::current()->post([this, action, alive = std::weak_ptr<int>(m_alive)] {
                if (alive.lock())
                    edit(action);
            });
        };
        m_restoreAll = content()->addChild<StandardButton>(tr("Restore all defaults"));
        m_restoreAll->setName("shortcuts:restoreAll");
        m_restoreAll->setLayoutHints({.fillWidth = true});
        m_restoreAll->onClicked = [this] { confirmRestoreAll(); };

        m_changed = m_model.changed.connect([this] { update(); });
        update();
    }

private:
    void update()
    {
        const bool available = m_model.isAvailable();
        m_unavailable->setVisible(!available);
        m_intro->setVisible(available);
        m_intro->setText(m_model.commandKeys()
                                 ? tr("Click a system shortcut to change it. Shortcuts with both Control and Command "
                                      "are the safest choice: applications never get them.")
                                 : tr("Click a system shortcut to change it. Shortcuts with Meta are the safest "
                                      "choice: applications never use them."));
        const std::vector<std::string> categories = ShortcutsModel::categories();
        for (size_t i = 0; i < categories.size(); ++i) {
            m_sections[i]->setVisible(available);
            Card* card = m_cards[i];
            while (!card->children().empty())
                card->takeChild(card->children().back().get());
            for (const ShortcutsModel::Action& action : m_model.actions()) {
                if (action.category != categories[i])
                    continue;
                ShortcutRow* row = card->addChild<ShortcutRow>(action);
                row->setName("shortcut:" + action.name);
                row->onClicked = [this, name = action.name] { edit(name); };
            }
        }
        m_customSection->setVisible(available);
        while (!m_customCard->children().empty())
            m_customCard->takeChild(m_customCard->children().back().get());
        bool anyCustom = false;
        for (const ShortcutsModel::Action& action : m_model.actions()) {
            if (!action.custom)
                continue;
            anyCustom = true;
            ShortcutRow* row = m_customCard->addChild<ShortcutRow>(action);
            row->setName("shortcut:" + action.name);
            row->onClicked = [this, name = action.name] { edit(name); };
        }
        m_customCard->setVisible(anyCustom);
        m_restoreAll->setVisible(available);
        m_restoreAll->setEnabled(m_model.hasCustomAccelerators());
    }

    void edit(const std::string& action)
    {
        m_editor = std::make_unique<ShortcutEditDialog>(settingsWindow(), m_model, action);
        m_editor->onEditCommand = [this](const std::string& name) {
            base::EventLoop::current()->post([this, name, alive = std::weak_ptr<int>(m_alive)] {
                if (alive.lock())
                    m_customDialog->show(name);
            });
        };
        m_editor->onFinished = [this] { disposeDialog(m_editor); };
        m_editor->show();
    }

    void confirmRestoreAll()
    {
        m_confirm = std::make_unique<ConfirmDialog>(&settingsWindow().window(), tr("Restore all defaults"),
                                                    tr("Every shortcut goes back to its default. Your changes will "
                                                       "be lost."));
        m_confirm->setCancelText(tr("Cancel"));
        m_confirm->setConfirmText(tr("Restore"));
        m_confirm->setDestructive(true);
        m_confirm->onAccepted = [this] { m_model.restoreAllDefaults(); };
        m_confirm->show();
    }

    ShortcutsModel m_model;
    base::Subscription m_changed;
    NoteCard* m_unavailable;
    Footnote* m_intro;
    std::vector<Section*> m_sections;
    std::vector<Card*> m_cards;
    Section* m_customSection;
    Card* m_customCard;
    StandardButton* m_addCustom;
    std::unique_ptr<CustomCommandDialog> m_customDialog;
    StandardButton* m_restoreAll;
    std::unique_ptr<ShortcutEditDialog> m_editor;
    std::unique_ptr<ConfirmDialog> m_confirm;
    std::shared_ptr<int> m_alive = std::make_shared<int>(0);
};

} // namespace

static const PageRegistration registration("shortcuts", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<ShortcutsPage>(window);
});

} // namespace settings
