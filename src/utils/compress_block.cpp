#include "biomxt/utils/compress_block.hpp"

#include <limits>
#include <lz4.h>
#include <zlib.h>
#include <zstd.h>


namespace {

    void set_error(std::string* error, const std::string& message) {
        if (error) *error = message;
    }

    std::string unsupported_message(biomxt::CompressAlgorithm algo) {
        return "Unsupported compression algorithm [" + std::to_string(static_cast<int>(algo)) + "]";
    }

    // -----------------------------------------------------------------------
    // ZSTD
    // -----------------------------------------------------------------------

    bool compress_zstd(const void* src, size_t src_size, std::vector<char>& dst, size_t& out_size, std::string* error) {
        const size_t bound = ZSTD_compressBound(src_size);
        if (dst.size() < bound) dst.resize(bound);

        const size_t result = ZSTD_compress(dst.data(), bound, src, src_size, 3);
        if (ZSTD_isError(result)) {
            set_error(error, "ZSTD_compress failed [" + std::string(ZSTD_getErrorName(result)) + "]");
            return false;
        }
        out_size = result;
        return true;
    }

    bool decompress_zstd(const void* src, size_t src_size, void* dst, size_t raw_size, std::string* error) {
        const size_t result = ZSTD_decompress(dst, raw_size, src, src_size);
        if (ZSTD_isError(result)) {
            set_error(error, "ZSTD_decompress failed [" + std::string(ZSTD_getErrorName(result)) + "]");
            return false;
        }
        if (result != raw_size) {
            set_error(error, "ZSTD_decompress produced " + std::to_string(result) + " bytes, expected " + std::to_string(raw_size));
            return false;
        }
        return true;
    }

    // -----------------------------------------------------------------------
    // GZIP (zlib, gzip wrapper)
    // -----------------------------------------------------------------------

    bool compress_gzip(const void* src, size_t src_size, std::vector<char>& dst, size_t& out_size, std::string* error) {
        if (src_size > static_cast<size_t>(std::numeric_limits<uInt>::max())) {
            set_error(error, "GZIP compress: input too large for zlib");
            return false;
        }

        z_stream zs{};
        int ret = deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY);
        if (ret != Z_OK) {
            set_error(error, "deflateInit2 failed [zlib code " + std::to_string(ret) + "]");
            return false;
        }

        const uLong bound = deflateBound(&zs, static_cast<uLong>(src_size));
        if (bound > static_cast<uLong>(std::numeric_limits<uInt>::max())) {
            deflateEnd(&zs);
            set_error(error, "GZIP compress: output bound too large for zlib");
            return false;
        }

        try {
            if (dst.size() < bound) dst.resize(bound);
        } catch (...) {
            deflateEnd(&zs);
            throw;
        }

        zs.next_in = static_cast<Bytef*>(const_cast<void*>(src));
        zs.avail_in = static_cast<uInt>(src_size);
        zs.next_out = reinterpret_cast<Bytef*>(dst.data());
        zs.avail_out = static_cast<uInt>(bound);

        ret = deflate(&zs, Z_FINISH);
        if (ret != Z_STREAM_END) {
            deflateEnd(&zs);
            set_error(error, "deflate failed [zlib code " + std::to_string(ret) + "]");
            return false;
        }

