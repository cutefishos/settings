// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/privacy/deviceaccess.h"

#include <chrono>
#include <cstdio>
#include <optional>

#include "base/i18n.h"
#include "ui/switch.h"
#include "widgets/card.h"
#include "widgets/listrow.h"
#include "widgets/picture.h"

using namespace cutefish::base;
using namespace cutefish::ui;
using cutefish::i18n::tr;
using cutefish::i18n::trc;

namespace settings {

namespace {

class DeviceRow : public SwitchRow
{
public:
    DeviceRow(dbus::Proxy& service, std::string title, const std::string& device, const std::string& setter)
        : SwitchRow(std::move(title))
    {
        Picture* icon = setLeading<Picture>(dataPath("images/" + device + ".svg"));
        icon->setTint(ColorId::Text);
        icon->setLayoutHints({.preferredWidth = 16, .preferredHeight = 16});
        icon->setName("privacy:" + device + "Icon");
        control()->setName("privacy:" + device);
        control()->setVisible(false);

        m_changed = service.onSignal(device + "EnabledChanged", [this](const dbus::Message& message) {
            bool enabled;
            if (!message.read(enabled))
                return;
            if (m_rollback)
                m_rollback = enabled;
            else
                setChecked(enabled);
        });
        onToggled = [this, &service, setter](bool enabled) {
            // The service signals before replying, possibly after another click.
            if (!m_rollback)
                m_rollback = !enabled;
            m_request = service.callAsync(setter, [this, setter](const dbus::Reply& reply) {
                if (reply.isError()) {
                    fprintf(stderr, "Cannot call %s: %s\n", setter.c_str(), reply.error().message.c_str());
                    setChecked(*m_rollback);
                }
                m_rollback.reset();
            }, enabled);
        };
    }

private:
    std::optional<bool> m_rollback;
    dbus::Match m_changed;
    dbus::PendingCall m_request;
};

} // namespace

DeviceAccess::DeviceAccess(dbus::Connection* bus)
    : Section(tr("Device access"))
    , m_service(bus, "org.cutefish.Privacy", "/org/cutefish/Privacy", "org.cutefish.Privacy")
{
    m_card = addChild<Card>(Card::Style::List);
    m_card->setName("privacy:devices");
    m_camera = m_card->addChild<DeviceRow>(m_service, trc("device access", "Camera"), "camera", "setCameraEnabled");
    m_microphone = m_card->addChild<DeviceRow>(m_service, tr("Microphone"), "microphone", "setMicrophoneEnabled");
    m_unavailable = addChild<NoteCard>(tr("Device access settings are unavailable."));
    m_unavailable->setVisible(false);
    m_note = addChild<Footnote>(tr("These settings apply to all users on this computer."));

    if (!bus) {
        setAvailable(false);
        return;
    }
    m_service.setTimeout(std::chrono::seconds(120));
    // The service exits when idle. Its settings persist until the next activation.
    m_watch = bus->watchName(m_service.service(), [this](const std::string& owner) {
        if (!owner.empty() && m_unavailable->isVisible())
            reload();
    });
    reload();
}

void DeviceAccess::reload()
{
    m_reload = m_service.getAllAsync([this](const dbus::Reply& reply) {
        dbus::VariantMap values;
        if (!reply.read(values)) {
            setAvailable(false);
            return;
        }
        const auto camera = values["cameraEnabled"].get<bool>();
        const auto microphone = values["microphoneEnabled"].get<bool>();
        if (!camera || !microphone) {
            setAvailable(false);
            return;
        }
        m_camera->setChecked(*camera);
        m_microphone->setChecked(*microphone);
        setAvailable(true);
    });
}

void DeviceAccess::setAvailable(bool available)
{
    m_card->setVisible(available);
    m_note->setVisible(available);
    m_camera->control()->setVisible(available);
    m_microphone->control()->setVisible(available);
    m_unavailable->setVisible(!available);
}

} // namespace settings
