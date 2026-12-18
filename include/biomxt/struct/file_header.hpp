#pragma once
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include "./data_type.hpp"
#include "./uuid.hpp"
#include "./compress_algorithm.hpp"


#pragma pack(push, 1)

namespace biomxt {
    /**
     * @brief File header struct.
     */
    struct FileHeader {
        char magic[4] = {'B', 'M', 'X', 't'};
        uint16_t version = 1;
        DataType dtype = DataType::FLOAT32;
        CompressAlgorithm algo = CompressAlgorithm::ZSTD;
        uint32_t nrow;
        uint32_t ncol;
        uint32_t block_width;
        uint32_t block_height;
        uint32_t block_count;
        uint32_t padding1 = 0;
        uint64_t block_table_offset;
        uint64_t name_table_offset;
        UUID uuid;

        const std::string to_string() const {
            std::stringstream ss;
            const auto line = [&ss](const char* label, const auto& value) {
                ss << std::left << std::setw(20) << label << value << std::endl;
            };
            line("Magic:", std::string(std::string_view(magic, 4)));
            line("Version:", version);
            line("Data type:", biomxt::dtype_to_string(dtype));
            line("Compress algorithm:", biomxt::algo_to_string(algo));
            line("Row counts:", nrow);
            line("Column counts:", ncol);
            line("Block width:", block_width);
            line("Block height:", block_height);
            line("Block count:", block_count);
            line("Block table offset:", block_table_offset);
            line("Name table offset:", name_table_offset);
            line("UUID:", uuid.to_string());
            return ss.str();
        }
    };
}

#pragma pack(pop)