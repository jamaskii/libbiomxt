#include "biomxt/biomxt_file.hpp"
#include "biomxt/utils/compress_block.hpp"

#include <limits>


// Constructor
biomxt::BiomxtFile::BiomxtFile(const std::string& path, BlockCache* block_cache) {
    // Open file in binary mode for reading
    _ifile.open(path, std::ios::binary | std::ios::in);
    if (!_ifile.is_open()) {
        _last_error = "Cannot open bmxt file: " + path;
        return;
    }

    // If block_cache is nullptr, use the internal block_cache
    if (block_cache) {
        _block_cache = block_cache;
        _is_outer_cache = true;
    } else {
        _owned_block_cache = std::make_unique<BlockCache>();
        _block_cache = _owned_block_cache.get();
        _is_outer_cache = false;
    }

    // Get file size for checking
    _ifile.seekg(0, std::ios::end);
    const std::streampos end_pos = _ifile.tellg();
    if (!_ifile || end_pos < 0) {
        _last_error = "Failed to get file size: " + path;
        return;
    }
    const uint64_t file_size = static_cast<uint64_t>(end_pos);
    _ifile.seekg(0, std::ios::beg);
    if (!_ifile) {
        _last_error = "Failed to seek to file start: " + path;
        return;
    }

    // Read file header
    if (file_size < sizeof(biomxt::FileHeader)) {
        _last_error = "Corrupted file: bad header size: " + std::to_string(file_size);
        return;
    }
    if (!_ifile.read(reinterpret_cast<char*>(&_header), sizeof(biomxt::FileHeader))) {
        _last_error = "Failed to read file header: " + path;
        return;
    }

    // Check magic
    if (std::string(_header.magic, 4) != "BMXt") {
        _last_error = "Corrupted file: bad magic: " + std::string(_header.magic, 4);
        return;
    }

    // Check format version, data type, algorithm and block geometry
    if (_header.version != 1) {
        _last_error = "Corrupted file: unsupported version [" + std::to_string(_header.version) + "]";
        return;
    }
    const uint32_t cell_size = biomxt::size_of_dtype(_header.dtype);
    if (cell_size == 0) {
        _last_error = "Corrupted file: unsupported data type [" + std::to_string(static_cast<int>(_header.dtype)) + "]";
        return;
    }
    if (_header.algo != biomxt::CompressAlgorithm::ZSTD &&
        _header.algo != biomxt::CompressAlgorithm::GZIP &&
        _header.algo != biomxt::CompressAlgorithm::LZ4) {
        _last_error = "Corrupted file: unsupported compression algorithm [" + std::to_string(static_cast<int>(_header.algo)) + "]";
        return;
    }
    if (_header.block_width == 0 || _header.block_height == 0) {
        _last_error = "Corrupted file: block width or height is zero";
        return;
    }
    if (_header.ncol == 0) {
        _last_error = "Corrupted file: column count is zero";
        return;
    }

    // Validate expected block grid dimensions
    const uint64_t blocks_x = (static_cast<uint64_t>(_header.ncol) + _header.block_width - 1) / _header.block_width;
    const uint64_t blocks_y = (static_cast<uint64_t>(_header.nrow) + _header.block_height - 1) / _header.block_height;
    const uint64_t expected_blocks = blocks_x * blocks_y;
    if (expected_blocks > std::numeric_limits<uint32_t>::max() || static_cast<uint64_t>(_header.block_count) != expected_blocks) {
        _last_error = "Corrupted file: block count [" + std::to_string(_header.block_count) + "] does not match expected [" + std::to_string(expected_blocks) + "]";
        return;
    }

    // Validate block table bounds
    const uint64_t block_table_bytes = static_cast<uint64_t>(_header.block_count) * sizeof(biomxt::IndexEntry);
    if (_header.block_table_offset > file_size || block_table_bytes > file_size - _header.block_table_offset) {
        _last_error = "Corrupted file: block table offset [" + std::to_string(_header.block_table_offset) + "] and size [" + std::to_string(block_table_bytes) + "] exceed file size [" + std::to_string(file_size) + "]";
        return;
    }

    // Read and validate block table
    if (_header.block_count > 0) {
        try {
            _ifile.seekg(static_cast<std::streamoff>(_header.block_table_offset), std::ios::beg);
            if (!_ifile) {
                _last_error = "Failed to seek to block table: " + path;
                return;
            }
            _block_table.resize(_header.block_count);
            if (!_ifile.read(reinterpret_cast<char*>(_block_table.data()), static_cast<std::streamsize>(block_table_bytes))) {
                _last_error = "Failed to read block table: " + path;
                return;
            }

            for (uint64_t i = 0; i < _header.block_count; ++i) {
                const auto& block_index = _block_table[static_cast<size_t>(i)];
                const uint64_t block_x = i % blocks_x;
                const uint64_t block_y = i / blocks_x;
                const uint64_t actual_width = std::min<uint64_t>(_header.block_width, static_cast<uint64_t>(_header.ncol) - block_x * _header.block_width);
                const uint64_t actual_height = std::min<uint64_t>(_header.block_height, static_cast<uint64_t>(_header.nrow) - block_y * _header.block_height);
                const uint64_t expected_raw_size = actual_width * actual_height * cell_size;
                if (static_cast<uint64_t>(block_index.raw_size) != expected_raw_size) {
                    _last_error = "Corrupted file: block [" + std::to_string(i) + "] raw size [" + std::to_string(block_index.raw_size) + "] does not match expected [" + std::to_string(expected_raw_size) + "]";
                    return;
                }
                if (block_index.size == 0 || block_index.offset > file_size || block_index.size > file_size - block_index.offset) {
                    _last_error = "Corrupted file: block [" + std::to_string(i) + "] exceeds file size";
                    return;
                }
                _max_compressed_block_size = std::max(_max_compressed_block_size, block_index.size);
                _max_uncompressed_block_size = std::max(_max_uncompressed_block_size, block_index.raw_size);
            }
        } catch (const std::exception& e) {
            _last_error = "Failed to read block table: " + std::string(e.what());
            return;
        }
    }

    // If use internal block_cache, set memory limit as minimal required:
    // enough for the worst case of reading one complete row or one complete column.
    if (block_cache == nullptr) {
        const uint64_t blocks_needed = std::max(blocks_x, blocks_y);
        const size_t entry_size = static_cast<size_t>(_max_uncompressed_block_size) + sizeof(biomxt::BlockKey);
        _block_cache->set_memory_limit(static_cast<size_t>(blocks_needed) * entry_size);
    }

    // Validate names table bounds
    const uint64_t name_count = static_cast<uint64_t>(_header.nrow) + static_cast<uint64_t>(_header.ncol);
    const uint64_t name_table_bytes = name_count * sizeof(biomxt::IndexEntry);
    if (_header.name_table_offset > file_size || name_table_bytes > file_size - _header.name_table_offset) {
        _last_error = "Corrupted file: names table offset [" + std::to_string(_header.name_table_offset) + "] and size [" + std::to_string(name_table_bytes) + "] exceed file size [" + std::to_string(file_size) + "]";
        return;
    }

    std::vector<biomxt::IndexEntry> name_table(static_cast<size_t>(name_count));
    try {
        if (name_count > 0) {
            _ifile.seekg(static_cast<std::streamoff>(_header.name_table_offset), std::ios::beg);
            if (!_ifile) {
                _last_error = "Failed to seek to names table: " + path;
                return;
            }
            if (!_ifile.read(reinterpret_cast<char*>(name_table.data()), static_cast<std::streamsize>(name_table_bytes))) {
                _last_error = "Failed to read names table: " + path;
                return;
            }
            for (uint64_t i = 0; i < name_count; ++i) {
                const auto& entry = name_table[static_cast<size_t>(i)];
                if (entry.offset > file_size || entry.size > file_size - entry.offset) {
                    _last_error = "Corrupted file: name [" + std::to_string(i) + "] exceeds file size";
                    return;
                }
            }
        }
    } catch (const std::exception& e) {
        _last_error = "Failed to read names table: " + std::string(e.what());
        return;
    }

    // Read row and column names and build maps.
    // Duplicate names are allowed; emplace keeps the first occurrence so
    // name-based lookups always resolve to the earliest matching index.
    //
    // Names are normally stored back-to-back as one contiguous string pool
    // (as written by csv_to_bmxt). In that case read the whole pool with a
    // single seek+read instead of one seek+read per name, which dominates
    // open time for files with hundreds of thousands of rows. Fall back to
    // per-name reads when a file has a non-contiguous name layout.
    const bool names_present = name_count > 0;
    bool names_contiguous = names_present;
    uint64_t names_base = 0;
    uint64_t names_total = 0;
    if (names_present) {
        names_base = name_table[0].offset;
        uint64_t expected_offset = names_base;
        for (uint64_t i = 0; i < name_count; ++i) {
            const auto& entry = name_table[static_cast<size_t>(i)];
            if (entry.offset != expected_offset) {
                names_contiguous = false;
                break;
            }
            expected_offset += entry.size;
        }
        if (names_contiguous) {
            names_total = expected_offset - names_base;
        }
    }

    std::vector<char> names_pool;
    if (names_contiguous) {
        try {
            _ifile.clear();
            _ifile.seekg(static_cast<std::streamoff>(names_base), std::ios::beg);
            if (!_ifile) {
                _last_error = "Failed to seek to names pool: " + path;
                return;
            }
            names_pool.resize(static_cast<size_t>(names_total));
            if (names_total > 0 &&
                !_ifile.read(names_pool.data(), static_cast<std::streamsize>(names_total))) {
                _last_error = "Failed to read names pool: " + path;
                return;
            }
        } catch (const std::exception& e) {
            _last_error = "Failed to read names pool: " + std::string(e.what());
            return;
        }
    }

    const auto load_name = [&](uint64_t table_index, std::string& out) -> bool {
        const auto& entry = name_table[static_cast<size_t>(table_index)];
        if (entry.size == 0) {
            // Avoid assigning from names_pool.data() when the pool is empty
            // (data() may be null, and even a zero-length assign from null is UB).
            out.clear();
            return true;
        }
        if (names_contiguous) {
            const uint64_t rel = entry.offset - names_base;
            out.assign(names_pool.data() + rel, entry.size);
            return true;
        }
        _ifile.clear();
        _ifile.seekg(static_cast<std::streamoff>(entry.offset), std::ios::beg);
        if (!_ifile) {
            return false;
        }
        out.resize(entry.size);
        if (entry.size > 0 && !_ifile.read(&out[0], entry.size)) {
            return false;
        }
        return true;
    };

    // Read row names and build map
    try {
        _row_names.resize(_header.nrow);
        _row_map.reserve(_header.nrow);
        for (uint32_t i = 0; i < _header.nrow; ++i) {
            if (!load_name(i, _row_names[i])) {
                _last_error = "Failed to read row name [" + std::to_string(i) + "]";
                return;
            }
            _row_map.emplace(_row_names[i], i);
        }
    } catch (const std::exception& e) {
        _last_error = "Failed to read row names: " + path;
        return;
    }

    // Read column names and build map
    try {
        _column_names.resize(_header.ncol);
        _column_map.reserve(_header.ncol);
        for (uint32_t i = 0; i < _header.ncol; ++i) {
            if (!load_name(static_cast<uint64_t>(_header.nrow) + i, _column_names[i])) {
                _last_error = "Failed to read column name [" + std::to_string(i) + "]";
                return;
            }
            _column_map.emplace(_column_names[i], i);
        }
    } catch (const std::exception& e) {
        _last_error = "Failed to read column names: " + path;
        return;
    }

    _last_error.clear();
    _open = true;
}

