#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace nc {

// 轻量 JSON 值类型，支持完整 UTF-8 / 转义 / 代理对解析与紧凑序列化。
class Json {
public:
	enum class Type { Null, Bool, Int, Double, String, Array, Object };

	Json() : type_(Type::Null) {}

	static Json null() { return Json(); }
	static Json boolean(bool v);
	static Json integer(int64_t v);
	static Json number(double v);
	static Json string(const std::string& v);
	static Json array();
	static Json object();

	Type type() const { return type_; }
	bool is_null() const { return type_ == Type::Null; }
	bool is_bool() const { return type_ == Type::Bool; }
	bool is_number() const { return type_ == Type::Int || type_ == Type::Double; }
	bool is_string() const { return type_ == Type::String; }
	bool is_array() const { return type_ == Type::Array; }
	bool is_object() const { return type_ == Type::Object; }

	bool as_bool(bool fallback = false) const;
	int64_t as_int(int64_t fallback = 0) const;
	double as_double(double fallback = 0) const;
	std::string as_string(const std::string& fallback = "") const;
	const std::vector<Json>& as_array() const;
	const std::map<std::string, Json>& as_object() const;

	Json& set(const std::string& key, Json value);
	const Json* get(const std::string& key) const;
	bool has(const std::string& key) const { return get(key) != nullptr; }
	void push_back(Json value);
	std::size_t size() const;

	std::string dump() const;
	static bool parse(const std::string& text, Json& out, std::string* error = nullptr);

private:
	Type type_;
	bool bool_ = false;
	int64_t int_ = 0;
	double double_ = 0;
	std::string str_;
	std::vector<Json> arr_;
	std::map<std::string, Json> obj_;
};

// 将可能包含非法 UTF-8 字节的文本清理为合法 UTF-8（非法字节替换为 U+FFFD）
std::string sanitize_utf8(const std::string& input);

}  // namespace nc
