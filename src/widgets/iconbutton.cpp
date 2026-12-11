// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "widgets/iconbutton.h"

#include "ui/icon.h"
#include "widgets/metrics.h"

using namespace cutefish::ui;

namespace settings {

static constexpr Color kWhite = Color::rgb(0xFFFFFF);

IconButton::IconButton(std::string glyph, double size)
    : m_glyph(std::move(glyph))
    , m_size(size)
{
    m_icon = addChild<Icon>(m_glyph, size);
    m_overlay = addChild<Icon>(m_glyph, size);
    m_overlay->setColor(kWhite);
    m_overlay->setOpacity(0.5);
    m_overlay->setVisible(false);
}

void IconButton::setColor(std::optional<ColorRecipe> color)
{
    m_icon->setColor(std::move(color));
}

double IconButton::trailingOverhang() const
{
    return -metrics::trailingGlyphMargin(m_glyph, m_size);
}

void IconButton::layout()
{
    for (const auto& child : children())
        child->setGeometry(localRect());
}

void IconButton::pointerPress(const PointerEvent& event)
{
    if (event.button != MouseButton::Left)
        return;
    m_pressed = true;
    m_overlay->setVisible(true);
}

void IconButton::pointerMove(const PointerEvent& event)
{
    if (m_pressed)
        m_overlay->setVisible(localRect().contains(event.position));
}

void IconButton::pointerRelease(const PointerEvent& event)
{
    if (!m_pressed)
        return;
    m_pressed = false;
    m_overlay->setVisible(false);
    if (localRect().contains(event.position) && onClicked)
        onClicked();
}

} // namespace settings
