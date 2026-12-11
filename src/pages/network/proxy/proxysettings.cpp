// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/network/proxy/proxysettings.h"

#include <cstdint>
#include <string_view>

#include "base/file.h"
#include "base/paths.h"
#include "base/strings.h"

namespace strings = cutefish::base::strings;

namespace settings::network {

static std::vector<std::string> readLines(const std::string& path)
{
    const std::optional<std::string> contents = cutefish::base::file::read(path);
    if (!contents)
        return {};
    std::vector<std::string> lines = strings::split(*contents, '\n');
    while (!lines.empty() && lines.back().empty())
        lines.pop_back();
    return lines;
}

static bool isGroupHeader(std::string_view line)
{
    return !line.empty() && line[0] == '[';
}

namespace keyfile {

std::map<std::string, Group> read(const std::string& path)
{
    std::map<std::string, Group> groups;
    Group* current = nullptr;
    for (const std::string& rawLine : readLines(path)) {
        const std::string_view line = strings::trimmed(rawLine);
        if (isGroupHeader(line)) {
            const size_t end = line.find(']');
            current = end != std::string_view::npos && end > 0 ? &groups[std::string(line.substr(1, end - 1))]
                                                               : nullptr;
            continue;
        }
        if (!current || line.starts_with('#') || line.starts_with(';'))
            continue;

        const size_t eq = line.find('=');
        if (eq != std::string_view::npos && eq > 0)
            (*current)[std::string(strings::trimmed(line.substr(0, eq)))] =
                    std::string(strings::trimmed(line.substr(eq + 1)));
    }
    return groups;
}

bool writeGroup(const std::string& path, const std::string& group, const Group& values)
{
    std::vector<std::string> lines = readLines(path);
    Group pending = values;
    const std::string header = "[" + group + "]";
    bool changed = false;
    long groupEnd = -1;
    bool inGroup = false;
    bool groupFound = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string_view line = strings::trimmed(lines[i]);
        if (isGroupHeader(line)) {
            if (inGroup) {
                groupEnd = long(i);
                break;
            }
            inGroup = line == header;
            groupFound = groupFound || inGroup;
            continue;
        }
        if (!inGroup)
            continue;

        const size_t eq = line.find('=');
        if (eq == std::string_view::npos || eq == 0)
            continue;
        const std::string key(strings::trimmed(line.substr(0, eq)));
        const auto found = pending.find(key);
        if (found == pending.end())
            continue;

        const std::string value = found->second;
        pending.erase(found);
        if (strings::trimmed(line.substr(eq + 1)) != value) {
            lines[i] = key + "=" + value;
            changed = true;
        }
    }
    if (inGroup && groupEnd < 0)
        groupEnd = long(lines.size());

    std::vector<std::string> added;
    for (const auto& [key, value] : pending)
        added.push_back(key + "=" + value);

    if (!groupFound) {
        if (!lines.empty())
            lines.emplace_back();
        lines.push_back(header);
        lines.insert(lines.end(), added.begin(), added.end());
        changed = true;
    } else if (!added.empty()) {
        // Keep the blank separator before the next group after the inserted keys.
        long insertAt = groupEnd;
        while (insertAt > 0 && strings::trimmed(lines[size_t(insertAt - 1)]).empty())
            --insertAt;
        lines.insert(lines.begin() + insertAt, added.begin(), added.end());
        changed = true;
    }

    if (!changed)
        return false;

    // GLib and KConfig replace these files atomically too; a partial write would read as empty.
    return cutefish::base::file::writeAtomically(path, strings::join(lines, "\n") + '\n');
}

} // namespace keyfile

// Parses one quoted GVariant string starting at text[pos] and moves pos past it.
static bool parseString(std::string_view text, size_t& pos, std::string& result)
{
    if (pos >= text.size())
        return false;
    const char quote = text[pos];
    if (quote != '\'' && quote != '"')
        return false;

    result.clear();
    for (++pos; pos < text.size(); ++pos) {
        const char c = text[pos];
        if (c == quote) {
            ++pos;
            return true;
        }
        if (c != '\\') {
            result += c;
            continue;
        }
        if (++pos >= text.size())
            return false;

        const char escaped = text[pos];
        switch (escaped) {
        case 'n': result += '\n'; break;
        case 't': result += '\t'; break;
        case 'r': result += '\r'; break;
        case 'b': result += '\b'; break;
        case 'f': result += '\f'; break;
        case 'v': result += '\v'; break;
        case 'a': result += '\a'; break;
        case 'u':
        case 'U': {
            const size_t digits = escaped == 'u' ? 4 : 8;
            if (pos + 1 + digits > text.size())
                return false;
            const auto code = strings::toNumber<uint32_t>(text.substr(pos + 1, digits), 16);
            if (!code)
                return false;
            strings::appendUtf8(result, char32_t(*code));
            pos += digits;
            break;
        }
        default:
            result += escaped;
        }
    }
    return false;
}

static void skipSpaces(std::string_view text, size_t& pos)
{
    while (pos < text.size() && strings::isAsciiWhitespace(text[pos]))
        ++pos;
}