// Constructor with inner block cache
biomxt::BiomxtFile::BiomxtFile(const std::string& path) : BiomxtFile(path, nullptr) {}

// Destructor
biomxt::BiomxtFile::~BiomxtFile() { _release_resources(); }

// Move constructor
biomxt::BiomxtFile::BiomxtFile(biomxt::BiomxtFile&& other) noexcept { *this = std::move(other); }

// Move assignment operator
biomxt::BiomxtFile& biomxt::BiomxtFile::operator=(biomxt::BiomxtFile&& other) noexcept {
    std::swap(_ifile, other._ifile);
    std::swap(_header, other._header);
    std::swap(_block_table, other._block_table);
    std::swap(_row_names, other._row_names);
    std::swap(_column_names, other._column_names);
    std::swap(_row_map, other._row_map);
    std::swap(_column_map, other._column_map);
    std::swap(_max_compressed_block_size, other._max_compressed_block_size);
    std::swap(_max_uncompressed_block_size, other._max_uncompressed_block_size);
    std::swap(_owned_block_cache, other._owned_block_cache);
    std::swap(_block_cache, other._block_cache);
    std::swap(_open, other._open);
    std::swap(_is_outer_cache, other._is_outer_cache);
    std::swap(_last_error, other._last_error);

    return *this;
}


