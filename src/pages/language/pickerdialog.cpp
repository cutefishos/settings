// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/language/pickerdialog.h"

#include <chrono>
#include <cmath>

#include "base/i18n.h"
#include "pages/language/language.h"
#include "pages/language/region.h"
#include "ui/cell_layout.h"
#include "ui/dialog_window.h"
#include "ui/icon.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/scroll_view.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/emptylistoverlay.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/searchfield.h"
#include "widgets/sections.h"

using namespace cutefish;
using namespace cutefish::ui;
using cutefish::i18n::tr;

namespace settings {

namespace {

// One row in the catalog: a single name, or a name with a secondary
// description underneath, and a check when it is the chosen one.
class PickerRow : public ListRow
{
public:
    PickerRow(const PickerDialog::Item& item, const std::string& namePrefix, bool checked)
        : ListRow(item.description.empty() ? item.name : std::string())
        , code(item.code)
    {
        if (!item.description.empty()) {
            ColumnLayout* names = addContent<ColumnLayout>();
            names->setSpacing(metrics::textSpacing);
            names->setLayoutHints({.fillWidth = true, .verticalAlignment = Alignment::Center});
            m_name = names->addChild<Label>(item.name);
            m_name->setLayoutHints({.fillWidth = true});
            m_description = names->addChild<Label>(item.description);
            m_description->setLayoutHints({.fillWidth = true});
        }
        m_check = addContent<TrailingIcon>("check", 18);
        m_check->setVisible(checked);
        setName(namePrefix + item.code);
    }

    const std::string code;

    void setChecked(bool checked)
    {
        m_check->setVisible(checked);
        requestLayout();
    }

protected:
    void layout() override
    {
        const Theme& theme = Theme::current();
        if (m_name)
            m_name->setFontSize(theme.fontSize());
        if (m_description) {
            m_description->setFontSize(std::max(1.0, theme.fontSize() - 1));
            m_description->setColor(theme.disabledText);
        }
        m_check->icon()->setColor(theme.highlight);
        ListRow::layout();
    }

private:
    Label* m_name = nullptr;
    Label* m_description = nullptr;
    TrailingIcon* m_check;
};

// The rows; once laid out, scrolls a row it was given to the middle.
class PickerColumn : public ColumnLayout
{
public:
    explicit PickerColumn(ScrollView* scroll)
        : m_scroll(scroll)
    {
    }

    // Null before the rows are replaced.
    void reveal(View* row)
    {
        m_reveal = row;
        if (row)
            requestLayout();
    }

