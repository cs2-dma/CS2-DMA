#pragma once

#include <Windows.h>
#include <wincrypt.h>

#include <optional>
#include <string>
#include <string_view>

#pragma comment(lib, "Crypt32.lib")

namespace app::platform
{
    inline constexpr size_t kMaximumUserSecretBytes = 4096;

    inline std::optional<std::string> ProtectUserSecret(std::string_view value)
    {
        if (value.empty()) return std::string{};
        if (value.size() > kMaximumUserSecretBytes) return std::nullopt;
        DATA_BLOB input{static_cast<DWORD>(value.size()),
            reinterpret_cast<BYTE*>(const_cast<char*>(value.data()))};
        DATA_BLOB protectedData{};
        if (!CryptProtectData(&input, L"WebRadar SSH password", nullptr, nullptr, nullptr,
                CRYPTPROTECT_UI_FORBIDDEN, &protectedData))
            return std::nullopt;

        struct LocalBlob {
            BYTE* bytes;
            ~LocalBlob() { LocalFree(bytes); }
        } owner{protectedData.pbData};
        constexpr DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
        DWORD size = 0;
        if (!CryptBinaryToStringA(owner.bytes, protectedData.cbData, flags, nullptr, &size) || size < 2)
            return std::nullopt;
        std::string encoded(size, '\0');
        if (!CryptBinaryToStringA(owner.bytes, protectedData.cbData, flags, encoded.data(), &size))
            return std::nullopt;
        encoded.resize(size);
        return encoded;
    }

    inline std::optional<std::string> UnprotectUserSecret(std::string_view encoded)
    {
        if (encoded.empty()) return std::string{};
        if (encoded.size() > 16384 || encoded.find('\0') != std::string_view::npos)
            return std::nullopt;
        constexpr DWORD flags = CRYPT_STRING_BASE64 | CRYPT_STRING_STRICT;
        DWORD size = 0;
        const auto length = static_cast<DWORD>(encoded.size());
        if (!CryptStringToBinaryA(encoded.data(), length, flags, nullptr, &size, nullptr, nullptr) || size == 0)
            return std::nullopt;
        std::string storage(size, '\0');
        auto* bytes = reinterpret_cast<BYTE*>(storage.data());
        if (!CryptStringToBinaryA(encoded.data(), length, flags, bytes, &size, nullptr, nullptr))
            return std::nullopt;
        DATA_BLOB input{size, bytes};
        DATA_BLOB plain{};
        if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr,
                CRYPTPROTECT_UI_FORBIDDEN, &plain))
            return std::nullopt;
        struct SecretBlob {
            DATA_BLOB blob;
            ~SecretBlob() { SecureZeroMemory(blob.pbData, blob.cbData); LocalFree(blob.pbData); }
        } owner{plain};
        if (owner.blob.cbData == 0 || owner.blob.cbData > kMaximumUserSecretBytes)
            return std::nullopt;
        return std::string(reinterpret_cast<const char*>(owner.blob.pbData), owner.blob.cbData);
    }
}
