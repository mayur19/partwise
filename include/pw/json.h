// A small JSON reader, enough for bench/budgets.json and report files.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pw::json {

struct Value {
  enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
  bool b = false;
  double num = 0;
  std::string str;
  std::vector<Value> arr;
  std::map<std::string, Value> obj;

  const Value& operator[](const std::string& key) const;  // Null value if absent
  bool has(const std::string& key) const { return obj.count(key) != 0; }
  std::string string_or(const std::string& fallback) const { return type == Type::String ? str : fallback; }
  double number_or(double fallback) const { return type == Type::Number ? num : fallback; }
};

Value parse(const std::string& text);  // throws pw::Error E_JSON
Value parse_file(const std::string& path);
std::string quote(const std::string& s);

}  // namespace pw::json
