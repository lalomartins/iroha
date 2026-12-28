module;

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>
#include <unicode/locid.h>
#include <unicode/messageformat2.h>
#include <yaml-cpp/yaml.h>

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

Catalog parse_catalog(std::string_view source) {
    const auto yaml = YAML::Load(std::string(source));
    if (!yaml.IsMap() || !yaml["locale"].IsScalar() || !yaml["messages"].IsMap()) {
        throw std::invalid_argument("Catalog YAML requires a locale and a messages mapping");
    }
    Catalog catalog{.locale = yaml["locale"].Scalar()};
    for (const auto& entry : yaml["messages"]) {
        if (!entry.first.IsScalar() || !entry.second.IsScalar() || entry.first.Scalar().empty()
            || !catalog.messages.emplace(entry.first.Scalar(), entry.second.Scalar()).second) {
            throw std::invalid_argument("Catalog messages require unique, nonempty identifiers and scalar patterns");
        }
    }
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
    auto tag = std::string(locale.getName());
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
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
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

ResolvedText resolve_text(const Text& text, const LocaleConfig& config) {
    if (text.is_literal()) return {.value = text.source()};
    ResolvedText result{.value = "[missing text: " + text.source() + "]"};
    try {
        const auto locale = locale_for(config.locale);
        auto try_pattern = [&](std::string_view pattern, const icu::Locale& language) {
            try {
                result.value = format(pattern, text, language);
                return true;
            } catch (const std::exception& error) {
                result.diagnostics.push_back(text.source() + " (" + language.getName() + "): " + error.what());
                return false;
            }
        };
        if (config.catalogs) {
            const std::string exact = locale.getName();
            const std::string language = locale.getLanguage();
            if (auto pattern = config.catalogs->find(exact, text.source()); pattern && try_pattern(*pattern, locale)) return result;
            if (exact != language) {
                if (auto pattern = config.catalogs->find(language, text.source()); pattern && try_pattern(*pattern, locale)) return result;
            }
            if (!config.fallback_locale.empty()) {
                const auto fallback = locale_for(config.fallback_locale);
                const std::string tag = fallback.getName();
                if (tag != exact && tag != language) {
                    if (auto pattern = config.catalogs->find(tag, text.source()); pattern && try_pattern(*pattern, fallback)) return result;
                }
            }
        }
        if (text.fallback_pattern() && try_pattern(*text.fallback_pattern(), locale)) return result;
        result.diagnostics.push_back("Missing usable translation for " + text.source() + " in " + config.locale);
    } catch (const std::exception& error) {
        result.diagnostics.push_back(error.what());
    }
    return result;
}

}
