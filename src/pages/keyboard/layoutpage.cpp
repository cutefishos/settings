// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include <unicode/ucasemap.h>

#include "base/i18n.h"
#include "base/strings.h"
#include "pages/input/checkrow.h"
#include "pages/keyboard/keyboard.h"
#include "ui/list_view.h"
#include "ui/cell_layout.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/emptylistoverlay.h"
#include "widgets/metrics.h"
#include "widgets/searchfield.h"
#include "widgets/sections.h"
#include "window/page.h"
#include "window/pagelist.h"

using namespace cutefish;
using namespace cutefish::ui;
using cutefish::i18n::tr;

namespace settings {

// Unicode's default lower case, as JavaScript's toLowerCase() gives it.
static std::string lowerCase(std::string_view text)
{
    UErrorCode status = U_ZERO_ERROR;
    std::unique_ptr<UCaseMap, decltype(&ucasemap_close)> map(ucasemap_open("", 0, &status), ucasemap_close);
    if (U_FAILURE(status))
        return std::string(text);
    std::string result(text.size() + 16, '\0');
    int32_t length = ucasemap_utf8ToLower(map.get(), result.data(), int32_t(result.size()), text.data(),
                                          int32_t(text.size()), &status);
    if (status == U_BUFFER_OVERFLOW_ERROR) {
        status = U_ZERO_ERROR;
        result.resize(size_t(length));
        length = ucasemap_utf8ToLower(map.get(), result.data(), int32_t(result.size()), text.data(),
                                      int32_t(text.size()), &status);
    }
    if (U_FAILURE(status))
        return std::string(text);
    result.resize(size_t(length));
    return result;
}

namespace {

class LayoutPage : public Page
{
public:
    explicit LayoutPage(SettingsWindow& window)
        : Page(window, tr("Layout"))
    {
        // The list scrolls, not the page.
        setScrollDirections(false, false);
        content()->setSpacing(metrics::l);

        m_note = content()->addChild<Footnote>();
        m_search = content()->addChild<SearchField>();
        m_search->setName("keyboardlayout:search");
        m_search->setPlaceholder(tr("Search layouts"));
        m_search->setLayoutHints({.fillWidth = true});
        m_search->onTextChanged = [this] {
            filter();
            m_list->setScrollPosition({0, 0});
        };

        Card* card = content()->addChild<Card>(Card::Style::List);
        card->setLayoutHints({.fillWidth = true, .fillHeight = true});
        StackView* stack = card->addChild<StackView>();
        stack->setName("keyboardlayout:list");
        stack->setLayoutHints({.fillWidth = true, .fillHeight = true});
        m_list = stack->addChild<ListView>();
        m_list->setCornerRadius(Theme::current().bigRadius);
        m_list->setElastic(false);
        m_list->setRowHeight(metrics::rowHeight);
        m_list->createItem = [] { return std::make_unique<CheckRow>(); };
        m_list->bindItem = [this](View* item, size_t row) {
            auto* check = static_cast<CheckRow*>(item);
            const KeyboardLayout& layout = *m_shown[row];
            check->setViewIndex(m_list, int(row));
            check->setText(layout.name);
            const bool selected = std::find(m_current.begin(), m_current.end(), layout.id) != m_current.end();
            check->setName("keyboardlayout:" + layout.id);
            check->setChecked(selected);
            check->setEnabled(m_keyboard.supportsLayouts()
                              && (selected ? m_current.size() > 1 : m_current.size() < Keyboard::maxLayouts));
            check->onClicked = [this, id = layout.id] { m_keyboard.toggleLayout(id); };
        };
        m_empty = stack->addChild<EmptyListOverlay>();
        m_empty->setName("keyboardlayout:empty");
        m_empty->label()->setText(tr("No layouts found"));
        m_empty->setVisible(false);

        m_changed = m_keyboard.changed().connect([this] { updateSelection(); });
        updateSelection();
        filter();
    }

private:
    void updateSelection()
    {
        m_current = m_keyboard.layouts();
        m_note->setVisible(m_keyboard.isAvailable());
        if (!m_keyboard.supportsLayouts())
            m_note->setText(tr("Update the Cutefish compositor to manage keyboard layouts."));
        else if (m_keyboard.layoutError())
            m_note->setText(tr("Could not apply keyboard settings."));
        else if (m_current.size() >= Keyboard::maxLayouts)
            m_note->setText(tr("Remove a layout to add another. Up to four layouts are supported."));
        else
            m_note->setText(tr("Select layouts to add them. Select a checked layout to remove it."));
        m_list->reload();
    }

    void filter()
    {
        const std::string query = lowerCase(base::strings::trimmed(m_search->text()));
        m_shown.clear();
        for (const KeyboardLayout& layout : keyboardLayouts()) {
            if (query.empty() || lowerCase(layout.name).find(query) != std::string::npos
                || lowerCase(layout.id).find(query) != std::string::npos)
                m_shown.push_back(&layout);
        }
        m_list->setRowCount(m_shown.size());
        m_list->reload();
        m_empty->setVisible(m_shown.empty());
    }

    Keyboard m_keyboard;
    base::Subscription m_changed;
    SearchField* m_search;
    ListView* m_list;
    EmptyListOverlay* m_empty;
    std::vector<const KeyboardLayout*> m_shown;
    Footnote* m_note;
    std::vector<std::string> m_current;
};

} // namespace

static const PageRegistration registration("keyboardlayout", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<LayoutPage>(window);
});

} // namespace settings
