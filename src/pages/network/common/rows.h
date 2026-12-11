// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <initializer_list>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "ui/view.h"

namespace settings::network {

// Puts the views in this order at the end of their parent's children.
inline void arrange(cutefish::ui::View* parent, const std::vector<cutefish::ui::View*>& order)
{
    const auto& children = parent->children();
    // Already in order at the end: nothing moves.
    if (children.size() >= order.size()) {
        bool inOrder = true;
        const size_t offset = children.size() - order.size();
        for (size_t i = 0; i < order.size() && inOrder; ++i)
            inOrder = children[offset + i].get() == order[i];
        if (inOrder)
            return;
    }
    for (cutefish::ui::View* view : order)
        parent->raiseChild(view);
}

// The rows a card shows for a list of networks, one per network key, kept
// across changes so a row's state and animation carry on.
template<typename RowType>
class KeyedRows
{
public:
    explicit KeyedRows(std::function<RowType*(cutefish::ui::View* parent)> make)
        : m_make(std::move(make))
    {
    }

    // Updates rows to match `items` (keyed by `keyOf`), calls `bind(row, item)`
    // for each, drops rows for absent keys, and arranges `before`, the rows,
    // and `after` at the end of `parent`.
    template<typename Items, typename KeyOf, typename Bind>
    void sync(cutefish::ui::View* parent, const Items& items, KeyOf&& keyOf, Bind&& bind,
              std::initializer_list<cutefish::ui::View*> before = {},
              std::initializer_list<cutefish::ui::View*> after = {})
    {
        std::map<std::string, RowType*> kept;
        std::vector<cutefish::ui::View*> order;
        order.reserve(before.size() + items.size() + after.size());
        order.insert(order.end(), before.begin(), before.end());
        for (const auto& item : items) {
            const std::string& key = keyOf(item);
            auto found = m_rows.find(key);
            RowType* row = found != m_rows.end() ? found->second : m_make(parent);
            if (found != m_rows.end())
                m_rows.erase(found);
            kept[key] = row;
            bind(row, item);
            order.push_back(row);
        }
        for (auto& [key, row] : m_rows)
            parent->takeChild(row);
        m_rows = std::move(kept);
        order.insert(order.end(), after.begin(), after.end());
        arrange(parent, order);
    }

private:
    std::function<RowType*(cutefish::ui::View* parent)> m_make;
    std::map<std::string, RowType*> m_rows;
};

} // namespace settings::network
