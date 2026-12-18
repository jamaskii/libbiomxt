#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include "biomxt/biomxt_converter.hpp"
#include "biomxt/biomxt_file.hpp"

namespace fs = std::filesystem;

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "CHECK failed: " #cond " at " << __FILE__ << ":" << __LINE__ << std::endl; \
        std::abort(); \
    } \
} while (0)

static fs::path TEST_DIR;

static void write_text(const fs::path& path, const std::string& content) {
    std::ofstream out(path);
    CHECK(out.is_open());
    out << content;
}

static std::vector<char> read_bytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    CHECK(in.is_open());
    return std::vector<char>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

static void write_bytes(const fs::path& path, const std::vector<char>& data) {
    std::ofstream out(path, std::ios::binary);
    CHECK(out.is_open());
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    CHECK(out.good());
}

template <typename T>
static void test_dtype_roundtrip(const std::string& name, const std::vector<std::vector<T>>& values, biomxt::CompressAlgorithm algo) {
    const fs::path csv_path = TEST_DIR / (name + ".csv");
    const fs::path bmxt_path = TEST_DIR / (name + ".bmxt");

    {
        std::ofstream out(csv_path);
        CHECK(out.is_open());
        out << "row";
        for (size_t c = 0; c < values[0].size(); ++c) out << ",c" << c;
        out << "\n";
        for (size_t r = 0; r < values.size(); ++r) {
            out << "r" << r;
            for (const T value : values[r]) {
                out << "," << std::setprecision(std::numeric_limits<T>::max_digits10) << value;
            }
            out << "\n";
        }
    }

    std::vector<std::string> warnings;
    const auto header = biomxt::csv_to_bmxt<T>(
        csv_path.string(), bmxt_path.string(), 3, 2, ',', algo, warnings);
    CHECK(header.nrow == values.size());
    CHECK(header.ncol == values[0].size());
    CHECK(header.block_count == 6);  // ceil(4/3) * ceil(5/2)
    CHECK(header.dtype == biomxt::dtype_from_type<T>::value);
    CHECK(header.algo == algo);
    CHECK(warnings.empty());

    biomxt::BiomxtFile file(bmxt_path.string());
    CHECK(file.is_open());
    CHECK(file.get_header() != nullptr);
    CHECK(file.get_header()->nrow == values.size());
    CHECK(file.get_header()->ncol == values[0].size());
    CHECK(file.get_row_names().size() == values.size());
    CHECK(file.get_column_names().size() == values[0].size());
    CHECK(file.get_row_names()[2] == "r2");
    CHECK(file.get_column_names()[1] == "c1");
    CHECK(file.get_block_cache_memory_limit() > 0);

    // Read every row by index
    for (uint32_t r = 0; r < values.size(); ++r) {
        std::vector<char> buffer;
        CHECK(file.read_row_data(r, buffer, nullptr));
        CHECK(buffer.size() == values[r].size() * sizeof(T));
        const T* row = reinterpret_cast<const T*>(buffer.data());
        for (size_t c = 0; c < values[r].size(); ++c) {
            CHECK(row[c] == values[r][c]);
        }
    }

    // Read a row by name
    {
        std::vector<char> buffer;
        CHECK(file.read_row_data(std::string("r2"), buffer, nullptr));
        CHECK(buffer.size() == values[2].size() * sizeof(T));
        const T* row = reinterpret_cast<const T*>(buffer.data());
        for (size_t c = 0; c < values[2].size(); ++c) {
            CHECK(row[c] == values[2][c]);
        }
    }

    // Read every column by index (includes partial-width and partial-height blocks)
    for (uint32_t c = 0; c < values[0].size(); ++c) {
        std::vector<char> buffer;
        CHECK(file.read_column_data(c, buffer, nullptr));
        CHECK(buffer.size() == values.size() * sizeof(T));
        const T* column = reinterpret_cast<const T*>(buffer.data());
        for (size_t r = 0; r < values.size(); ++r) {
            CHECK(column[r] == values[r][c]);
        }
    }

    // Read a column by name
    {
        std::vector<char> buffer;
        CHECK(file.read_column_data(std::string("c3"), buffer, nullptr));
        CHECK(buffer.size() == values.size() * sizeof(T));
        const T* column = reinterpret_cast<const T*>(buffer.data());
        for (size_t r = 0; r < values.size(); ++r) {
            CHECK(column[r] == values[r][3]);
        }
    }

    // Name/index lookups
    {
        std::vector<uint32_t> indices;
        CHECK(file.get_row_indices({"r0", "r4"}, indices));
        CHECK(indices.size() == 2 && indices[0] == 0 && indices[1] == 4);
        CHECK(file.get_column_indices({"c1", "c3"}, indices));
        CHECK(indices.size() == 2 && indices[0] == 1 && indices[1] == 3);
        std::vector<std::string> names;
        CHECK(file.get_row_names({0, 4}, names));
        CHECK(names.size() == 2 && names[0] == "r0" && names[1] == "r4");
    }

    // Full-size block read repeated (cache hit path)
    {
        std::vector<char> block_buffer;
        std::vector<char> compressed;
        CHECK(file.read_block(0, block_buffer, &compressed));
        CHECK(block_buffer.size() == 3 * 2 * sizeof(T));
        CHECK(!compressed.empty());
        CHECK(file.read_block(0, block_buffer, &compressed));
        CHECK(block_buffer.size() == 3 * 2 * sizeof(T));
    }

    // Last partial block (1x1) must be resized to its raw size on both miss and hit
    {
        std::vector<char> block_buffer(4096, 0);
        CHECK(file.read_block(5, block_buffer, nullptr));
        CHECK(block_buffer.size() == sizeof(T));
        block_buffer.resize(4096);
        CHECK(file.read_block(5, block_buffer, nullptr));
        CHECK(block_buffer.size() == sizeof(T));
    }
}

