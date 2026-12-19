#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace MapCatalog {

// A layered map is addressed by its directory, including when it is packaged for a client.
std::filesystem::path Layer(const std::filesystem::path& directory, const char* suffix);
bool IsLayered(const std::filesystem::path& directory);
bool IsRetired(const std::string& name);
std::vector<std::filesystem::path> List(const std::filesystem::path& root);

}  // namespace MapCatalog
