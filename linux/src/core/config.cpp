#include "config.h"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "crypto.h"
#include "json.h"
#include "util.h"

namespace nc {
namespace {

std::string trim_line(const std::string& s) {
	std::size_t a = 0, b = s.size();
	while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
	while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
	return s.substr(a, b - a);
}

void apply_key(Config& cfg, const std::string& key, const std::string& value) {
	if (key == "server") cfg.server = value;
	else if (key == "token") cfg.token = value;
	else if (key == "username") cfg.username = value;
	else if (key == "device") cfg.device = value;
	else if (key == "device_id") cfg.device_id = value;
	else if (key == "backend") cfg.backend = value;
	else if (key == "poll_interval") {
		try { cfg.poll_interval = std::stoi(value); } catch (...) {}
	} 	else if (key == "auto_upload") cfg.auto_upload = (value == "1" || value == "true");
	else if (key == "auto_download") cfg.auto_download = (value == "1" || value == "true");
	else if (key == "panel_enabled") cfg.panel_enabled = (value == "1" || value == "true");
	else if (key == "panel_port") {
		try { cfg.panel_port = std::stoi(value); } catch (...) {}
	}
	else if (key == "panel_bind") cfg.panel_bind = value;
	else if (key == "panel_token") cfg.panel_token = value;
	else if (key == "history_sync_enabled") cfg.history_sync_enabled = (value == "1" || value == "true" || value == "yes");
	else if (key == "history_sync_shells") cfg.history_sync_shells = value;
	else if (key == "max_content_length") {
		try { cfg.max_content_length = std::stoi(value); } catch (...) {}
	} else if (key == "last_seen_id") {
		try { cfg.last_seen_id = std::stoll(value); } catch (...) {}
	}
}

void load_ini(const std::string& path, Config& cfg) {
	std::ifstream in(path);
	if (!in) return;
	std::string line;
	while (std::getline(in, line)) {
		line = trim_line(line);
		if (line.empty() || line[0] == '#' || line[0] == ';') continue;
		std::size_t eq = line.find('=');
		if (eq == std::string::npos) continue;
		apply_key(cfg, trim_line(line.substr(0, eq)), trim_line(line.substr(eq + 1)));
	}
}

std::string json_str(const Json& obj, const char* key, const std::string& fallback = "") {
	const Json* v = obj.get(key);
	return v && v->is_string() ? v->as_string() : fallback;
}

int json_int(const Json& obj, const char* key, int fallback) {
	const Json* v = obj.get(key);
	return v && v->is_number() ? v->as_int() : fallback;
}

bool json_bool(const Json& obj, const char* key, bool fallback) {
	const Json* v = obj.get(key);
	return v && v->is_bool() ? v->as_bool() : fallback;
}

}  // namespace

Config::Config() { user_config_path = default_user_config_path(); }

std::string Config::default_user_config_path() {
	if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg && *xdg == '/') {
		return std::string(xdg) + "/net-clipboard/config.json";
	}
	if (const char* home = std::getenv("HOME"); home && *home) {
		return std::string(home) + "/.config/net-clipboard/config.json";
	}
	return ".config/net-clipboard/config.json";
}

void Config::load() {
	if (const char* env_conf = std::getenv("NC_CONFIG"); env_conf && *env_conf) {
		system_config_path = env_conf;
	}
	if (const char* env_user = std::getenv("NC_USER_CONFIG"); env_user && *env_user) {
		user_config_path = env_user;
	}
	load_ini(system_config_path, *this);

	if (!user_config_path.empty() && user_config_path != system_config_path) {
		std::string text;
		Json doc;
		if (read_file(user_config_path, text) && Json::parse(text, doc)) {
			for (const char* key : {"server", "token", "username", "device", "device_id", "backend"}) {
				std::string v = json_str(doc, key);
				if (!v.empty()) apply_key(*this, key, v);
			}
			fallback_clipboard = json_str(doc, "fallback_clipboard");
			poll_interval = json_int(doc, "poll_interval", poll_interval);
			max_content_length = json_int(doc, "max_content_length", max_content_length);
			auto_upload = json_bool(doc, "auto_upload", auto_upload);
			auto_download = json_bool(doc, "auto_download", auto_download);
			panel_enabled = json_bool(doc, "panel_enabled", panel_enabled);
			panel_port = json_int(doc, "panel_port", panel_port);
			panel_bind = json_str(doc, "panel_bind", panel_bind);
			panel_token = json_str(doc, "panel_token", panel_token);
			history_sync_enabled = json_bool(doc, "history_sync_enabled", history_sync_enabled);
			if (!json_str(doc, "history_sync_shells").empty()) {
				history_sync_shells = json_str(doc, "history_sync_shells");
			}
			if (const Json* v = doc.get("last_seen_id"); v && v->is_number()) {
				last_seen_id = v->as_int();
			}
		}
	}

	if (const char* env = std::getenv("NC_SERVER"); env && *env) server = env;
	if (const char* env = std::getenv("NC_TOKEN"); env && *env) token = env;
	if (poll_interval < 1) poll_interval = 1;
	if (poll_interval > 300) poll_interval = 300;
	if (panel_port < 1 || panel_port > 65535) panel_port = 8765;
	panel_bind = trim(panel_bind);
	if (panel_bind.empty()) panel_bind = "127.0.0.1";
	if (trim(history_sync_shells).empty()) history_sync_shells = "bash,zsh,fish";
	if (max_content_length < 1) max_content_length = 100000;
	while (!server.empty() && server.back() == '/') server.pop_back();
	if (device_id.empty()) device_id = uuid_v4();
}

bool Config::save_user() const {
	if (user_config_path.empty()) return false;
	Json doc = Json::object();
	doc.set("server", Json::string(server_url()));
	doc.set("token", Json::string(token));
	doc.set("username", Json::string(username));
	doc.set("device", Json::string(device));
	doc.set("device_id", Json::string(device_id));
	doc.set("backend", Json::string(backend));
	doc.set("fallback_clipboard", Json::string(fallback_clipboard));
	doc.set("poll_interval", Json::integer(poll_interval));
	doc.set("auto_upload", Json::boolean(auto_upload));
	doc.set("auto_download", Json::boolean(auto_download));
	doc.set("max_content_length", Json::integer(max_content_length));
	doc.set("last_seen_id", Json::integer(last_seen_id));
	doc.set("panel_enabled", Json::boolean(panel_enabled));
	doc.set("panel_port", Json::integer(panel_port));
	doc.set("panel_bind", Json::string(panel_bind));
	doc.set("panel_token", Json::string(panel_token));
	doc.set("history_sync_enabled", Json::boolean(history_sync_enabled));
	doc.set("history_sync_shells", Json::string(history_sync_shells));
	std::size_t slash = user_config_path.rfind('/');
	if (slash != std::string::npos && !make_dirs(user_config_path.substr(0, slash))) return false;
	if (!write_file_atomic(user_config_path, doc.dump())) return false;
#ifndef _WIN32
	::chmod(user_config_path.c_str(), 0600);
#endif
	return true;
}

std::string Config::server_url() const {
	std::string s = trim(server);
	while (!s.empty() && s.back() == '/') s.pop_back();
	return s;
}

std::string Config::default_device_name() {
	char host[256] = {};
#ifndef _WIN32
	if (::gethostname(host, sizeof(host) - 1) != 0) host[0] = '\0';
#endif
	std::string h = trim(host);
	return h.empty() ? "Linux 桌面" : "Linux · " + h;
}

std::string Config::effective_device() const {
	return trim(device).empty() ? default_device_name() : trim(device);
}

}  // namespace nc
