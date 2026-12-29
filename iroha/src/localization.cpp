module;

#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>
#include <unicode/locid.h>
#include <unicode/messageformat2.h>
#include <yaml-cpp/yaml.h>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

module iroha;

namespace iroha {
namespace {

icu::Locale locale_for(std::string_view tag) {
    UErrorCode status = U_ZERO_ERROR;
    auto locale = icu::Locale::forLanguageTag(icu::StringPiece(tag.data(), static_cast<int32_t>(tag.size())), status);
    if (tag.empty() || U_FAILURE(status) || locale.isBogus()) {
        throw std::invalid_argument("Invalid locale: " + std::string(tag));
    }
    return locale;
}

void read_messages(const YAML::Node& mapping, const std::string& prefix, Catalog& catalog,
    std::vector<YAML::Node>& ancestors) {
    if (std::ranges::any_of(ancestors, [&](const auto& ancestor) { return mapping.is(ancestor); })) {
        throw std::invalid_argument("Cyclic catalog mapping at " + prefix);
    }
    ancestors.push_back(mapping);
    for (const auto& entry : mapping) {
        if (!entry.first.IsScalar() || entry.first.Scalar().empty()) {
            throw std::invalid_argument("Catalog message keys must be nonempty scalars");
        }
        const auto id = prefix.empty() ? entry.first.Scalar() : prefix + "." + entry.first.Scalar();
        if (entry.second.IsMap()) {
            read_messages(entry.second, id, catalog, ancestors);
        } else if (!entry.second.IsScalar()) {
            throw std::invalid_argument("Catalog message must be a scalar pattern or a mapping: " + id);
        } else if (!catalog.messages.emplace(id, entry.second.Scalar()).second) {
            throw std::invalid_argument("Duplicate catalog message: " + id);
        }
    }
    ancestors.pop_back();
}

Catalog parse_catalog(std::string_view source) {
    const auto yaml = YAML::Load(std::string(source));
    if (!yaml.IsMap() || !yaml["locale"].IsScalar() || !yaml["messages"].IsMap()) {
        throw std::invalid_argument("Catalog YAML requires a locale and a messages mapping");
    }
    Catalog catalog{.locale = yaml["locale"].Scalar()};
    std::vector<YAML::Node> ancestors;
    read_messages(yaml["messages"], "", catalog, ancestors);
    return catalog;
}

icu::UnicodeString utf8(std::string_view text) {
    return icu::UnicodeString::fromUTF8(icu::StringPiece(text.data(), static_cast<int32_t>(text.size())));
}

std::string format(std::string_view pattern, const Text& text, const icu::Locale& locale) {
    using namespace icu::message2;
    UErrorCode status = U_ZERO_ERROR;
    UParseError error{};
    MessageFormatter::Builder builder(status);
    auto formatter = builder.setLocale(locale).setErrorHandlingBehavior(MessageFormatter::U_MF_STRICT)
        .setPattern(utf8(pattern), error, status).build(status);
    if (U_FAILURE(status)) {
        throw std::runtime_error(std::string(u_errorName(status)) + " at pattern offset " + std::to_string(error.offset));
    }
    std::map<icu::UnicodeString, Formattable> args;
    for (const auto& [name, value] : text.arguments()) {
        args.emplace(utf8(name), std::visit([](const auto& item) -> Formattable {
            using T = std::remove_cvref_t<decltype(item)>;
            if constexpr (std::is_same_v<T, std::string>) return Formattable(utf8(item));
            else if constexpr (std::is_same_v<T, bool>) return Formattable(utf8(item ? "true" : "false"));
            else return Formattable(item);
        }, value));
    }
    MessageArguments arguments(args, status);
    auto output = formatter.formatToString(arguments, status);
    if (U_FAILURE(status)) throw std::runtime_error(u_errorName(status));
    std::string result;
    return output.toUTF8String(result);
}

}

void Catalogs::add_catalog(Catalog catalog) {
    if (catalog.messages.contains("")) throw std::invalid_argument("Catalog identifier cannot be empty");
    auto locale = locale_for(catalog.locale);
    auto tag = std::string(locale.getBaseName());
    auto [entry, inserted] = catalogs_.try_emplace(tag, std::move(catalog));
    if (!inserted) {
        for (auto& [id, pattern] : catalog.messages) entry->second.messages.insert_or_assign(id, std::move(pattern));
    }
}

void Catalogs::add_catalog_yaml(std::string_view yaml) { add_catalog(parse_catalog(yaml)); }

void Catalogs::add_catalog_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open catalog: " + path.string());
    try {
        add_catalog_yaml(std::string(std::istreambuf_iterator<char>(input), {}));
    } catch (const std::exception& error) {
        throw std::runtime_error(path.string() + ": " + error.what());
    }
}

CatalogLoadReport Catalogs::add_catalog_directory(const std::filesystem::path& directory) {
    std::vector<std::filesystem::path> paths;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(directory)) {
        if (entry.is_regular_file() && entry.path().extension() == ".yaml") paths.push_back(entry.path());
    }
    std::ranges::sort(paths);
    CatalogLoadReport report;
    for (const auto& path : paths) {
        try {
            add_catalog_file(path);
            ++report.loaded;
        } catch (const std::exception& error) {
            report.diagnostics.push_back(error.what());
        }
    }
    return report;
}

