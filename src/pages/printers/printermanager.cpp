// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/printers/printermanager.h"

#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace settings {

namespace {

struct CommandResult
{
    int exitCode = -1;
    std::string stdoutText;
    std::string stderrText;
};

std::string readFd(int fd)
{
    std::string out;
    char buf[4096];
    for (;;) {
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n > 0) {
            out.append(buf, static_cast<size_t>(n));
        } else if (n == -1 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    return out;
}

CommandResult runCommand(const std::vector<std::string>& args)
{
    CommandResult res;
    if (args.empty())
        return res;

    int outPipe[2] = {-1, -1};
    int errPipe[2] = {-1, -1};
    if (::pipe(outPipe) != 0 || ::pipe(errPipe) != 0) {
        if (outPipe[0] != -1) {
            ::close(outPipe[0]);
            ::close(outPipe[1]);
        }
        return res;
    }

    const pid_t pid = ::fork();
    if (pid == -1) {
        ::close(outPipe[0]);
        ::close(outPipe[1]);
        ::close(errPipe[0]);
        ::close(errPipe[1]);
        return res;
    }

    if (pid == 0) {
        ::dup2(outPipe[1], STDOUT_FILENO);
        ::dup2(errPipe[1], STDERR_FILENO);
        ::close(outPipe[0]);
        ::close(outPipe[1]);
        ::close(errPipe[0]);
        ::close(errPipe[1]);

        ::setenv("LC_ALL", "C", 1);

        std::vector<char*> cArgs;
        cArgs.reserve(args.size() + 1);
        for (const auto& arg : args)
            cArgs.push_back(const_cast<char*>(arg.c_str()));
        cArgs.push_back(nullptr);

        ::execvp(cArgs[0], cArgs.data());
        ::_exit(127);
    }

    ::close(outPipe[1]);
    ::close(errPipe[1]);

    res.stdoutText = readFd(outPipe[0]);
    res.stderrText = readFd(errPipe[0]);

    ::close(outPipe[0]);
    ::close(errPipe[0]);

    int status = 0;
    while (::waitpid(pid, &status, 0) == -1 && errno == EINTR) {
    }
    if (WIFEXITED(status))
        res.exitCode = WEXITSTATUS(status);

    return res;
}

bool commandExists(const std::string& name)
{
    const CommandResult res = runCommand({"which", name});
    return res.exitCode == 0;
}

std::string trim(const std::string& s)
{
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::vector<std::string> splitLines(const std::string& text)
{
    std::vector<std::string> lines;
    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        lines.push_back(line);
    }
    return lines;
}

std::string resolveAdminCommand(const std::string& name)
{
    if (commandExists(name))
        return name;
    const std::string sbinPath = "/usr/sbin/" + name;
    if (::access(sbinPath.c_str(), X_OK) == 0)
        return sbinPath;
    return name;
}

CommandResult runPrivileged(const std::vector<std::string>& args)
{
    CommandResult res = runCommand(args);
    if (res.exitCode == 0)
        return res;
    if (commandExists("pkexec")) {
        std::vector<std::string> pkArgs;
        pkArgs.reserve(args.size() + 1);
        pkArgs.push_back("pkexec");
        pkArgs.insert(pkArgs.end(), args.begin(), args.end());
        return runCommand(pkArgs);
    }
    return res;
}

std::string sanitizeFilename(const std::string& s)
{
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('_');
        }
    }
    return out.empty() ? "printer" : out;
}

std::string printerIconCachePath(const std::string& name)
{
    const char* xdgCache = std::getenv("XDG_CACHE_HOME");
    const char* home = std::getenv("HOME");
    std::string base = xdgCache && *xdgCache ? std::string(xdgCache)
        : (home && *home ? std::string(home) + "/.cache" : "/tmp");
    std::string dir = base + "/cutefish-settings/printers";
    ::mkdir((base + "/cutefish-settings").c_str(), 0755);
    ::mkdir(dir.c_str(), 0755);
    return dir + "/" + sanitizeFilename(name) + ".png";
}

bool isValidPngFile(const std::string& path)
{
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    unsigned char sig[8] = {};
    const size_t n = std::fread(sig, 1, 8, f);
    std::fclose(f);
    return n == 8 && sig[0] == 0x89 && sig[1] == 'P' && sig[2] == 'N' && sig[3] == 'G';
}

