// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "base/signal.h"
#include "base/timer.h"
#include "widgets/formdialog.h"

namespace cutefish::ui {
class ColumnLayout;
class DialogButton;
class Label;
class ScrollView;
}

namespace settings {

class Footnote;
class Language;
class Region;
class SearchField;

// A searchable catalog dialog: used to add a language or choose a region.
class PickerDialog : public FormDialog
{
public:
    struct Item
    {
        std::string code;
        std::string name;
        std::string description;
    };

    static std::unique_ptr<PickerDialog> forLanguage(SettingsWindow& parent, Language& language);
    static std::unique_ptr<PickerDialog> forRegion(SettingsWindow& parent, Region& region);

private:
    struct Config
    {
        std::string title;
        std::string searchPlaceholder;
        std::string confirmLabel;
        std::string loadingText;
        std::string emptyText;
        std::string rowNamePrefix;
        std::string initialSelection;
        bool clearSelectionOnSearch = false;
        bool revealSelection = false;
        std::function<std::vector<Item>()> items;
        std::function<bool()> isLoading;
        std::function<std::string()> errorMessage;
        std::function<bool(const std::string&)> canConfirm;
        std::function<void(const std::string&)> onSearch;
        std::function<void(const std::string&)> onConfirm;
    };

    PickerDialog(SettingsWindow& parent, Config config);

    void updateRows();
    void updateStates();
    void select(const std::string& code);
    void setBusy(bool busy);

    Config m_config;
    std::vector<cutefish::base::Subscription> m_subscriptions;
    cutefish::base::Timer m_searchTimer;
    SearchField* m_search;
    cutefish::ui::ScrollView* m_scroll;
    cutefish::ui::ColumnLayout* m_rows;
    cutefish::ui::Label* m_empty;
    Footnote* m_error;
    cutefish::ui::DialogButton* m_cancel;
    cutefish::ui::DialogButton* m_confirm;
    std::string m_selectedCode;
    bool m_revealSelection = false;
    bool m_busy = false;
};

} // namespace settings
