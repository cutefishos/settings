// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <chrono>
#include <filesystem>
#include <string_view>

#include "base/file_watcher.h"
#include "base/i18n.h"
#include "base/strings.h"
#include "base/timer.h"
#include "base/url.h"
#include "pages/network/common/textchecks.h"
#include "pages/network/proxy/proxysettings.h"
#include "ui/button.h"
#include "ui/check_box.h"
#include "ui/color_provider.h"
#include "ui/file_chooser.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/painter.h"
#include "ui/cell_layout.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/colors.h"
#include "widgets/metrics.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace cutefish::ui;
using namespace std::chrono_literals;
using cutefish::i18n::tr;

namespace settings::network {

static constexpr double kPortWidth = 80;

static std::string scriptPath(const ProxySettings& settings)
{
    const std::string& url = settings.autoconfigUrl;
    return url.starts_with("file://") ? cutefish::base::url::percentDecoded(std::string_view(url).substr(7)) : url;
}

static std::string scriptUrl(const std::string& path)
{
    // The schema holds a URL; the file dialog hands over a local path.
    return !path.empty() && path[0] == '/' ? "file://" + path : path;
}

static std::string portText(const ProxySettings::Server& server)
{
    return server.host.empty() || server.port <= 0 ? std::string() : std::to_string(server.port);
}

static int portValue(std::string_view text)
{
    const auto port = cutefish::base::strings::toNumber<int>(text);
    return port && *port > 0 && *port < 65536 ? *port : 0;
}

static bool sameServer(const ProxySettings& settings)
{
    return !settings.http.host.empty() && settings.ftp == settings.http;
}

namespace {

// A hairline across, with air above and below.
class Divider : public View
{
public:
    Divider() { setLayoutHints({.fillWidth = true}); }

    SizeF sizeHint() const override { return {0, metrics::m}; }

protected:
    void paint(Painter& painter) override
    {
        // FishUI's Separator: a RoundedRectangle one device pixel high, centred.
        const double height = 1 / painter.scale();
        painter.drawRoundedRect({0, rounding::centeredStart(geometry().height, height), geometry().width, height}, {},
                                color(ColorId::Separator));
    }
};

class ProxyPage : public Page
{
public:
    explicit ProxyPage(SettingsWindow& window)
        : Page(window, tr("Proxy"))
        , m_settings(ProxySettings::load())
        , m_fileChooser(&window.window())
    {
        Card* modes = content()->addChild<Card>();
        m_noProxy = addRadio(modes, tr("No proxy"), ProxySettings::None);
        m_noProxy->setName("proxy:none");
        m_auto = addRadio(modes, tr("Use proxy auto configuration URL"), ProxySettings::Auto);
        m_auto->setVisible(false);
        m_manual = addRadio(modes, tr("Use manually specified proxy configuration"), ProxySettings::Manual);
        m_manual->setName("proxy:manual");

        m_proxyItem = content()->addChild<Card>();
        m_proxyItem->setName("proxy:servers");

        m_scriptRow = m_proxyItem->addChild<RowLayout>();
        m_scriptRow->setSpacing(metrics::controlSpacing);
        m_script = m_scriptRow->addChild<TextField>(scriptPath(m_settings));
        m_script->setName("proxy:script");
        m_script->setLayoutHints({.fillWidth = true});
        m_script->onTextEdited = [this] { markChanged(); };
        Button* selectFile = m_scriptRow->addChild<Button>(tr("Select file"));
        selectFile->onClicked = [this] { m_fileChooser.open(); };
        m_fileChooser.onAccepted = [this](const std::vector<std::string>& paths, const std::string&) {
            if (paths.empty())
                return;
            setField(m_script, paths.front());
            m_settings.autoconfigUrl = scriptUrl(paths.front());
            m_settings.save();
        };

        m_grid = m_proxyItem->addChild<GridLayout>(4);
        m_grid->setColumnSpacing(metrics::rowSpacing);
        m_grid->setRowSpacing(metrics::formRowSpacing);
        addLabel(tr("HTTP proxy"));
        m_http = addHostField(m_settings.http.host);
        addLabel(tr("Port"));
        m_http->setName("proxy:http");
        m_httpPort = addPortField(portText(m_settings.http));
        m_httpPort->setName("proxy:httpPort");
        addSpacer();
        m_forFtp = m_grid->addChild<CheckBox>(tr("Also use this proxy for FTP"));
        m_forFtp->setLayoutHints({.fillWidth = true});
        m_forFtp->setChecked(sameServer(m_settings));
        m_forFtp->onToggled = [this](bool) {
            mirrorFtp(true);
            markChanged();
        };
        addSpacer();
        addSpacer();
        addLabel(tr("FTP proxy"));
        m_ftp = addHostField(m_settings.ftp.host);
        addLabel(tr("Port"));
        m_ftp->setName("proxy:ftp");
        m_ftpPort = addPortField(portText(m_settings.ftp));
        m_ftpPort->setName("proxy:ftpPort");
        addLabel(tr("SOCKS proxy"));
        m_socks = addHostField(m_settings.socks.host);
        addLabel(tr("Port"));
        m_socks->setName("proxy:socks");
        m_socksPort = addPortField(portText(m_settings.socks));
        m_socksPort->setName("proxy:socksPort");

        m_divider = m_proxyItem->addChild<Divider>();
        m_saveRow = m_proxyItem->addChild<RowLayout>();
        m_saveRow->setSpacing(metrics::rowSpacing);
        m_saveRow->addChild<View>()->setLayoutHints({.fillWidth = true});
        Button* save = m_saveRow->addChild<Button>(tr("Save"));
        save->setName("proxy:save");
        save->onClicked = [this] { saveFields(); };

        // gsettings replaces the file by rename; the directory is what is watched.
        m_reloadTimer.setSingleShot(true);
        m_reloadTimer.onTimeout = [this] { reload(); };
        const std::string path = gsettings::path();
        std::error_code error;
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), error);
        m_watch = cutefish::base::FileWatch::file(path, [this] { m_reloadTimer.start(100ms); });

