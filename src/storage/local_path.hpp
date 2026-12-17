#pragma once
#include <filesystem>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace storage {
namespace fs = std::filesystem;

#ifdef _WIN32
constexpr bool localDrive(UINT type) {
    return type == DRIVE_FIXED || type == DRIVE_REMOVABLE || type == DRIVE_CDROM || type == DRIVE_RAMDISK;
}
#endif

// Check the root before querying any files. Walk one component at a time so
// a junction or symbolic link cannot redirect the next query to a share.
inline bool isLocal(const fs::path& file, bool directory = false) {
    if (file.empty() || file.native().find(fs::path::value_type{}) != fs::path::string_type::npos)
        return false;
    std::error_code ec;
    auto absolute = fs::absolute(file, ec).lexically_normal();
    if (ec || !absolute.is_absolute())
        return false;
    auto path = absolute.root_path();
#ifdef _WIN32
    if (absolute.root_name().native().size() != 2 || absolute.native()[1] != L':' ||
        absolute.native().find(L':', 2) != std::wstring::npos ||
        !localDrive(GetDriveTypeW(path.c_str())))
        return false;
#endif
    for (const auto& component : absolute.relative_path()) {
        if (component.empty())
            continue;
        path /= component;
#ifdef _WIN32
        DWORD attrs = GetFileAttributesW(path.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_OFFLINE))
            return false;
        if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) {
            // Locally available cloud files may have a non-redirecting tag.
            WIN32_FIND_DATAW info{};
            HANDLE find = FindFirstFileW(path.c_str(), &info);
            if (find == INVALID_HANDLE_VALUE)
                return false;
            FindClose(find);
            if (IsReparseTagNameSurrogate(info.dwReserved0))
                return false;
        }
#else
        if (fs::is_symlink(fs::symlink_status(path, ec)) || ec)
            return false;
#endif
    }
    return directory ? fs::is_directory(path, ec) : fs::is_regular_file(path, ec);
}
} // namespace storage
