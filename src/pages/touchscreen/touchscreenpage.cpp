// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <algorithm>
#include <string>
#include <vector>

#include "base/i18n.h"
#include "pages/input/availability.h"
#include "pages/input/compositorservice.h"
#include "widgets/card.h"
#include "widgets/listrow.h"
#include "window/page.h"
#include "window/pagelist.h"

using namespace cutefish;
using namespace cutefish::ui;
using cutefish::i18n::tr;

namespace settings {

namespace {

class TouchscreenPage : public Page
{
public:
    explicit TouchscreenPage(SettingsWindow& window)
        : Page(window, tr("Touchscreen"))
        , m_service("org.cutefish.Touchscreen1")
    {
        m_card = content()->addChild<Card>(Card::Style::List);
        m_changed = m_service.changed.connect([this] { update(); });
        update();
    }

private:
    void update()
    {
        const std::vector<std::string> devices = m_service.stringListValue("devices");
        m_card->setVisible(!devices.empty());
        if (devices != m_devices) {
            while (!m_card->children().empty())
                m_card->takeChild(m_card->children().back().get());
            m_rows.clear();
            for (const std::string& name : devices) {
                SwitchRow* row = m_card->addChild<SwitchRow>(name);
                row->onToggled = [this, name](bool checked) { m_service.call("setDeviceEnabled", name, checked); };
                m_rows.push_back(row);
            }
            m_devices = devices;
        }
        const std::vector<std::string> disabled = m_service.stringListValue("disabledDevices");
        for (size_t i = 0; i < m_rows.size(); ++i)
            m_rows[i]->setChecked(std::find(disabled.begin(), disabled.end(), m_devices[i]) == disabled.end());
    }

    CompositorService m_service;
    base::Subscription m_changed;
    Card* m_card;
    std::vector<std::string> m_devices;
    std::vector<SwitchRow*> m_rows;
};

} // namespace

static const PageRegistration registration(
        "touchscreen",
        [](SettingsWindow& window) -> std::unique_ptr<Page> { return std::make_unique<TouchscreenPage>(window); },
        [](SettingsWindow&, AvailabilityCallback callback) {
            return answerOnce(!CompositorService("org.cutefish.Touchscreen1").stringListValue("devices").empty(),
                              std::move(callback));
        });

} // namespace settings