std::string fetchPrinterIcon(const std::string& name, const std::string& uri)
{
    const std::string cachePath = printerIconCachePath(name);
    if (isValidPngFile(cachePath))
        return cachePath;

    if (uri.empty() || uri.rfind("ipp://localhost", 0) == 0)
        return {};

    // Query IPP printer-icons via ipptool if available
    if (commandExists("ipptool") && commandExists("curl") &&
        (uri.rfind("ipp://", 0) == 0 || uri.rfind("ipps://", 0) == 0)) {
        const CommandResult ippRes = runCommand({"ipptool", "-t", uri, "/usr/share/cups/ipptool/get-printer-attributes.test"});
        if (ippRes.exitCode == 0) {
            const auto pos = ippRes.stdoutText.find("printer-icons");
            if (pos != std::string::npos) {
                const auto httpPos = ippRes.stdoutText.find("http", pos);
                if (httpPos != std::string::npos) {
                    const auto endPos = ippRes.stdoutText.find_first_of(" \t\r\n,", httpPos);
                    const std::string iconUrl = ippRes.stdoutText.substr(httpPos, endPos - httpPos);
                    const CommandResult dl = runCommand({"curl", "-skL", "--max-time", "3", "-o", cachePath, iconUrl});
                    if (dl.exitCode == 0 && isValidPngFile(cachePath))
                        return cachePath;
                    ::unlink(cachePath.c_str());
                }
            }
        }
    }
    return {};
}

} // namespace

PrinterManager::PrinterManager()
{
    m_cupsAvailable = commandExists("lpstat");
    m_saneAvailable = commandExists("scanimage");
}

void PrinterManager::refresh()
{
    m_printers.clear();
    m_scanners.clear();
    m_defaultPrinter.clear();

    if (m_cupsAvailable) {
        const CommandResult defRes = runCommand({"lpstat", "-d"});
        if (defRes.exitCode == 0) {
            const auto pos = defRes.stdoutText.find(':');
            if (pos != std::string::npos)
                m_defaultPrinter = trim(defRes.stdoutText.substr(pos + 1));
        }

        const CommandResult pRes = runCommand({"lpstat", "-p"});
        const CommandResult vRes = runCommand({"lpstat", "-v"});
        if (pRes.exitCode == 0 || vRes.exitCode == 0) {
            m_printers = parseLpstatPrinters(pRes.stdoutText, vRes.stdoutText, m_defaultPrinter);
            for (auto& p : m_printers)
                p.iconPath = fetchPrinterIcon(p.name, p.uri);
        }

        const CommandResult optRes = runCommand({"lpoptions"});
        if (optRes.exitCode == 0) {
            const auto pos = optRes.stdoutText.find("media=");
            if (pos != std::string::npos) {
                const size_t start = pos + 6;
                const size_t end = optRes.stdoutText.find_first_of(" \t\r\n", start);
                const std::string media = trim(optRes.stdoutText.substr(start, end - start));
                if (!media.empty())
                    m_defaultPaperSize = media;
            }
        }
    }

    changed.emit();
}

void PrinterManager::applySnapshot(std::vector<PrinterInfo> printers,
                                   std::vector<ScannerInfo> scanners,
                                   std::string defaultPrinter,
                                   std::string defaultPaperSize)
{
    m_printers = std::move(printers);
    m_scanners = std::move(scanners);
    m_defaultPrinter = std::move(defaultPrinter);
    if (!defaultPaperSize.empty())
        m_defaultPaperSize = std::move(defaultPaperSize);
    changed.emit();
}

