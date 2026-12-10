// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <atomic>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "base/event_loop.h"
#include "base/i18n.h"
#include "pages/printers/printermanager.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/formdialog.h"
#include "widgets/iconbutton.h"
#include "widgets/listrow.h"
#include "widgets/picture.h"
#include "widgets/rowcombobox.h"
#include "widgets/rowicon.h"
#include "widgets/searchfield.h"
#include "widgets/standardbutton.h"
#include "window/page.h"
#include "window/pagelist.h"

using namespace cutefish::ui;
using cutefish::i18n::tr;

namespace settings {

namespace {

std::string paperSizeLabel(const std::string& media)
{
    if (media == "Letter")
        return tr("US Letter");
    return media;
}

std::string stateLabel(const std::string& state)
{
    if (state == "idle")
        return tr("Idle");
    if (state == "printing")
        return tr("Printing");
    if (state == "paused")
        return tr("Paused");
    return tr("Unknown");
}

class PrintersPage : public Page
{
public:
    explicit PrintersPage(SettingsWindow& window)
        : Page(window, tr("Printers & Scanners"))
        , m_window(window)
    {
        // Top settings card: Default printer & Default paper size (macOS style)
        Card* settingsCard = content()->addChild<Card>(Card::Style::List);

        m_defaultPrinterRow = settingsCard->addChild<ComboRow>(tr("Default printer"));
        m_defaultPrinterRow->control()->onActivated = [this](int index) {
            if (index <= 0) {
                m_manager.setDefaultPrinter({});
            } else {
                const auto& printers = m_manager.printers();
                const size_t printerIdx = static_cast<size_t>(index - 1);
                if (printerIdx < printers.size())
                    m_manager.setDefaultPrinter(printers[printerIdx].name);
            }
        };

        m_paperSizeRow = settingsCard->addChild<ComboRow>(tr("Default paper size"));
        {
            std::vector<RowComboBox::Item> items;
            for (const auto& size : PrinterManager::supportedPaperSizes())
                items.push_back({paperSizeLabel(size), {}});
            m_paperSizeRow->control()->setItems(std::move(items));
        }
        m_paperSizeRow->control()->onActivated = [this](int index) {
            const auto sizes = PrinterManager::supportedPaperSizes();
            if (index >= 0 && static_cast<size_t>(index) < sizes.size())
                m_manager.setDefaultPaperSize(sizes[static_cast<size_t>(index)]);
        };

        // Printers & Scanners list card
        m_devicesCard = content()->addChild<Card>(Card::Style::List);

        // Bottom action bar: "Add Printer, Scanner, or Fax..."
        auto* actionRow = content()->addChild<RowLayout>();
        actionRow->setSpacing(12);

        auto* addButton = actionRow->addChild<StandardButton>(tr("Add Printer, Scanner, or Fax"));
        addButton->onClicked = [this] { openAddPrinterDialog(); };

        m_subscription = m_manager.changed.connect([this] { rebuild(); });
        refreshAsync();
    }