static void expect_runtime_error(const fs::path& csv_path, const fs::path& bmxt_path, const std::string& needle, std::vector<std::string>* warnings_out = nullptr) {
    std::vector<std::string> warnings;
    bool threw = false;
    try {
        (void)biomxt::csv_to_bmxt<float>(
            csv_path.string(), bmxt_path.string(), 3, 2, ',', biomxt::CompressAlgorithm::ZSTD, warnings);
    } catch (const std::runtime_error& e) {
        threw = true;
        const std::string message = e.what();
        if (message.find(needle) == std::string::npos) {
            std::cerr << "Expected error containing \"" << needle << "\", got: " << message << std::endl;
            std::abort();
        }
    }
    CHECK(threw);
    if (warnings_out) *warnings_out = warnings;
}

static void test_conversion_errors() {
    const fs::path bmxt = TEST_DIR / "error.bmxt";
    std::vector<std::string> warnings;

    // Extra cells on a data line must be rejected, not silently dropped
    write_text(TEST_DIR / "extra.csv", ",a,b\nr0,1,2\nr1,3,4,999\n");
    expect_runtime_error(TEST_DIR / "extra.csv", bmxt, "Line 3 has error");

    // Fewer cells than the header
    write_text(TEST_DIR / "fewer.csv", ",a,b\nr0,1\n");
    expect_runtime_error(TEST_DIR / "fewer.csv", bmxt, "Line 2 has 1 cells");

    // Unclosed quote in a data line
    write_text(TEST_DIR / "unclosed_data.csv", ",a,b\nr0,\"1,2\n");
    expect_runtime_error(TEST_DIR / "unclosed_data.csv", bmxt, "Line 2 has error");
    write_text(TEST_DIR / "unclosed_data2.csv", ",a,b\nr0,\"1,2\n");
    expect_runtime_error(TEST_DIR / "unclosed_data2.csv", bmxt, "Unclosed quote");

    // Unclosed quote in the header
    write_text(TEST_DIR / "unclosed_header.csv", "\"a,b\nr0,1,2\n");
    expect_runtime_error(TEST_DIR / "unclosed_header.csv", bmxt, "Header line 1 has error");

    // Empty cell: warning must be recorded and the error must include line/cell
    write_text(TEST_DIR / "empty_cell.csv", ",a,b\nr0,1,\nr1,2,3\n");
    expect_runtime_error(TEST_DIR / "empty_cell.csv", bmxt, "Line 2 cell 2 has error", &warnings);
    CHECK(warnings.size() == 1);
    CHECK(warnings[0].find("empty cell 2") != std::string::npos);

    // Invalid header (no data columns) and empty input
    write_text(TEST_DIR / "one_col.csv", "row\nr0\n");
    expect_runtime_error(TEST_DIR / "one_col.csv", bmxt, "at least one data column");
    write_text(TEST_DIR / "empty_input.csv", "");
    expect_runtime_error(TEST_DIR / "empty_input.csv", bmxt, "empty or has no header");

    // Invalid block size / algorithm / data type lookups
    write_text(TEST_DIR / "valid.csv", ",a,b\nr0,1,2\n");
    {
        bool threw = false;
        try {
            (void)biomxt::csv_to_bmxt<float>((TEST_DIR / "valid.csv").string(), bmxt.string(), 0, 2, ',', biomxt::CompressAlgorithm::ZSTD, warnings);
        } catch (const std::invalid_argument&) {
            threw = true;
        }
        CHECK(threw);

        threw = false;
        try {
            (void)biomxt::csv_to_bmxt<float>((TEST_DIR / "valid.csv").string(), bmxt.string(), 2, 2, ',', biomxt::CompressAlgorithm::INVALID, warnings);
        } catch (const std::invalid_argument&) {
            threw = true;
        }
        CHECK(threw);

        // Block size must fit in uint32 raw_size (65536 * 65536 * 4 overflows).
        threw = false;
        try {
            (void)biomxt::csv_to_bmxt<float>((TEST_DIR / "valid.csv").string(), bmxt.string(), 65536, 65536, ',', biomxt::CompressAlgorithm::ZSTD, warnings);
        } catch (const std::invalid_argument&) {
            threw = true;
        }
        CHECK(threw);
    }
    CHECK(biomxt::algo_from_string("zstd") == biomxt::CompressAlgorithm::ZSTD);
    CHECK(biomxt::algo_from_string("gzip") == biomxt::CompressAlgorithm::GZIP);
    CHECK(biomxt::algo_from_string("lz4") == biomxt::CompressAlgorithm::LZ4);
    CHECK(biomxt::algo_from_string("bogus") == biomxt::CompressAlgorithm::INVALID);
}

