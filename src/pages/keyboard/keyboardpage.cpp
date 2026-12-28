// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "base/desktop_entry.h"
#include "base/file.h"
#include "base/i18n.h"
#include "base/paths.h"
#include "base/signal.h"
#include "pages/input/checkrow.h"
#include "pages/input/compositorservice.h"
#include "pages/keyboard/keyboard.h"
#include "ui/button.h"
#include "widgets/rowcombobox.h"
#include "widgets/card.h"
#include "widgets/listrow.h"
#include "widgets/sections.h"
#include "widgets/sliderrow.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace cutefish;
using namespace cutefish::ui;
using cutefish::i18n::tr;
using cutefish::i18n::trc;

namespace settings {

// Slider stops, slowest first, in milliseconds.
static const std::vector<int> kRepeatDelays{1500, 1000, 750, 500, 400, 300, 250, 200, 150};
static const std::vector<int> kRepeatIntervals{500, 250, 100, 67, 50, 40, 33, 25, 20};

static int nearestStop(const std::vector<int>& stops, int value)
{
    size_t best = 0;
    for (size_t i = 1; i < stops.size(); ++i) {
        if (std::abs(stops[i] - value) < std::abs(stops[best] - value))
            best = i;
    }
    return int(best);
}

namespace {

// Client of the compositor's org.cutefish.InputMethod1 service.
class InputMethod
{
public:
    struct Method
    {
        // The desktop entry's id; empty for none.
        std::string id;
        std::string name;
        // A theme icon name; empty when the entry gives none.
        std::string icon;
    };

    InputMethod()
        : m_service("org.cutefish.InputMethod1")
    {
        refreshMethods();
        m_wasAvailable = m_service.isAvailable();
        // The list is read again whenever the service comes back.
        m_serviceChanged = m_service.changed.connect([this] {
            if (m_service.isAvailable() != m_wasAvailable) {
                m_wasAvailable = m_service.isAvailable();
                refreshMethods();
            }
        });
    }

    bool isAvailable() const { return m_service.isAvailable(); }
    const std::vector<Method>& methods() const { return m_methods; }
    std::string current() const { return m_service.stringValue("inputMethod"); }
    bool isRunning() const { return m_service.boolValue("running", false); }

    // An empty id turns the input method off.
    void select(const std::string& id)
    {
        m_service.callWithReply("setInputMethod", [this, id](const base::dbus::Reply& reply) {
            if (reply.isError() || !reply.value<bool>().value_or(false)) {
                fprintf(stderr, "Cannot select input method %s: %s\n", id.c_str(), reply.error().message.c_str());
                refreshMethods();
            }
            m_service.changed.emit();
        }, id);
    }

    base::Signal<>& changed() { return m_service.changed; }

private:
    // The method as its desktop entry names it, found where the user's entries
    // override the system's.
    static Method describe(const std::string& id)
    {
        Method method{id, id, {}};
        std::vector<std::string> directories{base::paths::dataHome() + "/applications"};
        for (const std::string& directory : base::paths::dataDirectories())
            directories.push_back(directory + "/applications");
        for (const std::string& directory : directories) {
            const std::string path = directory + "/" + id;
            const std::optional<std::string> contents = base::file::read(path);
            if (!contents)
                continue;
            if (const std::optional<base::DesktopEntry> entry = base::DesktopEntry::parse(id, path, *contents)) {
                if (!entry->name.empty())
                    method.name = entry->name;
                method.icon = entry->icon;
            }
            break;
        }
        return method;
    }

    void refreshMethods()
    {
        m_methods.clear();
        if (!m_service.isAvailable())
            return;
        const base::dbus::Reply reply = m_service.proxy().call("availableInputMethods");
        for (const std::string& id : reply.value<std::vector<std::string>>().value_or(std::vector<std::string>()))
            m_methods.push_back(describe(id));
    }

