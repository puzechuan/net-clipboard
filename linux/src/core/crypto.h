#pragma once

#include <cstddef>
#include <string>

namespace nc {

// SHA-256 / HMAC / PBKDF2 与编码工具，纯 C++17 实现，不依赖 OpenSSL。
std::string sha256_bytes(const std::string& data);
std::string sha256_hex(const std::string& data);
std::string hmac_sha256(const std::string& key, const std::string& data);
std::string pbkdf2_hmac_sha256(const std::string& password, const std::string& salt,
							   int iterations, int key_len = 32);

// 与既有 Worker 端 crypto.js 兼容的密码哈希格式：pbkdf2$<iterations>$<salt_b64url>$<hash_b64url>
std::string hash_password(const std::string& password, int iterations = 60000);
bool verify_password(const std::string& password, const std::string& stored);

std::string base64url_encode(const std::string& bytes);
std::string base64url_decode(const std::string& text);

// 密码学安全随机字节（Linux: /dev/urandom；Windows 测试构建: BCryptGenRandom）
std::string random_bytes(std::size_t n);
std::string random_token(std::size_t byte_length = 32);

bool constant_time_equal(const std::string& a, const std::string& b);

}  // namespace nc