    std::function<void()> onRevealed;

protected:
    void layout() override
    {
        ColumnLayout::layout();
        if (!m_reveal)
            return;
        const RectF row = m_reveal->geometry();
        const double viewport = m_scroll->geometry().height;
        m_scroll->ensureVisible({row.x, row.y + row.height / 2 - viewport / 2, row.width, viewport});
        m_reveal = nullptr;
        if (onRevealed)
            onRevealed();
    }

private:
    ScrollView* m_scroll;
    View* m_reveal = nullptr;
};

} // namespace

PickerDialog::PickerDialog(SettingsWindow& parent, Config config)
    : FormDialog(parent, config.title, 460)
    , m_config(std::move(config))
    , m_selectedCode(m_config.initialSelection)
    , m_revealSelection(m_config.revealSelection)
{
    setFixedHeight(560);

    m_search = content()->addChild<SearchField>();
    m_search->setPlaceholder(m_config.searchPlaceholder);
    m_search->setLayoutHints({.fillWidth = true});
    m_search->onTextChanged = [this] {
        if (m_config.clearSelectionOnSearch)
            select({});
        m_searchTimer.start();
    };
    m_searchTimer.setSingleShot(true);
    m_searchTimer.setInterval(std::chrono::milliseconds(100));
    m_searchTimer.onTimeout = [this] {
        m_config.onSearch(m_search->text());
        m_scroll->setScrollPosition({0, 0});
    };

    Card* card = content()->addChild<Card>(Card::Style::List);
    card->setLayoutHints({.fillWidth = true, .fillHeight = true});
    StackView* stack = card->addChild<StackView>();
    stack->setLayoutHints({.fillWidth = true, .fillHeight = true});
    stack->setClipsChildren(true);
    m_scroll = stack->addChild<ScrollView>();
    m_scroll->setCornerRadius(Theme::current().bigRadius);
    m_scroll->setElastic(false);
    PickerColumn* column = m_scroll->setContent<PickerColumn>(m_scroll);
    column->onRevealed = [this] { m_revealSelection = false; };
    m_rows = column;
    m_rows->setSpacing(0);
    m_empty = stack->addChild<EmptyListOverlay>()->label();

    m_error = content()->addChild<Footnote>();
    m_error->setColor(accent::red);
    m_error->setVisible(false);

    RowLayout* buttons = addButtonRow();
    m_cancel = buttons->addChild<DialogButton>(tr("Cancel"));
    m_cancel->onClicked = [this] { requestClose(); };
    m_confirm = buttons->addChild<DialogButton>(m_config.confirmLabel, true);
    m_confirm->onClicked = [this] { m_config.onConfirm(m_selectedCode); };

    canClose = [this] { return !m_busy; };
    onShown = [this] { m_search->setFocus(); };
}

std::unique_ptr<PickerDialog> PickerDialog::forLanguage(SettingsWindow& parent, Language& language)
{
    Config config;
    config.title = tr("Add Language");
    config.searchPlaceholder = tr("Search languages");
    config.confirmLabel = tr("Add");
    config.loadingText = tr("Loading languages…");
    config.emptyText = tr("No languages found");
    config.rowNamePrefix = "language:";
    config.clearSelectionOnSearch = true;
    config.items = [&language] {
        std::vector<Item> items;
        for (const LanguageEntry& entry : language.availableLanguages())
            items.push_back({entry.code, entry.name, entry.description});
        return items;
    };
    config.isLoading = [&language] { return language.isLoading(); };
    config.errorMessage = [&language] { return language.errorMessage(); };
    config.canConfirm = [&language](const std::string& code) {
        return !code.empty() && !language.isSaving();
    };
    config.onSearch = [&language](const std::string& text) { language.search(text); };

    std::unique_ptr<PickerDialog> dialog(new PickerDialog(parent, std::move(config)));
    PickerDialog* raw = dialog.get();
    raw->m_config.onConfirm = [raw, &language](const std::string& code) {
        raw->setBusy(true);
        language.addLanguage(code);
    };
    raw->m_subscriptions.push_back(language.availableLanguagesChanged.connect([raw] { raw->updateRows(); }));
    raw->m_subscriptions.push_back(language.loadingChanged.connect([raw] { raw->updateRows(); }));
    raw->m_subscriptions.push_back(language.errorMessageChanged.connect([raw] { raw->updateStates(); }));
    raw->m_subscriptions.push_back(language.savingChanged.connect([raw, &language] {
        if (raw->m_busy && !language.isSaving()) {
            raw->m_busy = false;
            if (language.errorMessage().empty()) {
                raw->close();
                return;
            }
        }
        raw->updateStates();
    }));

    language.search({});
    language.loadLanguages();
    raw->updateRows();
    return dialog;
}

std::unique_ptr<PickerDialog> PickerDialog::forRegion(SettingsWindow& parent, Region& region)
{
    Config config;
    config.title = tr("Choose Region");
    config.searchPlaceholder = tr("Search regions");
    config.confirmLabel = tr("Choose");
    config.loadingText = tr("Loading regions…");
    config.emptyText = tr("No regions found");
    config.rowNamePrefix = "region:";
    config.initialSelection = region.region();
    config.revealSelection = true;
    config.items = [&region] {
        std::vector<Item> items;
        for (const RegionEntry& entry : region.availableRegions())
            items.push_back({entry.code, entry.name, {}});
        return items;
    };
    config.isLoading = [&region] { return region.isLoading(); };
    config.canConfirm = [&region](const std::string& code) {
        return !code.empty() && code != region.region();
    };
    config.onSearch = [&region](const std::string& text) { region.search(text); };

    std::unique_ptr<PickerDialog> dialog(new PickerDialog(parent, std::move(config)));
    PickerDialog* raw = dialog.get();
    raw->m_config.onConfirm = [raw, &region](const std::string& code) {
        region.setRegion(code);
        raw->close();
    };
    raw->m_subscriptions.push_back(region.availableRegionsChanged.connect([raw] { raw->updateRows(); }));
    raw->m_subscriptions.push_back(region.loadingChanged.connect([raw] { raw->updateRows(); }));

    region.search({});
    region.loadRegions();
    raw->updateRows();
    return dialog;
}

void PickerDialog::select(const std::string& code)
{
    m_selectedCode = code;
    for (const auto& child : m_rows->children()) {
        auto* row = static_cast<PickerRow*>(child.get());
        row->setChecked(row->code == code);
    }
    updateStates();
}

void PickerDialog::setBusy(bool busy)
{
    m_busy = busy;
    updateStates();
}

void PickerDialog::updateRows()
{
    const PointF position = m_scroll->scrollPosition();
    static_cast<PickerColumn*>(m_rows)->reveal(nullptr);
    while (!m_rows->children().empty())
        m_rows->takeChild(m_rows->children().front().get());
    const std::vector<Item> items = m_config.items();
    PickerRow* selected = nullptr;
    for (const Item& item : items) {
        PickerRow* row = m_rows->addChild<PickerRow>(item, m_config.rowNamePrefix, item.code == m_selectedCode);
        const std::string code = item.code;
        row->onClicked = [this, code] { select(code); };
        if (item.code == m_selectedCode)
            selected = row;
    }
    m_scroll->setScrollPosition(position);
    if (m_revealSelection && selected)
        static_cast<PickerColumn*>(m_rows)->reveal(selected);
    m_empty->setText(m_config.isLoading() ? m_config.loadingText : m_config.emptyText);
    m_empty->parent()->setVisible(items.empty());
    updateStates();
}

void PickerDialog::updateStates()
{
    m_search->setEnabled(!m_busy);
    m_scroll->setEnabled(!m_busy);
    m_cancel->setEnabled(!m_busy);
    m_confirm->setEnabled(m_config.canConfirm(m_selectedCode));
    const std::string error = m_config.errorMessage ? m_config.errorMessage() : std::string();
    m_error->setText(error);
    m_error->setVisible(!error.empty());
}

} // namespace settings