    CompositorService m_service;
    base::Subscription m_serviceChanged;
    bool m_wasAvailable = false;
    std::vector<Method> m_methods;
};

class KeyboardPage : public Page
{
public:
    explicit KeyboardPage(SettingsWindow& window)
        : Page(window, tr("Keyboard"))
    {
        m_layouts = content()->addChild<Section>(tr("Keyboard layouts"));
        m_selected = m_layouts->addChild<Card>(Card::Style::List);
        Card* actions = m_layouts->addChild<Card>(Card::Style::List);
        m_add = actions->addChild<NavigationItem>(tr("Add layout"));
        m_add->setName("keyboard:addLayout");
        m_add->onClicked = [&window] { window.pushPage("keyboardlayout"); };
        m_switch = actions->addChild<ComboRow>(tr("Switch layouts"))->control();
        m_switch->setName("keyboard:layoutSwitch");
        m_switch->onActivated = [this](int index) {
            if (index >= 0 && size_t(index) < m_choices.size())
                m_keyboard.setLayoutSwitch(m_choices[index].id);
        };
        m_layoutNote = m_layouts->addChild<Footnote>();

        Section* inputMethods = content()->addChild<Section>(tr("Input method"));
        m_noInputMethods = inputMethods->addChild<NoteCard>(
                tr("Input methods can only be selected in a Cutefish Wayland session."));
        m_inputMethodCard = inputMethods->addChild<Card>(Card::Style::List);
        m_inputMethodCard->setName("keyboard:inputMethods");
        m_notRunning = inputMethods->addChild<Footnote>(tr("The selected input method is not running."));
        m_restartNote = inputMethods->addChild<Footnote>(
                tr("Applications started before the input method may need to be restarted."));
        m_restartNote->setOpacity(0.8);

        m_shortcutKey = content()->addChild<Section>(tr("Shortcut key"));
        Card* conventions = m_shortcutKey->addChild<Card>(Card::Style::List);
        m_pc = conventions->addChild<CheckRow>(trc("key", "Ctrl"));
        m_pc->onClicked = [this] { m_keyboard.setShortcutConvention("pc"); };
        m_command = conventions->addChild<CheckRow>(trc("key", "Command"));
        m_command->onClicked = [this] { m_keyboard.setShortcutConvention("command"); };
        m_conventionNote = m_shortcutKey->addChild<Footnote>();

        Card* navigation = content()->addChild<Card>(Card::Style::List);
        NavigationItem* shortcuts = navigation->addChild<NavigationItem>(tr("Keyboard Shortcuts"));
        shortcuts->onClicked = [&window] { window.pushPage("shortcuts"); };

        m_repeatCard = content()->addChild<Card>(Card::Style::List);
        m_repeatCard->setName("keyboard:repeat");
        m_repeat = m_repeatCard->addChild<SwitchRow>(tr("Key repeat"));
        m_repeat->onToggled = [this](bool checked) { m_keyboard.setRepeatEnabled(checked); };
        m_delay = m_repeatCard->addChild<SliderRow>(tr("Delay until repeat"));
        m_delay->setRange(0, double(kRepeatDelays.size() - 1));
        m_delay->setStepSize(1);
        m_delay->onMoved = [this](double value) { m_keyboard.setRepeatDelay(kRepeatDelays[size_t(std::round(value))]); };
        m_rate = m_repeatCard->addChild<SliderRow>(tr("Repeat rate"));
        m_rate->setRange(0, double(kRepeatIntervals.size() - 1));
        m_rate->setStepSize(1);
        m_rate->onMoved = [this](double value) {
            m_keyboard.setRepeatInterval(kRepeatIntervals[size_t(std::round(value))]);
        };

        m_inputMethodChanged = m_inputMethod.changed().connect([this] { updateInputMethods(); });
        m_keyboardChanged = m_keyboard.changed().connect([this] { updateKeyboard(); });
        updateInputMethods();
        updateKeyboard();
    }

private:
    void updateInputMethods()
    {
        const bool available = m_inputMethod.isAvailable();
        const std::string current = m_inputMethod.current();
        m_noInputMethods->setVisible(!available);
        m_inputMethodCard->setVisible(available);
        m_notRunning->setVisible(available && !current.empty() && !m_inputMethod.isRunning());
        m_restartNote->setVisible(available);

        std::vector<InputMethod::Method> methods{{"", tr("None"), ""}};
        methods.insert(methods.end(), m_inputMethod.methods().begin(), m_inputMethod.methods().end());
        std::vector<std::string> ids;
        for (const InputMethod::Method& method : methods)
            ids.push_back(method.id);
        if (ids != m_methodIds) {
            while (!m_inputMethodCard->children().empty())
                m_inputMethodCard->takeChild(m_inputMethodCard->children().back().get());
            m_methodRows.clear();
            for (const InputMethod::Method& method : methods) {
                CheckRow* row = m_inputMethodCard->addChild<CheckRow>(method.name);
                row->setIcon(method.icon.empty() ? "input-keyboard" : method.icon);
                row->onClicked = [this, id = method.id] { m_inputMethod.select(id); };
                m_methodRows.push_back(row);
            }
            m_methodIds = ids;
        }
        for (size_t i = 0; i < m_methodRows.size(); ++i)
            m_methodRows[i]->setChecked(m_methodIds[i] == current);
    }

