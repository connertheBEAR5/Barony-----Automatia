#pragma once

#include <filesystem>
#include <string>
#include <system_error>

namespace BaronyResourcePaths
{
// PhysFS may return a relative mounted source such as "./". Freeze that source
// against the process CWD before openDataFile can prepend the licensed datadir.
// The chosen PhysFS search root and its precedence are not changed.
inline std::string absoluteMapSource(const char* sourceRoot, const std::string& virtualName)
{
    if (!sourceRoot || !*sourceRoot || virtualName.empty()) return {};
    std::error_code error;
    const auto path = std::filesystem::absolute(
        std::filesystem::path(sourceRoot) / virtualName, error);
    return error ? std::string{} : path.lexically_normal().string();
}
}