static void test_duplicate_names() {
    // Duplicate row/column names are allowed; name lookups resolve to the
    // first occurrence.
    const fs::path csv = TEST_DIR / "duplicate_names.csv";
    const fs::path bmxt = TEST_DIR / "duplicate_names.bmxt";
    write_text(csv,
        ",a,a,b\n"
        "r0,1,10,100\n"
        "r0,2,20,200\n"
        "r1,3,30,300\n");

    std::vector<std::string> warnings;
    const auto header = biomxt::csv_to_bmxt<float>(
        csv.string(), bmxt.string(), 2, 2, ',', biomxt::CompressAlgorithm::ZSTD, warnings);
    CHECK(header.nrow == 3);
    CHECK(header.ncol == 3);
    CHECK(warnings.empty());

    biomxt::BiomxtFile file(bmxt.string());
    CHECK(file.is_open());
    CHECK(file.get_row_names() == std::vector<std::string>({"r0", "r0", "r1"}));
    CHECK(file.get_column_names() == std::vector<std::string>({"a", "a", "b"}));

    std::vector<uint32_t> indices;
    CHECK(file.get_row_indices({"r0", "r1"}, indices));
    CHECK(indices.size() == 2 && indices[0] == 0 && indices[1] == 2);
    CHECK(file.get_column_indices({"a", "b"}, indices));
    CHECK(indices.size() == 2 && indices[0] == 0 && indices[1] == 2);

    std::vector<char> buffer;
    CHECK(file.read_row_data(std::string("r0"), buffer, nullptr));
    CHECK(buffer.size() == 3 * sizeof(float));
    const float* row = reinterpret_cast<const float*>(buffer.data());
    CHECK(row[0] == 1.0f && row[1] == 10.0f && row[2] == 100.0f);

    CHECK(file.read_column_data(std::string("a"), buffer, nullptr));
    CHECK(buffer.size() == 3 * sizeof(float));
    const float* column = reinterpret_cast<const float*>(buffer.data());
    CHECK(column[0] == 1.0f && column[1] == 2.0f && column[2] == 3.0f);
}

