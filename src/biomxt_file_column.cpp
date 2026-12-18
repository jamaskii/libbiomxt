#include "biomxt/biomxt_file.hpp"


/**
 * @brief Get column names
 * 
 * @return const std::vector<std::string>& Column names
 */
const std::vector<std::string>& biomxt::BiomxtFile::get_column_names() const noexcept { return _column_names; }

/**
 * @brief Get column names for given indices
 * 
 * @param column_indices Column indices
 * @param names_buffer Buffer to store the column names
 * @return true If all indices are valid, false otherwise.
 */
bool biomxt::BiomxtFile::get_column_names(const std::vector<uint32_t>& column_indices, std::vector<std::string>& names_buffer) {
    // Reserve
    names_buffer.clear();
    names_buffer.reserve(column_indices.size()); 
    
    // Fill
    for (const uint32_t idx : column_indices) {
        if (idx < _column_names.size()) {
            names_buffer.push_back(_column_names[idx]);
        }
        else {
            _last_error = "Column index out of range: " + std::to_string(idx);
            return false;
        }
    }
    return true;
}

/**
 * @brief Get column indices for given names
 * 
 * @param column_names Column names
 * @param indices_buffer Buffer to store the column indices
 * @return true If all names are found, false otherwise.
 */
bool biomxt::BiomxtFile::get_column_indices(const std::vector<std::string>& column_names, std::vector<uint32_t>& indices_buffer) {
    // Reserve
    indices_buffer.clear();
    indices_buffer.reserve(column_names.size()); 
    
    // Fill
    for (const auto& name : column_names) {
        // Locate via map
        auto it = _column_map.find(name);
        
        // Not found
        if (it == _column_map.end()) {
            _last_error = "Column name not found: " + name;
            return false;
        }

        // Found
        indices_buffer.push_back(it->second);
    }
    
    return true;
}

/**
 * @brief Read column data for given index
 * 
 * @param column_index Column index
 * @param buffer Buffer to store the column data
 * @param compressed_buffer Optional compressed buffer to store the compressed column data
 * @return true If the operation is successful, false otherwise.
 */
bool biomxt::BiomxtFile::read_column_data(const uint32_t column_index, std::vector<char>& buffer, std::vector<char>* compressed_buffer) {
    // Check file is closed
    if (!_open) {
        _last_error = "File is closed";
        return false;
    }
    
    // Check row index range
    if (column_index >= _header.ncol) {
        _last_error = "Column index out of range: " + std::to_string(column_index);
        return false;
    }
    
    // Prepare result container
    const uint32_t cell_size = biomxt::size_of_dtype(_header.dtype);
    try {
        buffer.resize(static_cast<size_t>(_header.nrow) * cell_size);
    } catch (const std::exception& e) {
        _last_error = "Failed to allocate column buffer: " + std::string(e.what());
        return false;
    }
    
    // Prepare block buffer
    std::vector<char> block_buffer;
    try {
        block_buffer.resize(_max_uncompressed_block_size);
    } catch (const std::exception& e) {
        _last_error = "Failed to allocate block buffer: " + std::string(e.what());
        return false;
    }

    // Calculate block pos
    uint32_t block_pos_x = column_index / _header.block_width; // Block's column index
    uint32_t col_in_block = column_index % _header.block_width;  // Target column index inner block

    // How many block in vertical direction
    uint32_t block_max_x = (_header.ncol + _header.block_width - 1) / _header.block_width;
    uint32_t block_max_y = (_header.nrow + _header.block_height - 1) / _header.block_height;

    // Traverse all blocks in vertical direction
    for (uint32_t block_pos_y = 0; block_pos_y < block_max_y; ++block_pos_y) {
        uint32_t block_idx = (uint32_t)block_pos_y * block_max_x + block_pos_x;
        
        // Read block
        if (!this->read_block(block_idx, block_buffer, compressed_buffer)) {
            _last_error = "Failed to read block " + std::to_string(block_idx) + ": " + _last_error;
            return false;
        }

        // Calculate actual block size from header; do not derive it from
        // block_buffer.size(), which may be larger than the actual block on
        // a cache hit and used to cause out-of-bounds writes.
        uint32_t actual_block_width = std::min(_header.block_width, _header.ncol - block_pos_x * _header.block_width);
        uint32_t actual_block_height = std::min(_header.block_height, _header.nrow - block_pos_y * _header.block_height);

        // Fetch target inner block col
        const size_t column_offset = static_cast<size_t>(col_in_block) * cell_size;
        if (column_offset > block_buffer.size() ||
            static_cast<size_t>(actual_block_height - 1) * actual_block_width * cell_size + column_offset + cell_size > block_buffer.size()) {
            _last_error = "Corrupted block data: column offset exceeds block buffer.";
            return false;
        }
        char* block_ptr = block_buffer.data() + column_offset; // Target column's first row in block
        const uint64_t cell_offset = static_cast<uint64_t>(block_pos_y) * _header.block_height * cell_size; // Calculate cell offset in result cells

        for (uint32_t i = 0; i < actual_block_height; ++i) {
            std::memcpy(
                buffer.data() + cell_offset + i * cell_size, 
                block_ptr, 
                cell_size);
            block_ptr += static_cast<size_t>(actual_block_width) * cell_size; // Jump to next row inner block
        }
    }

    return true;

}

/**
 * @brief Read column data for given name
 * 
 * @param column_name Column name
 * @param buffer Buffer to store the column data
 * @param compressed_buffer Optional compressed buffer to store the compressed column data
 * @return true If the operation is successful, false otherwise.
 */
bool biomxt::BiomxtFile::read_column_data(std::string column_name, std::vector<char>& buffer, std::vector<char>* compressed_buffer) {
    auto it = _column_map.find(column_name);
    if (it == _column_map.end()) {
        _last_error = "Column name not found: " + column_name;
        return false;
    }
    return read_column_data(it->second, buffer, compressed_buffer);
}