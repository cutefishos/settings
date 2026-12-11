// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "base/signal.h"
#include "pages/input/compositorservice.h"

namespace settings {

// Client of the compositor's org.cutefish.Mouse1 service.
class Mouse
{
public:
    Mouse()
        : m_service("org.cutefish.Mouse1")
    {
    }

    // Whether the service runs and a mouse is connected.
    bool isAvailable() const { return m_service.isAvailable() && m_service.boolValue("available", false); }

    bool leftHanded() const { return m_service.boolValue("leftHanded", false); }
    void setLeftHanded(bool enabled) { m_service.call("setLeftHanded", enabled); }

    // Without the service the switch shows the compositor's default.
    bool acceleration() const { return m_service.boolValue("acceleration", true); }
    void setAcceleration(bool enabled) { m_service.call("setAcceleration", enabled); }

    bool naturalScroll() const { return m_service.boolValue("naturalScroll", true); }
    void setNaturalScroll(bool enabled) { m_service.call("setNaturalScroll", enabled); }

    // libinput's pointer speed, -1 to 1.
    double pointerAcceleration() const { return m_service.doubleValue("pointerAcceleration", 0); }
    void setPointerAcceleration(double value) { m_service.call("setPointerAcceleration", value); }

    cutefish::base::Signal<>& changed() { return m_service.changed; }

private:
    CompositorService m_service;
};

} // namespace settings
