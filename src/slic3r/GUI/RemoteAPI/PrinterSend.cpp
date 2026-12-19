#include "PrinterSend.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace Slic3r::GUI::RemoteAPI {

std::optional<PrinterSendFileGeneration> PrinterSendFileGeneration::read(const boost::filesystem::path &path)
{
#ifdef _WIN32
    HANDLE handle = ::CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return std::nullopt;
    BY_HANDLE_FILE_INFORMATION identity {};
    FILE_BASIC_INFO times {};
    const bool ok = ::GetFileInformationByHandle(handle, &identity) &&
                    ::GetFileInformationByHandleEx(handle, FileBasicInfo, &times, sizeof(times));
    ::CloseHandle(handle);
    if (!ok || (identity.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
        return std::nullopt;
    const auto size = (std::uint64_t(identity.nFileSizeHigh) << 32) | identity.nFileSizeLow;
    const auto file_id = (std::uint64_t(identity.nFileIndexHigh) << 32) | identity.nFileIndexLow;
    if (size == 0)
        return std::nullopt;
    return PrinterSendFileGeneration{identity.dwVolumeSerialNumber, file_id, size,
                                     times.LastWriteTime.QuadPart, 0, times.ChangeTime.QuadPart, 0};
#else
    struct stat info {};
    if (::lstat(path.c_str(), &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0)
        return std::nullopt;
#if defined(__APPLE__)
    const auto &modified = info.st_mtimespec;
    const auto &changed  = info.st_ctimespec;
#else
    const auto &modified = info.st_mtim;
    const auto &changed  = info.st_ctim;
#endif
    return PrinterSendFileGeneration{static_cast<std::uint64_t>(info.st_dev), static_cast<std::uint64_t>(info.st_ino),
                                     static_cast<std::uint64_t>(info.st_size), modified.tv_sec, modified.tv_nsec,
                                     changed.tv_sec, changed.tv_nsec};
#endif
}

} // namespace Slic3r::GUI::RemoteAPI
