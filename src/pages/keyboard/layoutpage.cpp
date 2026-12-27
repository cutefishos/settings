// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 Wodsfort
// SPDX-License-Identifier: BSD-3-Clause

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <unicode/ucasemap.h>

#include "base/i18n.h"
#include "base/strings.h"
#include "pages/input/checkrow.h"
#include "pages/keyboard/keyboard.h"
#include "ui/button.h"
#include "ui/keys.h"
#include "ui/list_view.h"
#include "ui/cell_layout.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/emptylistoverlay.h"
#include "widgets/iconbutton.h"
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

class MoveButton : public IconButton
{
public:
    explicit MoveButton(const std::string& glyph)
        : IconButton(glyph)
    {
    }

    bool acceptsFocus() const override { return true; }

protected:
    void enabledChanged() override { setOpacity(isEnabled() ? 1 : 0.35); }

    bool keyPress(const KeyEvent& event) override
    {
        if (event.key != key::Space && event.key != key::Return && event.key != key::KeypadEnter)
            return false;
        onClicked();
        return true;
    }
};

// Opens with a row at the top, once it has its size. The Qt version asked
// for the row centred before its list had a height, which put it there.
class LayoutListView : public ListView
{
public:
    void openAt(std::optional<size_t> row) { m_openRow = row; }

protected:
    void layout() override
    {
        ListView::layout();
        if (!m_openRow || geometry().height <= 0)
            return;
        const RectF rect = rowRect(*m_openRow);
        m_openRow.reset();
        setScrollPosition({0, rect.y});
    }

private:
    std::optional<size_t> m_openRow;
};

class LayoutPage : public Page
{
public:
    explicit LayoutPage(SettingsWindow& window)
        : Page(window, tr("Layout"))
    {
        // The list scrolls, not the page.
        setScrollDirections(false, false);
        content()->setSpacing(metrics::l);

        m_selected = content()->addChild<Card>(Card::Style::List);
        m_selected->setName("keyboardlayout:selected");
        for (size_t i = 0; i < m_rows.size(); ++i) {
            const std::string index = std::to_string(i);
            LayoutRow& row = m_rows[i];
            row.choice = m_selected->addChild<CheckRow>();
            row.choice->setName("keyboardlayout:choice:" + index);
            row.choice->onClicked = [this, i] { m_keyboard.selectLayout(m_enabled[i]); };
            row.up = row.choice->addContent<MoveButton>("chevron-up");
            row.up->setName("keyboardlayout:up:" + index);
            row.up->setToolTip(tr("Move up"));
            row.up->onClicked = [this, i] { moveLayout(i, i - 1); };
            row.down = row.choice->addContent<MoveButton>("chevron-down");
            row.down->setName("keyboardlayout:down:" + index);
            row.down->setToolTip(tr("Move down"));
            row.down->onClicked = [this, i] { moveLayout(i, i + 1); };
            row.remove = row.choice->addContent<Button>(tr("Remove"));
            row.remove->setName("keyboardlayout:remove:" + index);
            row.remove->onClicked = [this, i] {
                auto layouts = m_enabled;
                layouts.erase(layouts.begin() + i);
                m_keyboard.setLayouts(layouts);
            };
        }
        m_note = content()->addChild<Footnote>();
        m_note->setName("keyboardlayout:note");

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
        m_list = stack->addChild<LayoutListView>();
        m_list->setCornerRadius(Theme::current().bigRadius);
        m_list->setElastic(false);
        m_list->setRowHeight(metrics::rowHeight);
        m_list->createItem = [] { return std::make_unique<CheckRow>(); };
        m_list->bindItem = [this](View* item, size_t row) {
            auto* check = static_cast<CheckRow*>(item);
            const KeyboardLayout& layout = *m_shown[row];
            check->setViewIndex(m_list, int(row));
            check->setText(layout.name);
            check->setName("keyboardlayout:layout:" + layout.id);
            check->setChecked(!m_multiple && layout.id == m_current);
            check->setEnabled(!m_multiple || m_enabled.size() < m_rows.size());
            check->onClicked = [this, id = layout.id] {
                if (!m_multiple) {
                    m_keyboard.selectLayout(id);
                    return;
                }
                auto layouts = m_enabled;
                layouts.push_back(id);
                m_keyboard.setLayouts(layouts);
            };
        };
        m_empty = stack->addChild<EmptyListOverlay>();
        m_empty->setName("keyboardlayout:empty");
        m_empty->label()->setText(tr("No layouts found"));
        m_empty->setVisible(false);

        m_changed = m_keyboard.changed().connect([this] { updateLayouts(); });
        updateLayouts();
        for (size_t row = 0; row < m_shown.size(); ++row) {
            if (m_shown[row]->id == m_current)
                m_list->openAt(row);
        }
    }

private:
    struct LayoutRow
    {
        CheckRow* choice;
        IconButton* up;
        IconButton* down;
        Button* remove;
    };

    void moveLayout(size_t from, size_t to)
    {
        auto layouts = m_enabled;
        std::swap(layouts[from], layouts[to]);
        m_keyboard.setLayouts(layouts);
    }

    void updateLayouts()
    {
        m_current = m_keyboard.layout();
        m_multiple = m_keyboard.isAvailable() && m_keyboard.supportsLayouts();
        m_enabled = m_keyboard.layouts();
        m_selected->setVisible(m_multiple);
        m_note->setVisible(m_multiple);
        m_note->setText(m_enabled.size() == m_rows.size()
                                ? tr("Remove a layout to add another.")
                                : tr("Select a layout above to use it. Choose up to four layouts from the list below."));
        const auto& catalog = keyboardLayouts();
        for (size_t i = 0; i < m_rows.size(); ++i) {
            LayoutRow& row = m_rows[i];
            row.choice->setVisible(i < m_enabled.size());
            if (i >= m_enabled.size())
                continue;
            const std::string& id = m_enabled[i];
            const auto match = std::find_if(catalog.begin(), catalog.end(),
                                            [&id](const KeyboardLayout& layout) { return layout.id == id; });
            row.choice->setText(match == catalog.end() ? id : match->name);
            row.choice->setChecked(id == m_current);
            row.up->setEnabled(i > 0);
            row.down->setEnabled(i + 1 < m_enabled.size());
            row.remove->setEnabled(m_enabled.size() > 1);
        }
        filter();
    }

    void filter()
    {
        const std::string query = lowerCase(base::strings::trimmed(m_search->text()));
        m_shown.clear();
        for (const KeyboardLayout& layout : keyboardLayouts()) {
            if (m_multiple && std::find(m_enabled.begin(), m_enabled.end(), layout.id) != m_enabled.end())
                continue;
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
    Card* m_selected;
    std::array<LayoutRow, 4> m_rows;
    Footnote* m_note;
    bool m_multiple = false;
    std::vector<std::string> m_enabled;
    SearchField* m_search;
    LayoutListView* m_list;
    EmptyListOverlay* m_empty;
    std::vector<const KeyboardLayout*> m_shown;
    std::string m_current;
};

} // namespace

static const PageRegistration registration("keyboardlayout", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<LayoutPage>(window);
});

} // namespace settings