    ~PrintersPage() override
    {
        *m_alive = false;
    }

private:
    void refreshAsync()
    {
        if (m_refreshing.exchange(true))
            return;
        auto alive = m_alive;
        auto* loop = cutefish::base::EventLoop::current();
        std::thread([this, alive, loop] {
            PrinterManager temp;
            temp.refresh();
            if (!*alive)
                return;
            auto printers = temp.printers();
            auto scanners = temp.scanners();
            auto defPrinter = temp.defaultPrinter();
            auto defPaper = temp.defaultPaperSize();
            if (loop) {
                loop->post([this, alive, printers = std::move(printers), scanners = std::move(scanners),
                            defPrinter = std::move(defPrinter), defPaper = std::move(defPaper)] {
                    m_refreshing = false;
                    if (!*alive)
                        return;
                    m_manager.applySnapshot(printers, scanners, defPrinter, defPaper);
                });
            }
        }).detach();
    }
    void rebuild()
    {
        const auto& printers = m_manager.printers();
        const auto& scanners = m_manager.scanners();

        // Update Default printer combo
        {
            std::vector<RowComboBox::Item> items;
            items.push_back({tr("Last Printer Used"), {}});
            int currentIdx = 0;
            for (size_t i = 0; i < printers.size(); ++i) {
                items.push_back({printers[i].name, {}});
                if (!m_manager.defaultPrinter().empty() && printers[i].name == m_manager.defaultPrinter())
                    currentIdx = static_cast<int>(i + 1);
            }
            m_defaultPrinterRow->control()->setItems(std::move(items));
            m_defaultPrinterRow->control()->setCurrentIndex(currentIdx);
        }

        // Update Default paper size combo
        {
            const auto sizes = PrinterManager::supportedPaperSizes();
            int sizeIdx = 0;
            for (size_t i = 0; i < sizes.size(); ++i) {
                if (sizes[i] == m_manager.defaultPaperSize()) {
                    sizeIdx = static_cast<int>(i);
                    break;
                }
            }
            m_paperSizeRow->control()->setCurrentIndex(sizeIdx);
        }

        // Rebuild devices list card
        while (!m_devicesCard->children().empty())
            m_devicesCard->takeChild(m_devicesCard->children().back().get());

        if (printers.empty() && scanners.empty()) {
            auto* emptyRow = m_devicesCard->addChild<ListRow>(tr("No Printers"));
            emptyRow->setEnabled(false);
            m_deviceRows.push_back(emptyRow);
            return;
        }

        for (const auto& printer : printers) {
            std::string title = printer.name;
            if (printer.isDefault)
                title += std::string(" (") + tr("Default") + ")";
            title += " — " + stateLabel(printer.state);

            auto* row = m_devicesCard->addChild<ListRow>(title);
            if (!printer.iconPath.empty()) {
                auto* pic = row->setLeading<Picture>(printer.iconPath);
                pic->setLayoutHints({.preferredWidth = 24, .preferredHeight = 24});
                pic->setCornerRadius(4);
            } else {
                row->setLeading<RowIcon>("printer.svg", Color::rgb(0x418CFF));
            }

            const size_t jobCount = m_manager.printJobs(printer.name).size();
            const std::string queueLabel = tr("Queue") + std::string(" (") + std::to_string(jobCount) + ")";
            const double queueWidth = 28.0 + static_cast<double>(queueLabel.size()) * 7.5;
            auto* queueBtn = row->addContent<StandardButton>(queueLabel);
            queueBtn->setLayoutHints({.fillWidth = false, .preferredWidth = queueWidth});
            queueBtn->onClicked = [this, printer] { openPrintQueueDialog(printer); };

            auto* infoBtn = row->addContent<IconButton>("info", 20);
            infoBtn->setColor(Theme::current().highlight);
            infoBtn->onClicked = [this, printer] { openPrinterDetailsDialog(printer); };

            row->onClicked = [this, printer] { openPrinterDetailsDialog(printer); };
            m_deviceRows.push_back(row);
        }

        for (const auto& scanner : scanners) {
            const std::string title =
                (scanner.model.empty() ? scanner.deviceName : scanner.model) + " — " + tr("Scanner");
            auto* row = m_devicesCard->addChild<ListRow>(title);
            row->onClicked = [this, scanner] { openScanDialog(scanner); };
            m_deviceRows.push_back(row);
        }
    }

