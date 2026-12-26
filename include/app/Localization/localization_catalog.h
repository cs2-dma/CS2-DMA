#pragma once

#include <json/json.hpp>

#include <string>
#include <string_view>
#include <algorithm>
#include <charconv>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace app::localization
{
    struct TransparentStringHash
    {
        using is_transparent = void;

        size_t operator()(std::string_view value) const noexcept
        {
            return std::hash<std::string_view>{}(value);
        }
    };

    using TranslationMap = std::unordered_map<
        std::string,
        std::string,
        TransparentStringHash,
        std::equal_to<>>;

    struct Catalog
    {
        TranslationMap translations;
    };

    inline std::optional<std::string> PrintfArgumentSignature(std::string_view format)
    {
        constexpr std::string_view kFlags = "-+ #0'";
        constexpr std::string_view kConversions = "diuoxXfFeEgGaAcsp";
        std::string signature;

        for (size_t i = 0; i < format.size(); ++i) {
            if (format[i] != '%')
                continue;
            if (i + 1u < format.size() && format[i + 1u] == '%') {
                ++i;
                continue;
            }

            size_t cursor = i + 1u;
            size_t positionalCursor = cursor;
            while (positionalCursor < format.size() &&
                   format[positionalCursor] >= '0' &&
                   format[positionalCursor] <= '9') {
                ++positionalCursor;
            }
            if (positionalCursor < format.size() &&
                format[positionalCursor] == '$') {
                return std::nullopt;
            }

            while (cursor < format.size() &&
                   kFlags.find(format[cursor]) != std::string_view::npos) {
                ++cursor;
            }

            int starArguments = 0;
            if (cursor < format.size() && format[cursor] == '*') {
                ++starArguments;
                ++cursor;
            } else {
                while (cursor < format.size() &&
                       format[cursor] >= '0' &&
                       format[cursor] <= '9') {
                    ++cursor;
                }
            }

            if (cursor < format.size() && format[cursor] == '.') {
                ++cursor;
                if (cursor < format.size() && format[cursor] == '*') {
                    ++starArguments;
                    ++cursor;
                } else {
                    while (cursor < format.size() &&
                           format[cursor] >= '0' &&
                           format[cursor] <= '9') {
                        ++cursor;
                    }
                }
            }

            std::string length;
            if (cursor + 2u < format.size() &&
                format.substr(cursor, 3u) == "I64") {
                length = "I64";
                cursor += 3u;
            } else if (cursor + 2u < format.size() &&
                       format.substr(cursor, 3u) == "I32") {
                length = "I32";
                cursor += 3u;
            } else if (cursor + 1u < format.size() &&
                       (format.substr(cursor, 2u) == "hh" ||
                        format.substr(cursor, 2u) == "ll")) {
                length.assign(format.substr(cursor, 2u));
                cursor += 2u;
            } else if (cursor < format.size() &&
                       std::string_view("hljztL").find(format[cursor]) !=
                           std::string_view::npos) {
                length.push_back(format[cursor]);
                ++cursor;
            }

            if (cursor >= format.size() ||
                kConversions.find(format[cursor]) == std::string_view::npos) {
                return std::nullopt;
            }

            signature.push_back('|');
            signature.append(static_cast<size_t>(starArguments), '*');
            signature.append(length);
            signature.push_back(format[cursor]);
            i = cursor;
        }
        return signature;
    }

    inline bool IsFormatSpecSupported(std::string_view spec)
    {
        if (std::any_of(spec.begin(), spec.end(), [](unsigned char ch) { return ch < 32 || ch > 126; }))
            return false;
        size_t cursor = 0;
        const auto align = [](char value) { return value == '<' || value == '>' || value == '^'; };
        if (spec.size() >= 2 && align(spec[1])) cursor = 2;
        else if (!spec.empty() && align(spec[0])) cursor = 1;
        if (cursor < spec.size() && std::string_view("+- ").find(spec[cursor]) != std::string_view::npos) ++cursor;
        if (cursor < spec.size() && spec[cursor] == '#') ++cursor;
        if (cursor < spec.size() && spec[cursor] == '0') ++cursor;
        while (cursor < spec.size() && spec[cursor] >= '0' && spec[cursor] <= '9') ++cursor;
        if (cursor < spec.size() && spec[cursor] == '.') {
            const size_t start = ++cursor;
            while (cursor < spec.size() && spec[cursor] >= '0' && spec[cursor] <= '9') ++cursor;
            if (cursor == start) return false;
        }
        if (cursor < spec.size() && spec[cursor] == 'L') ++cursor;
        if (cursor < spec.size() && std::string_view("aAbBcdeEfFgGopsxX?").find(spec[cursor]) != std::string_view::npos) ++cursor;
        return cursor == spec.size();
    }

    inline std::optional<std::vector<std::pair<unsigned, std::string>>> FormatArgumentSignature(std::string_view format)
    {
        std::vector<std::pair<unsigned, std::string>> arguments;
        unsigned automaticIndex = 0;
        bool automatic = false, explicitIndex = false;
        for (size_t i = 0; i < format.size(); ++i) {
            if (format[i] != '{' && format[i] != '}')
                continue;
            if (i + 1u < format.size() && format[i + 1u] == format[i]) {
                ++i;
                continue;
            }
            if (format[i] == '}') return std::nullopt;
            const size_t end = format.find('}', i + 1);
            if (end == std::string_view::npos) return std::nullopt;
            const auto body = format.substr(i + 1, end - i - 1);
            if (body.find('{') != std::string_view::npos) return std::nullopt;
            const size_t colon = body.find(':');
            const auto indexText = body.substr(0, colon);
            const auto spec = colon == std::string_view::npos ? std::string_view{} : body.substr(colon + 1);
            if (!IsFormatSpecSupported(spec)) return std::nullopt;
            unsigned index = 0;
            if (indexText.empty()) {
                automatic = true;
                index = automaticIndex++;
            } else {
                explicitIndex = true;
                if (indexText.size() > 1 && indexText.front() == '0') return std::nullopt;
                const auto parsed = std::from_chars(indexText.data(), indexText.data() + indexText.size(), index);
                if (parsed.ec != std::errc{} || parsed.ptr != indexText.data() + indexText.size()) return std::nullopt;
            }
            if ((automatic && explicitIndex) || index > 4096) return std::nullopt;
            arguments.emplace_back(index, spec);
            i = end;
        }
        std::sort(arguments.begin(), arguments.end());
        return arguments;
    }

    inline bool HasCompatibleFormatArguments(
        std::string_view source,
        std::string_view translation)
    {
        if (source.find('\0') != std::string_view::npos || translation.find('\0') != std::string_view::npos)
            return false;
        const auto sourcePrintf = PrintfArgumentSignature(source);
        const auto translatedPrintf = PrintfArgumentSignature(translation);
        const auto sourceFormat = FormatArgumentSignature(source);
        const auto translatedFormat = FormatArgumentSignature(translation);
        return sourcePrintf && translatedPrintf && sourceFormat && translatedFormat &&
            *sourcePrintf == *translatedPrintf && *sourceFormat == *translatedFormat;
    }

    inline const char* FindTranslation(
        const Catalog* primary,
        const Catalog* fallback,
        const char* englishKey) noexcept
    {
        if (!englishKey)
            return "";
        if (primary) {
            const auto translated = primary->translations.find(englishKey);
            if (translated != primary->translations.end())
                return translated->second.c_str();
        }
        if (fallback) {
            const auto translated = fallback->translations.find(englishKey);
            if (translated != fallback->translations.end())
                return translated->second.c_str();
        }
        return englishKey;
    }

    inline bool ParseCatalogJson(std::string_view jsonText, Catalog* output) noexcept
    {
        if (!output || jsonText.empty() || jsonText.size() > 2u * 1024u * 1024u)
            return false;

        try {
            bool valid = true;
            std::vector<std::unordered_set<std::string>> objectKeys;
            const auto callback = [&](int depth, nlohmann::json::parse_event_t event, nlohmann::json& parsed) {
                using Event = nlohmann::json::parse_event_t;
                if (depth > 8) valid = false;
                if (event == Event::object_start) objectKeys.emplace_back();
                if (event == Event::key) {
                    const auto& key = parsed.get_ref<const std::string&>();
                    if (objectKeys.empty() || !objectKeys.back().insert(key).second || key.find('\0') != std::string::npos)
                        valid = false;
                }
                if (event == Event::object_end && !objectKeys.empty()) objectKeys.pop_back();
                return valid;
            };
            const nlohmann::json root = nlohmann::json::parse(jsonText.begin(), jsonText.end(), callback, false);
            if (!valid || root.is_discarded() || !root.is_object())
                return false;

            const auto translationsIt = root.find("translations");
            if (translationsIt == root.end() || !translationsIt->is_object())
                return false;

            Catalog parsed;
            parsed.translations.reserve(translationsIt->size());
            for (auto it = translationsIt->begin(); it != translationsIt->end(); ++it) {
                if (!it.value().is_string() || it.key().empty())
                    return false;
                const std::string translated = it.value().get<std::string>();
                if (translated.empty() ||
                    !HasCompatibleFormatArguments(it.key(), translated)) {
                    return false;
                }
                parsed.translations.emplace(it.key(), translated);
            }

            if (parsed.translations.empty())
                return false;
            *output = std::move(parsed);
            return true;
        }
        catch (...) {
            return false;
        }
    }
}
