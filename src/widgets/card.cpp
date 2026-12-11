// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "widgets/card.h"

#include "ui/color_provider.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "widgets/metrics.h"

using namespace cutefish::ui;

namespace settings {

Card::Card(Style style)
{
    if (style == Style::Padded) {
        setPadding({metrics::cardHorizontalPadding, metrics::cardVerticalPadding, metrics::cardHorizontalPadding,
                    metrics::cardVerticalPadding});
        setSpacing(metrics::cardSpacing);
    } else {
        setSpacing(0);
    }
    setLayoutHints({.fillWidth = true});
}

void Card::paint(Painter& painter)
{
    const Theme& theme = Theme::current();
    painter.drawRoundedRect(localRect(), {theme.bigRadius, 0, themeCorners()}, theme.secondBackground);
}

NoteCard::NoteCard(std::string text)
{
    m_label = addChild<Label>(std::move(text));
    m_label->setColor(ColorId::DisabledText);
    m_label->setWrap(true);
    m_label->setLayoutHints({.fillWidth = true});
}

void NoteCard::setText(std::string text)
{
    m_label->setText(std::move(text));
}

} // namespace settings
