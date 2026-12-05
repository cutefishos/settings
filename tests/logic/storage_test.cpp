// SPDX-FileCopyrightText: 2026 chengzhi23 <thanhtranngoc2211@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include "pages/storage/diskname.h"
#include "pages/storage/storagescan.h"

using namespace settings::storage;
namespace fs = std::filesystem;

namespace {

class TemporaryTree
{
public:
    TemporaryTree()
    {
        std::string pattern = fs::temp_directory_path().string() + "/settings-storage-XXXXXX";
        root = mkdtemp(pattern.data());
    }
    ~TemporaryTree()
    {
        // Unreadable folders left by a test would stop the removal.
        for (const auto& entry : fs::recursive_directory_iterator(
                     root, fs::directory_options::skip_permission_denied)) {
            if (entry.is_directory() && !entry.is_symlink())
                fs::permissions(entry.path(), fs::perms::owner_all, fs::perm_options::add);
        }
        fs::permissions(root, fs::perms::owner_all, fs::perm_options::add);
        fs::remove_all(root);
    }

    std::string path(const std::string& relative) const { return root + "/" + relative; }

    std::string folder(const std::string& relative) const
    {
        fs::create_directories(path(relative));
        return path(relative);
    }

    std::string file(const std::string& relative, size_t size) const
    {
        fs::create_directories(fs::path(path(relative)).parent_path());
        std::ofstream(path(relative)) << std::string(size, 'x');
        return path(relative);
    }

    std::string root;
};

// What the scan counts for a path itself: its blocks, links not followed.
uint64_t blocks(const std::string& path)
{
    struct stat info;
    EXPECT_EQ(lstat(path.c_str(), &info), 0) << path;
    return uint64_t(info.st_blocks) * 512;
}

// The blocks of a folder and everything in it, each counted once.
uint64_t treeBlocks(const std::string& path)
{
    uint64_t total = blocks(path);
    for (const auto& entry : fs::recursive_directory_iterator(path))
        total += blocks(entry.path());
    return total;
}

std::string writeUserDirs(const TemporaryTree& tree, const std::string& home)
{
    const std::string file = tree.path("user-dirs.dirs");
    std::ofstream(file) << "XDG_DESKTOP_DIR=\"" << home << "\"\n"
                        << "XDG_DOCUMENTS_DIR=\"" << home << "/Documents\"\n"
                        << "XDG_DOWNLOAD_DIR=\"" << home << "/Downloads\"\n"
                        << "XDG_MUSIC_DIR=\"" << home << "/Music\"\n"
                        << "XDG_PICTURES_DIR=\"" << home << "/Pictures\"\n"
                        << "XDG_PUBLICSHARE_DIR=\"" << home << "/Public\"\n"
                        << "XDG_TEMPLATES_DIR=\"" << home << "/Templates\"\n"
                        << "XDG_VIDEOS_DIR=\"" << home << "/Videos\"\n";
    return file;
}

Locations treeLocations(const TemporaryTree& tree)
{
    const std::string home = tree.folder("home/me");
    return makeLocations(home, writeUserDirs(tree, home), tree.root, tree.path("home"));
}

constexpr settings::DiskSpace kSpace{.total = uint64_t(1) << 40, .used = uint64_t(1) << 36};

} // namespace

TEST(StorageScan, FindsTheFoldersOfEachCategory)
{
    TemporaryTree tree;
    const Locations locations = treeLocations(tree);
    const std::string home = tree.path("home/me");
    const auto has = [&locations](Category category, const std::string& path) {
        for (const auto& [folderCategory, folder] : locations.folders) {
            if (folderCategory == category && folder == path)
                return true;
        }
        return false;
    };
    EXPECT_EQ(locations.disk, tree.root);
    EXPECT_TRUE(has(Category::Applications, tree.path("usr")));
    EXPECT_TRUE(has(Category::Applications, home + "/.local/share/flatpak"));
    EXPECT_TRUE(has(Category::Downloads, home + "/Downloads"));
    EXPECT_TRUE(has(Category::Photos, home + "/Pictures"));
    EXPECT_TRUE(has(Category::Trash, home + "/.local/share/Trash"));
    EXPECT_TRUE(has(Category::Caches, home + "/.cache"));
    EXPECT_TRUE(has(Category::Caches, tree.path("var/cache/apt/archives")));
    EXPECT_TRUE(has(Category::Documents, home + "/Documents"));
    // The desktop is set to the home folder, which is the rest of Documents.
    EXPECT_EQ(locations.folders.back(), std::make_pair(Category::Documents, home));
}

