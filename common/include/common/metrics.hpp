#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace daemon_agent {

// CPU time counters, in clock ticks (as reported by /proc/stat).
struct CpuTimes {
    std::uint64_t user = 0;
    std::uint64_t nice = 0;
    std::uint64_t system = 0;
    std::uint64_t idle = 0;
    std::uint64_t iowait = 0;
    std::uint64_t irq = 0;
    std::uint64_t softirq = 0;
    std::uint64_t steal = 0;

    std::uint64_t total() const {
        return user + nice + system + idle + iowait + irq + softirq + steal;
    }

    // Time spent doing useful work (everything except idle and iowait).
    std::uint64_t busy() const { return total() - idle - iowait; }
};

struct CpuMetrics {
    CpuTimes aggregate;              // "cpu" line
    std::vector<CpuTimes> cores;     // "cpuN" lines, in core order
};

struct MemoryMetrics {
    std::uint64_t total_kb = 0;
    std::uint64_t free_kb = 0;
    std::uint64_t available_kb = 0;
    std::uint64_t buffers_kb = 0;
    std::uint64_t cached_kb = 0;
    std::uint64_t swap_total_kb = 0;
    std::uint64_t swap_free_kb = 0;
};

struct NetInterfaceMetrics {
    std::string name;
    std::uint64_t rx_bytes = 0;
    std::uint64_t rx_packets = 0;
    std::uint64_t tx_bytes = 0;
    std::uint64_t tx_packets = 0;
};

struct NetworkMetrics {
    std::vector<NetInterfaceMetrics> interfaces;
};

struct LoadMetrics {
    double load1 = 0.0;
    double load5 = 0.0;
    double load15 = 0.0;
    std::uint64_t uptime_seconds = 0;
};

// A complete point-in-time snapshot produced by the collector.
struct MetricsSnapshot {
    CpuMetrics cpu;
    MemoryMetrics memory;
    NetworkMetrics network;
    LoadMetrics load;
};

}  // namespace daemon_agent
