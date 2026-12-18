#pragma once
#include <cstdint>
#include <iostream>
#include "./data_type.hpp"
#include "./uuid.hpp"
#include "./compress_algorithm.hpp"
#include "../utils/true_string.hpp"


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
            ss << TrueString::String("Magic:").fix_width(20) << std::string(std::string_view(magic, 4)) << std::endl;
            ss << TrueString::String("Version:").fix_width(20) << version << std::endl;
            ss << TrueString::String("Data type:").fix_width(20) << biomxt::dtype_to_string(dtype) << std::endl;
            ss << TrueString::String("Compress algorithm:").fix_width(20) << biomxt::algo_to_string(algo) << std::endl;
            ss << TrueString::String("Row counts:").fix_width(20) << nrow << std::endl;
            ss << TrueString::String("Column counts:").fix_width(20) << ncol << std::endl;
            ss << TrueString::String("Block width:").fix_width(20) << block_width << std::endl;
            ss << TrueString::String("Block height:").fix_width(20) << block_height << std::endl;
            ss << TrueString::String("Block count:").fix_width(20) << block_count << std::endl;
            ss << TrueString::String("Block table offset:").fix_width(20) << block_table_offset << std::endl;
            ss << TrueString::String("Name table offset:").fix_width(20) << name_table_offset << std::endl;
            ss << TrueString::String("UUID:").fix_width(20) << uuid.to_string() << std::endl;
            return ss.str();
        }
    };
}

#pragma pack(pop)