    void updateLayouts()
    {
        m_layouts->setVisible(m_keyboard.isAvailable());
        const bool editable = m_keyboard.supportsLayouts();
        const auto ids = m_keyboard.layouts();
        if (ids != m_ids || editable != m_editable) {
            while (!m_selected->children().empty())
                m_selected->takeChild(m_selected->children().back().get());
            for (const auto& id : ids) {
                auto* row = m_selected->addChild<ListRow>(Keyboard::layoutName(id));
                row->setInteractive(false);
                auto* remove = row->addContent<Button>(tr("Remove"));
                remove->setName("keyboard:remove:" + id);
                remove->setEnabled(editable && ids.size() > 1);
                remove->onClicked = [this, id] { m_keyboard.toggleLayout(id); };
            }
            m_ids = ids;
            m_editable = editable;
        }
        m_add->setEnabled(editable && ids.size() < Keyboard::maxLayouts);
        m_switch->setEnabled(editable && ids.size() > 1);
        const auto current = m_keyboard.layoutSwitch();
        if (m_choices.empty() || current != m_currentSwitch || m_keyboard.layoutError()) {
            m_currentSwitch = current;
            m_choices = {
                {"", tr("None")},
                {"grp:lctrl_lshift_toggle", tr("Left Ctrl + Left Shift")},
                {"grp:rctrl_rshift_toggle", tr("Right Ctrl + Right Shift")},
                {"grp:ctrl_shift_toggle", "Ctrl + Shift"},
                {"grp:lalt_lshift_toggle", tr("Left Alt + Left Shift")},
                {"grp:alt_shift_toggle", "Alt + Shift"},
                {"grp:win_space_toggle", tr("Super + Space")},
                {"grp:ctrl_space_toggle", tr("Ctrl + Space")},
                {"grp:caps_toggle", "Caps Lock"},
            };
            const auto it = std::find_if(m_choices.begin(), m_choices.end(),
                                         [&](const auto& choice) { return choice.id == current; });
            const int index = int(it - m_choices.begin());
            if (it == m_choices.end())
                m_choices.push_back({current, current});
            std::vector<std::string> labels;
            for (const auto& choice : m_choices)
                labels.push_back(choice.label);
            m_switch->setItems(labels);
            m_switch->setCurrentIndex(index);
        }
        std::string note;
        if (!editable)
            note = tr("Update the Cutefish compositor to manage keyboard layouts.");
        else if (m_keyboard.layoutError())
            note = tr("Could not apply keyboard settings.");
        else if (ids.size() >= Keyboard::maxLayouts)
            note = tr("Remove a layout to add another. Up to four layouts are supported.");
        m_layoutNote->setText(note);
        m_layoutNote->setVisible(!note.empty());
    }

    void updateKeyboard()
    {
        const bool available = m_keyboard.isAvailable();
        const std::string convention = m_keyboard.shortcutConvention();
        m_shortcutKey->setVisible(available);
        m_pc->setChecked(convention == "pc");
        m_command->setChecked(convention == "command");
        m_conventionNote->setText(
                convention == "command"
                        ? tr("The key next to the space bar works as Command and the one beside it as Option, on "
                             "any keyboard: Command+C copies, Command+Tab switches windows, Command+Q quits. The "
                             "shortcuts can be changed in Keyboard Shortcuts.")
                        : tr("Ctrl is the shortcut key and Alt switches windows. The shortcuts can be changed in "
                             "Keyboard Shortcuts."));
        updateLayouts();
        m_repeatCard->setVisible(available);
        const bool repeat = m_keyboard.repeatEnabled();
        m_repeat->setChecked(repeat);
        m_delay->setEnabled(repeat);
        m_delay->setValue(nearestStop(kRepeatDelays, m_keyboard.repeatDelay()));
        m_rate->setEnabled(repeat);
        m_rate->setValue(nearestStop(kRepeatIntervals, m_keyboard.repeatInterval()));
    }

    InputMethod m_inputMethod;
    Keyboard m_keyboard;
    base::Subscription m_inputMethodChanged;
    base::Subscription m_keyboardChanged;
    NoteCard* m_noInputMethods;
    Card* m_inputMethodCard;
    Footnote* m_notRunning;
    Footnote* m_restartNote;
    std::vector<std::string> m_methodIds;
    std::vector<CheckRow*> m_methodRows;
    Section* m_shortcutKey;
    CheckRow* m_pc;
    CheckRow* m_command;
    Footnote* m_conventionNote;
    Section* m_layouts;
    Card* m_selected;
    NavigationItem* m_add;
    RowComboBox* m_switch;
    Footnote* m_layoutNote;
    std::vector<std::string> m_ids;
    struct SwitchChoice {
        std::string id;
        std::string label;
    };
    std::vector<SwitchChoice> m_choices;
    std::string m_currentSwitch;
    bool m_editable = false;
    Card* m_repeatCard;
    SwitchRow* m_repeat;
    SliderRow* m_delay;
    SliderRow* m_rate;
};

} // namespace

static const PageRegistration registration("keyboard", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<KeyboardPage>(window);
});

} // namespace settings
