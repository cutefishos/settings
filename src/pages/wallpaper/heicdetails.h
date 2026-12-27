// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <cutefish/wallpaper/heic_asset.h>
#include "ui/cell_layout.h"

namespace settings {
// Rebuild the optional detail row only when the selected asset changes.
void presentHeicSelection(cutefish::ui::ColumnLayout& slot,
                          const std::string& selected, const std::string& managedRoot);
// The selected file's actual metadata, not a fixed set of sample times.
// Kept separate from the grid so an ordinary image uses no HEIC widgets.
class HeicDetails : public cutefish::ui::ColumnLayout {
public:
    explicit HeicDetails(const cutefish::wallpaper::Asset& asset);
};
}
