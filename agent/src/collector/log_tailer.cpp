#include "collector/log_tailer.hpp"

#include <algorithm>
#include <cstddef>
#include <ios>
#include <istream>
#include <iterator>
#include <utility>

namespace daemon_agent {
namespace {

// Maximum number of bytes read from the log file in a single pass. This bounds
// the memory used and the size of a single batch sent to the server; any
// remaining data is picked up on the next tick.
constexpr std::size_t kMaxReadBytes = 256 * 1024;

}  // namespace

LogTailer::LogTailer(std::string path) : path_(std::move(path)) {}

bool LogTailer::readNew(std::string& out, std::string& error) {
    if (!file_.is_open()) {
        file_.open(path_, std::ios::binary);
        if (!file_.is_open()) {
            error = "cannot open log file: " + path_;
            return false;
        }
    }

    // Detect truncation or rotation: if the file shrank below our offset,
    // restart reading from the beginning.
    file_.clear();
    file_.seekg(0, std::ios::end);
    const std::streamoff size = file_.tellg();
    if (size < 0) {
        error = "cannot determine log file size: " + path_;
        return false;
    }
    if (static_cast<std::size_t>(size) < offset_) {
        offset_ = 0;
    }

    const std::size_t available = static_cast<std::size_t>(size) - offset_;
    const std::size_t to_read = std::min(available, kMaxReadBytes);

    file_.seekg(static_cast<std::streamoff>(offset_), std::ios::beg);
    std::string chunk(to_read, '\0');
    file_.read(chunk.data(), static_cast<std::streamsize>(to_read));
    const std::streamsize got = file_.gcount();
    if (file_.bad()) {
        error = "error reading log file: " + path_;
        return false;
    }
    chunk.resize(static_cast<std::size_t>(got));

    // When more data remains than we read in this pass, stop at the last
    // newline so a log line is never split across batches. A single line
    // longer than the limit is skipped to keep memory bounded.
    if (available > to_read) {
        const std::size_t newline = chunk.find_last_of('\n');
        if (newline == std::string::npos) {
            offset_ += chunk.size();
            return true;
        }
        chunk.resize(newline + 1);
    }

    offset_ += chunk.size();
    out += chunk;
    return true;
}

}  // namespace daemon_agent
