// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <unicode/unistr.h>

#include "base/signal.h"
#include "base/thread_pool.h"

namespace settings::language {

inline constexpr const char* kService = "org.cutefish.Services";
inline constexpr const char* kPath = "/org/cutefish/Services/Language";
inline constexpr const char* kInterface = "org.cutefish.Services.Language";

inline icu::UnicodeString folded(const std::string& text)
{
    icu::UnicodeString string = icu::UnicodeString::fromUTF8(text);
    string.foldCase();
    return string;
}

// Built once per display language and process, so reopening the page
// repeats no ICU work, even when the page that asked first closed meanwhile.
template<typename Entry>
struct CatalogCache
{
    std::mutex mutex;
    std::map<std::string, std::shared_ptr<const std::vector<Entry>>> entries;
};

template<typename Entry, typename BuildFn>
void loadCatalog(CatalogCache<Entry>& cache,
                 const std::string& displayCode,
                 BuildFn build,
                 cutefish::base::Job& job,
                 std::vector<Entry>& target,
                 bool& loaded,
                 bool& loading,
                 cutefish::base::Signal<>& loadingChanged,
                 cutefish::base::Signal<>& availableChanged)
{
    if (loading || loaded)
        return;
    {
        std::lock_guard lock(cache.mutex);
        if (const auto cached = cache.entries.find(displayCode); cached != cache.entries.end()) {
            target = *cached->second;
            loaded = true;
            availableChanged.emit();
            return;
        }
    }
    loading = true;
    loadingChanged.emit();
    job = cutefish::base::runInThread(
            [&cache, displayCode, build] {
                auto entries = std::make_shared<const std::vector<Entry>>(build(displayCode));
                std::lock_guard lock(cache.mutex);
                return cache.entries.emplace(displayCode, std::move(entries)).first->second;
            },
            [&target, &loaded, &loading, &loadingChanged, &availableChanged](
                    std::shared_ptr<const std::vector<Entry>> entries) {
                target = *entries;
                loaded = true;
                loading = false;
                loadingChanged.emit();
                availableChanged.emit();
            });
}

} // namespace settings::language
