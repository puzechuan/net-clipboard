#include "crypto.h"

#include <cstdio>
#include <cstdint>

#ifdef _WIN32
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#else
#include <unistd.h>
#endif

namespace nc {

bool random_bytes(void* out, std::size_t length) {
	if (!out || length == 0) return false;
#ifdef _WIN32
	return BCryptGenRandom(nullptr, static_cast<PUCHAR>(out), static_cast<ULONG>(length),
						   BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
#else
	FILE* f = std::fopen("/dev/urandom", "rb");
	if (!f) return false;
	std::size_t n = std::fread(out, 1, length, f);
	std::fclose(f);
	return n == length;
#endif
}

namespace {
const char kBase64Url[] =
	"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
}

std::string random_token(std::size_t byte_length) {
	if (byte_length == 0) return {};
	std::string bytes(byte_length, '\0');
	if (!random_bytes(&bytes[0], byte_length)) return {};
	std::string out;
	out.reserve((byte_length * 4 + 2) / 3);
	for (std::size_t i = 0; i < byte_length; i += 3) {
		std::uint32_t n = static_cast<unsigned char>(bytes[i]) << 16;
		if (i + 1 < byte_length) n |= static_cast<unsigned char>(bytes[i + 1]) << 8;
		if (i + 2 < byte_length) n |= static_cast<unsigned char>(bytes[i + 2]);
		out.push_back(kBase64Url[(n >> 18) & 63]);
		out.push_back(kBase64Url[(n >> 12) & 63]);
		if (i + 1 < byte_length) out.push_back(kBase64Url[(n >> 6) & 63]);
		if (i + 2 < byte_length) out.push_back(kBase64Url[n & 63]);
	}
	return out;
}

std::string uuid_v4() {
	unsigned char b[16];
	if (!random_bytes(b, sizeof(b))) return {};
	b[6] = static_cast<unsigned char>((b[6] & 0x0f) | 0x40);
	b[8] = static_cast<unsigned char>((b[8] & 0x3f) | 0x80);
	static const char kHex[] = "0123456789abcdef";
	std::string out(36, '-');
	int pos = 0;
	for (int i = 0; i < 16; ++i) {
		if (i == 4 || i == 6 || i == 8 || i == 10) out[pos++] = '-';
		out[pos++] = kHex[(b[i] >> 4) & 0x0f];
		out[pos++] = kHex[b[i] & 0x0f];
	}
	return out;
}

}  // namespace nc
