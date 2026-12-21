// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <unistd.h>

#include "base/application_registry.h"
#include "base/event_loop.h"
#include "base/mime_apps.h"
#include "base/timer.h"
#include "pages/defaultapps/defaultapplications.h"

using namespace cutefish::base;
using settings::DefaultApplications;
namespace fs = std::filesystem;

namespace {

class DefaultApps : public testing::Test
{
protected:
    void SetUp() override
    {
        m_directory = fs::temp_directory_path() / ("settings-defaultapps-" + std::to_string(getpid()));
        fs::create_directories(path("applications"));
        fs::create_directories(path("bundles"));
        std::ofstream(path("applications/runner.desktop"))
                << "[Desktop Entry]\nType=Application\nName=Runner\nExec=runner %f\nMimeType=application/x-apple-app;\n"
                   "NoDisplay=true\n";
    }
    void TearDown() override { fs::remove_all(m_directory); }

    std::string path(const std::string& name) const { return (m_directory / name).string(); }

    void writeBundle(const std::string& name, const std::string& keys)
    {
        fs::create_directories(path("bundles/" + name + ".app/Contents"));
        std::ofstream(path("bundles/" + name + ".app/Contents/Info.plist"))
                << "<plist version=\"1.0\"><dict><key>CFBundleName</key><string>" << name << "</string>" << keys
                << "</dict></plist>";
    }

    // The applications, read once the registry has loaded them.
    std::unique_ptr<DefaultApplications> load()
    {
        EventLoop& loop = *EventLoop::current();
        ApplicationRegistry::setInstance(loop,
                                         ApplicationRegistry::create(loop, {path("applications")}, {path("bundles")}));
        auto applications = std::make_unique<DefaultApplications>(
                DefaultApplications::Lists{path("mimeapps.list"), path("xdg-terminals.list"), {path("mimeapps.list")}});
        Timer timeout(&loop);
        timeout.setSingleShot(true);
        timeout.onTimeout = [&loop] { loop.quit(); };
        Subscription loaded = applications->changed.connect([&loop] {
            if (!ApplicationRegistry::instance().isLoading())
                loop.quit();
        });
        if (ApplicationRegistry::instance().isLoading()) {
            timeout.start(std::chrono::seconds(5));
            loop.run();
        }
        return applications;
    }

    static int indexOf(const DefaultApplications& applications, DefaultApplications::Kind kind, const std::string& name)
    {
        const auto& list = applications.applications(kind);
        const auto found = std::find_if(list.begin(), list.end(), [&name](const auto& app) { return app.name == name; });
        return found == list.end() ? -1 : int(found - list.begin());
    }

    fs::path m_directory;
};

} // namespace

TEST_F(DefaultApps, BrowsersWithTheSameNameRemainDistinctChoices)
{
    std::ofstream(path("applications/web.desktop"))
            << "[Desktop Entry]\nType=Application\nName=Web\nExec=web %u\nCategories=WebBrowser;\n"
               "MimeType=x-scheme-handler/http;x-scheme-handler/https;\n";
    writeBundle("Web", "<key>CFBundleURLTypes</key><array><dict><key>CFBundleURLSchemes</key>"
                       "<array><string>http</string><string>https</string></array></dict></array>");

    auto applications = load();
    const auto browser = DefaultApplications::Browser;
    ASSERT_EQ(applications->applications(browser).size(), 2u);
    for (const std::string name : {"Web.app", "Web"}) {
        const int index = indexOf(*applications, browser, name);
        ASSERT_GE(index, 0);
        applications->setDefault(browser, index);
        const auto choices = mimeapps::associations(path("mimeapps.list"), "Default Applications",
                                                    "x-scheme-handler/https");
        ASSERT_FALSE(choices.empty());
        EXPECT_EQ(choices.front(), name == "Web" ? "web.desktop" : path("bundles/Web.app"));
        EXPECT_EQ(applications->defaultIndex(browser), indexOf(*applications, browser, name));
    }
}

// An installed bundle that opens web links is a web browser beside the
// desktop's own, and choosing either writes the same types: the links and,
// when the browser opens them, web pages.
TEST_F(DefaultApps, OffersBundlesThatOpenWebLinksAsTheBrowser)
{
    std::ofstream(path("applications/web.desktop"))
            << "[Desktop Entry]\nType=Application\nName=Web\nExec=web %u\nCategories=Network;WebBrowser;\n"
               "MimeType=text/html;x-scheme-handler/http;x-scheme-handler/https;\n";
    writeBundle("Browser", "<key>CFBundleDocumentTypes</key><array><dict><key>LSItemContentTypes</key>"
                           "<array><string>public.html</string></array></dict></array>"
                           "<key>CFBundleURLTypes</key><array><dict><key>CFBundleURLSchemes</key>"
                           "<array><string>http</string><string>https</string></array></dict></array>");
    writeBundle("Chat", "<key>CFBundleURLTypes</key><array><dict><key>CFBundleURLSchemes</key>"
                        "<array><string>mailto</string></array></dict></array>");
    writeBundle("Editor", "<key>CFBundleDocumentTypes</key><array><dict><key>LSItemContentTypes</key>"
                          "<array><string>public.plain-text</string></array></dict></array>");

    const std::unique_ptr<DefaultApplications> applications = load();
    const auto browser = DefaultApplications::Browser;
    ASSERT_EQ(applications->applications(browser).size(), 2u);
    const int bundle = indexOf(*applications, browser, "Browser");
    const int web = indexOf(*applications, browser, "Web");
    ASSERT_GE(bundle, 0);
    ASSERT_GE(web, 0);
    EXPECT_EQ(applications->applications(browser)[size_t(bundle)].fileName, path("bundles/Browser.app"));
    EXPECT_EQ(applications->defaultIndex(browser), -1);
    // Mail links alone make no mail client: bundles have no categories to
    // tell one from a chat program that takes them.
    EXPECT_EQ(indexOf(*applications, DefaultApplications::Email, "Chat"), -1);
    EXPECT_EQ(indexOf(*applications, browser, "Chat"), -1);
    EXPECT_EQ(indexOf(*applications, browser, "Editor"), -1);

    const auto chosen = [this](const std::string& type) {
        const auto listed = mimeapps::associations(path("mimeapps.list"), "Default Applications", type);
        return listed.empty() ? std::string() : listed.front();
    };
    applications->setDefault(browser, bundle);
    EXPECT_EQ(applications->defaultIndex(browser), indexOf(*applications, browser, "Browser"));
    EXPECT_EQ(chosen("x-scheme-handler/http"), path("bundles/Browser.app"));
    EXPECT_EQ(chosen("x-scheme-handler/https"), path("bundles/Browser.app"));
    EXPECT_EQ(chosen("text/html"), path("bundles/Browser.app"));

    applications->setDefault(browser, indexOf(*applications, browser, "Web"));
    EXPECT_EQ(applications->defaultIndex(browser), indexOf(*applications, browser, "Web"));
    EXPECT_EQ(chosen("x-scheme-handler/http"), "web.desktop");
    EXPECT_EQ(chosen("x-scheme-handler/https"), "web.desktop");
    EXPECT_EQ(chosen("text/html"), "web.desktop");
}
