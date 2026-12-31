#include "json.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace nc {

namespace {

void append_utf8(std::string& out, uint32_t cp) {
	if (cp <= 0x7f) {
		out.push_back(char(cp));
	} else if (cp <= 0x7ff) {
		out.push_back(char(0xc0 | (cp >> 6)));
		out.push_back(char(0x80 | (cp & 0x3f)));
	} else if (cp <= 0xffff) {
		out.push_back(char(0xe0 | (cp >> 12)));
		out.push_back(char(0x80 | ((cp >> 6) & 0x3f)));
		out.push_back(char(0x80 | (cp & 0x3f)));
	} else if (cp <= 0x10ffff) {
		out.push_back(char(0xf0 | (cp >> 18)));
		out.push_back(char(0x80 | ((cp >> 12) & 0x3f)));
		out.push_back(char(0x80 | ((cp >> 6) & 0x3f)));
		out.push_back(char(0x80 | (cp & 0x3f)));
	} else {
		out.append("\xef\xbf\xbd");
	}
}

class Parser {
public:
	Parser(const std::string& text, std::string* error) : s_(text), err_(error) {}

	bool parse(Json& out) {
		skip_ws();
		if (!parse_value(out)) return false;
		skip_ws();
		if (pos_ != s_.size()) return fail("JSON 尾部存在多余字符");
		return true;
	}

private:
	const std::string& s_;
	std::size_t pos_ = 0;
	std::string* err_;

	bool fail(const char* message) {
		if (err_) *err_ = std::string(message) + " (位置 " + std::to_string(pos_) + ")";
		return false;
	}

	void skip_ws() {
		while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) {
			++pos_;
		}
	}

	bool parse_value(Json& out) {
		if (pos_ >= s_.size()) return fail("JSON 意外结束");
		char c = s_[pos_];
		if (c == '{') return parse_object(out);
		if (c == '[') return parse_array(out);
		if (c == '"') {
			std::string str;
			if (!parse_string(str)) return false;
			out = Json::string(str);
			return true;
		}
		if (c == 't') {
			if (!parse_literal("true")) return false;
			out = Json::boolean(true);
			return true;
		}
		if (c == 'f') {
			if (!parse_literal("false")) return false;
			out = Json::boolean(false);
			return true;
		}
		if (c == 'n') {
			if (!parse_literal("null")) return false;
			out = Json::null();
			return true;
		}
		if (c == '-' || (c >= '0' && c <= '9')) return parse_number(out);
		return fail("无法识别的 JSON 值");
	}

	bool parse_literal(const char* lit) {
		std::size_t len = std::strlen(lit);
		if (s_.compare(pos_, len, lit) != 0) return fail("字面量不匹配");
		pos_ += len;
		return true;
	}

	bool parse_hex4(uint32_t& cp) {
		if (pos_ + 4 > s_.size()) return fail("Unicode 转义不完整");
		cp = 0;
		for (int i = 0; i < 4; ++i) {
			char c = s_[pos_++];
			cp <<= 4;
			if (c >= '0' && c <= '9') cp |= uint32_t(c - '0');
			else if (c >= 'a' && c <= 'f') cp |= uint32_t(c - 'a' + 10);
			else if (c >= 'A' && c <= 'F') cp |= uint32_t(c - 'A' + 10);
			else return fail("非法的十六进制转义");
		}
		return true;
	}

	bool parse_string(std::string& out) {
		if (pos_ >= s_.size() || s_[pos_] != '"') return fail("字符串缺少起始引号");
		++pos_;
		out.clear();
		while (pos_ < s_.size()) {
			unsigned char c = static_cast<unsigned char>(s_[pos_++]);
			if (c == '"') return true;
			if (c < 0x20) return fail("字符串包含未转义的控制字符");
			if (c != '\\') {
				out.push_back(char(c));
				continue;
			}
			if (pos_ >= s_.size()) return fail("转义序列不完整");
			char esc = s_[pos_++];
			switch (esc) {
				case '"': out.push_back('"'); break;
				case '\\': out.push_back('\\'); break;
				case '/': out.push_back('/'); break;
				case 'b': out.push_back('\b'); break;
				case 'f': out.push_back('\f'); break;
				case 'n': out.push_back('\n'); break;
				case 'r': out.push_back('\r'); break;
				case 't': out.push_back('\t'); break;
				case 'u': {
					uint32_t cp = 0;
					if (!parse_hex4(cp)) return false;
					if (cp >= 0xd800 && cp <= 0xdbff) {
						if (pos_ + 2 > s_.size() || s_[pos_] != '\\' || s_[pos_ + 1] != 'u') {
							return fail("缺少低代理项");
						}
						pos_ += 2;
						uint32_t low = 0;
						if (!parse_hex4(low)) return false;
						if (low < 0xdc00 || low > 0xdfff) return fail("非法的低代理项");
						cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
					} else if (cp >= 0xdc00 && cp <= 0xdfff) {
						return fail("孤立的低代理项");
					}
					append_utf8(out, cp);
					break;
				}
				default: return fail("非法的转义字符");
			}
		}
		return fail("字符串缺少结束引号");
	}

