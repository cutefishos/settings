// SPDX-FileCopyrightText: 2026 chengzhi23 <thanhtranngoc2211@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <cstdint>
#include <string>

namespace settings {

// The size of a file system and the part of it that is not free to the user,
// reserved blocks included.
struct DiskSpace
{
    uint64_t total = 0;
    uint64_t used = 0;
};

// Of the file system holding the path; zero when it cannot be read.
DiskSpace diskSpace(const std::string& path = "/");

// With binary units, B through YB, whole numbers.
std::string formatByteSize(double size);

} // namespace settings