        out_size = static_cast<size_t>(zs.total_out);
        deflateEnd(&zs);
        return true;
    }

    bool decompress_gzip(const void* src, size_t src_size, void* dst, size_t raw_size, std::string* error) {
        if (src_size > static_cast<size_t>(std::numeric_limits<uInt>::max()) ||
            raw_size > static_cast<size_t>(std::numeric_limits<uInt>::max())) {
            set_error(error, "GZIP decompress: buffer too large for zlib");
            return false;
        }

        z_stream zs{};
        int ret = inflateInit2(&zs, 15 + 16);
        if (ret != Z_OK) {
            set_error(error, "inflateInit2 failed [zlib code " + std::to_string(ret) + "]");
            return false;
        }

        zs.next_in = static_cast<Bytef*>(const_cast<void*>(src));
        zs.avail_in = static_cast<uInt>(src_size);
        zs.next_out = static_cast<Bytef*>(dst);
        zs.avail_out = static_cast<uInt>(raw_size);

        ret = inflate(&zs, Z_FINISH);
        const size_t produced = static_cast<size_t>(zs.total_out);
        const uInt remaining_in = zs.avail_in;
        inflateEnd(&zs);

        if (ret != Z_STREAM_END) {
            set_error(error, "inflate failed [zlib code " + std::to_string(ret) + "]");
            return false;
        }
        if (produced != raw_size) {
            set_error(error, "GZIP decompress produced " + std::to_string(produced) + " bytes, expected " + std::to_string(raw_size));
            return false;
        }
        if (remaining_in != 0) {
            set_error(error, "GZIP decompress has " + std::to_string(remaining_in) + " trailing bytes");
            return false;
        }
        return true;
    }

    // -----------------------------------------------------------------------
    // LZ4 (raw block format)
    // -----------------------------------------------------------------------

    bool compress_lz4(const void* src, size_t src_size, std::vector<char>& dst, size_t& out_size, std::string* error) {
        if (src_size > static_cast<size_t>(std::numeric_limits<int>::max())) {
            set_error(error, "LZ4 compress: input too large for LZ4");
            return false;
        }

        const int src_len = static_cast<int>(src_size);
        const int bound = LZ4_compressBound(src_len);
        if (bound <= 0) {
            set_error(error, "LZ4 compress: input too large for LZ4");
            return false;
        }
        if (dst.size() < static_cast<size_t>(bound)) dst.resize(static_cast<size_t>(bound));

        const int result = LZ4_compress_default(static_cast<const char*>(src), dst.data(), src_len, bound);
        if (result <= 0) {
            set_error(error, "LZ4_compress_default failed");
            return false;
        }
        out_size = static_cast<size_t>(result);
        return true;
    }

    bool decompress_lz4(const void* src, size_t src_size, void* dst, size_t raw_size, std::string* error) {
        if (src_size > static_cast<size_t>(std::numeric_limits<int>::max()) ||
            raw_size > static_cast<size_t>(std::numeric_limits<int>::max())) {
            set_error(error, "LZ4 decompress: buffer too large for LZ4");
            return false;
        }

        const int result = LZ4_decompress_safe(
            static_cast<const char*>(src),
            static_cast<char*>(dst),
            static_cast<int>(src_size),
            static_cast<int>(raw_size));
        if (result < 0) {
            set_error(error, "LZ4_decompress_safe failed [code " + std::to_string(result) + "]");
            return false;
        }
        if (static_cast<size_t>(result) != raw_size) {
            set_error(error, "LZ4 decompress produced " + std::to_string(result) + " bytes, expected " + std::to_string(raw_size));
            return false;
        }
        return true;
    }

} // namespace


bool biomxt::compress_block(
    CompressAlgorithm algo,
    const void* src,
    size_t src_size,
    std::vector<char>& dst,
    size_t& out_size,
    std::string* error) {
    switch (algo) {
        case CompressAlgorithm::ZSTD:
            return compress_zstd(src, src_size, dst, out_size, error);
        case CompressAlgorithm::GZIP:
            return compress_gzip(src, src_size, dst, out_size, error);
        case CompressAlgorithm::LZ4:
            return compress_lz4(src, src_size, dst, out_size, error);
        default:
            set_error(error, unsupported_message(algo));
            return false;
    }
}

bool biomxt::decompress_block(
    CompressAlgorithm algo,
    const void* src,
    size_t src_size,
    void* dst,
    size_t raw_size,
    std::string* error) {
    switch (algo) {
        case CompressAlgorithm::ZSTD:
            return decompress_zstd(src, src_size, dst, raw_size, error);
        case CompressAlgorithm::GZIP:
            return decompress_gzip(src, src_size, dst, raw_size, error);
        case CompressAlgorithm::LZ4:
            return decompress_lz4(src, src_size, dst, raw_size, error);
        default:
            set_error(error, unsupported_message(algo));
            return false;
    }
}
