// SPDX-FileCopyrightText: 2026 chengzhi23 <thanhtranngoc2211@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "common/diskspace.h"

namespace settings::storage {

// What the space on the system disk holds, as the Storage page splits it.
enum class Category {
    Applications,
    Documents,
    Downloads,
    Photos,
    Music,
    Videos,
    Trash,
    Caches,
    OtherUsers,
    System,
};
inline constexpr size_t kCategoryCount = size_t(Category::System) + 1;

// The folders each category takes in.
struct Locations
{
    // A folder on the file system shown; what lies on another one is left out.
    std::string disk = "/";
    std::string home;
    // A folder inside another one counts for its own category, not the outer
    // one's; of two folders that are the same, the first counts.
    std::vector<std::pair<Category, std::string>> folders;
};

// The home folder's XDG folders come from the user-dirs.dirs file, the
// system's folders sit under systemRoot ("" for /), and the other users are
// the folders in `homes` besides the home folder that this user may read.
Locations makeLocations(const std::string& home, const std::string& userDirsFile, const std::string& systemRoot,
                        const std::string& homes);
// This user's and this system's.
Locations systemLocations();

// One folder's part of a category. The home folder is split by the folders
// in it, its own entry being the files right inside it.
struct FolderUsage
{
    Category category = Category::System;
    std::string path;
    uint64_t size = 0;
};

struct Usage
{
    DiskSpace space;
    std::array<uint64_t, kCategoryCount> sizes{};
    std::vector<FolderUsage> folders;

    uint64_t size(Category category) const { return sizes[size_t(category)]; }
};

// The blocks the locations' folders take, by category, without following
// links, entering another file system, or counting a hard-linked file twice;
// what cannot be read is left out. System is what the space used leaves.
// Once `stop` is set the scan ends early with what it has counted.
Usage scan(const Locations& locations, DiskSpace space, const std::atomic<bool>* stop = nullptr);

// The category's folders that hold anything, largest first.
std::vector<FolderUsage> foldersOf(const Usage& usage, Category category);
// The categories that hold anything, largest first.
std::vector<Category> bySize(const Usage& usage);

// The folders whose contents clearing the category removes: the home trash's
// for Trash and the user's cache for Caches; none for the others.
std::vector<std::string> clearableFolders(Category category, const Locations& locations);
// The page's one destructive action: removes what is inside the category's
// clearable folders, never the folders themselves or anything outside the
// home folder, without following links or entering another file system.
// False when anything stayed.
bool clear(Category category, const Locations& locations);

} // namespace settings::storage
