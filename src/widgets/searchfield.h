// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "base/i18n.h"
#include "ui/search_field.h"
#include "widgets/metrics.h"

namespace settings {

// Settings' search field: the toolkit's pill at 28 high, its glyphs 8 from
// the ends and 4 from the text.
class SearchField : public cutefish::ui::SearchField
{
public:
    SearchField()
        : cutefish::ui::SearchField(cutefish::i18n::tr("Search"))
    {
        setIconMetrics(metrics::s, metrics::xs, metrics::xs);
        setLayoutHints({.fillWidth = true});
    }

    cutefish::ui::SizeF sizeHint() const override
    {
        return {cutefish::ui::SearchField::sizeHint().width, 28};
    }
};

} // namespace settings
