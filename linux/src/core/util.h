#pragma once

#include <cstdint>
#include <string>

namespace nc {

int64_t now_seconds();
std::string iso8601(int64_t epoch_seconds);
std::string trim(const std::string& s);
std::string url_encode(const std::string& value);

bool valid_username(const std::string& name);
bool valid_password(const std::string& password);

bool make_dirs(const std::string& path);
bool read_file(const std::string& path, std::string& out);
bool write_file_atomic(const std::string& path, const std::string& content);

}  // namespace nc
