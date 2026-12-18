#include "biomxt/biomxt_file.hpp"
#include "biomxt/utils/compress_block.hpp"


// Constructor
biomxt::BiomxtFile::BiomxtFile(const std::string& path, BlockCache* block_cache) {
    // Open file in binary mode for reading
    try {
        _ifile.open(path, std::ios::binary | std::ios::in);
    } catch (...) {}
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
    std::streamsize file_size;
    try {
        _ifile.seekg(0, std::ios::end);
        file_size = _ifile.tellg();
        _ifile.seekg(0, std::ios::beg);
    } catch (...) {
        _last_error = "Failed to get file size: " + path;
        return;
    }

    // Read file header
    if (file_size < sizeof(biomxt::FileHeader)) {
        _last_error = "Corrupted file: bad header size: " + std::to_string(file_size);
        return;
    }
    try {
        _ifile.read(reinterpret_cast<char*>(&_header), sizeof(biomxt::FileHeader));
    } catch (...) {
        _last_error = "Failed to read file header: " + path;
        return;
    }
    

    // Check magic
    if (std::string(_header.magic, 4) != "BMXt") {
        _last_error = "Corrupted file: bad magic: " + std::string(_header.magic, 4);
        return;
    }

    // Read block table
    if (_header.block_table_offset >= file_size) {
        _last_error = "Corrupted file: block table offset [" + std::to_string(_header.block_table_offset) + "] exceeds file size [" + std::to_string(file_size) + "]";
        return;
    }
    try {
        _ifile.seekg(_header.block_table_offset, std::ios::beg);
        _block_table.resize(_header.block_count);
        _ifile.read(reinterpret_cast<char*>(_block_table.data()), _header.block_count * sizeof(biomxt::IndexEntry));
    } catch (...) {
        _last_error = "Failed to read block table: " + path;
        return;
    }

    // Calculate max compressed block size
    for (const auto& block_index : _block_table) {
        _max_compressed_block_size = std::max(_max_compressed_block_size, block_index.size);
        _max_uncompressed_block_size = std::max(_max_uncompressed_block_size, block_index.raw_size);
    }

    // If use internal block_cache, set memory limit as minimal required
    if (block_cache == nullptr) _block_cache->set_memory_limit(std::max(_header.ncol / _header.block_width, _header.nrow / _header.block_height) * (_max_uncompressed_block_size + sizeof(biomxt::CacheEntry)));

    // Read names table
    if (_header.name_table_offset >= file_size) {
        _last_error = "Corrupted file: names table offset [" + std::to_string(_header.name_table_offset) + "] exceeds file size [" + std::to_string(file_size) + "]";
        return;
    }
    std::vector<biomxt::IndexEntry> name_table(_header.nrow + _header.ncol);
    try {
        _ifile.seekg(_header.name_table_offset, std::ios::beg);
        name_table.resize(_header.nrow + _header.ncol);
        _ifile.read(reinterpret_cast<char*>(name_table.data()), (_header.nrow + _header.ncol) * sizeof(biomxt::IndexEntry));
    } catch (...) {
        _last_error = "Failed to read names table: " + path;
        return;
    }

    // Read row names and build map
    try {
        _row_names.resize(_header.nrow);
        _row_map.reserve(_header.nrow);
        for (uint32_t i = 0; i < _header.nrow; ++i) {
            _ifile.seekg(name_table[i].offset, std::ios::beg);
            _row_names[i].resize(name_table[i].size);
            _ifile.read(&_row_names[i][0], name_table[i].size);
            _row_map[_row_names[i]] = i;
        }
    } catch (...) {
        _last_error = "Failed to read row names: " + path;
        return;
    }

    // Read column names and build map
    try {
        _column_names.resize(_header.ncol);
        _column_map.reserve(_header.ncol);
        for (uint32_t i = 0; i < _header.ncol; ++i) {
            uint32_t idx = _header.nrow + i;
            _ifile.seekg(name_table[idx].offset, std::ios::beg);
            _column_names[i].resize(name_table[idx].size);
            _ifile.read(&_column_names[i][0], name_table[idx].size);
            _column_map[_column_names[i]] = i;
        }
    } catch (...) {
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
    _ifile.seekg(block_index.offset, std::ios::beg);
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

