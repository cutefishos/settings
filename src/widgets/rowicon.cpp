// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "widgets/rowicon.h"

#include "ui/icon.h"
#include "ui/painter.h"
#include "widgets/picture.h"

using namespace cutefish::ui;

namespace settings {

static constexpr double kGlyph = 16;

RowIcon::RowIcon(std::string glyph, Color tint)
    : m_tint(tint)
{
    // The sidebar's own glyphs are white already; the toolkit's need tinting.
    if (glyph.ends_with(".svg")) {
        Picture* picture = addChild<Picture>(dataPath("images/sidebar/dark/" + glyph));
        picture->setTint(Color::rgb(0xFFFFFF));
        m_glyph = picture;
    } else {
        Icon* icon = addChild<Icon>(std::move(glyph), kGlyph);
        icon->setColor(Color::rgb(0xFFFFFF));
        m_glyph = icon;
    }
}

void RowIcon::layout()
{
    m_glyph->setGeometry({(geometry().width - kGlyph) / 2, (geometry().height - kGlyph) / 2, kGlyph, kGlyph});
}

void RowIcon::paint(Painter& painter)
{
    painter.fillRoundedRect(localRect(), 6, LinearGradient::vertical(localRect(), m_tint.lighter(1.15), m_tint),
                            themeCorners());
}

} // namespace settings