const std::string* Catalogs::find(std::string_view locale, std::string_view id) const {
    const auto catalog = catalogs_.find(locale);
    if (catalog == catalogs_.end()) return nullptr;
    const auto entry = catalog->second.messages.find(id);
    return entry == catalog->second.messages.end() ? nullptr : &entry->second;
}

std::vector<std::string> system_locales() {
    std::vector<std::string> result;
    auto add = [&result](const icu::Locale& locale) {
        UErrorCode status = U_ZERO_ERROR;
        auto tag = locale.toLanguageTag<std::string>(status);
        if (U_SUCCESS(status) && !tag.empty() && tag != "und"
            && std::ranges::find(result, tag) == result.end()) result.push_back(std::move(tag));
    };
    auto environment = [](const char* name) -> std::string {
#ifdef _WIN32
        char* value = nullptr;
        std::size_t size = 0;
        const auto error = _dupenv_s(&value, &size, name);
        std::unique_ptr<char, decltype(&std::free)> storage(value, &std::free);
        return error == 0 && storage ? storage.get() : "";
#else
        const auto* value = std::getenv(name);
        return value ? value : "";
#endif
    };
    auto effective = environment("LC_ALL");
    if (effective.empty()) effective = environment("LC_MESSAGES");
    if (effective.empty()) effective = environment("LANG");
    auto is_posix = [](std::string_view locale) {
        const auto name = locale.substr(0, locale.find_first_of(".@"));
        return name == "C" || name == "POSIX";
    };
    const auto preferred_list = environment("LANGUAGE");
    std::string_view preferred = preferred_list;
    if (is_posix(effective)) return result;
    if (!effective.empty() || !preferred.empty()) {
        auto add_posix = [&](std::string_view value) {
            if (value.empty() || is_posix(value)) return;
            auto locale = icu::Locale::createCanonical(std::string(value).c_str());
            if (!locale.isBogus()) add(locale);
        };
        while (!preferred.empty()) {
            const auto separator = preferred.find(':');
            const auto entry = preferred.substr(0, separator);
            if (is_posix(entry)) return result;
            add_posix(entry);
            if (separator == std::string_view::npos) break;
            preferred.remove_prefix(separator + 1);
        }
        add_posix(effective);
        return result;
    }

#ifdef _WIN32
    ULONG count = 0, size = 0;
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) && size) {
        std::vector<wchar_t> languages(size);
        if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, languages.data(), &size)) {
            for (const wchar_t* next = languages.data(); *next; next += std::wcslen(next) + 1) {
                std::string tag;
                icu::UnicodeString(next).toUTF8String(tag);
                try { add(locale_for(tag)); } catch (const std::invalid_argument&) {}
            }
        }
    }
    if (result.empty()) {
        wchar_t name[LOCALE_NAME_MAX_LENGTH];
        if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH)) {
            std::string tag;
            icu::UnicodeString(name).toUTF8String(tag);
            try { add(locale_for(tag)); } catch (const std::invalid_argument&) {}
        }
    }
#endif
    return result;
}

ResolvedText resolve_text(const Text& text, const LocaleConfig& config) {
    if (text.is_literal()) return {.value = text.source()};
    ResolvedText result{.value = "[missing text: " + text.source() + "]"};
    try {
        auto try_pattern = [&](std::string_view pattern, const icu::Locale& language) {
            try {
                result.value = format(pattern, text, language);
                return true;
            } catch (const std::exception& error) {
                result.diagnostics.push_back(text.source() + " (" + language.getName() + "): " + error.what());
                return false;
            }
        };
        std::optional<icu::Locale> first_locale;
        auto try_locale = [&](std::string_view tag) {
            try {
                auto locale = locale_for(tag);
                if (!first_locale) first_locale = locale;
                if (!config.catalogs) return false;
                std::string candidate = locale.getBaseName();
                for (;;) {
                    if (auto pattern = config.catalogs->find(candidate, text.source()); pattern && try_pattern(*pattern, locale)) return true;
                    const auto separator = candidate.rfind('_');
                    if (separator == std::string::npos) break;
                    candidate.resize(separator);
                }
            } catch (const std::invalid_argument& error) {
                result.diagnostics.push_back(error.what());
            }
            return false;
        };
        for (const auto& tag : config.locales) if (try_locale(tag)) return result;
        if (!config.fallback_locale.empty()
            && std::ranges::find(config.locales, config.fallback_locale) == config.locales.end()
            && try_locale(config.fallback_locale)) return result;
        if (text.fallback_pattern()
            && try_pattern(*text.fallback_pattern(), first_locale.value_or(icu::Locale::getEnglish()))) return result;
        result.diagnostics.push_back("Missing usable translation for " + text.source());
    } catch (const std::exception& error) {
        result.diagnostics.push_back(error.what());
    }
    return result;
}

}
