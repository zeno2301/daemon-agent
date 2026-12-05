#pragma once

#include <cstddef>
#include <fstream>
#include <string>

namespace daemon_agent {

// Reads bytes appended to a log file since the previous call.
//
// The first call reads the file from the beginning; subsequent calls continue
// from the last read position, so the whole file is never re-read. This keeps
// log ingestion cheap even for large files.
class LogTailer {
public:
    explicit LogTailer(std::string path);

    // Appends newly available content to `out`. Returns false (and fills
    // `error`) only when the file cannot be opened or read.
    bool readNew(std::string& out, std::string& error);

private:
    std::string path_;
    std::ifstream file_;
    std::size_t offset_ = 0;
};

}  // namespace daemon_agent