void PrinterManager::discoverDevices()
{
    m_discoveredDevices.clear();
    if (m_cupsAvailable) {
        // 1. Unprivileged discovery via lpstat -l -e (finds real IPP/IPPS/USB/network URIs)
        const CommandResult eRes = runCommand({"lpstat", "-l", "-e"});
        if (eRes.exitCode == 0) {
            for (const auto& line : splitLines(eRes.stdoutText)) {
                std::istringstream iss(line);
                std::string name, kind, driver, uri;
                if (!(iss >> name >> kind >> driver >> uri))
                    continue;
                if (uri.empty() || uri == "none" || uri.rfind("ipp://localhost/printers/", 0) == 0)
                    continue;
                DiscoveredDevice dev;
                dev.deviceClass = kind;
                dev.name = name;
                dev.uri = uri;
                dev.iconPath = fetchPrinterIcon(name, uri);
                m_discoveredDevices.push_back(std::move(dev));
            }
        }

        // 2. Also try lpinfo -v (in /usr/sbin on Debian/Ubuntu) if permitted
        const std::string lpinfoBin = commandExists("lpinfo") ? "lpinfo"
            : (::access("/usr/sbin/lpinfo", X_OK) == 0 ? "/usr/sbin/lpinfo" : "");
        if (!lpinfoBin.empty()) {
            const CommandResult res = runCommand({lpinfoBin, "-v"});
            if (res.exitCode == 0) {
                auto extra = parseLpinfoDevices(res.stdoutText);
                m_discoveredDevices.insert(m_discoveredDevices.end(),
                                           std::make_move_iterator(extra.begin()),
                                           std::make_move_iterator(extra.end()));
            }
        }
    }
    if (m_saneAvailable) {
        const CommandResult sRes = runCommand({"scanimage", "-L"});
        if (sRes.exitCode == 0) {
            m_scanners = parseScanimageOutput(sRes.stdoutText);
            for (const auto& s : m_scanners) {
                DiscoveredDevice dev;
                dev.deviceClass = "scanner";
                dev.name = s.model.empty() ? s.deviceName : s.model;
                dev.uri = s.deviceName;
                m_discoveredDevices.push_back(std::move(dev));
            }
            changed.emit();
        }
    }
    discoveredChanged.emit();
}

bool PrinterManager::setDefaultPrinter(const std::string& name)
{
    if (!m_cupsAvailable) {
        m_lastError = "CUPS is not available.";
        return false;
    }

    CommandResult res;
    if (name.empty()) {
        // "Last Printer Used" -> clear user default via lpoptions -x or lpadmin
        res = runCommand({"lpoptions", "-x", "printer"});
        m_defaultPrinter.clear();
        refresh();
        return true;
    }

    res = runCommand({"lpoptions", "-d", name});
    if (res.exitCode != 0)
        res = runPrivileged({resolveAdminCommand("lpadmin"), "-d", name});

    if (res.exitCode != 0) {
        m_lastError = trim(res.stderrText.empty() ? res.stdoutText : res.stderrText);
        return false;
    }
    m_defaultPrinter = name;
    refresh();
    return true;
}

bool PrinterManager::setDefaultPaperSize(const std::string& paperSize)
{
    if (!m_cupsAvailable) {
        m_lastError = "CUPS is not available.";
        return false;
    }

    bool ok = true;
    if (!m_defaultPrinter.empty()) {
        const CommandResult res = runCommand({"lpoptions", "-p", m_defaultPrinter, "-o", "media=" + paperSize});
        ok = (res.exitCode == 0);
    } else if (!m_printers.empty()) {
        for (const auto& p : m_printers) {
            runCommand({"lpoptions", "-p", p.name, "-o", "media=" + paperSize});
        }
    }

    m_defaultPaperSize = paperSize;
    changed.emit();
    return ok;
}

std::vector<std::string> PrinterManager::supportedPaperSizes()
{
    return {"Letter", "A4", "Legal", "A5", "B5", "Executive", "Tabloid"};
}

bool PrinterManager::addPrinter(const std::string& name,
                                const std::string& uri,
                                const std::string& model,
                                const std::string& location)
{
    if (!m_cupsAvailable) {
        m_lastError = "CUPS is not available.";
        return false;
    }

    std::vector<std::string> args = {resolveAdminCommand("lpadmin"), "-p", name, "-E", "-v", uri};
    if (!model.empty()) {
        args.push_back("-m");
        args.push_back(model);
    }
    if (!location.empty()) {
        args.push_back("-L");
        args.push_back(location);
    }

    CommandResult res = runPrivileged(args);
    if (res.exitCode != 0 && model == "everywhere") {
        // Some printers/temporary CUPS URIs don't support IPP Everywhere PPD generation;
        // retry without -m so CUPS configures the queue directly.
        std::vector<std::string> fallbackArgs = {resolveAdminCommand("lpadmin"), "-p", name, "-E", "-v", uri};
        if (!location.empty()) {
            fallbackArgs.push_back("-L");
            fallbackArgs.push_back(location);
        }
        res = runPrivileged(fallbackArgs);
    }
    if (res.exitCode != 0) {
        m_lastError = trim(res.stderrText.empty() ? res.stdoutText : res.stderrText);
        return false;
    }
    refresh();
    return true;
}