static void test_non_contiguous_names() {
    // Names written by csv_to_bmxt form one contiguous pool and take the bulk
    // read path. A file whose name entries are not laid out back-to-back must
    // still load correctly through the per-name fallback.
    const fs::path csv = TEST_DIR / "noncontig.csv";
    const fs::path bmxt = TEST_DIR / "noncontig.bmxt";
    const fs::path patched = TEST_DIR / "noncontig_patched.bmxt";
    write_text(csv, ",a,b\nr0,1,2\nr1,3,4\n");

    std::vector<std::string> warnings;
    (void)biomxt::csv_to_bmxt<float>(
        csv.string(), bmxt.string(), 2, 2, ',', biomxt::CompressAlgorithm::ZSTD, warnings);

    std::vector<char> data = read_bytes(bmxt);
    biomxt::FileHeader header;
    CHECK(data.size() >= sizeof(header));
    std::memcpy(&header, data.data(), sizeof(header));
    const size_t entries_at = static_cast<size_t>(header.name_table_offset);
    CHECK(entries_at + 2 * sizeof(biomxt::IndexEntry) <= data.size());

    // Swap the offsets/sizes of row names "r0" and "r1" so offsets are out of order.
    biomxt::IndexEntry e0, e1;
    std::memcpy(&e0, data.data() + entries_at, sizeof(e0));
    std::memcpy(&e1, data.data() + entries_at + sizeof(e0), sizeof(e1));
    CHECK(e0.size == 2 && e1.size == 2);
    std::memcpy(data.data() + entries_at, &e1, sizeof(e1));
    std::memcpy(data.data() + entries_at + sizeof(e0), &e0, sizeof(e0));
    write_bytes(patched, data);

    biomxt::BiomxtFile file(patched.string());
    CHECK(file.is_open());
    CHECK(file.get_row_names() == std::vector<std::string>({"r1", "r0"}));
    CHECK(file.get_column_names() == std::vector<std::string>({"a", "b"}));

    std::vector<char> buffer;
    CHECK(file.read_row_data(std::string("r0"), buffer, nullptr));
    const float* row = reinterpret_cast<const float*>(buffer.data());
    CHECK(buffer.size() == 2 * sizeof(float) && row[0] == 3.0f && row[1] == 4.0f);
    CHECK(file.read_row_data(std::string("r1"), buffer, nullptr));
    row = reinterpret_cast<const float*>(buffer.data());
    CHECK(buffer.size() == 2 * sizeof(float) && row[0] == 1.0f && row[1] == 2.0f);
}

static void test_header_only_file() {
    // A header with no data rows produces a valid zero-row file
    const fs::path csv = TEST_DIR / "header_only.csv";
    const fs::path bmxt = TEST_DIR / "header_only.bmxt";
    write_text(csv, ",a,b\n");
    std::vector<std::string> warnings;
    const auto header = biomxt::csv_to_bmxt<float>(
        csv.string(), bmxt.string(), 2, 2, ',', biomxt::CompressAlgorithm::ZSTD, warnings);
    CHECK(header.nrow == 0);
    CHECK(header.ncol == 2);
    CHECK(header.block_count == 0);

    biomxt::BiomxtFile file(bmxt.string());
    CHECK(file.is_open());
    CHECK(file.get_column_names().size() == 2);
    CHECK(file.get_column_names()[1] == "b");
    std::vector<char> buffer;
    CHECK(file.read_column_data(static_cast<uint32_t>(0), buffer, nullptr));
    CHECK(buffer.empty());
}

static void expect_open_error(const fs::path& path, const std::string& needle) {
    biomxt::BiomxtFile file(path.string());
    CHECK(!file.is_open());
    CHECK(file.get_header() == nullptr);
    // Must not crash regardless of whether the internal cache was created yet
    (void)file.get_block_cache_memory_limit();
    const std::string message = file.get_error_message();
    if (message.find(needle) == std::string::npos) {
        std::cerr << "Expected error containing \"" << needle << "\", got: \"" << message << "\"" << std::endl;
        std::abort();
    }
}

static void test_corrupt_files() {
    // Start from a valid file produced above
    const fs::path valid_path = TEST_DIR / "float32_lz4.bmxt";
    const std::vector<char> valid = read_bytes(valid_path);
    const fs::path bad = TEST_DIR / "corrupt.bmxt";

    // Truncated header
    write_bytes(bad, std::vector<char>(valid.begin(), valid.begin() + 10));
    expect_open_error(bad, "bad header size");

    // Bad magic
    {
        auto data = valid;
        data[0] = 'X';
        write_bytes(bad, data);
        expect_open_error(bad, "bad magic");
    }

    auto patch_header = [&](const std::function<void(biomxt::FileHeader&)>& fn, const std::string& needle) {
        auto data = valid;
        biomxt::FileHeader header;
        std::memcpy(&header, data.data(), sizeof(header));
        fn(header);
        std::memcpy(data.data(), &header, sizeof(header));
        write_bytes(bad, data);
        expect_open_error(bad, needle);
    };

    patch_header([](biomxt::FileHeader& h) { h.version = 2; }, "unsupported version");
    patch_header([](biomxt::FileHeader& h) { h.dtype = static_cast<biomxt::DataType>(99); }, "unsupported data type");
    patch_header([](biomxt::FileHeader& h) { h.algo = static_cast<biomxt::CompressAlgorithm>(99); }, "unsupported compression algorithm");
    patch_header([](biomxt::FileHeader& h) { h.block_width = 0; }, "block width or height is zero");
    patch_header([](biomxt::FileHeader& h) { h.block_height = 0; }, "block width or height is zero");
    patch_header([](biomxt::FileHeader& h) { h.ncol = 0; }, "column count is zero");
    patch_header([](biomxt::FileHeader& h) { h.block_count += 1; }, "does not match expected");
    patch_header([&](biomxt::FileHeader& h) { h.block_table_offset = valid.size() + 10; }, "block table offset");
    patch_header([&](biomxt::FileHeader& h) { h.name_table_offset = valid.size() + 10; }, "names table offset");

    // Corrupt a block table entry so it points past EOF
    {
        auto data = valid;
        biomxt::FileHeader header;
        std::memcpy(&header, data.data(), sizeof(header));
        biomxt::IndexEntry entry;
        std::memcpy(&entry, data.data() + header.block_table_offset, sizeof(entry));
        entry.offset = valid.size() + 5;
        std::memcpy(data.data() + header.block_table_offset, &entry, sizeof(entry));
        write_bytes(bad, data);
        expect_open_error(bad, "block [0] exceeds file size");
    }

    // Corrupt block raw_size so it does not match the grid geometry
    {
        auto data = valid;
        biomxt::FileHeader header;
        std::memcpy(&header, data.data(), sizeof(header));
        biomxt::IndexEntry entry;
        std::memcpy(&entry, data.data() + header.block_table_offset, sizeof(entry));
        entry.raw_size += 4;
        std::memcpy(data.data() + header.block_table_offset, &entry, sizeof(entry));
        write_bytes(bad, data);
        expect_open_error(bad, "raw size");
    }
}

