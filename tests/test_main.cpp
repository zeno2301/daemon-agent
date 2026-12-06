#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "collector/log_tailer.hpp"
#include "common/log_parser.hpp"
#include "common/log_record.hpp"
#include "db/metrics_store.hpp"
#include "ingest/snapshot.hpp"
#include "json/json.hpp"

namespace {

int g_failures = 0;

void check(bool condition, const std::string& name) {
    if (condition) {
        std::cout << "[PASS] " << name << "\n";
    } else {
        std::cout << "[FAIL] " << name << "\n";
        ++g_failures;
    }
}

void testJson() {
    using daemon_agent::json::Value;
    Value value;
    std::string error;

    check(daemon_agent::json::parse("{\"a\":1,\"b\":[true,null,\"x\"]}", value,
                                    error),
          "json: parses nested document");
    const Value* a = value.find("a");
    check(a != nullptr && a->isNumber() && a->asNumber() == 1.0,
          "json: reads number field");

    check(!daemon_agent::json::parse("{", value, error),
          "json: rejects truncated input");

    std::string deep(500, '[');
    deep += std::string(500, ']');
    check(!daemon_agent::json::parse(deep, value, error),
          "json: rejects excessive nesting");

    std::string control = "{\"a\":\"";
    control += '\n';
    control += "\"}";
    check(!daemon_agent::json::parse(control, value, error),
          "json: rejects unescaped control characters in strings");

    check(!daemon_agent::json::parse("1e999", value, error),
          "json: rejects numbers that overflow to infinity");
}

void testLogParser() {
    daemon_agent::LogParser parser;
    daemon_agent::LogRecord record;
    const std::string line =
        "2026-12-05T10:15:30Z INFO  [net] 10.0.0.1:443 -> 10.0.0.2:51234 200 "
        "1024";

    check(parser.parseLine(line, record), "log parser: accepts a valid line");
    check(record.level == daemon_agent::LogLevel::Info,
          "log parser: reads level");
    check(record.source == "10.0.0.1:443", "log parser: reads source");
    check(record.bytes == 1024, "log parser: reads bytes");

    check(!parser.parseLine("garbage", record),
          "log parser: rejects a malformed line");
}

// Parses a label JSON object and returns true when `key` maps to the string
// `expected`. This asserts that the labels produced by flattenSnapshot are
// well-formed JSON; a plain substring check would miss quoting/escaping bugs.
bool labelEquals(const std::string& labels, const char* key,
                 const std::string& expected) {
    daemon_agent::json::Value value;
    std::string error;
    if (!daemon_agent::json::parse(labels, value, error) || !value.isObject()) {
        return false;
    }
    const daemon_agent::json::Value* member = value.find(key);
    return member != nullptr && member->isString() &&
           member->asString() == expected;
}

void testFlatten() {
    daemon_agent::json::Value snapshot;
    std::string error;
    const std::string doc =
        "{\"cpu\":{\"aggregate\":{\"user\":10},\"cores\":[{\"user\":5}]},"
        "\"memory\":{\"total_kb\":100},"
        "\"network\":{\"interfaces\":[{\"name\":\"eth0\",\"rx_bytes\":7}]},"
        "\"load\":{\"load1\":0.5}}";
    check(daemon_agent::json::parse(doc, snapshot, error),
          "flatten: parses input");

    std::vector<daemon_agent::MetricSample> samples;
    check(daemon_agent::flattenSnapshot(snapshot, samples), "flatten: succeeds");

    bool found_cpu_user = false;
    bool found_core = false;
    bool found_iface = false;
    for (const daemon_agent::MetricSample& sample : samples) {
        if (sample.metric == "cpu_user" && sample.value == 10.0) {
            found_cpu_user = true;
        }
        if (sample.metric == "cpu_core_user" &&
            labelEquals(sample.labels, "core", "0")) {
            found_core = true;
        }
        if (sample.metric == "network_rx_bytes" &&
            labelEquals(sample.labels, "iface", "eth0")) {
            found_iface = true;
        }
    }
    check(found_cpu_user, "flatten: produces cpu_user");
    check(found_core, "flatten: labels cpu cores");
    check(found_iface, "flatten: labels network interfaces");
}

void testLogTailer() {
    const std::string path = "daemon-agent-tailer-test.log";
    const std::string line1 =
        "2026-12-05T10:15:30Z INFO  [net] 10.0.0.1:443 -> 10.0.0.2:51234 200 "
        "1024\n";
    const std::string line2_partial =
        "2026-12-05T10:15:31Z INFO  [net] 10.0.0.1:443 -> 10.0.0.2:51234 200 "
        "2048";

    {
        std::ofstream out(path, std::ios::binary);
        out << line1 << line2_partial;
    }

    daemon_agent::LogTailer tailer(path);
    std::string buffer;
    std::string error;
    check(tailer.readNew(buffer, error), "tailer: reads the file");
    check(buffer == line1,
          "tailer: emits only complete lines (holds back the partial line)");

    {
        std::ofstream out(path, std::ios::binary | std::ios::app);
        out << " 4096\n";
    }
    buffer.clear();
    check(tailer.readNew(buffer, error), "tailer: reads appended data");
    check(buffer == line2_partial + " 4096\n",
          "tailer: completes the split line on the next pass");

    // Rotation: replace the file with a fresh one (new inode). The tailer must
    // detect the identity change and start reading the new file from the top,
    // even though the new file is not smaller than the old offset.
    std::remove(path.c_str());
    const std::string line3 =
        "2026-12-05T10:16:00Z WARN  [net] 10.0.0.1:443 -> 10.0.0.2:51234 500 "
        "8192\n";
    {
        std::ofstream out(path, std::ios::binary);
        out << line3;
    }
    buffer.clear();
    check(tailer.readNew(buffer, error), "tailer: reads the rotated file");
    check(buffer == line3, "tailer: detects rotation via inode change");

    std::remove(path.c_str());
}

}  // namespace

int main() {
    testJson();
    testLogParser();
    testFlatten();
    testLogTailer();

    if (g_failures == 0) {
        std::cout << "all tests passed\n";
        return 0;
    }
    std::cout << g_failures << " test(s) failed\n";
    return 1;
}
