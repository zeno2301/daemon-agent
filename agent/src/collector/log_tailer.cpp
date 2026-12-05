#include "collector/log_tailer.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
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

// Returns the device and inode of `path`. Returns false when the file cannot be
// stat'ed (e.g. it does not exist yet).
bool fileIdentity(const std::string& path, std::uint64_t& dev, std::uint64_t& ino) {
    struct stat st {};
    if (::stat(path.c_str(), &st) != 0) {
        return false;
    }
    dev = static_cast<std::uint64_t>(st.st_dev);
    ino = static_cast<std::uint64_t>(st.st_ino);
    return true;
}

}  // namespace

LogTailer::LogTailer(std::string path) : path_(std::move(path)) {}

bool LogTailer::readNew(std::string& out, std::string& error) {
    // Query the current file identity first. Comparing device/inode detects
    // rotation/replacement even when the new file is larger than our offset,
    // which a size-only check would miss.
    std::uint64_t dev = 0;
    std::uint64_t ino = 0;
    const bool haveId = fileIdentity(path_, dev, ino);

    if (file_.is_open() && haveId_ && haveId && (dev != dev_ || ino != ino_)) {
        // The path now points to a different file: the log was rotated or
        // replaced. Reopen and restart reading from the beginning.
        file_.close();
        offset_ = 0;
    }

    if (!file_.is_open()) {
        file_.open(path_, std::ios::binary);
        if (!file_.is_open()) {
            error = "cannot open log file: " + path_;
            return false;
        }
    }

    if (haveId) {
        dev_ = dev;
        ino_ = ino;
        haveId_ = true;
    }

    // Detect truncation (e.g. `> file` or copytruncate rotation): if the file
    // shrank below our offset, restart reading from the beginning.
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

    // Emit only complete lines: stop at the last newline and leave any trailing
    // partial line unread (offset_ is not advanced past it) so it is picked up,
    // and completed, on the next pass. This prevents a half-written line from
    // being parsed as a bogus record and then lost.
    const std::size_t newline = chunk.find_last_of('\n');
    if (newline == std::string::npos) {
        // No newline in this window. If more data is pending the current line is
        // longer than kMaxReadBytes: skip it to keep memory and progress
        // bounded. Otherwise it is an as-yet-unterminated last line, so wait
        // for more data.
        if (available > to_read) {
            offset_ += chunk.size();
        }
        return true;
    }
    chunk.resize(newline + 1);

    offset_ += chunk.size();
    out += chunk;
    return true;
}

}  // namespace daemon_agent