	bool parse_number(Json& out) {
		std::size_t start = pos_;
		if (s_[pos_] == '-') ++pos_;
		if (pos_ >= s_.size()) return fail("非法的数字");
		if (s_[pos_] == '0') {
			++pos_;
		} else if (s_[pos_] >= '1' && s_[pos_] <= '9') {
			while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
		} else {
			return fail("非法的数字");
		}
		bool floating = false;
		if (pos_ < s_.size() && s_[pos_] == '.') {
			floating = true;
			++pos_;
			if (pos_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[pos_]))) return fail("非法的数字");
			while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
		}
		if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
			floating = true;
			++pos_;
			if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
			if (pos_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[pos_]))) return fail("非法的数字");
			while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) ++pos_;
		}
		std::string token = s_.substr(start, pos_ - start);
		if (!floating) {
			try {
				out = Json::integer(std::stoll(token));
				return true;
			} catch (...) {
				return fail("整数超出范围");
			}
		}
		try {
			out = Json::number(std::stod(token));
			return true;
		} catch (...) {
			return fail("浮点数超出范围");
		}
	}

	bool parse_array(Json& out) {
		++pos_;
		Json arr = Json::array();
		skip_ws();
		if (pos_ < s_.size() && s_[pos_] == ']') {
			++pos_;
			out = arr;
			return true;
		}
		while (true) {
			skip_ws();
			Json item;
			if (!parse_value(item)) return false;
			arr.push_back(std::move(item));
			skip_ws();
			if (pos_ >= s_.size()) return fail("数组未闭合");
			if (s_[pos_] == ']') {
				++pos_;
				out = arr;
				return true;
			}
			if (s_[pos_] != ',') return fail("数组缺少逗号分隔符");
			++pos_;
		}
	}

	bool parse_object(Json& out) {
		++pos_;
		Json obj = Json::object();
		skip_ws();
		if (pos_ < s_.size() && s_[pos_] == '}') {
			++pos_;
			out = obj;
			return true;
		}
		while (true) {
			skip_ws();
			std::string key;
			if (!parse_string(key)) return false;
			skip_ws();
			if (pos_ >= s_.size() || s_[pos_] != ':') return fail("对象缺少冒号");
			++pos_;
			skip_ws();
			Json value;
			if (!parse_value(value)) return false;
			obj.set(key, std::move(value));
			skip_ws();
			if (pos_ >= s_.size()) return fail("对象未闭合");
			if (s_[pos_] == '}') {
				++pos_;
				out = obj;
				return true;
			}
			if (s_[pos_] != ',') return fail("对象缺少逗号分隔符");
			++pos_;
		}
	}
};

void dump_string(const std::string& s, std::string& out) {
	static const char* hex = "0123456789abcdef";
	out.push_back('"');
	for (unsigned char c : s) {
		switch (c) {
			case '"': out.append("\\\""); break;
			case '\\': out.append("\\\\"); break;
			case '\b': out.append("\\b"); break;
			case '\f': out.append("\\f"); break;
			case '\n': out.append("\\n"); break;
			case '\r': out.append("\\r"); break;
			case '\t': out.append("\\t"); break;
			default:
				if (c < 0x20) {
					out.append("\\u00");
					out.push_back(hex[c >> 4]);
					out.push_back(hex[c & 0x0f]);
				} else {
					out.push_back(char(c));
				}
		}
	}
	out.push_back('"');
}

}  // namespace

Json Json::boolean(bool v) {
	Json j;
	j.type_ = Type::Bool;
	j.bool_ = v;
	return j;
}

Json Json::integer(int64_t v) {
	Json j;
	j.type_ = Type::Int;
	j.int_ = v;
	return j;
}