TEST(StorageScan, CountsOtherUsersOnlyWhenReadable)
{
    TemporaryTree tree;
    tree.folder("home/me");
    const std::string guest = tree.folder("home/guest");
    const std::string locked = tree.folder("home/locked");
    chmod(locked.c_str(), 0);
    if (access(locked.c_str(), R_OK) == 0)
        GTEST_SKIP() << "Root reads every folder.";
    const Locations locations = treeLocations(tree);
    std::vector<std::string> others;
    for (const auto& [category, folder] : locations.folders) {
        if (category == Category::OtherUsers)
            others.push_back(folder);
    }
    EXPECT_EQ(others, std::vector<std::string>{guest});
}

TEST(StorageScan, SizesEachCategoryOnce)
{
    TemporaryTree tree;
    const Locations locations = treeLocations(tree);
    const std::string home = tree.path("home/me");
    tree.file("usr/bin/tool", 20000);
    tree.file("home/me/Downloads/setup.iso", 70000);
    tree.file("home/me/Documents/letter.txt", 3000);
    tree.file("home/me/notes.txt", 5000);
    tree.file("home/me/.cache/thumbnails/a.png", 9000);
    tree.file("home/me/.local/share/Trash/files/old.txt", 4000);
    tree.file("home/me/.local/state/history", 2000);
    const std::string photo = tree.file("home/me/Pictures/cat.jpg", 40000);
    // A second name for the photo, and a link into Downloads.
    ASSERT_EQ(link(photo.c_str(), tree.path("home/me/Pictures/cat-copy.jpg").c_str()), 0);
    fs::create_symlink(home + "/Downloads", home + "/Documents/downloads-link");

    const Usage usage = scan(locations, kSpace);
    EXPECT_EQ(usage.space.total, kSpace.total);
    EXPECT_EQ(usage.size(Category::Applications), treeBlocks(tree.path("usr")));
    EXPECT_EQ(usage.size(Category::Downloads), treeBlocks(home + "/Downloads"));
    EXPECT_EQ(usage.size(Category::Photos), treeBlocks(home + "/Pictures") - blocks(photo));
    EXPECT_EQ(usage.size(Category::Trash), treeBlocks(home + "/.local/share/Trash"));
    EXPECT_EQ(usage.size(Category::Caches), treeBlocks(home + "/.cache"));
    // The documents folder, then what the other folders leave of home.
    const uint64_t local = blocks(home + "/.local") + blocks(home + "/.local/share")
                           + treeBlocks(home + "/.local/state");
    const uint64_t rest = blocks(home) + blocks(home + "/notes.txt") + local;
    EXPECT_EQ(usage.size(Category::Documents), treeBlocks(home + "/Documents") + rest);

    // Split by folder, the rest of home by the folders in it.
    const std::vector<FolderUsage> documents = foldersOf(usage, Category::Documents);
    ASSERT_EQ(documents.size(), 3u);
    std::map<std::string, uint64_t> parts;
    for (const FolderUsage& folder : documents)
        parts[folder.path] = folder.size;
    EXPECT_GE(documents[0].size, documents[1].size);
    EXPECT_EQ(parts[home + "/Documents"], treeBlocks(home + "/Documents"));
    EXPECT_EQ(parts[home], blocks(home) + blocks(home + "/notes.txt"));
    EXPECT_EQ(parts[home + "/.local"], local);
    const std::vector<FolderUsage> applications = foldersOf(usage, Category::Applications);
    ASSERT_EQ(applications.size(), 1u);
    EXPECT_EQ(applications[0].path, tree.path("usr"));

    uint64_t counted = 0;
    for (size_t i = 0; i + 1 < kCategoryCount; ++i)
        counted += usage.sizes[i];
    EXPECT_EQ(usage.size(Category::System), kSpace.used - counted);
}

TEST(StorageScan, SkipsWhatItCannotRead)
{
    TemporaryTree tree;
    const Locations locations = treeLocations(tree);
    const std::string hidden = tree.folder("home/me/Music/hidden");
    tree.file("home/me/Music/hidden/song.ogg", 30000);
    tree.file("home/me/Music/open.ogg", 1000);
    chmod(hidden.c_str(), 0);
    if (access(hidden.c_str(), R_OK) == 0)
        GTEST_SKIP() << "Root reads every folder.";
    const Usage usage = scan(locations, kSpace);
    const std::string music = tree.path("home/me/Music");
    EXPECT_EQ(usage.size(Category::Music), blocks(music) + blocks(hidden) + blocks(music + "/open.ogg"));
}

TEST(StorageScan, LeavesOtherFileSystemsOut)
{
    TemporaryTree tree;
    Locations locations = treeLocations(tree);
    const std::string elsewhere = "/dev/shm";
    struct stat disk;
    struct stat other;
    if (stat(tree.root.c_str(), &disk) != 0 || stat(elsewhere.c_str(), &other) != 0 || disk.st_dev == other.st_dev)
        GTEST_SKIP() << "No second file system to look at.";
    locations.folders.insert(locations.folders.begin(), {Category::Videos, elsewhere});
    EXPECT_EQ(scan(locations, kSpace).size(Category::Videos), 0u);
}

