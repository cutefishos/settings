// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "widgets/sections.h"

#include "ui/color_mixer.h"
#include "widgets/metrics.h"

using namespace cutefish::ui;

namespace settings {

LinkLabel::LinkLabel(std::string text)
{
    m_label = addChild<Label>(std::move(text));
    m_label->setColor(ColorId::Highlight);
}

void LinkLabel::layout()
{
    m_label->setGeometry(localRect());
}

void LinkLabel::pointerPress(const PointerEvent& event)
{
    if (event.button == MouseButton::Left) {
        m_pressed = true;
        m_label->setOpacity(0.6);
    }
}

void LinkLabel::pointerRelease(const PointerEvent& event)
{
    if (!m_pressed)
        return;
    m_pressed = false;
    m_label->setOpacity(1);
    if (localRect().contains(event.position) && onClicked)
        onClicked();
}

SectionLabel::SectionLabel(std::string text)
{
    setMargins({metrics::cardHorizontalPadding, 0, metrics::cardHorizontalPadding, 0});
    setLayoutHints({.fillWidth = true});
    m_label = addChild<Label>(std::move(text));
    m_label->setWeight(500);
    m_label->setColor(withAlpha(ColorId::Text, 0.85));
    m_label->setLayoutHints({.fillWidth = true});
}

Footnote::Footnote(std::string text)
    : SectionLabel(std::move(text))
{
    label()->setWrap(true);
    label()->setWeight(400);
    label()->setColor(ColorId::DisabledText);
}

void Footnote::setColor(std::optional<ColorRecipe> color)
{
    label()->setColor(std::move(color).value_or(ColorId::DisabledText));
}

Section::Section(std::string title)
{
    setSpacing(metrics::sectionLabelSpacing);
    m_title = addChild<SectionLabel>(std::move(title));
}

} // namespace settings
