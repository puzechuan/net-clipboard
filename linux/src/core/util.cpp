#include "util.h"

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#include <direct.h>
#include <sys/stat.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace nc {

int64_t now_seconds() { return static_cast<int64_t>(std::time(nullptr)); }

std::string iso8601(int64_t epoch_seconds) {
	std::time_t t = static_cast<std::time_t>(epoch_seconds);
	std::tm tm_utc{};
#ifdef _WIN32
	gmtime_s(&tm_utc, &t);
#else
	gmtime_r(&t, &tm_utc);
#endif
	char buf[64];
	std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
				  tm_utc.tm_year + 1900, tm_utc.tm_mon + 1, tm_utc.tm_mday,
				  tm_utc.tm_hour, tm_utc.tm_min, tm_utc.tm_sec);
	return buf;
}

std::string trim(const std::string& s) {
	std::size_t a = 0, b = s.size();
	while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
	while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
	return s.substr(a, b - a);
}

std::string url_encode(const std::string& value) {
	static const char kHex[] = "0123456789ABCDEF";
	std::string out;
	out.reserve(value.size());
	for (unsigned char c : value) {
		if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
			out.push_back(static_cast<char>(c));
		} else {
			out.push_back('%');
			out.push_back(kHex[c >> 4]);
			out.push_back(kHex[c & 0x0f]);
		}
	}
	return out;
}

bool valid_username(const std::string& name) {
	if (name.size() < 3 || name.size() > 32) return false;
	for (unsigned char c : name) {
		if (!std::isalnum(c) && c != '_' && c != '-') return false;
	}
	return true;
}

bool valid_password(const std::string& password) {
	return password.size() >= 8 && password.size() <= 128;
}

bool make_dirs(const std::string& path) {
	if (path.empty()) return false;
	std::string cur;
	std::size_t i = 0;
#ifdef _WIN32
	if (path.size() >= 2 && path[1] == ':') {
		cur = path.substr(0, 2);
		i = 2;
	}
#else
	if (path[0] == '/') {
		cur = "/";
		i = 1;
	}
#endif
	while (i <= path.size()) {
		std::size_t slash = path.find_first_of("/\\", i);
		std::string part = path.substr(i, slash == std::string::npos ? std::string::npos : slash - i);
		if (!part.empty()) {
			if (!cur.empty() && cur.back() != '/' && cur.back() != '\\') cur.push_back('/');
			cur += part;
#ifdef _WIN32
			if (_mkdir(cur.c_str()) != 0 && errno != EEXIST) return false;
#else
			if (::mkdir(cur.c_str(), 0750) != 0 && errno != EEXIST) return false;
#endif
		}
		if (slash == std::string::npos) break;
		i = slash + 1;
	}
	return true;
}

bool read_file(const std::string& path, std::string& out) {
	std::ifstream in(path, std::ios::binary);
	if (!in) return false;
	std::ostringstream ss;
	ss << in.rdbuf();
	out = ss.str();
	return true;
}

bool write_file_atomic(const std::string& path, const std::string& content) {
	std::string tmp = path + ".tmp";
	{
		std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
		if (!out) return false;
		out.write(content.data(), static_cast<std::streamsize>(content.size()));
		out.flush();
		if (!out.good()) return false;
	}
#ifdef _WIN32
	::remove(path.c_str());
#endif
	return std::rename(tmp.c_str(), path.c_str()) == 0;
}

}  // namespace nc