TEST(StorageScan, StopsWhenAsked)
{
    TemporaryTree tree;
    const Locations locations = treeLocations(tree);
    tree.file("home/me/Downloads/a.bin", 50000);
    tree.file("home/me/Downloads/b.bin", 50000);
    const std::atomic<bool> stop = true;
    const Usage usage = scan(locations, kSpace, &stop);
    // Only the folders themselves.
    EXPECT_EQ(usage.size(Category::Downloads), blocks(tree.path("home/me/Downloads")));
}

TEST(StorageScan, ListsTheLargestFirst)
{
    Usage usage;
    usage.sizes[size_t(Category::Music)] = 10;
    usage.sizes[size_t(Category::Applications)] = 30;
    usage.sizes[size_t(Category::System)] = 20;
    EXPECT_EQ(bySize(usage), (std::vector{Category::Applications, Category::System, Category::Music}));
}

TEST(StorageScan, ClearsOnlyInsideTheFolders)
{
    TemporaryTree tree;
    const Locations locations = treeLocations(tree);
    const std::string home = tree.path("home/me");
    const std::string keep = tree.file("home/me/Documents/keep.txt", 100);
    tree.file("home/me/.cache/app/deep/blob", 1000);
    tree.file("home/me/.cache/top", 10);
    fs::create_symlink(home + "/Documents", home + "/.cache/documents-link");
    tree.file("home/me/.local/share/Trash/files/old/inner.txt", 100);
    tree.file("home/me/.local/share/Trash/info/old.trashinfo", 100);

    EXPECT_TRUE(clear(Category::Caches, locations));
    EXPECT_TRUE(fs::is_directory(home + "/.cache"));
    EXPECT_TRUE(fs::is_empty(home + "/.cache"));
    // The link went, not what it pointed to.
    EXPECT_TRUE(fs::exists(keep));

    EXPECT_TRUE(clear(Category::Trash, locations));
    EXPECT_TRUE(fs::is_empty(home + "/.local/share/Trash/files"));
    EXPECT_TRUE(fs::is_empty(home + "/.local/share/Trash/info"));

    EXPECT_FALSE(clear(Category::Documents, locations));
    EXPECT_TRUE(fs::exists(keep));
}

TEST(StorageScan, ClearsNothingOutsideTheHomeFolder)
{
    TemporaryTree tree;
    Locations locations = treeLocations(tree);
    const std::string outside = tree.file("elsewhere/.cache/file", 100);
    locations.home = tree.path("home/me/../../elsewhere");
    EXPECT_FALSE(clear(Category::Caches, locations));
    EXPECT_TRUE(fs::exists(outside));
    locations.home.clear();
    EXPECT_FALSE(clear(Category::Caches, locations));
    EXPECT_TRUE(fs::exists(outside));
}

TEST(StorageDisk, NamesTheDiskUnderTheRoot)
{
    TemporaryTree tree;
    const std::string sys = tree.folder("sys");
    const std::string disk = tree.folder("sys/devices/pci0/nvme/block/nvme0n1");
    tree.file("sys/devices/pci0/nvme/block/nvme0n1/nvme0n1p2/partition", 1);
    tree.file("sys/devices/pci0/nvme/block/nvme0n1/device/model", 0);
    std::ofstream(disk + "/device/model") << "Example SSD 512GB      \n";
    tree.folder("sys/dev/block");
    fs::create_symlink(disk + "/nvme0n1p2", sys + "/dev/block/259:2");
    const std::string mountInfo = tree.path("mountinfo");
    std::ofstream(mountInfo) << "22 1 259:1 / /boot rw - ext4 /dev/nvme0n1p1 rw\n"
                             << "23 1 259:2 / / rw,relatime shared:1 - ext4 /dev/nvme0n1p2 rw\n";
    EXPECT_EQ(diskName("/", mountInfo, sys), "Example SSD 512GB");

    // Without a model, the device.
    fs::remove(disk + "/device/model");
    EXPECT_EQ(diskName("/", mountInfo, sys), "/dev/nvme0n1");

    // An anonymous device, as Btrfs mounts, through its source; and through a
    // mapped device to the disk under it.
    const std::string mapped = tree.folder("sys/devices/virtual/block/dm-0/slaves");
    fs::create_symlink(disk + "/nvme0n1p2", mapped + "/nvme0n1p2");
    tree.folder("sys/class/block");
    fs::create_symlink(tree.path("sys/devices/virtual/block/dm-0"), sys + "/class/block/dm-0");
    std::ofstream(mountInfo) << "23 1 0:31 / / rw - btrfs /dev/dm-0 rw\n";
    EXPECT_EQ(diskName("/", mountInfo, sys), "/dev/nvme0n1");

    EXPECT_EQ(diskName("/data", mountInfo, sys), "");
}
