#pragma once

#include <string>

namespace UserFiles {
// Paths are UTF-8. OGAN_CONFIG_DIR lets local test seats keep independent
// settings, room listings and logs without writing to the installation.
std::string Path(const char* name);
bool Save(const std::string& path, const std::string& contents);
} // namespace UserFiles
