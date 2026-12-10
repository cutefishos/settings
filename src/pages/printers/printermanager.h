// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>
#include <vector>

#include "base/signal.h"

namespace settings {

struct PrinterInfo
{
    std::string name;
    std::string uri;
    std::string location;
    std::string model;
    std::string state; // "idle", "printing", "paused", "unknown"
    std::string stateMessage;
    std::string iconPath;
    bool isDefault = false;
    bool acceptingJobs = true;
};

struct PrintJobInfo
{
    std::string id;
    std::string printer;
    std::string title;
    std::string user;
    std::string size;
    std::string state;
};

struct DiscoveredDevice
{
    std::string uri;
    std::string name;
    std::string deviceClass; // "direct", "network", "scanner"
    std::string info;
    std::string makeAndModel;
    std::string iconPath;
};

struct ScannerInfo
{
    std::string deviceName; // SANE device string, e.g. "airscan:e0:HP..."
    std::string vendor;
    std::string model;
    std::string type;
};

class PrinterManager
{
public:
    PrinterManager();

    void refresh();
    void applySnapshot(std::vector<PrinterInfo> printers,
                       std::vector<ScannerInfo> scanners,
                       std::string defaultPrinter,
                       std::string defaultPaperSize);
    void discoverDevices();

    const std::vector<PrinterInfo>& printers() const { return m_printers; }
    const std::vector<ScannerInfo>& scanners() const { return m_scanners; }
    const std::vector<DiscoveredDevice>& discoveredDevices() const { return m_discoveredDevices; }

    std::string defaultPrinter() const { return m_defaultPrinter; }
    bool setDefaultPrinter(const std::string& name); // empty = "Last Printer Used"

    std::string defaultPaperSize() const { return m_defaultPaperSize; }
    bool setDefaultPaperSize(const std::string& paperSize);

    static std::vector<std::string> supportedPaperSizes();

    bool addPrinter(const std::string& name,
                    const std::string& uri,
                    const std::string& model = "everywhere",
                    const std::string& location = {});
    bool removePrinter(const std::string& name);
    bool setPrinterEnabled(const std::string& name, bool enabled);
    bool printTestPage(const std::string& name);

    std::vector<PrintJobInfo> printJobs(const std::string& printerName) const;
    bool cancelJob(const std::string& jobId);
    bool cancelAllJobs(const std::string& printerName);

    bool scanToFile(const std::string& deviceName,
                    const std::string& outputPath,
                    const std::string& format = "png",
                    int resolutionDpi = 300);

    std::string lastError() const { return m_lastError; }
    bool cupsAvailable() const { return m_cupsAvailable; }
    bool saneAvailable() const { return m_saneAvailable; }

    // Pure parsing helpers (exposed for unit testing)
    static std::vector<PrinterInfo> parseLpstatPrinters(const std::string& lpstatOutput,
                                                        const std::string& lpstatVOutput,
                                                        const std::string& defaultPrinterName);
    static std::vector<DiscoveredDevice> parseLpinfoDevices(const std::string& lpinfoOutput);
    static std::vector<ScannerInfo> parseScanimageOutput(const std::string& scanimageOutput);
    static std::vector<PrintJobInfo> parseLpstatJobs(const std::string& lpstatOOutput);

    cutefish::base::Signal<> changed;
    cutefish::base::Signal<> discoveredChanged;

private:
    std::vector<PrinterInfo> m_printers;
    std::vector<ScannerInfo> m_scanners;
    std::vector<DiscoveredDevice> m_discoveredDevices;
    std::string m_defaultPrinter;
    std::string m_defaultPaperSize = "Letter";
    std::string m_lastError;
    bool m_cupsAvailable = false;
    bool m_saneAvailable = false;
};

} // namespace settings
