#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <filesystem>
#include <algorithm>
#include <atomic>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>
#include "app/Platform/win_handle.h"

namespace app::platform
{
    class FileTransactionLock
    {
    public:
        explicit FileTransactionLock(const std::filesystem::path& path)
        {
            if (path.empty() || !path.is_absolute())
                return;
            const auto fullPath = path.lexically_normal().wstring();
            if (fullPath.size() > 32768)
                return;
            const int length = static_cast<int>(fullPath.size());
            const int required = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE,
                fullPath.data(), length, nullptr, 0, nullptr, nullptr, 0);
            if (required <= 0)
                return;
            std::wstring folded(static_cast<size_t>(required), L'\0');
            if (LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE,
                    fullPath.data(), length, folded.data(), required, nullptr, nullptr, 0) != required)
                return;
            uint64_t hash = 14695981039346656037ull;
            for (const wchar_t value : folded) {
                hash ^= static_cast<uint16_t>(value);
                hash *= 1099511628211ull;
            }
            const auto name = L"Local\\KevqDMA.File." + std::to_wstring(hash);
            mutex_.Reset(CreateMutexW(nullptr, FALSE, name.c_str()));
            if (mutex_) {
                const DWORD result = WaitForSingleObject(mutex_.Get(), 3000);
                acquired_ = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
            }
        }

        ~FileTransactionLock() { if (acquired_) ReleaseMutex(mutex_.Get()); }
        FileTransactionLock(const FileTransactionLock&) = delete;
        FileTransactionLock& operator=(const FileTransactionLock&) = delete;
        explicit operator bool() const noexcept { return acquired_; }

    private:
        UniqueWinHandle mutex_;
        bool acquired_ = false;
    };

    inline bool ReadFileBounded(const std::filesystem::path& path, size_t limit,
        std::string& output, std::error_code& ec)
    {
        ec.clear();
        output.clear();
        if (path.empty() || !path.is_absolute()) {
            ec = std::make_error_code(std::errc::invalid_argument);
            return false;
        }
        UniqueWinHandle file(CreateFileW(path.c_str(), GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
        if (!file) {
            ec = std::error_code(static_cast<int>(GetLastError()), std::system_category());
            return false;
        }
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file.Get(), &size)) {
            ec = std::error_code(static_cast<int>(GetLastError()), std::system_category());
            return false;
        }
        if (size.QuadPart < 0 || static_cast<uint64_t>(size.QuadPart) > limit) {
            ec = std::make_error_code(std::errc::file_too_large);
            return false;
        }
        output.reserve(static_cast<size_t>(size.QuadPart));
        std::array<char, 4096> buffer{};
        for (;;) {
            DWORD received = 0;
            if (!ReadFile(file.Get(), buffer.data(), static_cast<DWORD>(buffer.size()), &received, nullptr)) {
                ec = std::error_code(static_cast<int>(GetLastError()), std::system_category());
                output.clear();
                return false;
            }
            if (received == 0)
                return true;
            if (received > limit - output.size()) {
                ec = std::make_error_code(std::errc::file_too_large);
                output.clear();
                return false;
            }
            output.append(buffer.data(), received);
        }
    }

    inline bool DeleteFileIfExists(const std::filesystem::path& path, std::error_code& ec)
    {
        ec.clear();
        if (path.empty() || !path.is_absolute()) {
            ec = std::make_error_code(std::errc::invalid_argument);
            return false;
        }
        if (DeleteFileW(path.c_str()))
            return true;
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
            return true;
        ec = std::error_code(static_cast<int>(error), std::system_category());
        return false;
    }

    inline bool RemoveFileIfExists(const std::filesystem::path& path)
    {
        if (path.empty())
            return false;

        std::error_code ec;
        const bool removed = std::filesystem::remove(path, ec);
        return removed && !ec;
    }

    inline bool ReplaceFileWithTemp(
        const std::filesystem::path& tempPath,
        const std::filesystem::path& finalPath,
        std::error_code& ec)
    {
        ec.clear();
        if (tempPath.empty() || finalPath.empty()) {
            ec = std::make_error_code(std::errc::invalid_argument);
            return false;
        }

        const std::wstring tempWide = tempPath.wstring();
        const std::wstring finalWide = finalPath.wstring();
        if (::MoveFileExW(
                tempWide.c_str(),
                finalWide.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return true;
        }

        ec = std::error_code(static_cast<int>(::GetLastError()), std::system_category());
        return false;
    }

    namespace file_detail {
    enum class WritePhase { Create, WriteChunk, Flush, Close, Replace, Committed };

    template <class Checkpoint>
    bool WriteFileAtomically(const std::filesystem::path& path,
        std::string_view contents, std::error_code& ec, Checkpoint&& checkpoint)
    {
        ec.clear();
        if (path.empty() || !path.is_absolute() || path.native().find(L'\0') != std::wstring::npos) {
            ec = std::make_error_code(std::errc::invalid_argument);
            return false;
        }
        FileTransactionLock transaction(path);
        if (!transaction) {
            ec = std::make_error_code(std::errc::resource_unavailable_try_again);
            return false;
        }
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec)
            return false;
        const auto proceed = [&](WritePhase phase) {
            ec = checkpoint(phase);
            return !ec;
        };
        if (!proceed(WritePhase::Create))
            return false;
        static std::atomic<uint64_t> sequence{0};
        std::filesystem::path temporary;
        UniqueWinHandle file;
        for (int attempt = 0; attempt < 8; ++attempt) {
            temporary = path;
            temporary += L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." +
                std::to_wstring(GetTickCount64()) + L"." + std::to_wstring(++sequence);
            file.Reset(CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr,
                CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
            if (file)
                break;
            const DWORD error = GetLastError();
            if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS) {
                ec = std::error_code(static_cast<int>(error), std::system_category());
                return false;
            }
        }
        if (!file) {
            ec = std::make_error_code(std::errc::file_exists);
            return false;
        }
        bool written = true;
        for (size_t offset = 0; offset < contents.size();) {
            if (!proceed(WritePhase::WriteChunk)) {
                written = false;
                break;
            }
            const DWORD chunk = static_cast<DWORD>((std::min)(contents.size() - offset, size_t{65536}));
            DWORD completed = 0;
            if (!WriteFile(file.Get(), contents.data() + offset, chunk, &completed, nullptr) || completed == 0) {
                const DWORD error = GetLastError();
                ec = std::error_code(static_cast<int>(error ? error : ERROR_WRITE_FAULT), std::system_category());
                written = false;
                break;
            }
            offset += completed;
        }
        if (written && !proceed(WritePhase::Flush))
            written = false;
        if (written && !FlushFileBuffers(file.Get())) {
            ec = std::error_code(static_cast<int>(GetLastError()), std::system_category());
            written = false;
        }
        if (!CloseHandle(file.Release()) && written) {
            ec = std::error_code(static_cast<int>(GetLastError()), std::system_category());
            written = false;
        }
        if (written && proceed(WritePhase::Close) && proceed(WritePhase::Replace) &&
            ReplaceFileWithTemp(temporary, path, ec)) {
            static_cast<void>(checkpoint(WritePhase::Committed));
            return true;
        }
        DeleteFileW(temporary.c_str());
        return false;
    }
    }

    inline bool WriteFileAtomically(const std::filesystem::path& path,
        std::string_view contents, std::error_code& ec)
    {
        return file_detail::WriteFileAtomically(path, contents, ec,
            [](file_detail::WritePhase) noexcept { return std::error_code{}; });
    }
}
