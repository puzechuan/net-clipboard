#pragma once

#include <cstddef>
#include <string>

namespace nc {

// 生成密码学安全的随机字节（Linux 读取 /dev/urandom）
bool random_bytes(void* out, std::size_t length);

// 生成 URL 安全的 base64url 随机令牌
std::string random_token(std::size_t byte_length = 32);

// 生成标准 UUID v4 字符串（用作设备 ID 与客户端上传标识）
std::string uuid_v4();

}  // namespace nc
