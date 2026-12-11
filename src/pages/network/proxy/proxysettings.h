// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <map>
#include <string>
#include <vector>

namespace settings::network {

// Line-preserving access to INI-style files that several programs share, such
// as GLib's GSettings keyfile. Lines this code does not touch stay byte-identical.
namespace keyfile {

using Group = std::map<std::string, std::string>;

// Raw text after '=' for every key, by group.
std::map<std::string, Group> read(const std::string& path);
// Replaces or appends the given keys of one group. True only when the file changed.
bool writeGroup(const std::string& path, const std::string& group, const Group& values);

} // namespace keyfile

// The session runs GLib with GSETTINGS_BACKEND=keyfile: a schema at /a/b/
// lives in group [a/b] and each value is GVariant text. Missing keys mean the
// schema default.
namespace gsettings {

std::string path();
// Points path() at another file; tests keep the session's own untouched.
void setPath(std::string path);
std::string toString(const std::string& text, const std::string& fallback = {});
int toInt(const std::string& text, int fallback);
bool toBool(const std::string& text, bool fallback);
std::vector<std::string> toStringList(const std::string& text, const std::vector<std::string>& fallback);
// GVariant text for a string, an integer or a boolean.
std::string stringValue(const std::string& value);
std::string intValue(int value);

} // namespace gsettings

// The session proxy, stored where GNOME keeps it: org.gnome.system.proxy in
// the GSettings keyfile. Third-party proxy clients write it with gsettings, so
// every other consumer derives from it.
struct ProxySettings
{
    enum Mode {
        None,
        Auto,
        Manual,
    };

    struct Server
    {
        std::string host;
        int port = 0;

        bool operator==(const Server&) const = default;
    };

    Mode mode = None;
    std::string autoconfigUrl;
    std::vector<std::string> ignoreHosts{"localhost", "127.0.0.0/8", "::1"};
    Server http{{}, 8080};
    Server https;
    Server ftp;
    Server socks;
    bool httpUseAuthentication = false;
    std::string httpUser;
    std::string httpPassword;

    static ProxySettings load();
    // Writes the mode, the PAC URL and the servers. Ignore hosts and
    // credentials are left as they are, since nothing in Cutefish edits them.
    void save() const;

    bool operator==(const ProxySettings&) const = default;
};

} // namespace settings::network
