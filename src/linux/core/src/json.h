#pragma once

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

// The little JSON the voice room's and guest rooms' events need: kannu_core has no JSON library,
// and these events come from other devices, so the reader takes any valid JSON and refuses the
// rest.
namespace kannu::json {

struct Value;
using Array = std::vector<Value>;
// In the order written. No two keys are equal.
using Object = std::vector<std::pair<std::string, Value>>;

struct Value {
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> data;

    const Value* member(const std::string& key) const;
    const std::string* string() const { return std::get_if<std::string>(&data); }
    const double* number() const { return std::get_if<double>(&data); }
    const Object* object() const { return std::get_if<Object>(&data); }
    const Array* array() const { return std::get_if<Array>(&data); }
    const bool* boolean() const { return std::get_if<bool>(&data); }
    bool isNull() const { return std::holds_alternative<std::nullptr_t>(data); }
};

// Nil for text that is not one JSON value in UTF-8, and for an object with a key written twice,
// which other readers take the first or the last of. A number a double cannot hold reads as
// infinity.
std::optional<Value> parse(const std::string& text);

// The text in quotes, escaped as Swift's JSONEncoder does with slashes left as they are.
std::string quoted(const std::string& text);

}  // namespace kannu::json
