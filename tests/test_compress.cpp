#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "biomxt/utils/compress_block.hpp"

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "CHECK failed: " #cond " at " << __FILE__ << ":" << __LINE__ << std::endl; \
        std::abort(); \
    } \
} while (0)

static std::vector<char> make_sample(size_t size) {
    std::vector<char> data(size);
    uint32_t state = 0x12345678u;
    for (size_t i = 0; i < size; ++i) {
        // Mix of repeated pattern and pseudo-random bytes
        state = state * 1664525u + 1013904223u;
        data[i] = (i % 17 == 0) ? static_cast<char>(state >> 24) : static_cast<char>(i % 7);
    }
    return data;
}

static void test_roundtrip(biomxt::CompressAlgorithm algo, const char* name) {
    for (size_t size : {size_t(1), size_t(255), size_t(4096), size_t(100000)}) {
        const std::vector<char> raw = make_sample(size);
        std::vector<char> compressed;
        std::string error;
        size_t compressed_size = 0;

        CHECK(biomxt::compress_block(algo, raw.data(), raw.size(), compressed, compressed_size, &error));
        CHECK(compressed_size > 0 && compressed_size <= compressed.size());

        std::vector<char> restored(size);
        CHECK(biomxt::decompress_block(algo, compressed.data(), compressed_size, restored.data(), restored.size(), &error));
        CHECK(std::memcmp(raw.data(), restored.data(), size) == 0);

        // Wrong raw size must be rejected
        if (size > 16) {
            std::vector<char> short_buf(size - 8);
            error.clear();
            const bool ok = biomxt::decompress_block(algo, compressed.data(), compressed_size, short_buf.data(), short_buf.size(), &error);
            CHECK(!ok && !error.empty());
        }

        // Corrupted compressed data must be rejected
        if (size >= 64) {
            std::vector<char> bad = compressed;
            bad[bad.size() / 2] ^= 0x5A;
            error.clear();
            const bool ok = biomxt::decompress_block(algo, bad.data(), bad.size(), restored.data(), restored.size(), &error);
            CHECK(!ok && !error.empty());
        }
    }
    std::cout << name << ": roundtrip/negative tests OK" << std::endl;
}

int main() {
    test_roundtrip(biomxt::CompressAlgorithm::ZSTD, "zstd");
    test_roundtrip(biomxt::CompressAlgorithm::GZIP, "gzip");
    test_roundtrip(biomxt::CompressAlgorithm::LZ4, "lz4");

    std::string error;
    std::vector<char> out;
    size_t out_size = 0;
    const biomxt::CompressAlgorithm unknown = static_cast<biomxt::CompressAlgorithm>(99);
    const char raw[] = "abc";
    std::vector<char> dst(3);
    CHECK(!biomxt::compress_block(unknown, raw, 3, out, out_size, &error));
    CHECK(error.find("Unsupported") != std::string::npos);
    error.clear();
    CHECK(!biomxt::decompress_block(unknown, raw, 3, dst.data(), 3, &error));
    CHECK(error.find("Unsupported") != std::string::npos);

    std::cout << "All compress_block tests passed." << std::endl;
    return 0;
}
