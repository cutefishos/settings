// SPDX-FileCopyrightText: 2026 chengzhi23 <thanhtranngoc2211@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/storage/storagescan.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <functional>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_set>

#include "base/paths.h"

namespace settings::storage {

namespace {

struct FileId
{
    dev_t device = 0;
    ino_t inode = 0;

    bool operator==(const FileId&) const = default;
};

struct FileIdHash
{
    size_t operator()(const FileId& id) const
    {
        return std::hash<uint64_t>()(uint64_t(id.inode)) ^ (std::hash<uint64_t>()(uint64_t(id.device)) << 1);
    }
};

using FileIds = std::unordered_set<FileId, FileIdHash>;

uint64_t blocksOf(const struct stat& info)
{
    return uint64_t(info.st_blocks) * 512;
}

bool isDotEntry(const char* name)
{
    return strcmp(name, ".") == 0 || strcmp(name, "..") == 0;
}

class Walker
{
public:
    Walker(dev_t device, const FileIds& folders, const std::atomic<bool>* stop)
        : m_device(device)
        , m_folders(folders)
        , m_stop(stop)
    {
    }

    // The folder's size, split by the folders in it: first the folder with
    // the files right inside it, then each of those folders.
    std::vector<std::pair<std::string, uint64_t>> splitSizeOf(const std::string& path)
    {
        std::vector<std::pair<std::string, uint64_t>> sizes;
        DIR* directory = openFolder(path);
        if (!directory)
            return sizes;
        struct stat info;
        fstat(dirfd(directory), &info);
        sizes.emplace_back(path, blocksOf(info));
        while (const dirent* entry = readdir(directory)) {
            if (stopped())
                break;
            if (isDotEntry(entry->d_name))
                continue;
            bool folder = false;
            const uint64_t size = entrySize(dirfd(directory), entry->d_name, &folder);
            if (folder)
                sizes.emplace_back(path + "/" + entry->d_name, size);
            else
                sizes.front().second += size;
        }
        closedir(directory);
        return sizes;
    }

    uint64_t sizeOf(const std::string& path)
    {
        uint64_t total = 0;
        for (const auto& [_, size] : splitSizeOf(path))
            total += size;
        return total;
    }

private:
    bool stopped() const { return m_stop && m_stop->load(std::memory_order_relaxed); }

    // A category's folder, followed if it is a link; null when not on the disk.
    DIR* openFolder(const std::string& path) const
    {
        const int fd = open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd < 0)
            return nullptr;
        struct stat info;
        DIR* directory = nullptr;
        if (fstat(fd, &info) == 0 && info.st_dev == m_device)
            directory = fdopendir(fd);
        if (!directory)
            close(fd);
        return directory;
    }

