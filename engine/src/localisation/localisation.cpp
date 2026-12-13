// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/core/path_utf8.h>
#include <vibranceUI/localisation/localisation.h>
#include <vibranceUI/core/file.h>
#include <vibranceUI/core/logger.h>
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <optional>
#include <sstream>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

std::string normalise_locale_tag(std::string_view locale)
{
    std::string result(locale.substr(0, locale.find_first_of(".@")));
    for (auto& character : result)
    {
        if (character == '-') character = '_';
        else if (character >= 'A' && character <= 'Z') character += 'a' - 'A';
    }
    const auto language = std::string_view(result).substr(0, result.find('_'));
    if (language == "iw") result.replace(0, 2, "he");
    if (language == "in") result.replace(0, 2, "id");
    return result;
}

namespace
{
    std::string_view locale_language(std::string_view locale)
    {
        return locale.substr(0, locale.find('_'));
    }

    std::string_view chinese_script(std::string_view tag)
    {
        std::string_view script = "hans";
        for (auto separator = tag.find('_'); separator != tag.npos; separator = tag.find('_'))
        {
            tag.remove_prefix(separator + 1);
            const auto part = tag.substr(0, tag.find('_'));
            if (part.size() == 1) break;
            if (part == "hans" || part == "hant") return part;
            if (part == "tw" || part == "hk" || part == "mo") script = "hant";
        }
        return script;
    }
}

std::string_view match_locale_tag(std::string_view locale, std::span<const std::string_view> available)
{
    const auto tag = normalise_locale_tag(locale);
    if (tag.empty()) return {};
    auto candidateTag = tag;
    while (!candidateTag.empty())
    {
        for (auto candidate : available)
            if (normalise_locale_tag(candidate) == candidateTag) return candidate;
        const auto split = candidateTag.rfind('_');
        if (split == candidateTag.npos) break;
        candidateTag.resize(split);
    }

    const auto language = locale_language(tag);
    std::string_view languageMatch;
    for (auto candidate : available)
    {
        const auto normalised = normalise_locale_tag(candidate);
        if (locale_language(normalised) != language) continue;
        if (language != "zh" || chinese_script(normalised) == chinese_script(tag)) return candidate;
        if (languageMatch.empty()) languageMatch = candidate;
    }
    return languageMatch;
}

#if !defined(__APPLE__)
std::string system_locale_tag()
{
#if defined(_WIN32)
    wchar_t name[LOCALE_NAME_MAX_LENGTH] {};
    const auto length = GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH);
    return length > 1 ? std::string(name, name + length - 1) : std::string {};
#else
    for (const auto variable : { "LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG" })
        if (const auto* value = std::getenv(variable); value && *value)
        {
            const std::string_view locale(value);
            return std::string(locale.substr(0, locale.find(':')));
        }
    return {};
#endif
}
#endif