        mirrorFtp(false);
        // Filling the fields is no change to save.
        m_needSave = false;
        update();
    }

private:
    RadioButton* addRadio(Card* card, const char* text, ProxySettings::Mode mode)
    {
        RadioButton* radio = card->addChild<RadioButton>(text);
        // The circle, not the button's padding, starts on the text column.
        radio->setPadding({0, 4, 0, 4});
        radio->setGroup(&m_modes);
        radio->setChecked(m_settings.mode == mode);
        radio->onToggled = [this, mode](bool checked) {
            if (!checked || m_settings.mode == mode)
                return;
            m_settings.mode = mode;
            m_settings.save();
            update();
        };
        return radio;
    }

    void addLabel(const char* text)
    {
        m_grid->addChild<Label>(text);
    }

    void addSpacer()
    {
        View* spacer = m_grid->addChild<View>();
        spacer->setLayoutHints({.fallbackWidth = 1});
    }

    TextField* addHostField(const std::string& text)
    {
        TextField* field = m_grid->addChild<TextField>(text);
        field->setLayoutHints({.fillWidth = true});
        field->onTextEdited = [this] {
            mirrorFtp(false);
            markChanged();
        };
        return field;
    }

    TextField* addPortField(const std::string& text)
    {
        TextField* field = m_grid->addChild<TextField>(text);
        field->setLayoutHints({.preferredWidth = kPortWidth});
        field->setValidator(isPortText);
        field->onTextEdited = [this] {
            mirrorFtp(false);
            markChanged();
        };
        return field;
    }

    // While "Also use this proxy for FTP" is on, the FTP fields show the HTTP
    // proxy; off again, the FTP server comes back and the port stays.
    void mirrorFtp(bool toggled)
    {
        const bool same = m_forFtp->isChecked();
        m_ftp->setEnabled(!same);
        m_ftpPort->setEnabled(!same);
        if (same) {
            setField(m_ftp, m_http->text());
            setField(m_ftpPort, m_httpPort->text());
        } else if (toggled) {
            setField(m_ftp, m_settings.ftp.host);
        }
    }

    // A field the page fills in itself, which still counts as a change to save.
    void setField(TextField* field, const std::string& text)
    {
        if (field->text() == text)
            return;
        field->setText(text);
        markChanged();
    }

    void markChanged()
    {
        m_needSave = true;
        update();
    }

    void reload()
    {
        const ProxySettings previous = m_settings;
        m_settings = ProxySettings::load();
        if (m_settings == previous)
            return;

        if (m_settings.mode != previous.mode) {
            m_noProxy->setChecked(m_settings.mode == ProxySettings::None);
            m_auto->setChecked(m_settings.mode == ProxySettings::Auto);
            m_manual->setChecked(m_settings.mode == ProxySettings::Manual);
        }
        if (m_settings.autoconfigUrl != previous.autoconfigUrl)
            setField(m_script, scriptPath(m_settings));
        if (m_settings.http.host != previous.http.host)
            setField(m_http, m_settings.http.host);
        if (m_settings.http != previous.http)
            setField(m_httpPort, portText(m_settings.http));
        m_forFtp->setChecked(sameServer(m_settings));
        if (!m_forFtp->isChecked()) {
            if (m_settings.ftp.host != previous.ftp.host)
                setField(m_ftp, m_settings.ftp.host);
            if (m_settings.ftp != previous.ftp)
                setField(m_ftpPort, portText(m_settings.ftp));
        }
        if (m_settings.socks.host != previous.socks.host)
            setField(m_socks, m_settings.socks.host);
        if (m_settings.socks != previous.socks)
            setField(m_socksPort, portText(m_settings.socks));
        mirrorFtp(false);
        update();
    }

    void saveFields()
    {
        m_needSave = false;
        m_settings.autoconfigUrl = scriptUrl(m_script->text());
        m_settings.http = {m_http->text(), portValue(m_httpPort->text())};
        // The page has no HTTPS field; HTTPS goes through the HTTP proxy.
        m_settings.https = m_settings.http;
        m_settings.ftp = {m_ftp->text(), portValue(m_ftpPort->text())};
        m_settings.socks = {m_socks->text(), portValue(m_socksPort->text())};
        m_settings.save();
        update();
    }

    void update()
    {
        m_proxyItem->setVisible(!m_noProxy->isChecked());
        m_scriptRow->setVisible(m_auto->isChecked());
        m_grid->setVisible(m_manual->isChecked());
        m_divider->setVisible(m_needSave);
        m_saveRow->setVisible(m_needSave);
        requestLayout();
    }

    ProxySettings m_settings;
    cutefish::base::FileWatch m_watch;
    cutefish::base::Timer m_reloadTimer;
    FileChooser m_fileChooser;
    ButtonGroup m_modes;
    bool m_needSave = false;
    RadioButton* m_noProxy;
    RadioButton* m_auto;
    RadioButton* m_manual;
    Card* m_proxyItem;
    RowLayout* m_scriptRow;
    TextField* m_script;
    GridLayout* m_grid;
    TextField* m_http;
    TextField* m_httpPort;
    CheckBox* m_forFtp;
    TextField* m_ftp;
    TextField* m_ftpPort;
    TextField* m_socks;
    TextField* m_socksPort;
    Divider* m_divider;
    RowLayout* m_saveRow;
};

} // namespace

static const PageRegistration registration("proxy", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<ProxyPage>(window);
});

} // namespace settings::network
