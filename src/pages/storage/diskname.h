// SPDX-FileCopyrightText: 2026 chengzhi23 <thanhtranngoc2211@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>

namespace settings::storage {

// The disk behind the file system mounted at the mount point: its model from
// sysfs, else its device path, such as "/dev/nvme0n1"; empty when it is not
// found. A partition names its disk, and a mapped device, such as an
// encrypted one, the disk under it.
std::string diskName(const std::string& mountPoint = "/", const std::string& mountInfo = "/proc/self/mountinfo",
                     const std::string& sys = "/sys");

} // namespace settings::storage