// Accessors
biomxt::FileHeader* biomxt::BiomxtFile::get_header() { return _open ? &_header : nullptr; }
uint32_t biomxt::BiomxtFile::get_max_compressed_block_size() const noexcept { return _max_compressed_block_size; }
uint32_t biomxt::BiomxtFile::get_max_uncompressed_block_size() const noexcept { return _max_uncompressed_block_size; }
uint32_t biomxt::BiomxtFile::get_block_cache_memory_limit() const noexcept { return _block_cache ? static_cast<uint32_t>(_block_cache->get_memory_limit()) : 0; }
bool biomxt::BiomxtFile::is_open() const noexcept { return _open;}
std::string biomxt::BiomxtFile::get_error_message() const noexcept { return _last_error; }


// Operators
void biomxt::BiomxtFile::close() { _release_resources(); _open = false;}

/**
 * @brief Read block data from file.
 * 
 * @param index Block index.
 * @param buffer Result buffer to store block data.
 * @param compressed_buffer Optional compressed buffer to store compressed block data.
 * @return true if read successfully, false otherwise.
 */
bool biomxt::BiomxtFile::read_block(uint32_t index, std::vector<char>& buffer, std::vector<char>* compressed_buffer)
{
    // Check file is closed
    if (!_open) {
        _last_error = "File is closed";
        return false;
    }

    // Check index range
    if (index >= _header.block_count) {
        _last_error = "Block index [" + std::to_string(index) + "] exceeds block count [" + std::to_string(_header.block_count) + "]";
        return false;
    }

    const auto& block_index = _block_table[index];
    biomxt::BlockKey key = {index, _header.uuid};

    // If cache hit
    if (_block_cache->get_block_data(key, &buffer, 0, block_index.raw_size)) {
        // Keep the result buffer size consistent with the decoded block size.
        if (buffer.size() != block_index.raw_size) {
            try {
                buffer.resize(block_index.raw_size);
            } catch (std::exception& e) {
                _last_error = "Failed to resize result buffer: " + std::string(e.what());
                return false;
            }
        }
        return true;
    }

    // Check buffer size
    try {
        if (buffer.size() != block_index.raw_size) buffer.resize(block_index.raw_size);
    } catch (std::exception& e) {
        _last_error = "Failed to resize result buffer: " + std::string(e.what());
        return false;
    }

    // Otherwise read from file and decompress
    // Prepare compressed buffer
    std::vector<char> local_comp_buf;
    std::vector<char>* target_comp_buf = compressed_buffer ? compressed_buffer : &local_comp_buf;

    // Check compressed buffer size
    try {
        if (target_comp_buf->size() != block_index.size) target_comp_buf->resize(block_index.size);
    } catch (std::exception& e) {
        _last_error = "Failed to resize compressed buffer: " + std::string(e.what());
        return false;
    }

    // Read from file
    _ifile.clear();
    _ifile.seekg(static_cast<std::streamoff>(block_index.offset), std::ios::beg);
    if (!_ifile) {
        _last_error = "Seek to block [" + std::to_string(index) + "] offset [" + std::to_string(block_index.offset) + "] failed";
        return false;
    }
    if (!_ifile.read(target_comp_buf->data(), block_index.size)) {
        _last_error = "Read block [" + std::to_string(index) + "] data from file failed";
        return false;
    }

    // Decompress
    std::string decompress_error;
    if (!biomxt::decompress_block(
            _header.algo,
            target_comp_buf->data(),
            block_index.size,
            buffer.data(),
            block_index.raw_size,
            &decompress_error)) {
        _last_error = "Failed to decompress block [" + std::to_string(index) + "]: " + decompress_error;
        return false;
    }

    // Cache block data
    try {
        std::vector<char> cache_data = buffer;
        _block_cache->insert({index, _header.uuid}, std::move(cache_data));
    } catch (std::exception& e) {
        _last_error = "Failed to cache block data: " + std::string(e.what());
        return true;
    }

    return true;
}

