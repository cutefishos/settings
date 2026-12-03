// SPDX-FileCopyrightText: 2026 chengzhi23 <thanhtranngoc2211@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/storage/diskname.h"

#include <climits>
#include <cstdlib>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include <unistd.h>
#include <vector>

namespace settings::storage {

namespace {

struct Mount
{
    std::string device;
    std::string source;
};

// proc(5): "36 35 98:0 /mnt1 /mnt2 rw,noatime master:1 - ext3 /dev/root rw";
// the mount point escapes spaces and the like as octal.
std::string unescaped(const std::string& field)
{
    std::string result;
    for (size_t i = 0; i < field.size(); ++i) {
        if (field[i] == '\\' && i + 3 < field.size()) {
            const std::string digits = field.substr(i + 1, 3);
            if (digits.find_first_not_of("01234567") == std::string::npos) {
                result += char(std::stoi(digits, nullptr, 8));
                i += 3;
                continue;
            }
        }
        result += field[i];
    }
    return result;
}

Mount findMount(const std::string& mountPoint, const std::string& mountInfo)
{
    std::ifstream file(mountInfo);
    Mount found;
    std::string line;
    // The last mount on a point is the one in sight.
    while (std::getline(file, line)) {
        std::istringstream fields(line);
        std::vector<std::string> words;
        std::string word;
        while (fields >> word)
            words.push_back(word);
        if (words.size() < 5 || unescaped(words[4]) != mountPoint)
            continue;
        found = {.device = words[2]};
        for (size_t i = 5; i + 2 < words.size(); ++i) {
            if (words[i] == "-") {
                found.source = unescaped(words[i + 2]);
                break;
            }
        }
    }
    return found;
}

std::string readFirstLine(const std::string& path)
{
    std::ifstream file(path);
    std::string line;
    std::getline(file, line);
    const size_t end = line.find_last_not_of(" \t\r\n");
    line.erase(end == std::string::npos ? 0 : end + 1);
    const size_t begin = line.find_first_not_of(" \t");
    return begin == std::string::npos ? std::string() : line.substr(begin);
}

bool exists(const std::string& path)
{
    return access(path.c_str(), F_OK) == 0;
}

std::string resolved(const std::string& path)
{
    char buffer[PATH_MAX];
    return realpath(path.c_str(), buffer) ? std::string(buffer) : std::string();
}

std::string baseName(const std::string& path)
{
    const size_t slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string firstEntry(const std::string& folder)
{
    std::string first;
    if (DIR* directory = opendir(folder.c_str())) {
        while (const dirent* entry = readdir(directory)) {
            const std::string name = entry->d_name;
            if (name != "." && name != ".." && (first.empty() || name < first))
                first = name;
        }
        closedir(directory);
    }
    return first;
}

} // namespace

std::string diskName(const std::string& mountPoint, const std::string& mountInfo, const std::string& sys)
{
    const Mount mount = findMount(mountPoint, mountInfo);
    // Btrfs and the like mount an anonymous device; their source names the
    // block device then.
    std::string block = mount.device.empty() ? std::string() : resolved(sys + "/dev/block/" + mount.device);
    if (block.empty() && mount.source.starts_with("/dev/")) {
        const std::string device = resolved(mount.source);
        block = resolved(sys + "/class/block/" + baseName(device.empty() ? mount.source : device));
    }
    if (block.empty())
        return {};

    // Down through mapped devices to the first one they sit on.
    for (int depth = 0; depth < 8; ++depth) {
        const std::string slave = firstEntry(block + "/slaves");
        if (slave.empty())
            break;
        const std::string next = resolved(block + "/slaves/" + slave);
        if (next.empty())
            break;
        block = next;
    }
    if (exists(block + "/partition"))
        block = block.substr(0, block.rfind('/'));

    const std::string model = readFirstLine(block + "/device/model");
    return model.empty() ? "/dev/" + baseName(block) : model;
}

} // namespace settings::storage