    void openAddPrinterDialog()
    {
        m_activeDialog = std::make_unique<FormDialog>(m_window, tr("Add Printer"), 540);
        auto* col = m_activeDialog->content();

        // Top mode tabs: Default | IP | Windows
        auto* tabRow = col->addChild<RowLayout>();
        tabRow->setSpacing(12);
        auto* defaultTabBtn = tabRow->addChild<StandardButton>(tr("Default"));
        auto* ipTabBtn = tabRow->addChild<StandardButton>(tr("IP"));
        auto* windowsTabBtn = tabRow->addChild<StandardButton>(tr("Windows"));

        // Search field (macOS style)
        auto* searchField = col->addChild<SearchField>();
        searchField->setPlaceholder(tr("Search"));

        // Discovered devices card with Name | Kind header (shown in Default mode)
        auto* devicesCard = col->addChild<Card>(Card::Style::List);
        auto* headerRow = devicesCard->addChild<ListRow>(tr("Name                    Kind"));
        headerRow->setEnabled(false);
        auto* scanningRow = devicesCard->addChild<ListRow>(tr("Searching for printers and scanners..."));
        scanningRow->setEnabled(false);

        // Bottom form fields: Name, Location, URI, Use (Driver)
        col->addChild<Label>(tr("Name:"));
        auto* nameField = col->addChild<TextField>();
        nameField->setLayoutHints({.fillWidth = true});

        col->addChild<Label>(tr("Location:"));
        auto* locationField = col->addChild<TextField>();
        locationField->setLayoutHints({.fillWidth = true});

        auto* uriLabel = col->addChild<Label>(tr("Address / URI:"));
        auto* uriField = col->addChild<TextField>();
        uriField->setLayoutHints({.fillWidth = true});

        auto* useCard = col->addChild<Card>(Card::Style::List);
        auto* useRow = useCard->addChild<ComboRow>(tr("Use"));
        const std::vector<std::pair<std::string, std::string>> driverOptions = {
            {tr("IPP Everywhere (Driverless)"), "everywhere"},
            {tr("Generic PostScript Printer"), "drv:///sample.drv/generic.ppd"},
            {tr("Generic PCL Laser Printer"), "drv:///sample.drv/laserjet.ppd"},
            {tr("Raw Queue"), "raw"},
        };
        {
            std::vector<RowComboBox::Item> items;
            for (const auto& opt : driverOptions)
                items.push_back({opt.first, {}});
            useRow->control()->setItems(std::move(items));
            useRow->control()->setCurrentIndex(0);
        }
        auto selectedModel = std::make_shared<std::string>("everywhere");
        useRow->control()->onActivated = [selectedModel, driverOptions](int index) {
            if (index >= 0 && static_cast<size_t>(index) < driverOptions.size())
                *selectedModel = driverOptions[static_cast<size_t>(index)].second;
        };

        auto* errorLabel = col->addChild<Label>();
        errorLabel->setColor(Color::rgb(0xFF453A));

        auto setTab = [devicesCard, searchField, uriLabel, uriField](int tab) {
            devicesCard->setVisible(tab == 0);
            searchField->setVisible(tab == 0);
            if (tab == 1) {
                uriLabel->setText(tr("Address (ipp://, ipps://, socket://, lpd://):"));
                if (uriField->text().empty())
                    uriField->setText("ipp://");
            } else if (tab == 2) {
                uriLabel->setText(tr("Windows SMB URI (smb://host/printer):"));
                if (uriField->text().empty() || uriField->text() == "ipp://")
                    uriField->setText("smb://");
            } else {
                uriLabel->setText(tr("URI:"));
            }
        };
        defaultTabBtn->onClicked = [setTab] { setTab(0); };
        ipTabBtn->onClicked = [setTab] { setTab(1); };
        windowsTabBtn->onClicked = [setTab] { setTab(2); };
        setTab(0);

        auto* buttons = m_activeDialog->addButtonRow();
        auto* cancelBtn = buttons->addChild<StandardButton>(tr("Cancel"));
        cancelBtn->onClicked = [this] { m_activeDialog->close(); };

        auto* addBtn = buttons->addChild<StandardButton>(tr("Add"));
        addBtn->onClicked = [this, nameField, uriField, locationField, selectedModel, errorLabel] {
            const std::string name = nameField->text();
            const std::string uri = uriField->text();
            if (name.empty() || uri.empty()) {
                errorLabel->setText(tr("Name and URI are required."));
                return;
            }
            if (!m_manager.addPrinter(name, uri, *selectedModel, locationField->text())) {
                errorLabel->setText(m_manager.lastError().empty() ? tr("Failed to add printer.") : m_manager.lastError());
                return;
            }
            m_activeDialog->close();
        };

        m_activeDialog->show();

        // Discover printers & scanners in background so dialog opens instantly
        auto alive = m_alive;
        auto* loop = cutefish::base::EventLoop::current();
        std::thread([this, alive, loop, devicesCard, searchField, nameField, uriField] {
            PrinterManager temp;
            temp.discoverDevices();
            if (!*alive || !m_activeDialog || !m_activeDialog->isOpen())
                return;
            auto devices = temp.discoveredDevices();
            if (loop) {
                loop->post([alive, devices = std::move(devices), devicesCard, searchField, nameField, uriField, this] {
                    if (!*alive || !m_activeDialog || !m_activeDialog->isOpen())
                        return;

                    auto populate = [devices, devicesCard, nameField, uriField](const std::string& filter) {
                        while (!devicesCard->children().empty())
                            devicesCard->takeChild(devicesCard->children().back().get());

                        int shown = 0;
                        for (const auto& dev : devices) {
                            std::string display = dev.name.empty() ? dev.uri : dev.name;
                            // Trim whitespace/newlines and keep single-line concise label
                            for (char& ch : display) {
                                if (ch == '\n' || ch == '\r')
                                    ch = ' ';
                            }
                            const auto first = display.find_first_not_of(" \t");
                            if (first == std::string::npos)
                                continue;
                            display = display.substr(first);
                            if (display.size() > 56)
                                display = display.substr(0, 53) + "...";

                            if (!filter.empty() &&
                                display.find(filter) == std::string::npos &&
                                dev.deviceClass.find(filter) == std::string::npos) {
                                continue;
                            }

                            const std::string label = display + "  (" + dev.deviceClass + ")";
                            auto* row = devicesCard->addChild<ListRow>(label);
                            if (!dev.iconPath.empty()) {
                                auto* pic = row->setLeading<Picture>(dev.iconPath);
                                pic->setLayoutHints({.preferredWidth = 24, .preferredHeight = 24});
                                pic->setCornerRadius(4);
                            } else {
                                const Color tint = (dev.deviceClass == "scanner")
                                    ? Color::rgb(0x34B4A7)
                                    : Color::rgb(0x418CFF);
                                row->setLeading<RowIcon>("printer.svg", tint);
                            }
                            row->onClicked = [dev, nameField, uriField] {
                                uriField->setText(dev.uri);
                                if (nameField->text().empty())
                                    nameField->setText(dev.name.empty() ? "Printer" : dev.name);
                            };
                            ++shown;
                        }

                        if (shown == 0) {
                            auto* empty = devicesCard->addChild<ListRow>(tr("No printers found. Use IP or Windows tab."));
                            empty->setEnabled(false);
                        }
                    };

                    populate({});
                    searchField->onTextChanged = [populate, searchField] {
                        populate(searchField->text());
                    };
                });
            }
        }).detach();
    }