int main() {
    TEST_DIR = fs::temp_directory_path() / "biomxt_test_conv";
    fs::remove_all(TEST_DIR);
    fs::create_directories(TEST_DIR);

    const std::vector<std::vector<float>> float_values = {
        {1.5f, -2.25f, 3.0f, 4.75f},
        {5.0f, 6.5f, -7.25f, 8.0f},
        {9.5f, 10.0f, 11.25f, -12.5f},
        {13.0f, 14.75f, 15.5f, 16.0f},
        {17.25f, -18.0f, 19.5f, 20.0f},
    };
    const std::vector<std::vector<double>> double_values = {
        {1.125, -2.5, 3.25, 4.875},
        {5.5, 6.125, -7.75, 8.0},
        {9.25, 10.5, 11.0, -12.125},
        {13.75, 14.0, 15.5, 16.25},
        {17.0, -18.5, 19.125, 20.75},
    };
    const std::vector<std::vector<int16_t>> int16_values = {
        {1, -2, 3, 4}, {5, 6, -7, 8}, {9, 10, 11, -12}, {13, 14, 15, 16}, {17, 18, 19, 20}
    };
    const std::vector<std::vector<int32_t>> int32_values = {
        {100000, -200000, 300000, 400000},
        {500000, 600000, -700000, 800000},
        {900000, 1000000, 1100000, -1200000},
        {1300000, 1400000, 1500000, 1600000},
        {1700000, 1800000, 1900000, 2000000}
    };
    const std::vector<std::vector<int64_t>> int64_values = {
        {10000000000LL, -20000000000LL, 30000000000LL, 40000000000LL},
        {50000000000LL, 60000000000LL, -70000000000LL, 80000000000LL},
        {90000000000LL, 100000000000LL, 110000000000LL, -120000000000LL},
        {130000000000LL, 140000000000LL, 150000000000LL, 160000000000LL},
        {170000000000LL, 180000000000LL, 190000000000LL, 200000000000LL}
    };

    test_dtype_roundtrip<int16_t>("int16_zstd", int16_values, biomxt::CompressAlgorithm::ZSTD);
    test_dtype_roundtrip<int32_t>("int32_gzip", int32_values, biomxt::CompressAlgorithm::GZIP);
    test_dtype_roundtrip<int64_t>("int64_lz4", int64_values, biomxt::CompressAlgorithm::LZ4);
    test_dtype_roundtrip<float>("float32_zstd", float_values, biomxt::CompressAlgorithm::ZSTD);
    test_dtype_roundtrip<float>("float32_gzip", float_values, biomxt::CompressAlgorithm::GZIP);
    test_dtype_roundtrip<float>("float32_lz4", float_values, biomxt::CompressAlgorithm::LZ4);
    test_dtype_roundtrip<double>("float64_zstd", double_values, biomxt::CompressAlgorithm::ZSTD);

    test_conversion_errors();
    test_duplicate_names();
    test_non_contiguous_names();
    test_header_only_file();
    test_corrupt_files();

    fs::remove_all(TEST_DIR);
    std::cout << "test_conv: all tests passed." << std::endl;
    return 0;
}