Json Json::number(double v) {
	Json j;
	j.type_ = Type::Double;
	j.double_ = v;
	return j;
}

Json Json::string(const std::string& v) {
	Json j;
	j.type_ = Type::String;
	j.str_ = v;
	return j;
}

Json Json::array() {
	Json j;
	j.type_ = Type::Array;
	return j;
}

Json Json::object() {
	Json j;
	j.type_ = Type::Object;
	return j;
}

bool Json::as_bool(bool fallback) const { return is_bool() ? bool_ : fallback; }
int64_t Json::as_int(int64_t fallback) const {
	if (type_ == Type::Int) return int_;
	if (type_ == Type::Double) return static_cast<int64_t>(double_);
	return fallback;
}
double Json::as_double(double fallback) const {
	if (type_ == Type::Int) return static_cast<double>(int_);
	if (type_ == Type::Double) return double_;
	return fallback;
}
std::string Json::as_string(const std::string& fallback) const {
	return is_string() ? str_ : fallback;
}
const std::vector<Json>& Json::as_array() const { return arr_; }
const std::map<std::string, Json>& Json::as_object() const { return obj_; }

Json& Json::set(const std::string& key, Json value) {
	if (type_ != Type::Object) {
		type_ = Type::Object;
		obj_.clear();
	}
	obj_[key] = std::move(value);
	return *this;
}

const Json* Json::get(const std::string& key) const {
	if (type_ != Type::Object) return nullptr;
	auto it = obj_.find(key);
	return it == obj_.end() ? nullptr : &it->second;
}

void Json::push_back(Json value) {
	if (type_ != Type::Array) {
		type_ = Type::Array;
		arr_.clear();
	}
	arr_.push_back(std::move(value));
}

std::size_t Json::size() const {
	if (type_ == Type::Array) return arr_.size();
	if (type_ == Type::Object) return obj_.size();
	return 0;
}

std::string Json::dump() const {
	switch (type_) {
		case Type::Null: return "null";
		case Type::Bool: return bool_ ? "true" : "false";
		case Type::Int: return std::to_string(int_);
		case Type::Double: {
			char buf[64];
			std::snprintf(buf, sizeof(buf), "%.17g", double_);
			return buf;
		}
		case Type::String: {
			std::string out;
			dump_string(str_, out);
			return out;
		}
		case Type::Array: {
			std::string out = "[";
			for (std::size_t i = 0; i < arr_.size(); ++i) {
				if (i) out.push_back(',');
				out.append(arr_[i].dump());
			}
			out.push_back(']');
			return out;
		}
		case Type::Object: {
			std::string out = "{";
			bool first = true;
			for (const auto& kv : obj_) {
				if (!first) out.push_back(',');
				first = false;
				dump_string(kv.first, out);
				out.push_back(':');
				out.append(kv.second.dump());
			}
			out.push_back('}');
			return out;
		}
	}
	return "null";
}

bool Json::parse(const std::string& text, Json& out, std::string* error) {
	Parser parser(text, error);
	return parser.parse(out);
}

std::string sanitize_utf8(const std::string& input) {
	std::string out;
	out.reserve(input.size());
	std::size_t i = 0;
	while (i < input.size()) {
		unsigned char c = static_cast<unsigned char>(input[i]);
		std::size_t len = 0;
		uint32_t cp = 0;
		if (c < 0x80) { len = 1; cp = c; }
		else if ((c & 0xe0) == 0xc0) { len = 2; cp = c & 0x1f; }
		else if ((c & 0xf0) == 0xe0) { len = 3; cp = c & 0x0f; }
		else if ((c & 0xf8) == 0xf0) { len = 4; cp = c & 0x07; }
		else { out.append("\xef\xbf\xbd"); ++i; continue; }

		bool valid = i + len <= input.size();
		if (valid) {
			for (std::size_t j = 1; j < len; ++j) {
				unsigned char b = static_cast<unsigned char>(input[i + j]);
				if ((b & 0xc0) != 0x80) { valid = false; break; }
				cp = (cp << 6) | (b & 0x3f);
			}
		}
		if (!valid || (len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) ||
			(len == 4 && cp < 0x10000) || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) {
			out.append("\xef\xbf\xbd");
			++i;
			continue;
		}
		out.append(input, i, len);
		i += len;
	}
	return out;
}

}  // namespace nc
