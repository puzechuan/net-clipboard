#include "config.h"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "util.h"

namespace nc {
namespace {

std::string trim(const std::string& s) {
	std::size_t a = 0, b = s.size();
	while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
	while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
	return s.substr(a, b - a);
}

int parse_int(const std::string& s, int fallback, int lo, int hi) {
	try {
		int v = std::stoi(s);
		return (v >= lo && v <= hi) ? v : fallback;
	} catch (...) {
		return fallback;
	}
}

}  // namespace

bool Config::load(const std::string& path, std::string* error) {
	config_path = path;
	std::ifstream in(path);
	if (in) {
		std::string line;
		while (std::getline(in, line)) {
			std::size_t hash = line.find('#');
			if (hash != std::string::npos) line = line.substr(0, hash);
			std::size_t eq = line.find('=');
			if (eq == std::string::npos) continue;
			std::string key = trim(line.substr(0, eq));
			std::string val = trim(line.substr(eq + 1));
			if (val.size() >= 2 && ((val.front() == '"' && val.back() == '"') ||
									(val.front() == '\'' && val.back() == '\''))) {
				val = val.substr(1, val.size() - 2);
			}
			if (key == "host") host = val;
			else if (key == "port") port = parse_int(val, port, 1, 65535);
			else if (key == "data_dir") data_dir = val;
			else if (key == "web_dir") web_dir = val;
			else if (key == "backend") backend = val;
			else if (key == "poll_interval") poll_interval = parse_int(val, poll_interval, 1, 3600);
			else if (key == "max_content_length") max_content_length = parse_int(val, max_content_length, 1024, 10 * 1024 * 1024);
			else if (key == "init_key_sha256") init_key_sha256 = val;
			else if (key == "device_name") device_name = val;
		}
	} else {
		// 默认配置文件不存在属正常情况
	}
	apply_env();
	if (host.empty()) host = "127.0.0.1";
	if (data_dir.empty()) data_dir = "/var/lib/net-clipboard";
	if (web_dir.empty()) web_dir = "/usr/share/net-clipboard/web";
	if (backend != "auto" && backend != "wayland" && backend != "x11" && backend != "internal") {
		if (error) *error = "不支持的剪切板后端: " + backend;
		return false;
	}
	return true;
}

void Config::apply_env() {
	if (const char* v = std::getenv("NC_HOST"); v && *v) host = v;
	if (const char* v = std::getenv("NC_PORT"); v && *v) port = parse_int(v, port, 1, 65535);
	if (const char* v = std::getenv("NC_DATA_DIR"); v && *v) data_dir = v;
	if (const char* v = std::getenv("NC_WEB_DIR"); v && *v) web_dir = v;
	if (const char* v = std::getenv("NC_BACKEND"); v && *v) backend = v;
	if (const char* v = std::getenv("NC_POLL_INTERVAL"); v && *v)
		poll_interval = parse_int(v, poll_interval, 1, 3600);
	if (const char* v = std::getenv("NC_MAX_CONTENT_LENGTH"); v && *v)
		max_content_length = parse_int(v, max_content_length, 1024, 10 * 1024 * 1024);
	if (const char* v = std::getenv("NC_INIT_KEY_SHA256"); v && *v) init_key_sha256 = v;
	if (const char* v = std::getenv("NC_DEVICE_NAME"); v && *v) device_name = v;
}

std::string Config::server_url() const { return "http://" + host + ":" + std::to_string(port); }

}  // namespace nc