bool PrinterManager::removePrinter(const std::string& name)
{
    if (!m_cupsAvailable)
        return false;

    const CommandResult res = runPrivileged({resolveAdminCommand("lpadmin"), "-x", name});
    if (res.exitCode != 0) {
        m_lastError = trim(res.stderrText.empty() ? res.stdoutText : res.stderrText);
        return false;
    }
    refresh();
    return true;
}

bool PrinterManager::setPrinterEnabled(const std::string& name, bool enabled)
{
    if (!m_cupsAvailable)
        return false;

    const std::string cmd = resolveAdminCommand(enabled ? "cupsenable" : "cupsdisable");
    const CommandResult res = runPrivileged({cmd, name});
    if (res.exitCode != 0) {
        m_lastError = trim(res.stderrText.empty() ? res.stdoutText : res.stderrText);
        return false;
    }
    refresh();
    return true;
}

bool PrinterManager::printTestPage(const std::string& name)
{
    if (!m_cupsAvailable)
        return false;

    const std::string testPage = "/usr/share/cups/data/testprint";
    CommandResult res;
    if (::access(testPage.c_str(), R_OK) == 0) {
        res = runCommand({"lp", "-d", name, testPage});
    } else {
        // Fallback: print a minimal text test page via lp
        FILE* pipe = ::popen(("lp -d " + name + " 2>&1").c_str(), "w");
        if (pipe) {
            std::fprintf(pipe, "Cutefish OS - Printer Test Page\nPrinter: %s\n", name.c_str());
            const int status = ::pclose(pipe);
            res.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        }
    }

    if (res.exitCode != 0) {
        m_lastError = trim(res.stderrText.empty() ? res.stdoutText : res.stderrText);
        return false;
    }
    refresh();
    return true;
}

std::vector<PrintJobInfo> PrinterManager::printJobs(const std::string& printerName) const
{
    if (!m_cupsAvailable)
        return {};

    const CommandResult res = printerName.empty()
        ? runCommand({"lpstat", "-o"})
        : runCommand({"lpstat", "-o", printerName});
    if (res.exitCode != 0)
        return {};
    return parseLpstatJobs(res.stdoutText);
}

bool PrinterManager::cancelJob(const std::string& jobId)
{
    if (!m_cupsAvailable)
        return false;

    const CommandResult res = runCommand({"cancel", jobId});
    if (res.exitCode != 0) {
        m_lastError = trim(res.stderrText.empty() ? res.stdoutText : res.stderrText);
        return false;
    }
    refresh();
    return true;
}

bool PrinterManager::cancelAllJobs(const std::string& printerName)
{
    if (!m_cupsAvailable)
        return false;

    const CommandResult res = runCommand({"cancel", "-a", printerName});
    if (res.exitCode != 0) {
        m_lastError = trim(res.stderrText.empty() ? res.stdoutText : res.stderrText);
        return false;
    }
    refresh();
    return true;
}

bool PrinterManager::scanToFile(const std::string& deviceName,
                                const std::string& outputPath,
                                const std::string& format,
                                int resolutionDpi)
{
    if (!m_saneAvailable) {
        m_lastError = "SANE (scanimage) is not available.";
        return false;
    }

    const CommandResult res = runCommand({
        "scanimage",
        "-d", deviceName,
        "--format=" + format,
        "--resolution", std::to_string(resolutionDpi),
        "-o", outputPath
    });
    if (res.exitCode != 0) {
        m_lastError = trim(res.stderrText.empty() ? res.stdoutText : res.stderrText);
        return false;
    }
    return true;
}

