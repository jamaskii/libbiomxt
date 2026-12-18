#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "../struct/compress_algorithm.hpp"


namespace biomxt {

    /**
     * @brief Compress a raw block using the given algorithm.
     *
     * @param algo Compression algorithm.
     * @param src Uncompressed source data.
     * @param src_size Size of source data in bytes.
     * @param dst Output buffer, resized as needed (never shrunk).
     * @param out_size Compressed size in bytes, set on success.
     * @param error Optional error message output.
     * @return true on success, false otherwise.
     */
    bool compress_block(
        CompressAlgorithm algo,
        const void* src,
        size_t src_size,
        std::vector<char>& dst,
        size_t& out_size,
        std::string* error = nullptr);

    /**
     * @brief Decompress a block into a buffer of known raw size.
     *
     * @param algo Compression algorithm.
     * @param src Compressed source data.
     * @param src_size Size of compressed source data in bytes.
     * @param dst Destination buffer, must hold at least `raw_size` bytes.
     * @param raw_size Expected uncompressed size in bytes.
     * @param error Optional error message output.
     * @return true if exactly `raw_size` bytes were produced, false otherwise.
     */
    bool decompress_block(
        CompressAlgorithm algo,
        const void* src,
        size_t src_size,
        void* dst,
        size_t raw_size,
        std::string* error = nullptr);

} // namespace biomxt
