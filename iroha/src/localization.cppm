module;

#include <concepts>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

export module iroha:localization;

export namespace iroha {

struct TextLiteral { std::string value; };

using TextValue = std::variant<std::string, std::int64_t, double, bool>;
struct TextArgument { std::string name; TextValue value; };

inline TextArgument arg(std::string name, std::string_view value) {
    return {std::move(name), std::string(value)};
}
inline TextArgument arg(std::string name, bool value) { return {std::move(name), value}; }
inline TextArgument arg(std::string name, const char* value) { return arg(std::move(name), std::string_view(value)); }
inline TextArgument arg(std::string name, TextLiteral value) { return {std::move(name), std::move(value.value)}; }
template <std::integral T> requires (!std::same_as<T, bool>)
TextArgument arg(std::string name, T value) {
    if constexpr (std::unsigned_integral<T>) {
        if (static_cast<std::uintmax_t>(value) > INT64_MAX) throw std::out_of_range("Text integer exceeds int64 range");
    }
    return {std::move(name), static_cast<std::int64_t>(value)};
}
template <std::floating_point T>
TextArgument arg(std::string name, T value) { return {std::move(name), static_cast<double>(value)}; }

class Text {
public:
    Text() : literal_(true) {}
    Text(TextLiteral literal) : source_(std::move(literal.value)), literal_(true) {}

    static Text catalog(std::string id) {
        Text result;
        result.source_ = std::move(id);
        result.literal_ = false;
        return result;
    }

    Text fallback(std::string pattern) const {
        auto result = *this;
        result.fallback_ = std::move(pattern);
        return result;
    }

    template <std::same_as<TextArgument>... Args>
    Text operator()(Args... args) const {
        auto result = *this;
        (result.arguments_.insert_or_assign(std::move(args.name), std::move(args.value)), ...);
        return result;
    }

    bool is_literal() const { return literal_; }
    const std::string& source() const { return source_; }
    const std::optional<std::string>& fallback_pattern() const { return fallback_; }
    const auto& arguments() const { return arguments_; }
    bool operator==(const Text&) const = default;

private:
    std::string source_;
    bool literal_;
    std::optional<std::string> fallback_;
    std::map<std::string, TextValue, std::less<>> arguments_;
};

inline namespace literals {
inline Text operator""_t(const char* id, std::size_t size) { return Text::catalog(std::string(id, size)); }
}

struct Catalog {
    std::string locale;
    std::map<std::string, std::string, std::less<>> messages;
};

struct CatalogLoadReport {
    std::size_t loaded = 0;
    std::vector<std::string> diagnostics;
};

struct LocaleConfig;
struct ResolvedText;

class Catalogs {
public:
    void add_catalog(Catalog catalog);
    void add_catalog_yaml(std::string_view yaml);
    template <std::size_t N> void add_catalog(const char (&yaml)[N]) {
        add_catalog_yaml({yaml, N - (yaml[N - 1] == '\0')});
    }
    template <std::size_t N> void add_catalog(const unsigned char (&yaml)[N]) {
        add_catalog_yaml({reinterpret_cast<const char*>(yaml), N});
    }
    void add_catalog_file(const std::filesystem::path& path);
    CatalogLoadReport add_catalog_directory(const std::filesystem::path& path);

private:
    friend ResolvedText resolve_text(const Text&, const LocaleConfig&);
    const std::string* find(std::string_view locale, std::string_view id) const;
    std::map<std::string, Catalog, std::less<>> catalogs_;
};

struct LocaleConfig {
    std::vector<std::string> locales = {"en"};
    std::shared_ptr<const Catalogs> catalogs;
    std::string fallback_locale = "en";
};

[[nodiscard]] std::vector<std::string> system_locales();

struct ResolvedText {
    std::string value;
    std::vector<std::string> diagnostics;
};

[[nodiscard]] ResolvedText resolve_text(const Text& text, const LocaleConfig& config = {});

}