namespace gsettings {

static std::string s_path;

std::string path()
{
    return s_path.empty() ? cutefish::base::paths::configHome() + "/glib-2.0/settings/keyfile" : s_path;
}

void setPath(std::string path)
{
    s_path = std::move(path);
}

std::string toString(const std::string& text, const std::string& fallback)
{
    size_t pos = 0;
    std::string result;
    if (!parseString(text, pos, result))
        return fallback;
    return result;
}

int toInt(const std::string& text, int fallback)
{
    // Other writers may annotate the type, as in "uint32 8080".
    const size_t space = text.rfind(' ');
    const std::string_view number = space == std::string::npos ? std::string_view(text)
                                                               : std::string_view(text).substr(space + 1);
    return strings::toNumber<int>(number).value_or(fallback);
}

bool toBool(const std::string& text, bool fallback)
{
    if (text == "true")
        return true;
    if (text == "false")
        return false;
    return fallback;
}

std::vector<std::string> toStringList(const std::string& text, const std::vector<std::string>& fallback)
{
    std::string_view list = text;
    if (list.starts_with("@as"))
        list = strings::trimmed(list.substr(3));
    if (!list.starts_with('['))
        return fallback;

    std::vector<std::string> result;
    size_t pos = 1;
    skipSpaces(list, pos);
    if (pos < list.size() && list[pos] == ']')
        return result;

    while (pos < list.size()) {
        std::string item;
        if (!parseString(list, pos, item))
            return fallback;
        result.push_back(item);

        skipSpaces(list, pos);
        if (pos >= list.size())
            return fallback;
        if (list[pos] == ']')
            return result;
        if (list[pos] != ',')
            return fallback;
        ++pos;
        skipSpaces(list, pos);
    }
    return fallback;
}

std::string stringValue(const std::string& value)
{
    std::string escaped = "'";
    for (const char c : value) {
        if (c == '\\')
            escaped += "\\\\";
        else if (c == '\'')
            escaped += "\\'";
        else if (c == '\n')
            escaped += "\\n";
        else
            escaped += c;
    }
    return escaped + "'";
}

std::string intValue(int value)
{
    return std::to_string(value);
}

} // namespace gsettings

static const std::string kProxyGroup = "system/proxy";

static std::string serverGroup(const std::string& scheme)
{
    return kProxyGroup + "/" + scheme;
}

static const keyfile::Group& groupOf(const std::map<std::string, keyfile::Group>& groups, const std::string& name)
{
    static const keyfile::Group empty;
    const auto found = groups.find(name);
    return found == groups.end() ? empty : found->second;
}

static std::string valueOf(const keyfile::Group& group, const std::string& key)
{
    const auto found = group.find(key);
    return found == group.end() ? std::string() : found->second;
}

static ProxySettings::Server loadServer(const keyfile::Group& values, int defaultPort)
{
    ProxySettings::Server server;
    server.host = gsettings::toString(valueOf(values, "host"));
    server.port = gsettings::toInt(valueOf(values, "port"), defaultPort);
    return server;
}

static void saveServer(const std::string& scheme, const ProxySettings::Server& server)
{
    keyfile::writeGroup(gsettings::path(), serverGroup(scheme),
                        {{"host", gsettings::stringValue(server.host)}, {"port", gsettings::intValue(server.port)}});
}

static std::string modeName(ProxySettings::Mode mode)
{
    switch (mode) {
    case ProxySettings::Auto:
        return "auto";
    case ProxySettings::Manual:
        return "manual";
    default:
        return "none";
    }
}

static ProxySettings::Mode modeFromName(const std::string& name)
{
    if (name == "auto")
        return ProxySettings::Auto;
    if (name == "manual")
        return ProxySettings::Manual;
    return ProxySettings::None;
}

ProxySettings ProxySettings::load()
{
    const std::map<std::string, keyfile::Group> groups = keyfile::read(gsettings::path());
    const keyfile::Group& proxy = groupOf(groups, kProxyGroup);
    const keyfile::Group& http = groupOf(groups, serverGroup("http"));

    ProxySettings settings;
    settings.mode = modeFromName(gsettings::toString(valueOf(proxy, "mode")));
    settings.autoconfigUrl = gsettings::toString(valueOf(proxy, "autoconfig-url"));
    settings.ignoreHosts = gsettings::toStringList(valueOf(proxy, "ignore-hosts"), settings.ignoreHosts);

    settings.http = loadServer(http, settings.http.port);
    settings.httpUseAuthentication = gsettings::toBool(valueOf(http, "use-authentication"), false);
    settings.httpUser = gsettings::toString(valueOf(http, "authentication-user"));
    settings.httpPassword = gsettings::toString(valueOf(http, "authentication-password"));

    settings.https = loadServer(groupOf(groups, serverGroup("https")), 0);
    settings.ftp = loadServer(groupOf(groups, serverGroup("ftp")), 0);
    settings.socks = loadServer(groupOf(groups, serverGroup("socks")), 0);
    return settings;
}

void ProxySettings::save() const
{
    // Servers first: watchers react to the mode, so it lands after what it points at.
    saveServer("http", http);
    saveServer("https", https);
    saveServer("ftp", ftp);
    saveServer("socks", socks);
    keyfile::writeGroup(gsettings::path(), kProxyGroup,
                        {{"mode", gsettings::stringValue(modeName(mode))},
                         {"autoconfig-url", gsettings::stringValue(autoconfigUrl)}});
}

} // namespace settings::network
