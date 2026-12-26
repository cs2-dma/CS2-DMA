#pragma once

#include <cctype>
#include <string>
#include <string_view>

namespace app::text
{
    inline constexpr std::string_view TrimView(std::string_view value) noexcept
    {
        size_t begin = 0;
        size_t end = value.size();

        while (begin < end &&
               (value[begin] == ' ' || (value[begin] >= '\t' && value[begin] <= '\r'))) {
            ++begin;
        }
        while (end > begin &&
               (value[end - 1] == ' ' || (value[end - 1] >= '\t' && value[end - 1] <= '\r'))) {
            --end;
        }

        return value.substr(begin, end - begin);
    }

    inline std::string Trim(std::string_view value)
    {
        return std::string(TrimView(value));
    }

    inline std::string ToLowerAscii(std::string_view value)
    {
        std::string lowered;
        lowered.reserve(value.size());
        for (const char ch : value) {
            if (ch >= 'A' && ch <= 'Z')
                lowered.push_back(static_cast<char>(ch - 'A' + 'a'));
            else
                lowered.push_back(ch);
        }
        return lowered;
    }
}
