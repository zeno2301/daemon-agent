#include "collector/log_tailer.hpp"

#include <ios>
#include <istream>
#include <iterator>
#include <utility>

namespace daemon_agent {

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
    file_.seekg(static_cast<std::streamoff>(offset_), std::ios::beg);

    std::string chunk;
    chunk.assign(std::istreambuf_iterator<char>(file_),
                 std::istreambuf_iterator<char>());
    if (file_.bad()) {
        error = "error reading log file: " + path_;
        return false;
    }

    offset_ += chunk.size();
    out += chunk;
    return true;
}

}  // namespace daemon_agent
