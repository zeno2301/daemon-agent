#pragma once

#include <string>

#include "common/metrics.hpp"

namespace daemon_agent {

// Low-level, allocation-conscious reader for the Linux /proc pseudo-files.
//
// Every method takes an explicit path so it can be pointed at fixtures in
// tests; the defaults match a normal Linux system.
class ProcReader {
public:
    static bool readCpu(CpuMetrics& out, const std::string& path = "/proc/stat");
    static bool readMemory(MemoryMetrics& out,
                           const std::string& path = "/proc/meminfo");
    static bool readNetwork(NetworkMetrics& out,
                            const std::string& path = "/proc/net/dev");
    static bool readLoad(LoadMetrics& out,
                         const std::string& loadavg_path = "/proc/loadavg",
                         const std::string& uptime_path = "/proc/uptime");
};

}  // namespace daemon_agent