namespace
{
    void append_utf8(std::string& out, uint32_t codepoint)
    {

        if (codepoint <= 0x7Fu)
        {
            out.push_back(static_cast<char>(codepoint));
        }
        else if (codepoint <= 0x7FFu)
        {
            out.push_back(static_cast<char>(0xC0u | (codepoint >> 6u)));
            out.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
        }
        else if (codepoint <= 0xFFFFu)
        {
            out.push_back(static_cast<char>(0xE0u | (codepoint >> 12u)));
            out.push_back(static_cast<char>(0x80u | ((codepoint >> 6u) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
        }
        else
        {
            out.push_back(static_cast<char>(0xF0u | (codepoint >> 18u)));
            out.push_back(static_cast<char>(0x80u | ((codepoint >> 12u) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((codepoint >> 6u) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
        }
    }

    std::optional<uint32_t> parse_hex4(std::string_view value, std::size_t offset)
    {

        if (offset + 4u > value.size())
        {
            return std::nullopt;
        }

        uint32_t out = 0u;
        for (std::size_t i = 0u; i < 4u; ++i)
        {
            const char ch = value[offset + i];
            out <<= 4u;
            if (ch >= '0' && ch <= '9')
            {
                out += static_cast<uint32_t>(ch - '0');
            }
            else if (ch >= 'a' && ch <= 'f')
            {
                out += static_cast<uint32_t>(ch - 'a' + 10);
            }
            else if (ch >= 'A' && ch <= 'F')
            {
                out += static_cast<uint32_t>(ch - 'A' + 10);
            }
            else
            {
                return std::nullopt;
            }
        }
        return out;
    }

    class FlatJsonObjectParser
    {
    public:

        explicit FlatJsonObjectParser(std::string_view source) : source_(source) {}

        bool parse(std::unordered_map<std::string, std::string>& out)
        {

            skip_ws();
            if (!consume('{'))
            {
                return false;
            }

            skip_ws();
            if (consume('}'))
            {
                return true;
            }

            while (!done())
            {
                std::string key;
                if (!parse_string(key))
                {
                    return false;
                }

                skip_ws();
                if (!consume(':'))
                {
                    return false;
                }

                skip_ws();
                std::string value;
                if (peek() == '"')
                {
                    if (!parse_string(value))
                    {
                        return false;
                    }
                    out[std::move(key)] = std::move(value);
                }
                else if (!skip_value())
                {
                    return false;
                }

                skip_ws();
                if (consume('}'))
                {
                    return true;
                }
                if (!consume(','))
                {
                    return false;
                }
                skip_ws();
            }
            return false;
        }

    private:
        bool done() const
        {
            return position_ >= source_.size();
        }

        char peek() const
        {
            return done() ? '\0' : source_[position_];
        }

        void skip_ws()
        {
            while (!done() && std::isspace(static_cast<unsigned char>(source_[position_])))
            {
                ++position_;
            }
        }

        bool consume(char expected)
        {
            if (peek() != expected)
            {
                return false;
            }
            ++position_;
            return true;
        }

        bool parse_string(std::string& out)
        {
            if (!consume('"'))
            {
                return false;
            }

            while (!done())
            {
                const char ch = source_[position_++];
                if (ch == '"')
                {
                    return true;
                }
                if (ch != '\\')
                {
                    out.push_back(ch);
                    continue;
                }
                if (done())
                {
                    return false;
                }

                const char escaped = source_[position_++];
                switch (escaped)
                {
                case '"':
                case '\\':
                case '/':
                    out.push_back(escaped);
                    break;
                case 'b':
                    out.push_back('\b');
                    break;
                case 'f':
                    out.push_back('\f');
                    break;
                case 'n':
                    out.push_back('\n');
                    break;
                case 'r':
                    out.push_back('\r');
                    break;
                case 't':
                    out.push_back('\t');
                    break;
                case 'u':
                {

                    std::optional<uint32_t> codepoint = parse_hex4(source_, position_);
                    if (!codepoint)
                    {
                        return false;
                    }
                    position_ += 4u;
                    if (*codepoint >= 0xD800u && *codepoint <= 0xDBFFu &&
                        position_ + 6u <= source_.size() &&
                        source_[position_] == '\\' &&
                        source_[position_ + 1u] == 'u')
                    {
                        std::optional<uint32_t> low = parse_hex4(source_, position_ + 2u);
                        if (low && *low >= 0xDC00u && *low <= 0xDFFFu)
                        {
                            position_ += 6u;
                            codepoint = 0x10000u + ((*codepoint - 0xD800u) << 10u) + (*low - 0xDC00u);
                        }
                    }
                    append_utf8(out, *codepoint);
                    break;
                }
                default:
                    return false;
                }
            }
            return false;
        }

        bool skip_value()
        {

            if (peek() == '"')
            {
                std::string ignored;
                return parse_string(ignored);
            }

            int depth = 0;
            bool inString = false;
            bool escaping = false;
            while (!done())
            {
                const char ch = source_[position_];
                if (inString)
                {
                    escaping = !escaping && ch == '\\';
                    if (!escaping && ch == '"')
                    {
                        inString = false;
                    }
                    ++position_;
                    continue;
                }

                if (ch == '"')
                {
                    inString = true;
                }
                else if (ch == '{' || ch == '[')
                {
                    ++depth;
                }
                else if (ch == '}' || ch == ']')
                {
                    if (depth == 0)
                    {
                        return true;
                    }
                    --depth;
                }
                else if (ch == ',' && depth == 0)
                {
                    return true;
                }
                ++position_;
            }
            return true;
        }

        std::string_view source_;
        std::size_t position_ = 0u;
    };

    std::string format_pattern(std::string pattern, const std::vector<std::string>& arguments)
    {

        for (std::size_t i = 0u; i < arguments.size(); ++i)
        {
            const std::string token = "{" + std::to_string(i) + "}";
            std::size_t at = 0u;
            while ((at = pattern.find(token, at)) != std::string::npos)
            {
                pattern.replace(at, token.size(), arguments[i]);
                at += arguments[i].size();
            }
        }
        return pattern;
    }
}

Text Text::literal(std::string literalValue)
{
    Text text = {};
    text.kind = TextKind::eLiteral;
    text.value = std::move(literalValue);
    return text;
}

Text Text::translatable(std::string key, std::string fallbackValue)
{
    Text text = {};
    text.kind = TextKind::eTranslatable;
    text.value = std::move(key);
    text.fallback = std::move(fallbackValue);
    return text;
}

Text Text::formatted(std::string key, std::vector<Text> textArguments, std::string fallbackValue)
{
    Text text = {};
    text.kind = TextKind::eFormatted;
    text.value = std::move(key);
    text.fallback = std::move(fallbackValue);
    text.arguments = std::move(textArguments);
    return text;
}

Text Text::plural(
    int64_t textCount,
    std::string singularKey,
    std::string pluralKey,
    std::string singularFallback,
    std::string textPluralFallback)
{
    Text text = {};
    text.kind = TextKind::ePlural;
    text.count = textCount;
    text.value = std::move(singularKey);
    text.pluralValue = std::move(pluralKey);
    text.fallback = std::move(singularFallback);
    text.pluralFallback = std::move(textPluralFallback);
    return text;
}

Text Text::number(double numberValue, int numberPrecision)
{
    Text text = {};
    text.kind = TextKind::eNumber;
    text.numericValue = numberValue;
    text.precision = numberPrecision;
    return text;
}

Text Text::join(std::vector<Text> values, std::string textSeparator)
{
    Text text = {};
    text.kind = TextKind::eJoin;
    text.arguments = std::move(values);
    text.separator = std::move(textSeparator);
    return text;
}

bool Localisation::load_directory(
    const std::filesystem::path& directory,
    bool mergeExisting)
{

    if (!std::filesystem::exists(directory))
    {
        Logger::fetch_logger()->print("Localisation directory missing: " + vibrance::path_utf8(directory));
        return false;
    }

    bool loadedAny = false;
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(directory))
    {
        if (!entry.is_regular_file() || entry.path().extension() != ".json")
        {
            continue;
        }
        loadedAny = load_file(entry.path(), {}, mergeExisting) || loadedAny;
    }
    return loadedAny;
}

bool Localisation::load_file(
    const std::filesystem::path& path,
    std::string locale,
    bool mergeExisting)
{
    if (locale.empty())
    {
        locale = vibrance::path_utf8(path.stem());
    }
    locale = normalise_locale_tag(locale);
    if (locale.empty())
    {
        return false;
    }

    const std::string source = read_text_file(path);
    if (source.empty())
    {
        Logger::fetch_logger()->print("Failed to read localisation file: " + vibrance::path_utf8(path));
        return false;
    }

    Dictionary parsed;
    FlatJsonObjectParser parser(source);
    if (!parser.parse(parsed))
    {
        Logger::fetch_logger()->print("Failed to parse localisation file: " + vibrance::path_utf8(path));
        return false;
    }

    if (mergeExisting)
    {
        Dictionary& dictionary = dictionaries_[locale];
        for (auto& [key, value] : parsed)
        {
            dictionary[std::move(key)] = std::move(value);
        }
    }
    else
    {
        dictionaries_[locale] = std::move(parsed);
    }
    Logger::fetch_logger()->print(
        std::string(mergeExisting ? "Merged localisation " : "Loaded localisation ") +
        locale +
        " from " +
        vibrance::path_utf8(path) +
        ".");
    return true;
}

void Localisation::clear()
{
    dictionaries_.clear();
}

bool Localisation::set_locale(std::string locale)
{
    locale = normalise_locale_tag(locale);
    if (locale.empty() || !has_locale(locale))
    {
        return false;
    }
    currentLocale_ = std::move(locale);
    return true;
}

const std::string& Localisation::locale() const
{
    return currentLocale_;
}

void Localisation::set_default_locale(std::string locale)
{
    locale = normalise_locale_tag(locale);
    if (!locale.empty())
    {
        defaultLocale_ = std::move(locale);
    }
}

const std::string& Localisation::default_locale() const
{
    return defaultLocale_;
}

std::vector<std::string> Localisation::available_locales() const
{
    std::vector<std::string> locales;
    locales.reserve(dictionaries_.size());
    for (const auto& [locale, _] : dictionaries_)
    {
        locales.push_back(locale);
    }
    std::sort(locales.begin(), locales.end());
    return locales;
}

bool Localisation::has_locale(std::string_view locale) const
{
    return dictionary_for(locale) != nullptr;
}

std::string Localisation::match_locale(std::string_view locale, std::string_view fallback) const
{
    const auto locales = available_locales();
    const std::vector<std::string_view> available(locales.begin(), locales.end());
    const auto selected = match_locale_tag(locale, available);
    if (!selected.empty()) return std::string(selected);
    return std::string(match_locale_tag(fallback, available));
}

bool Localisation::has_translation(std::string_view key, std::string_view locale) const
{
    return find_translation(key, locale.empty() ? currentLocale_ : locale) != nullptr;
}

std::string Localisation::translate(std::string_view key, std::string_view fallback) const
{

    return translate_for_locale(key, currentLocale_, fallback);
}

std::string Localisation::resolve(const Text& text) const
{
    switch (text.kind)
    {
    case TextKind::eLiteral:
        return text.value;
    case TextKind::eTranslatable:
        return translate(text.value, text.fallback);
    case TextKind::eFormatted:
    {
        std::vector<std::string> arguments;
        arguments.reserve(text.arguments.size());
        for (const Text& argument : text.arguments)
        {
            arguments.push_back(resolve(argument));
        }
        return format_pattern(translate(text.value, text.fallback), arguments);
    }
    case TextKind::ePlural:
    {
        const bool singular = text.count == 1 || text.count == -1;
        std::vector<std::string> arguments;
        arguments.push_back(resolve(Text::number(static_cast<double>(text.count), 0)));
        for (const Text& argument : text.arguments)
        {
            arguments.push_back(resolve(argument));
        }
        return format_pattern(
            translate(singular ? text.value : text.pluralValue, singular ? text.fallback : text.pluralFallback),
            arguments);
    }
    case TextKind::eNumber:
    {
        std::ostringstream out;
        if (text.precision >= 0)
        {
            out << std::fixed << std::setprecision(text.precision);
        }
        out << text.numericValue;
        return out.str();
    }
    case TextKind::eJoin:
    {
        std::string out;
        for (std::size_t i = 0u; i < text.arguments.size(); ++i)
        {
            if (i > 0u)
            {
                out += text.separator;
            }
            out += resolve(text.arguments[i]);
        }
        return out;
    }
    case TextKind::eEmpty:
    default:
        return {};
    }
}

std::string Localisation::all_text() const
{
    std::string out;
    for (const auto& [locale, dictionary] : dictionaries_)
    {
        out += locale;
        out.push_back('\n');
        for (const auto& [key, value] : dictionary)
        {
            out += key;
            out.push_back('\n');
            out += value;
            out.push_back('\n');
        }
    }
    return out;
}

std::string Localisation::locale_text(std::string_view locale) const
{
    const Dictionary* dictionary = dictionary_for(locale.empty() ? currentLocale_ : locale);
    if (!dictionary)
    {
        return {};
    }

    std::string out;
    for (const auto& [_, value] : *dictionary)
    {
        out += value;
        out.push_back('\n');
    }
    return out;
}

const Localisation::Dictionary* Localisation::dictionary_for(std::string_view locale) const
{
    const auto it = dictionaries_.find(normalise_locale_tag(locale));
    return it != dictionaries_.end() ? &it->second : nullptr;
}

const Localisation::Dictionary* Localisation::language_dictionary_for(std::string_view locale) const
{
    const std::string normalised = normalise_locale_tag(locale);
    const std::size_t underscore = normalised.find('_');
    if (underscore == std::string::npos)
    {
        return nullptr;
    }

    const std::string prefix = normalised.substr(0u, underscore + 1u);
    for (const auto& [candidate, dictionary] : dictionaries_)
    {
        if (candidate.rfind(prefix, 0u) == 0u)
        {
            return &dictionary;
        }
    }
    return nullptr;
}

const std::string* Localisation::find_translation(std::string_view key, std::string_view locale) const
{
    const Dictionary* dictionary = dictionary_for(locale);
    if (!dictionary)
    {
        return nullptr;
    }

    const auto it = dictionary->find(std::string(key));
    return it != dictionary->end() ? &it->second : nullptr;
}

std::string Localisation::translate_for_locale(std::string_view key, std::string_view locale, std::string_view fallback) const
{
    if (const std::string* value = find_translation(key, locale))
    {
        return *value;
    }
    if (const Dictionary* languageDictionary = language_dictionary_for(locale))
    {
        if (const auto it = languageDictionary->find(std::string(key)); it != languageDictionary->end())
        {
            return it->second;
        }
    }
    if (locale != defaultLocale_)
    {
        if (const std::string* value = find_translation(key, defaultLocale_))
        {
            return *value;
        }
    }
    if (defaultLocale_ != "en_us")
    {
        if (const std::string* value = find_translation(key, "en_us"))
        {
            return *value;
        }
    }
    if (!fallback.empty())
    {
        return std::string(fallback);
    }
    return std::string(key);
}
