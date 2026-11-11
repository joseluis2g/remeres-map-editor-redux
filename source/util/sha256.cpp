//////////////////////////////////////////////////////////////////////
// This file is part of Remere's Map Editor
//////////////////////////////////////////////////////////////////////
// Remere's Map Editor is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#include "util/sha256.h"

#include <array>
#include <bit>
#include <cstring>
#include <fstream>

namespace util {
namespace {

class Sha256 {
public:
	Sha256() :
		state { 0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au, 0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u } { }

	void update(const uint8_t* data, size_t size) {
		for (size_t i = 0; i < size; ++i) {
			buffer[buflen++] = data[i];
			if (buflen == 64) {
				transform(buffer.data());
				bitlen += 512;
				buflen = 0;
			}
		}
	}

	std::array<uint8_t, 32> finish() {
		size_t i = buflen;

		if (buflen < 56) {
			buffer[i++] = 0x80;
			while (i < 56) {
				buffer[i++] = 0x00;
			}
		} else {
			buffer[i++] = 0x80;
			while (i < 64) {
				buffer[i++] = 0x00;
			}
			transform(buffer.data());
			std::memset(buffer.data(), 0, 56);
		}

		bitlen += static_cast<uint64_t>(buflen) * 8u;
		for (int j = 0; j < 8; ++j) {
			buffer[63 - j] = static_cast<uint8_t>(bitlen >> (j * 8));
		}
		transform(buffer.data());

		std::array<uint8_t, 32> digest {};
		for (int j = 0; j < 8; ++j) {
			digest[j * 4 + 0] = static_cast<uint8_t>(state[j] >> 24);
			digest[j * 4 + 1] = static_cast<uint8_t>(state[j] >> 16);
			digest[j * 4 + 2] = static_cast<uint8_t>(state[j] >> 8);
			digest[j * 4 + 3] = static_cast<uint8_t>(state[j]);
		}
		return digest;
	}

private:
	static constexpr std::array<uint32_t, 64> k = {
		0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
		0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
		0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
		0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
		0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
		0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
		0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
		0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
	};

	void transform(const uint8_t* chunk) {
		std::array<uint32_t, 64> w {};
		for (int i = 0; i < 16; ++i) {
			w[i] = (static_cast<uint32_t>(chunk[i * 4]) << 24) |
				(static_cast<uint32_t>(chunk[i * 4 + 1]) << 16) |
				(static_cast<uint32_t>(chunk[i * 4 + 2]) << 8) |
				static_cast<uint32_t>(chunk[i * 4 + 3]);
		}
		for (int i = 16; i < 64; ++i) {
			const uint32_t s0 = std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
			const uint32_t s1 = std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
			w[i] = w[i - 16] + s0 + w[i - 7] + s1;
		}

		uint32_t a = state[0];
		uint32_t b = state[1];
		uint32_t c = state[2];
		uint32_t d = state[3];
		uint32_t e = state[4];
		uint32_t f = state[5];
		uint32_t g = state[6];
		uint32_t h = state[7];

		for (int i = 0; i < 64; ++i) {
			const uint32_t s1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
			const uint32_t ch = (e & f) ^ (~e & g);
			const uint32_t temp1 = h + s1 + ch + k[i] + w[i];
			const uint32_t s0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
			const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
			const uint32_t temp2 = s0 + maj;

			h = g;
			g = f;
			f = e;
			e = d + temp1;
			d = c;
			c = b;
			b = a;
			a = temp1 + temp2;
		}

		state[0] += a;
		state[1] += b;
		state[2] += c;
		state[3] += d;
		state[4] += e;
		state[5] += f;
		state[6] += g;
		state[7] += h;
	}

	std::array<uint32_t, 8> state {};
	std::array<uint8_t, 64> buffer {};
	uint64_t bitlen = 0;
	size_t buflen = 0;
};

std::string to_hex(const std::array<uint8_t, 32>& digest) {
	static constexpr char kHex[] = "0123456789abcdef";
	std::string out(64, '0');
	for (size_t i = 0; i < digest.size(); ++i) {
		out[i * 2] = kHex[digest[i] >> 4];
		out[i * 2 + 1] = kHex[digest[i] & 0x0F];
	}
	return out;
}

} // namespace

std::string sha256_hex(std::span<const uint8_t> data) {
	Sha256 hash;
	hash.update(data.data(), data.size());
	return to_hex(hash.finish());
}

std::string sha256_hex(std::string_view data) {
	return sha256_hex(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(data.data()), data.size()));
}

bool sha256_file(const std::filesystem::path& path, std::string& out_hex, std::string& error) {
	std::ifstream file(path, std::ios::binary);
	if (!file.is_open()) {
		error = "cannot open file: " + path.string();
		return false;
	}

	Sha256 hash;
	std::array<char, 64 * 1024> buffer {};
	while (file) {
		file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
		const std::streamsize read = file.gcount();
		if (read > 0) {
			hash.update(reinterpret_cast<const uint8_t*>(buffer.data()), static_cast<size_t>(read));
		}
	}
	if (!file.eof() && file.fail()) {
		error = "read error: " + path.string();
		return false;
	}
	out_hex = to_hex(hash.finish());
	return true;
}

} // namespace util
