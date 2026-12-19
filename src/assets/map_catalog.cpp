#include "assets/map_catalog.h"

#include <algorithm>
#include <cctype>

namespace MapCatalog {
namespace fs = std::filesystem;

fs::path Layer(const fs::path& directory, const char* suffix) {
    return directory / "exports" / (directory.filename().string() + "-" + suffix);
}

bool IsLayered(const fs::path& directory) {
    return fs::is_directory(directory) && fs::is_regular_file(Layer(directory, "terrain.png")) &&
           fs::is_regular_file(Layer(directory, "objects.png"));
}

bool IsRetired(const std::string& name) {
    // Keep retired source maps available for explicit replays and regression fixtures.
    std::string key = name;
    std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return std::tolower(c); });
    return key == "classic" || key == "classic.png";
}

std::vector<fs::path> List(const fs::path& root) {
    std::vector<fs::path> maps;
    if (!fs::is_directory(root)) return maps;
    for (const auto& entry : fs::directory_iterator(root)) {
        const auto& path = entry.path();
        const auto name = path.filename().string();
        if (name.empty() || name.front() == '.' || IsRetired(name)) continue;
        const auto ext = path.extension();
        if ((entry.is_regular_file() && (ext == ".png" || ext == ".PNG")) || IsLayered(path)) {
            maps.push_back(path);
        }
    }
    std::sort(maps.begin(), maps.end());
    return maps;
}
}  // namespace MapCatalog
