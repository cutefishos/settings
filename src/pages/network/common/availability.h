// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "base/signal.h"
#include "window/pagelist.h"

namespace settings::network {

// Watches one or more signals owned by `State`, reporting changed availability
// from `check` once it produces a value.
template<typename State>
class StateAvailabilityWatch : public AvailabilityWatch
{
public:
    using Check = std::function<std::optional<bool>(const State&)>;

    template<typename Connect>
    StateAvailabilityWatch(AvailabilityCallback callback, Check check, Connect&& connect)
        : m_callback(std::move(callback))
        , m_check(std::move(check))
    {
        connect(m_state, [this] { report(); }, m_subscriptions);
        report();
    }

private:
    void report()
    {
        const std::optional<bool> available = m_check(m_state);
        if (!available || m_reported == available)
            return;
        m_reported = available;
        m_callback(*available);
    }

    State m_state;
    AvailabilityCallback m_callback;
    Check m_check;
    std::vector<cutefish::base::Subscription> m_subscriptions;
    std::optional<bool> m_reported;
};

template<typename State, typename Check, typename Connect>
std::unique_ptr<AvailabilityWatch> makeAvailabilityWatch(AvailabilityCallback callback, Check&& check,
                                                         Connect&& connect)
{
    return std::make_unique<StateAvailabilityWatch<State>>(std::move(callback), std::forward<Check>(check),
                                                           std::forward<Connect>(connect));
}

} // namespace settings::network
