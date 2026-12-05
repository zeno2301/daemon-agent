#include "collector/proc_reader.hpp"

#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>

namespace daemon_agent {
namespace {

bool isSpace(char c) {
    return c == ' ' || c == '	' || c == '\r' || c == '\n';
}

bool readFileToString(const std::string& path, std::string& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(file),
               std::istreambuf_iterator<char>());
    return true;
}

// Extracts the next whitespace-separated token, advancing the view.
std::string_view nextToken(std::string_view& sv) {
    while (!sv.empty() && isSpace(sv.front())) {
        sv.remove_prefix(1);
    }
    std::size_t length = 0;
    while (length < sv.size() && !isSpace(sv[length])) {
        ++length;
    }
    std::string_view token = sv.substr(0, length);
    sv.remove_prefix(length);
    return token;
}

std::string_view trim(std::string_view sv) {
    while (!sv.empty() && isSpace(sv.front())) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && isSpace(sv.back())) {
        sv.remove_suffix(1);
    }
    return sv;
}

std::uint64_t parseU64(std::string_view sv) {
    std::uint64_t value = 0;
    for (char c : sv) {
        if (c < '0' || c > '9') {
            break;
        }
        value = value * 10 + static_cast<std::uint64_t>(c - '0');
    }
    return value;
}

double parseDouble(std::string_view sv) {
    std::size_t i = 0;
    bool negative = false;
    if (i < sv.size() && (sv[i] == '-' || sv[i] == '+')) {
        negative = (sv[i] == '-');
        ++i;
    }
    double value = 0.0;
    while (i < sv.size() && sv[i] >= '0' && sv[i] <= '9') {
        value = value * 10.0 + static_cast<double>(sv[i] - '0');
        ++i;
    }
    if (i < sv.size() && sv[i] == '.') {
        ++i;
        double scale = 0.1;
        while (i < sv.size() && sv[i] >= '0' && sv[i] <= '9') {
            value += static_cast<double>(sv[i] - '0') * scale;
            scale *= 0.1;
            ++i;
        }
    }
    return negative ? -value : value;
}

// Extracts the next line (without the trailing newline) from `content`.
std::string_view nextLine(std::string_view& content) {
    std::size_t pos = content.find('\n');
    if (pos == std::string_view::npos) {
        std::string_view line = content;
        content = std::string_view{};
        return line;
    }
    std::string_view line = content.substr(0, pos);
    content.remove_prefix(pos + 1);
    return line;
}

}  // namespace

bool ProcReader::readCpu(CpuMetrics& out, const std::string& path) {
    std::string buffer;
    if (!readFileToString(path, buffer)) {
        return false;
    }

    CpuMetrics metrics;
    std::string_view content(buffer);
    while (!content.empty()) {
        std::string_view line = nextLine(content);
        if (line.size() < 3 || line.substr(0, 3) != "cpu") {
            continue;
        }

        std::string_view rest = line;
        std::string_view name = nextToken(rest);

        CpuTimes times;
        times.user = parseU64(nextToken(rest));
        times.nice = parseU64(nextToken(rest));
        times.system = parseU64(nextToken(rest));
        times.idle = parseU64(nextToken(rest));
        times.iowait = parseU64(nextToken(rest));
        times.irq = parseU64(nextToken(rest));
        times.softirq = parseU64(nextToken(rest));
        times.steal = parseU64(nextToken(rest));

        if (name == "cpu") {
            metrics.aggregate = times;
        } else {
            metrics.cores.push_back(times);
        }
    }

    out = std::move(metrics);
    return true;
}

bool ProcReader::readMemory(MemoryMetrics& out, const std::string& path) {
    std::string buffer;
    if (!readFileToString(path, buffer)) {
        return false;
    }

    MemoryMetrics metrics;
    std::string_view content(buffer);
    while (!content.empty()) {
        std::string_view line = nextLine(content);
        std::size_t colon = line.find(':');
        if (colon == std::string_view::npos) {
            continue;
        }

        std::string_view key = line.substr(0, colon);
        std::string_view rest = line.substr(colon + 1);
        std::uint64_t value = parseU64(nextToken(rest));

        if (key == "MemTotal") {
            metrics.total_kb = value;
        } else if (key == "MemFree") {
            metrics.free_kb = value;
        } else if (key == "MemAvailable") {
            metrics.available_kb = value;
        } else if (key == "Buffers") {
            metrics.buffers_kb = value;
        } else if (key == "Cached") {
            metrics.cached_kb = value;
        } else if (key == "SwapTotal") {
            metrics.swap_total_kb = value;
        } else if (key == "SwapFree") {
            metrics.swap_free_kb = value;
        }
    }

    out = metrics;
    return true;
}

bool ProcReader::readNetwork(NetworkMetrics& out, const std::string& path) {
    std::string buffer;
    if (!readFileToString(path, buffer)) {
        return false;
    }

    NetworkMetrics metrics;
    std::string_view content(buffer);
    int line_index = 0;
    while (!content.empty()) {
        std::string_view line = nextLine(content);
        ++line_index;
        if (line_index <= 2) {
            continue;  // Two header lines precede the interface rows.
        }
        std::size_t colon = line.find(':');
        if (colon == std::string_view::npos) {
            continue;
        }

        NetInterfaceMetrics iface;
        iface.name.assign(trim(line.substr(0, colon)));

        std::string_view rest = line.substr(colon + 1);
        iface.rx_bytes = parseU64(nextToken(rest));
        iface.rx_packets = parseU64(nextToken(rest));
        // Skip rx_errs, rx_drop, rx_fifo, rx_frame, rx_compressed, rx_multicast.
        for (int i = 0; i < 6; ++i) {
            nextToken(rest);
        }
        iface.tx_bytes = parseU64(nextToken(rest));
        iface.tx_packets = parseU64(nextToken(rest));

        metrics.interfaces.push_back(std::move(iface));
    }

    out = std::move(metrics);
    return true;
}

bool ProcReader::readLoad(LoadMetrics& out, const std::string& loadavg_path,
                          const std::string& uptime_path) {
    std::string buffer;
    if (!readFileToString(loadavg_path, buffer)) {
        return false;
    }

    LoadMetrics metrics;
    std::string_view content(buffer);
    metrics.load1 = parseDouble(nextToken(content));
    metrics.load5 = parseDouble(nextToken(content));
    metrics.load15 = parseDouble(nextToken(content));

    std::string uptime_buffer;
    if (readFileToString(uptime_path, uptime_buffer)) {
        std::string_view uptime_content(uptime_buffer);
        metrics.uptime_seconds =
            static_cast<std::uint64_t>(parseDouble(nextToken(uptime_content)));
    }

    out = metrics;
    return true;
}

}  // namespace daemon_agent