    void openPrintQueueDialog(const PrinterInfo& printer)
    {
        m_activeDialog = std::make_unique<FormDialog>(m_window, printer.name + " — " + tr("Print Queue"), 500);
        auto* col = m_activeDialog->content();

        auto* jobsCard = col->addChild<Card>(Card::Style::List);
        auto* errorLabel = col->addChild<Label>();
        errorLabel->setColor(Color::rgb(0xFF453A));

        auto populateJobs = std::make_shared<std::function<void()>>();
        *populateJobs = [this, printer, jobsCard, errorLabel, populateJobs] {
            while (!jobsCard->children().empty())
                jobsCard->takeChild(jobsCard->children().back().get());

            const auto jobs = m_manager.printJobs(printer.name);
            if (jobs.empty()) {
                auto* empty = jobsCard->addChild<ListRow>(tr("No queued print jobs."));
                empty->setEnabled(false);
                return;
            }
            for (const auto& job : jobs) {
                const std::string label = job.id + "  •  " + job.user + "  (" + job.size + " B)";
                auto* row = jobsCard->addChild<ListRow>(label);
                auto* cancelBtn = row->addContent<StandardButton>(tr("Cancel"));
                cancelBtn->onClicked = [this, job, errorLabel, populateJobs] {
                    if (m_manager.cancelJob(job.id))
                        (*populateJobs)();
                    else
                        errorLabel->setText(m_manager.lastError());
                };
            }
        };
        (*populateJobs)();

        auto* buttons = m_activeDialog->addButtonRow();
        auto* refreshBtn = buttons->addChild<StandardButton>(tr("Refresh"));
        refreshBtn->onClicked = [populateJobs] { (*populateJobs)(); };

        auto* pauseBtn = buttons->addChild<StandardButton>(
            printer.acceptingJobs ? tr("Pause Printer") : tr("Resume Printer"));
        pauseBtn->onClicked = [this, printer, errorLabel] {
            if (m_manager.setPrinterEnabled(printer.name, !printer.acceptingJobs))
                m_activeDialog->close();
            else
                errorLabel->setText(m_manager.lastError());
        };

        auto* cancelAllBtn = buttons->addChild<StandardButton>(tr("Cancel All"));
        cancelAllBtn->onClicked = [this, printer, errorLabel, populateJobs] {
            if (m_manager.cancelAllJobs(printer.name))
                (*populateJobs)();
            else
                errorLabel->setText(m_manager.lastError());
        };

        auto* doneBtn = buttons->addChild<StandardButton>(tr("Done"));
        doneBtn->onClicked = [this] { m_activeDialog->close(); };

        m_activeDialog->show();
    }

