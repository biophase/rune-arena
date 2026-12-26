#include "config/user_files.h"

#include "core/constants.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <platform_folders.h>

namespace UserFiles {
namespace fs = std::filesystem;

std::string Path(const char* name) {
    fs::path directory;
#ifdef _WIN32
    if (const auto* override_path = _wgetenv(L"OGAN_CONFIG_DIR")) directory = override_path;
#else
    if (const auto* override_path = std::getenv("OGAN_CONFIG_DIR")) directory = override_path;
#endif
    std::error_code ec;
    if (directory.empty()) {
        try {
            directory = fs::u8path(sago::getConfigHome()) / Constants::kConfigFolderName;
            fs::create_directories(directory, ec);
        } catch (const std::exception&) {
            directory.clear();
        }
        if (directory.empty() || ec) directory = ".rune_arena_config";
    }
    fs::create_directories(directory, ec);
    return (directory / name).u8string();
}

bool Save(const std::string& path, const std::string& contents) {
    if (path.empty()) return false;
    const auto target = fs::u8path(path);
    auto temporary = target;
    temporary += "." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".tmp";
    std::error_code ec;
    std::ofstream output(temporary, std::ios::binary);
    if (!output) return false;
    output << contents;
    output.close();
    if (output) {
        fs::rename(temporary, target, ec);
        if (!ec) return true;
    }
    fs::remove(temporary, ec);
    return false;
}
} // namespace UserFiles
