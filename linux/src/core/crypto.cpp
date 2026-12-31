#include "crypto.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#ifdef _MSC_VER
#pragma comment(lib, "bcrypt.lib")
#endif
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace nc {
namespace {

inline uint32_t rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); }

struct Sha256 {
	uint32_t state[8] = {
		0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
		0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
	};
	uint64_t bit_len = 0;
	std::array<uint8_t, 64> buffer{};
	std::size_t buffer_len = 0;

	static constexpr uint32_t k[64] = {
		0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u,
		0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
		0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u,
		0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
		0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
		0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
		0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
		0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
		0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au,
		0x5b9cca4fu, 0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
		0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
	};

	void transform(const uint8_t block[64]) {
		uint32_t w[64];
		for (int i = 0; i < 16; ++i) {
			w[i] = (uint32_t(block[i * 4]) << 24) | (uint32_t(block[i * 4 + 1]) << 16) |
				   (uint32_t(block[i * 4 + 2]) << 8) | uint32_t(block[i * 4 + 3]);
		}
		for (int i = 16; i < 64; ++i) {
			uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
			uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
			w[i] = w[i - 16] + s0 + w[i - 7] + s1;
		}
		uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
		uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
		for (int i = 0; i < 64; ++i) {
			uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
			uint32_t ch = (e & f) ^ (~e & g);
			uint32_t temp1 = h + s1 + ch + k[i] + w[i];
			uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
			uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
			uint32_t temp2 = s0 + maj;
			h = g; g = f; f = e; e = d + temp1;
			d = c; c = b; b = a; a = temp1 + temp2;
		}
		state[0] += a; state[1] += b; state[2] += c; state[3] += d;
		state[4] += e; state[5] += f; state[6] += g; state[7] += h;
	}

	void update(const void* data, std::size_t len) {
		const uint8_t* ptr = static_cast<const uint8_t*>(data);
		bit_len += uint64_t(len) * 8;
		while (len > 0) {
			std::size_t take = std::min(len, 64 - buffer_len);
			std::memcpy(buffer.data() + buffer_len, ptr, take);
			buffer_len += take;
			ptr += take;
			len -= take;
			if (buffer_len == 64) {
				transform(buffer.data());
				buffer_len = 0;
			}
		}
	}

	std::string final() {
		uint64_t bits = bit_len;
		uint8_t pad = 0x80;
		update(&pad, 1);
		uint8_t zero = 0;
		while (buffer_len != 56) update(&zero, 1);
		uint8_t length[8];
		for (int i = 0; i < 8; ++i) length[i] = uint8_t((bits >> (56 - i * 8)) & 0xff);
		update(length, 8);
		std::string out(32, '\0');
		for (int i = 0; i < 8; ++i) {
			out[i * 4] = char((state[i] >> 24) & 0xff);
			out[i * 4 + 1] = char((state[i] >> 16) & 0xff);
			out[i * 4 + 2] = char((state[i] >> 8) & 0xff);
			out[i * 4 + 3] = char(state[i] & 0xff);
		}
		return out;
	}
};

constexpr uint32_t Sha256::k[64];

}  // namespace

std::string sha256_bytes(const std::string& data) {
	Sha256 ctx;
	ctx.update(data.data(), data.size());
	return ctx.final();
}

std::string sha256_hex(const std::string& data) {
	static const char* hex = "0123456789abcdef";
	const std::string raw = sha256_bytes(data);
	std::string out;
	out.reserve(raw.size() * 2);
	for (unsigned char c : raw) {
		out.push_back(hex[c >> 4]);
		out.push_back(hex[c & 0x0f]);
	}
	return out;
}

std::string hmac_sha256(const std::string& key, const std::string& data) {
	std::string k = key;
	if (k.size() > 64) k = sha256_bytes(k);
	k.resize(64, '\0');
	std::string ipad(64, '\0'), opad(64, '\0');
	for (std::size_t i = 0; i < 64; ++i) {
		ipad[i] = char(uint8_t(k[i]) ^ 0x36);
		opad[i] = char(uint8_t(k[i]) ^ 0x5c);
	}
	Sha256 inner;
	inner.update(ipad.data(), ipad.size());
	inner.update(data.data(), data.size());
	std::string inner_digest = inner.final();
	Sha256 outer;
	outer.update(opad.data(), opad.size());
	outer.update(inner_digest.data(), inner_digest.size());
	return outer.final();
}

std::string pbkdf2_hmac_sha256(const std::string& password, const std::string& salt,
							   int iterations, int key_len) {
	if (iterations < 1 || key_len < 1) return {};
	std::string out;
	out.reserve(std::size_t(key_len));
	int block = 1;
	while (int(out.size()) < key_len) {
		std::string salt_block = salt;
		salt_block.push_back(char((block >> 24) & 0xff));
		salt_block.push_back(char((block >> 16) & 0xff));
		salt_block.push_back(char((block >> 8) & 0xff));
		salt_block.push_back(char(block & 0xff));
		std::string u = hmac_sha256(password, salt_block);
		std::string t = u;
		for (int i = 1; i < iterations; ++i) {
			u = hmac_sha256(password, u);
			for (std::size_t j = 0; j < t.size(); ++j) t[j] = char(uint8_t(t[j]) ^ uint8_t(u[j]));
		}
		out.append(t, 0, std::size_t(std::min(key_len - int(out.size()), int(t.size()))));
		++block;
	}
	return out;
}

