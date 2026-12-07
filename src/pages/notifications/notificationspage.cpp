// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <cstdint>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "base/i18n.h"
#include "base/signal.h"
#include "ui/icon.h"
#include "widgets/card.h"
#include "widgets/listrow.h"
#include "widgets/rowcombobox.h"
#include "widgets/sections.h"
#include "window/page.h"
#include "window/pagelist.h"

using namespace cutefish::base;
using namespace cutefish::ui;
using cutefish::i18n::tr;

namespace settings {

namespace {

// The shell's notification settings: Do Not Disturb, and how each
// application that has sent a notification is shown.
class Notifications
{
public:
    // Matches NotificationSettings::ApplicationMode in the shell.
    enum ApplicationMode {
        Banners = 0,
        CenterOnly = 1,
        Off = 2,
    };

    struct Application
    {
        std::string key;
        std::string name;
        std::string icon;
        int mode = Banners;
    };

    Notifications()
        : m_shell(dbus::Connection::session(), "org.cutefish.Notification", "/Notification",
                  "org.cutefish.Notification")
    {
        m_doNotDisturb = m_shell.property<bool>("doNotDisturb").value_or(false);
        m_doNotDisturbMatch = m_shell.onSignal("doNotDisturbChanged", [this](const dbus::Message&) {
            m_doNotDisturbCall = m_shell.getPropertyAsync("doNotDisturb", [this](const dbus::Reply& reply) {
                const auto value = reply.value<dbus::Variant>();
                m_doNotDisturb = value ? value->value<bool>(false) : false;
                doNotDisturbChanged.emit();
            });
        });
        m_applicationsMatch = m_shell.onSignal("applicationsChanged", [this](const dbus::Message&) {
            loadApplications();
        });
        loadApplications();
    }

    bool doNotDisturb() const { return m_doNotDisturb; }
    void setDoNotDisturb(bool enabled)
    {
        m_doNotDisturb = enabled;
        m_shell.send("setDoNotDisturb", enabled);
        doNotDisturbChanged.emit();
    }

    const std::vector<Application>& applications() const { return m_applications; }
    // The list is not updated here: the shell's applicationsChanged reloads it.
    void setApplicationMode(const std::string& key, int mode)
    {
        m_shell.send("setApplicationMode", key, int32_t(mode));
    }

    Signal<> doNotDisturbChanged;
    Signal<> applicationsChanged;

private:
    void loadApplications()
    {
        m_applicationsCall = m_shell.callAsync("applications", [this](const dbus::Reply& reply) {
            const auto list = reply.value<std::vector<dbus::VariantMap>>();
            if (!list)
                return;
            m_applications.clear();
            for (const dbus::VariantMap& entry : *list) {
                Application application;
                const auto text = [&entry](const char* key) {
                    const auto it = entry.find(key);
                    return it == entry.end() ? std::string() : it->second.value<std::string>();
                };
                application.key = text("key");
                application.name = text("name");
                application.icon = text("icon");
                if (const auto it = entry.find("mode"); it != entry.end())
                    application.mode = it->second.value<int32_t>(Banners);
                m_applications.push_back(std::move(application));
            }
            applicationsChanged.emit();
        });
    }

    dbus::Proxy m_shell;
    dbus::Match m_doNotDisturbMatch;
    dbus::Match m_applicationsMatch;
    dbus::PendingCall m_doNotDisturbCall;
    dbus::PendingCall m_applicationsCall;
    bool m_doNotDisturb = false;
    std::vector<Application> m_applications;
};

class NotificationsPage : public Page
{
public:
    explicit NotificationsPage(SettingsWindow& window)
        : Page(window, tr("Notifications"))
    {
        Card* card = content()->addChild<Card>(Card::Style::List);
        m_doNotDisturb = card->addChild<SwitchRow>(tr("Do Not Disturb"));
        m_doNotDisturb->setName("notifications:doNotDisturb");
        m_doNotDisturb->setChecked(m_notifications.doNotDisturb());
        m_doNotDisturb->onToggled = [this](bool checked) { m_notifications.setDoNotDisturb(checked); };
        m_subscriptions.push_back(m_notifications.doNotDisturbChanged.connect(
                [this] { m_doNotDisturb->setChecked(m_notifications.doNotDisturb()); }));

        Section* section = content()->addChild<Section>(tr("Applications"));
        m_empty = section->addChild<NoteCard>(tr("Applications appear here after they send a notification."));
        m_empty->setName("notifications:empty");
        m_list = section->addChild<Card>(Card::Style::List);
        m_footnote = section->addChild<Footnote>(
                tr("Notifications that skip the banner still go to the Notification Center. Turned off, "
                   "they are dropped."));
        m_footnote->setName("notifications:footnote");
        m_subscriptions.push_back(m_notifications.applicationsChanged.connect([this] { updateApplications(); }));
        updateApplications();
    }

private:
    void updateApplications()
    {
        const auto& applications = m_notifications.applications();
        m_empty->setVisible(applications.empty());
        m_list->setVisible(!applications.empty());
        m_footnote->setVisible(!applications.empty());
        while (!m_list->children().empty())
            m_list->takeChild(m_list->children().front().get());
        for (const Notifications::Application& application : applications) {
            ComboRow* row = m_list->addChild<ComboRow>(application.name);
            row->setLeading<ThemeIcon>(application.icon.empty() ? "application-x-executable" : application.icon, 24);
            // Indexes follow Notifications::ApplicationMode.
            RowComboBox* mode = row->control();
            mode->setItems(std::vector<std::string>{tr("Banners"), tr("Notification Center only"), tr("Off")});
            mode->setName("notifications:mode");
            mode->setCurrentIndex(application.mode);
            const std::string key = application.key;
            mode->onActivated = [this, key](int index) { m_notifications.setApplicationMode(key, index); };
        }
    }

    Notifications m_notifications;
    std::vector<Subscription> m_subscriptions;
    SwitchRow* m_doNotDisturb;
    NoteCard* m_empty;
    Card* m_list;
    Footnote* m_footnote;
};

} // namespace

static const PageRegistration registration("notifications", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<NotificationsPage>(window);
});

} // namespace settings
