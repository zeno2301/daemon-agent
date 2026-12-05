#include "ingest/snapshot.hpp"

#include <string>
#include <string_view>

namespace daemon_agent {
namespace {

// Escapes a string so it can be embedded as a JSON string value.
std::string escapeJson(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (char c : value) {
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '	':
                out += "\t";
                break;
            default:
                out += c;
                break;
        }
    }
    return out;
}

// Builds a JSON object with a single string label, or "{}" when key is empty.
std::string makeLabels(std::string_view key, std::string_view value) {
    if (key.empty()) {
        return "{}";
    }
    return "{\"" + escapeJson(key) + "\":\"" + escapeJson(value) + "\"}";
}

// Appends every numeric field of `object` as a sample named `<prefix><field>`.
void appendNumericFields(const json::Value& object, std::string_view prefix,
                         std::string_view label_key, std::string_view label_value,
                         std::vector<MetricSample>& out) {
    if (!object.isObject()) {
        return;
    }
    const std::string labels = makeLabels(label_key, label_value);
    for (const json::Value::Member& member : object.asObject()) {
        if (!member.second.isNumber()) {
            continue;
        }
        MetricSample sample;
        sample.metric = std::string(prefix) + member.first;
        sample.value = member.second.asNumber();
        sample.labels = labels;
        out.push_back(std::move(sample));
    }
}

}  // namespace

bool flattenSnapshot(const json::Value& snapshot,
                     std::vector<MetricSample>& out) {
    if (!snapshot.isObject()) {
        return false;
    }

    // CPU: aggregate plus per-core values.
    if (const json::Value* cpu = snapshot.find("cpu")) {
        if (const json::Value* aggregate = cpu->find("aggregate")) {
            appendNumericFields(*aggregate, "cpu_", {}, {}, out);
        }
        if (const json::Value* cores = cpu->find("cores")) {
            if (cores->isArray()) {
                const json::Value::Array& array = cores->asArray();
                for (std::size_t i = 0; i < array.size(); ++i) {
                    appendNumericFields(array[i], "cpu_core_", "core",
                                        std::to_string(i), out);
                }
            }
        }
    }

    // Memory.
    if (const json::Value* memory = snapshot.find("memory")) {
        appendNumericFields(*memory, "memory_", {}, {}, out);
    }

    // Network interfaces.
    if (const json::Value* network = snapshot.find("network")) {
        if (const json::Value* interfaces = network->find("interfaces")) {
            if (interfaces->isArray()) {
                for (const json::Value& iface : interfaces->asArray()) {
                    std::string name;
                    if (const json::Value* name_value = iface.find("name")) {
                        if (name_value->isString()) {
                            name = name_value->asString();
                        }
                    }
                    appendNumericFields(iface, "network_", "iface", name, out);
                }
            }
        }
    }

    // Load average and uptime.
    if (const json::Value* load = snapshot.find("load")) {
        appendNumericFields(*load, "", {}, {}, out);
    }

    return true;
}

}  // namespace daemon_agent