    // The entry's blocks, with everything inside it for a folder; zero for
    // what is left out.
    uint64_t entrySize(int parent, const char* name, bool* folder = nullptr)
    {
        struct stat info;
        if (fstatat(parent, name, &info, AT_SYMLINK_NOFOLLOW) != 0 || info.st_dev != m_device)
            return 0;
        if (S_ISDIR(info.st_mode)) {
            if (m_folders.contains({info.st_dev, info.st_ino}))
                return 0;
            if (folder)
                *folder = true;
            const int child = openat(parent, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            return blocksOf(info) + (child >= 0 ? walk(child) : 0);
        }
        if (info.st_nlink > 1 && !m_links.insert({info.st_dev, info.st_ino}).second)
            return 0;
        return blocksOf(info);
    }

    // Takes the descriptor.
    uint64_t walk(int fd)
    {
        DIR* directory = fdopendir(fd);
        if (!directory) {
            close(fd);
            return 0;
        }
        uint64_t total = 0;
        while (const dirent* entry = readdir(directory)) {
            if (stopped())
                break;
            if (!isDotEntry(entry->d_name))
                total += entrySize(dirfd(directory), entry->d_name);
        }
        closedir(directory);
        return total;
    }

    const dev_t m_device;
    const FileIds& m_folders;
    const std::atomic<bool>* m_stop;
    FileIds m_links;
};

std::string withoutTrailingSlash(std::string path)
{
    while (path.size() > 1 && path.back() == '/')
        path.pop_back();
    return path;
}

bool sameFile(const std::string& first, const std::string& second)
{
    struct stat a;
    struct stat b;
    return stat(first.c_str(), &a) == 0 && stat(second.c_str(), &b) == 0 && a.st_dev == b.st_dev
           && a.st_ino == b.st_ino;
}

// Takes the descriptor.
bool removeInside(int fd, dev_t device)
{
    DIR* directory = fdopendir(fd);
    if (!directory) {
        close(fd);
        return false;
    }
    bool removed = true;
    while (const dirent* entry = readdir(directory)) {
        if (isDotEntry(entry->d_name))
            continue;
        struct stat info;
        if (fstatat(dirfd(directory), entry->d_name, &info, AT_SYMLINK_NOFOLLOW) != 0 || info.st_dev != device) {
            removed = false;
            continue;
        }
        if (S_ISDIR(info.st_mode)) {
            const int child = openat(dirfd(directory), entry->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (child < 0 || !removeInside(child, device)) {
                removed = false;
                continue;
            }
            if (unlinkat(dirfd(directory), entry->d_name, AT_REMOVEDIR) != 0)
                removed = false;
        } else if (unlinkat(dirfd(directory), entry->d_name, 0) != 0) {
            removed = false;
        }
    }
    closedir(directory);
    return removed;
}

bool removeContents(const std::string& folder)
{
    const int fd = open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return errno == ENOENT;
    struct stat info;
    if (fstat(fd, &info) != 0) {
        close(fd);
        return false;
    }
    return removeInside(fd, info.st_dev);
}

bool isInside(const std::string& path, const std::string& folder)
{
    if (folder.empty() || path.find("/..") != std::string::npos)
        return false;
    return path.starts_with(withoutTrailingSlash(folder) + "/");
}

} // namespace

Locations makeLocations(const std::string& home, const std::string& userDirsFile, const std::string& systemRoot,
                        const std::string& homes)
{
    using cutefish::base::paths::UserDirectory;

    Locations locations{.disk = systemRoot.empty() ? "/" : systemRoot, .home = withoutTrailingSlash(home)};
    const auto add = [&locations](Category category, std::string path) {
        locations.folders.emplace_back(category, withoutTrailingSlash(std::move(path)));
    };
    // A folder set to the home folder itself, as user-dirs.dirs does for
    // those the user does not want, names no category of its own.
    const auto addUserDirectory = [&](Category category, UserDirectory directory) {
        const std::string path = withoutTrailingSlash(cutefish::base::paths::userDirectory(directory, userDirsFile));
        if (!path.empty() && path != locations.home)
            add(category, path);
    };
    const std::string data = locations.home + "/.local/share";

    add(Category::Applications, systemRoot + "/usr");
    add(Category::Applications, systemRoot + "/opt");
    add(Category::Applications, systemRoot + "/var/lib/flatpak");
    add(Category::Applications, data + "/flatpak");
    add(Category::Applications, systemRoot + "/var/lib/snapd");
    add(Category::Applications, systemRoot + "/snap");
    addUserDirectory(Category::Downloads, UserDirectory::Downloads);
    addUserDirectory(Category::Photos, UserDirectory::Pictures);
    addUserDirectory(Category::Music, UserDirectory::Music);
    addUserDirectory(Category::Videos, UserDirectory::Videos);
    add(Category::Trash, data + "/Trash");
    add(Category::Caches, locations.home + "/.cache");
    add(Category::Caches, systemRoot + "/var/cache/apt/archives");
    addUserDirectory(Category::Documents, UserDirectory::Documents);
    addUserDirectory(Category::Documents, UserDirectory::Desktop);

    if (DIR* directory = opendir(homes.c_str())) {
        std::vector<std::string> others;
        while (const dirent* entry = readdir(directory)) {
            if (isDotEntry(entry->d_name))
                continue;
            const std::string path = withoutTrailingSlash(homes) + "/" + entry->d_name;
            struct stat info;
            if (stat(path.c_str(), &info) != 0 || !S_ISDIR(info.st_mode) || sameFile(path, locations.home))
                continue;
            if (access(path.c_str(), R_OK | X_OK) == 0)
                others.push_back(path);
        }
        closedir(directory);
        std::sort(others.begin(), others.end());
        for (std::string& path : others)
            add(Category::OtherUsers, std::move(path));
    }

    // Last: the rest of the home folder.
    add(Category::Documents, locations.home);
    return locations;
}

Locations systemLocations()
{
    return makeLocations(cutefish::base::paths::home(), cutefish::base::paths::configHome() + "/user-dirs.dirs", "",
                         "/home");
}

Usage scan(const Locations& locations, DiskSpace space, const std::atomic<bool>* stop)
{
    Usage usage{.space = space};
    struct stat disk;
    if (stat(locations.disk.c_str(), &disk) == 0) {
        // Every folder is known before any is walked, so a walk leaves the
        // folders inside it to their own categories.
        FileIds folders;
        std::vector<std::pair<Category, std::string>> counted;
        for (const auto& [category, path] : locations.folders) {
            struct stat info;
            if (stat(path.c_str(), &info) != 0 || !S_ISDIR(info.st_mode) || info.st_dev != disk.st_dev)
                continue;
            if (folders.insert({info.st_dev, info.st_ino}).second)
                counted.emplace_back(category, path);
        }
        Walker walker(disk.st_dev, folders, stop);
        for (const auto& [category, path] : counted) {
            // The rest of home is split by its folders, the others are one each.
            std::vector<std::pair<std::string, uint64_t>> sizes;
            if (path == locations.home)
                sizes = walker.splitSizeOf(path);
            else
                sizes = {{path, walker.sizeOf(path)}};
            for (auto& [folder, size] : sizes) {
                usage.sizes[size_t(category)] += size;
                usage.folders.push_back({category, std::move(folder), size});
            }
        }
    }

    uint64_t total = 0;
    for (uint64_t size : usage.sizes)
        total += size;
    usage.sizes[size_t(Category::System)] = space.used > total ? space.used - total : 0;
    return usage;
}

std::vector<FolderUsage> foldersOf(const Usage& usage, Category category)
{
    std::vector<FolderUsage> folders;
    for (const FolderUsage& folder : usage.folders) {
        if (folder.category == category && folder.size > 0)
            folders.push_back(folder);
    }
    std::stable_sort(folders.begin(), folders.end(),
                     [](const FolderUsage& a, const FolderUsage& b) { return a.size > b.size; });
    return folders;
}

std::vector<Category> bySize(const Usage& usage)
{
    std::vector<Category> categories;
    for (size_t i = 0; i < kCategoryCount; ++i) {
        if (usage.sizes[i] > 0)
            categories.push_back(Category(i));
    }
    std::stable_sort(categories.begin(), categories.end(),
                     [&usage](Category a, Category b) { return usage.size(a) > usage.size(b); });
    return categories;
}

std::vector<std::string> clearableFolders(Category category, const Locations& locations)
{
    if (locations.home.empty())
        return {};
    const std::string trash = locations.home + "/.local/share/Trash";
    switch (category) {
    case Category::Trash:
        return {trash + "/files", trash + "/info", trash + "/expunged"};
    case Category::Caches:
        return {locations.home + "/.cache"};
    default:
        return {};
    }
}

bool clear(Category category, const Locations& locations)
{
    const std::vector<std::string> folders = clearableFolders(category, locations);
    if (folders.empty())
        return false;
    bool cleared = true;
    for (const std::string& folder : folders) {
        if (!isInside(folder, locations.home)) {
            cleared = false;
            continue;
        }
        if (!removeContents(folder))
            cleared = false;
    }
    return cleared;
}

} // namespace settings::storage