std::string base64url_encode(const std::string& bytes) {
	static const char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
	std::string out;
	std::size_t i = 0;
	while (i + 2 < bytes.size()) {
		uint32_t v = (uint32_t(uint8_t(bytes[i])) << 16) | (uint32_t(uint8_t(bytes[i + 1])) << 8) |
					 uint32_t(uint8_t(bytes[i + 2]));
		out.push_back(alphabet[(v >> 18) & 63]);
		out.push_back(alphabet[(v >> 12) & 63]);
		out.push_back(alphabet[(v >> 6) & 63]);
		out.push_back(alphabet[v & 63]);
		i += 3;
	}
	std::size_t rest = bytes.size() - i;
	if (rest == 1) {
		uint32_t v = uint32_t(uint8_t(bytes[i])) << 16;
		out.push_back(alphabet[(v >> 18) & 63]);
		out.push_back(alphabet[(v >> 12) & 63]);
	} else if (rest == 2) {
		uint32_t v = (uint32_t(uint8_t(bytes[i])) << 16) | (uint32_t(uint8_t(bytes[i + 1])) << 8);
		out.push_back(alphabet[(v >> 18) & 63]);
		out.push_back(alphabet[(v >> 12) & 63]);
		out.push_back(alphabet[(v >> 6) & 63]);
	}
	return out;
}

std::string base64url_decode(const std::string& text) {
	auto value_of = [](char c) -> int {
		if (c >= 'A' && c <= 'Z') return c - 'A';
		if (c >= 'a' && c <= 'z') return c - 'a' + 26;
		if (c >= '0' && c <= '9') return c - '0' + 52;
		if (c == '-') return 62;
		if (c == '_') return 63;
		return -1;
	};
	std::string out;
	uint32_t acc = 0;
	int bits = 0;
	for (char c : text) {
		int v = value_of(c);
		if (v < 0) return {};
		acc = (acc << 6) | uint32_t(v);
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			out.push_back(char((acc >> bits) & 0xff));
		}
	}
	return out;
}

std::string random_bytes(std::size_t n) {
	std::string out(n, '\0');
	if (n == 0) return out;
#ifdef _WIN32
	BYTE* ptr = reinterpret_cast<BYTE*>(out.data());
	if (BCryptGenRandom(nullptr, ptr, static_cast<ULONG>(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
		return {};
	}
#else
	int fd = ::open("/dev/urandom", O_RDONLY);
	if (fd < 0) return {};
	std::size_t got = 0;
	while (got < n) {
		ssize_t r = ::read(fd, out.data() + got, n - got);
		if (r <= 0) break;
		got += std::size_t(r);
	}
	::close(fd);
	if (got < n) return {};
#endif
	return out;
}

std::string random_token(std::size_t byte_length) {
	return base64url_encode(random_bytes(byte_length));
}

bool constant_time_equal(const std::string& a, const std::string& b) {
	if (a.size() != b.size()) return false;
	volatile unsigned char diff = 0;
	for (std::size_t i = 0; i < a.size(); ++i) {
		diff |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i]);
	}
	return diff == 0;
}

std::string hash_password(const std::string& password, int iterations) {
	std::string salt = random_bytes(16);
	if (salt.empty() || iterations < 1000) return {};
	std::string digest = pbkdf2_hmac_sha256(password, salt, iterations, 32);
	return "pbkdf2$" + std::to_string(iterations) + "$" + base64url_encode(salt) + "$" +
		   base64url_encode(digest);
}

bool verify_password(const std::string& password, const std::string& stored) {
	std::size_t p1 = stored.find('$');
	if (p1 == std::string::npos || stored.substr(0, p1) != "pbkdf2") return false;
	std::size_t p2 = stored.find('$', p1 + 1);
	if (p2 == std::string::npos) return false;
	std::size_t p3 = stored.find('$', p2 + 1);
	if (p3 == std::string::npos) return false;
	int iterations = 0;
	try {
		iterations = std::stoi(stored.substr(p1 + 1, p2 - p1 - 1));
	} catch (...) {
		return false;
	}
	if (iterations < 1000 || iterations > 1000000) return false;
	std::string salt = base64url_decode(stored.substr(p2 + 1, p3 - p2 - 1));
	std::string expected = base64url_decode(stored.substr(p3 + 1));
	if (salt.size() != 16 || expected.size() != 32) return false;
	std::string actual = pbkdf2_hmac_sha256(password, salt, iterations, 32);
	return constant_time_equal(actual, expected);
}

}  // namespace nc
