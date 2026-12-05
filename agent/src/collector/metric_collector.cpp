#include "collector/metric_collector.hpp"

namespace daemon_agent {

MetricsSnapshot MetricCollector::collect() const {
    MetricsSnapshot snapshot;
    ProcReader::readCpu(snapshot.cpu);
    ProcReader::readMemory(snapshot.memory);
    ProcReader::readNetwork(snapshot.network);
    ProcReader::readLoad(snapshot.load);
    return snapshot;
}

}  // namespace daemon_agent