    void openPrinterDetailsDialog(const PrinterInfo& printer)
    {
        m_activeDialog = std::make_unique<FormDialog>(m_window, printer.name, 480);
        auto* col = m_activeDialog->content();

        // Top summary card: Printer name & status
        auto* headerCard = col->addChild<Card>(Card::Style::List);
        headerCard->addChild<ListRow>(printer.name + " — " + stateLabel(printer.state));

        auto* quickRow = col->addChild<RowLayout>();
        quickRow->setSpacing(8);
        auto* testBtn = quickRow->addChild<StandardButton>(tr("Print Test Page"));
        auto* toggleBtn = quickRow->addChild<StandardButton>(
            printer.acceptingJobs ? tr("Pause Printing") : tr("Resume Printing"));

        // Info card: Name, Location, URI, Queued jobs
        auto* infoCard = col->addChild<Card>(Card::Style::List);
        infoCard->addChild<ListRow>(tr("Name: ") + printer.name);
        infoCard->addChild<ListRow>(tr("Location: ") + (printer.location.empty() ? tr("None") : printer.location));
        if (!printer.uri.empty())
            infoCard->addChild<ListRow>(tr("URI: ") + printer.uri);

        const auto jobs = m_manager.printJobs(printer.name);
        infoCard->addChild<ListRow>(tr("Queued jobs: ") + std::to_string(jobs.size()));

        auto* errorLabel = col->addChild<Label>();
        errorLabel->setColor(Color::rgb(0xFF453A));

        testBtn->onClicked = [this, printer, errorLabel] {
            if (!m_manager.printTestPage(printer.name))
                errorLabel->setText(m_manager.lastError());
        };
        toggleBtn->onClicked = [this, printer, errorLabel] {
            if (m_manager.setPrinterEnabled(printer.name, !printer.acceptingJobs))
                m_activeDialog->close();
            else
                errorLabel->setText(m_manager.lastError());
        };

        auto* buttons = m_activeDialog->addButtonRow();
        auto* removeBtn = buttons->addChild<StandardButton>(tr("Remove Printer"));
        removeBtn->onClicked = [this, printer, errorLabel] {
            if (m_manager.removePrinter(printer.name))
                m_activeDialog->close();
            else
                errorLabel->setText(m_manager.lastError());
        };

        auto* defaultBtn = buttons->addChild<StandardButton>(tr("Set Default Printer"));
        defaultBtn->onClicked = [this, printer, errorLabel] {
            if (m_manager.setDefaultPrinter(printer.name))
                m_activeDialog->close();
            else
                errorLabel->setText(m_manager.lastError());
        };

        if (!jobs.empty()) {
            auto* cancelBtn = buttons->addChild<StandardButton>(tr("Cancel Jobs"));
            cancelBtn->onClicked = [this, printer, errorLabel] {
                if (m_manager.cancelAllJobs(printer.name))
                    m_activeDialog->close();
                else
                    errorLabel->setText(m_manager.lastError());
            };
        }

        auto* doneBtn = buttons->addChild<StandardButton>(tr("Done"));
        doneBtn->onClicked = [this] { m_activeDialog->close(); };

        m_activeDialog->show();
    }

    void openScanDialog(const ScannerInfo& scanner)
    {
        m_activeDialog = std::make_unique<FormDialog>(
            m_window, scanner.model.empty() ? scanner.deviceName : scanner.model, 460);
        auto* col = m_activeDialog->content();

        col->addChild<Label>(tr("Save scanned image to:"));
        auto* pathField = col->addChild<TextField>();
        const char* home = std::getenv("HOME");
        const std::string baseDir = home ? std::string(home) + "/Pictures" : "/tmp";
        pathField->setText(baseDir + "/scan_" + std::to_string(std::time(nullptr)) + ".png");

        auto* errorLabel = col->addChild<Label>();
        errorLabel->setColor(Color::rgb(0xFF453A));

        auto* buttons = m_activeDialog->addButtonRow();
        auto* cancelBtn = buttons->addChild<StandardButton>(tr("Cancel"));
        cancelBtn->onClicked = [this] { m_activeDialog->close(); };

        auto* scanBtn = buttons->addChild<StandardButton>(tr("Scan"));
        scanBtn->onClicked = [this, scanner, pathField, errorLabel] {
            if (!m_manager.scanToFile(scanner.deviceName, pathField->text())) {
                errorLabel->setText(m_manager.lastError().empty() ? tr("Scan failed.") : m_manager.lastError());
                return;
            }
            m_activeDialog->close();
        };

        m_activeDialog->show();
    }

    SettingsWindow& m_window;
    std::shared_ptr<std::atomic<bool>> m_alive = std::make_shared<std::atomic<bool>>(true);
    std::atomic<bool> m_refreshing{false};
    PrinterManager m_manager;
    cutefish::base::Subscription m_subscription;
    ComboRow* m_defaultPrinterRow = nullptr;
    ComboRow* m_paperSizeRow = nullptr;
    Card* m_devicesCard = nullptr;
    std::vector<View*> m_deviceRows;
    std::unique_ptr<FormDialog> m_activeDialog;
};

} // namespace

static const PageRegistration registration("printers", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<PrintersPage>(window);
});

} // namespace settings