std::vector<PrinterInfo> PrinterManager::parseLpstatPrinters(const std::string& lpstatOutput,
                                                             const std::string& lpstatVOutput,
                                                             const std::string& defaultPrinterName)
{
    std::vector<PrinterInfo> printers;

    auto findOrCreate = [&printers, &defaultPrinterName](const std::string& name) -> PrinterInfo& {
        for (auto& p : printers) {
            if (p.name == name)
                return p;
        }
        PrinterInfo info;
        info.name = name;
        info.state = "unknown";
        info.isDefault = (!defaultPrinterName.empty() && name == defaultPrinterName);
        printers.push_back(std::move(info));
        return printers.back();
    };

    for (const auto& line : splitLines(lpstatOutput)) {
        // Format: "printer <name> is idle.  enabled since ..."
        // or "printer <name> now printing <job>.  enabled since ..."
        // or "printer <name> disabled since ..."
        if (line.rfind("printer ", 0) != 0)
            continue;
        std::istringstream iss(line);
        std::string kw, name;
        iss >> kw >> name;
        if (name.empty())
            continue;

        PrinterInfo& p = findOrCreate(name);
        if (line.find("is idle") != std::string::npos) {
            p.state = "idle";
            p.acceptingJobs = true;
        } else if (line.find("now printing") != std::string::npos) {
            p.state = "printing";
            p.acceptingJobs = true;
        } else if (line.find("disabled") != std::string::npos) {
            p.state = "paused";
            p.acceptingJobs = false;
        }
    }

    for (const auto& line : splitLines(lpstatVOutput)) {
        // Format: "device for <name>: <uri>"
        if (line.rfind("device for ", 0) != 0)
            continue;
        const size_t colon = line.find(':');
        if (colon == std::string::npos)
            continue;
        const std::string name = trim(line.substr(11, colon - 11));
        const std::string uri = trim(line.substr(colon + 1));
        if (name.empty())
            continue;
        PrinterInfo& p = findOrCreate(name);
        p.uri = uri;
    }

    return printers;
}

std::vector<DiscoveredDevice> PrinterManager::parseLpinfoDevices(const std::string& lpinfoOutput)
{
    std::vector<DiscoveredDevice> devices;
    for (const auto& line : splitLines(lpinfoOutput)) {
        // Format: "<class> <uri>"
        const auto trimmed = trim(line);
        if (trimmed.empty())
            continue;
        const size_t space = trimmed.find_first_of(" \t");
        if (space == std::string::npos)
            continue;
        DiscoveredDevice dev;
        dev.deviceClass = trim(trimmed.substr(0, space));
        dev.uri = trim(trimmed.substr(space + 1));
        // Skip generic backend placeholders without a host/device
        if (dev.uri == "ipp" || dev.uri == "ipps" || dev.uri == "lpd" ||
            dev.uri == "socket" || dev.uri == "http" || dev.uri == "https" ||
            dev.uri == "smb" || dev.uri == "cups-brf:/") {
            continue;
        }
        dev.name = dev.uri;
        devices.push_back(std::move(dev));
    }
    return devices;
}

std::vector<ScannerInfo> PrinterManager::parseScanimageOutput(const std::string& scanimageOutput)
{
    std::vector<ScannerInfo> scanners;
    for (const auto& line : splitLines(scanimageOutput)) {
        // Format: "device `airscan:e0:HP Smart Tank' is a eSCL HP Smart Tank flatbed scanner"
        if (line.rfind("device `", 0) != 0)
            continue;
        const size_t openTick = line.find('`');
        const size_t closeTick = line.find('\'', openTick == std::string::npos ? 0 : openTick + 1);
        if (openTick == std::string::npos || closeTick == std::string::npos || closeTick <= openTick + 1)
            continue;

        ScannerInfo s;
        s.deviceName = line.substr(openTick + 1, closeTick - openTick - 1);
        const size_t isA = line.find("is a ", closeTick);
        if (isA != std::string::npos) {
            s.model = trim(line.substr(isA + 5));
        } else {
            s.model = s.deviceName;
        }
        scanners.push_back(std::move(s));
    }
    return scanners;
}

std::vector<PrintJobInfo> PrinterManager::parseLpstatJobs(const std::string& lpstatOOutput)
{
    std::vector<PrintJobInfo> jobs;
    for (const auto& line : splitLines(lpstatOOutput)) {
        // Format: "<printer>-<jobid> <user> <size> <date...>"
        std::istringstream iss(line);
        PrintJobInfo job;
        if (!(iss >> job.id >> job.user >> job.size))
            continue;
        const size_t dash = job.id.rfind('-');
        if (dash != std::string::npos)
            job.printer = job.id.substr(0, dash);
        job.state = "queued";
        jobs.push_back(std::move(job));
    }
    return jobs;
}

} // namespace settings
