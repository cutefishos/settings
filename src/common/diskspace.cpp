// SPDX-FileCopyrightText: 2026 chengzhi23 <thanhtranngoc2211@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "common/diskspace.h"

#include <cmath>
#include <cstdio>
#include <sys/statvfs.h>

#include "base/i18n.h"

using cutefish::i18n::format;
using cutefish::i18n::tr;
using cutefish::i18n::trNoop;

namespace settings {

DiskSpace diskSpace(const std::string& path)
{
    struct statvfs system;
    if (statvfs(path.c_str(), &system) != 0)
        return {};
    const uint64_t total = uint64_t(system.f_blocks) * system.f_frsize;
    const uint64_t available = uint64_t(system.f_bavail) * system.f_frsize;
    return {.total = total, .used = total > available ? total - available : 0};
}

std::string formatByteSize(double size)
{
    static const char* const units[] = {trNoop("B"), trNoop("KB"), trNoop("MB"), trNoop("GB"), trNoop("TB"),
                                        trNoop("PB"), trNoop("EB"), trNoop("ZB"), trNoop("YB")};
    int unit = 0;
    while (std::abs(size) >= 1024 && unit < 8) {
        size /= 1024;
        ++unit;
    }
    char number[64];
    snprintf(number, sizeof(number), "%.0f", size);
    // TRANSLATORS: a size, such as "16 GB".
    return format(tr("{value} {unit}"), {{"value", number}, {"unit", tr(units[unit])}});
}

} // namespace settings
