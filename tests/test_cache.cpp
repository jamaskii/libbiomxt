#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "biomxt/biomxt_converter.hpp"
#include "biomxt/biomxt_file.hpp"
#include "biomxt/cache/block_cache.hpp"

namespace fs = std::filesystem;

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "CHECK failed: " #cond " at " << __FILE__ << ":" << __LINE__ << std::endl; \
        std::abort(); \
    } \
} while (0)

static void test_block_cache_basics() {
    biomxt::BlockCache cache;
    CHECK(cache.get_memory_limit() == 128u * 1024u * 1024u);
    CHECK(cache.get_memory_used() == 0);

    const biomxt::UUID uuid = biomxt::UUID::generate();
    const biomxt::BlockKey k0(0, uuid);
    const biomxt::BlockKey k1(1, uuid);
    const biomxt::BlockKey missing(99, uuid);

    cache.set_memory_limit(1024);
    cache.insert(k0, std::vector<char>(100, 'a'));
    CHECK(cache.get_memory_used() > 0);
    const size_t used_one = cache.get_memory_used();

    cache.insert(k1, std::vector<char>(100, 'b'));
    const size_t used_two = cache.get_memory_used();
    CHECK(used_two > used_one);

    // Re-inserting an existing key must update it in place without use-after-free
    cache.insert(k0, std::vector<char>(100, 'x'));
    CHECK(cache.get_memory_used() == used_two);

    std::vector<char> buffer;
    CHECK(cache.get_block_data(k0, &buffer, 0, 100));
    CHECK(buffer.size() == 100);
    CHECK(buffer[0] == 'x');

    // Partial read
    std::vector<char> partial;
    CHECK(cache.get_block_data(k0, &partial, 50, 10));
    CHECK(partial.size() == 10);
    CHECK(partial[0] == 'x');

    // Out-of-range and overflow-safe range checks
    CHECK(!cache.get_block_data(k0, &buffer, 90, 20));
    CHECK(!cache.get_block_data(k0, &buffer, std::numeric_limits<size_t>::max(), 10));
    CHECK(!cache.get_block_data(missing, &buffer, 0, 1));

    // k0 was accessed most recently, so shrinking the limit to one entry keeps k0 and evicts k1
    cache.set_memory_limit(used_two / 2);
    CHECK(cache.get_memory_used() <= used_two / 2);
    CHECK(cache.get_memory_used() > 0);
    CHECK(cache.get_block_data(k0, &buffer, 0, 100));
    CHECK(!cache.get_block_data(k1, &buffer, 0, 100));

    // A zero limit evicts everything and rejects new inserts
    cache.set_memory_limit(0);
    CHECK(cache.get_memory_used() == 0);
    cache.insert(k0, std::vector<char>(10, 'z'));
    CHECK(cache.get_memory_used() == 0);
    CHECK(!cache.get_block_data(k0, &buffer, 0, 10));
}

static void test_file_cache(const fs::path& test_dir) {
    const fs::path csv = test_dir / "small.csv";
    const fs::path bmxt = test_dir / "small.bmxt";
    {
        std::ofstream out(csv);
        CHECK(out.is_open());
        out << ",a,b,c\nr0,1,2,3\nr1,4,5,6\nr2,7,8,9\nr3,10,11,12\n";
    }
    std::vector<std::string> warnings;
    const auto header = biomxt::csv_to_bmxt<float>(
        csv.string(), bmxt.string(), 8, 16, ',', biomxt::CompressAlgorithm::ZSTD, warnings);
    CHECK(header.block_count == 1);

    // Internal cache limit must be non-zero even when matrix is smaller than one block
    {
        biomxt::BiomxtFile file(bmxt.string());
        CHECK(file.is_open());
        CHECK(file.get_block_cache_memory_limit() > 0);
        const uint32_t limit = file.get_block_cache_memory_limit();
        CHECK(limit >= header.block_count * sizeof(float));  // sanity

        std::vector<char> buffer;
        std::vector<char> compressed;
        for (int i = 0; i < 5; ++i) {
            CHECK(file.read_block(0, buffer, &compressed));
            CHECK(buffer.size() == 12 * sizeof(float));
            CHECK(!compressed.empty());
        }
        // Row and column reads through the cache
        for (uint32_t r = 0; r < 4; ++r) {
            CHECK(file.read_row_data(r, buffer, nullptr));
            CHECK(buffer.size() == 3 * sizeof(float));
        }
        for (uint32_t c = 0; c < 3; ++c) {
            CHECK(file.read_column_data(c, buffer, nullptr));
            CHECK(buffer.size() == 4 * sizeof(float));
        }
    }

    // External cache: limit is owned by the caller and must be returned as-is
    {
        biomxt::BlockCache cache;
        cache.set_memory_limit(1024);
        biomxt::BiomxtFile file(bmxt.string(), &cache);
        CHECK(file.is_open());
        CHECK(file.get_block_cache_memory_limit() == 1024);
        std::vector<char> buffer;
        CHECK(file.read_block(0, buffer, nullptr));
        CHECK(cache.get_memory_used() > 0);
        // Read again to exercise the cache-hit path
        CHECK(file.read_block(0, buffer, nullptr));
        CHECK(buffer.size() == 12 * sizeof(float));
    }
}

static void test_failed_open(const biomxt::BlockCache* unused_cache) {
    (void)unused_cache;
    const std::string missing = (fs::temp_directory_path() / "biomxt_does_not_exist_12345.bmxt").string();

    {
        biomxt::BiomxtFile file(missing);
        CHECK(!file.is_open());
        CHECK(file.get_error_message().find("Cannot open") != std::string::npos);
        CHECK(file.get_header() == nullptr);
        CHECK(file.get_block_cache_memory_limit() == 0);
        CHECK(file.get_row_names().empty());
        CHECK(file.get_column_names().empty());
        std::vector<char> buffer;
        CHECK(!file.read_block(0, buffer, nullptr));
        CHECK(!file.read_row_data(0, buffer, nullptr));
        CHECK(!file.read_column_data(0, buffer, nullptr));
    }

    // Failed open with an external cache must not crash either
    {
        biomxt::BlockCache cache;
        biomxt::BiomxtFile file(missing, &cache);
        CHECK(!file.is_open());
        CHECK(file.get_block_cache_memory_limit() == 0);
    }
}

int main() {
    const fs::path test_dir = fs::temp_directory_path() / "biomxt_test_cache";
    fs::remove_all(test_dir);
    fs::create_directories(test_dir);

    test_block_cache_basics();
    test_file_cache(test_dir);
    test_failed_open(nullptr);

    fs::remove_all(test_dir);
    std::cout << "test_cache: all tests passed." << std::endl;
    return 0;
}
