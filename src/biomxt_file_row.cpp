#include "biomxt/biomxt_file.hpp"


/**
 * @brief Get row names.
 * 
 * @return const std::vector<std::string>& The row names.
 */
const std::vector<std::string>& biomxt::BiomxtFile::get_row_names() const noexcept { return _row_names; }

/**
 * @brief Get row names for given indices
 * 
 * @param row_indices Row indices
 * @param names_buffer Buffer to store the row names
 * @return true If all indices are valid, false otherwise.
 */
bool biomxt::BiomxtFile::get_row_names(const std::vector<uint32_t>& row_indices, std::vector<std::string>& names_buffer) {
    // Reserve
    names_buffer.clear();
    names_buffer.reserve(row_indices.size()); 
    
    // Fill
    for (const uint32_t idx : row_indices) {
        if (idx < _row_names.size()) {
            names_buffer.push_back(_row_names[idx]);
        }
        else {
            _last_error = "Row index out of range: " + std::to_string(idx);
            return false;
        }
    }
    return true;
}

/**
 * @brief Get row indices for given names
 * 
 * @param row_names Row names
 * @param indices_buffer Buffer to store the row indices
 * @return true If all names are found, false otherwise.
 */
bool biomxt::BiomxtFile::get_row_indices(const std::vector<std::string>& row_names, std::vector<uint32_t>& indices_buffer) {
    // Reserve
    indices_buffer.clear();
    indices_buffer.reserve(row_names.size()); 
    
    // Fill
    for (const auto& name : row_names) {
        // Locate via map
        auto it = _row_map.find(name);
        
        // Not found
        if (it == _row_map.end()) {
            _last_error = "Row name not found: " + name;
            return false;
        }

        // Found
        indices_buffer.push_back(it->second);
    }
    
    return true;
}

/**
 * @brief Read row data for given index
 * 
 * @param row_index Row index
 * @param buffer Buffer to store the row data
 * @param compressed_buffer Optional compressed buffer to store the compressed row data
 * @return true If the row data is read successfully, false otherwise.
 */
bool biomxt::BiomxtFile::read_row_data(uint32_t row_index, std::vector<char>& buffer, std::vector<char>* compressed_buffer) {
    // Check file is closed
    if (!_open) {
        _last_error = "File is closed";
        return false;
    }
    
    // Check row index range
    if (row_index >= _header.nrow) {
        _last_error = "Row index out of range: " + std::to_string(row_index);
        return false;
    }
    
    // Prepare result container
    uint32_t cell_size = biomxt::size_of_dtype(_header.dtype);
    try {
        buffer.resize(static_cast<size_t>(_header.ncol) * cell_size);
    } catch (const std::exception& e) {
        _last_error = "Failed to allocate row buffer: " + std::string(e.what());
        return false;
    }

    // Calculate block pos
    uint32_t block_pos_y = row_index / _header.block_height; // Block's row index
    uint32_t row_in_block = row_index % _header.block_height;  // Target row index inner block

    // How many block in horizontal direction
    uint32_t block_max_x = (_header.ncol + _header.block_width - 1) / _header.block_width;

    std::vector<char> block_buffer;
    try {
        block_buffer.resize(_max_uncompressed_block_size);
    } catch (const std::exception& e) {
        _last_error = "Failed to allocate block buffer: " + std::string(e.what());
        return false;
    }

    // Traverse all blocks in horizontal direction
    for (uint32_t block_pos_x = 0; block_pos_x < block_max_x; ++block_pos_x) {
        uint32_t block_idx = (uint32_t)block_pos_y * block_max_x + block_pos_x;
        
        // Read block
        if(!this->read_block(block_idx, block_buffer, compressed_buffer)) {
            _last_error = "Failed to read block " + std::to_string(block_idx) + ": " + _last_error;
            return false;
        }

        // Calculate actual block size
        uint32_t actual_block_width = std::min(_header.block_width, _header.ncol - block_pos_x * _header.block_width);

        // Fetch target inner block row
        const size_t row_offset = static_cast<size_t>(row_in_block) * actual_block_width * cell_size;
        const size_t dest_offset = static_cast<size_t>(block_pos_x) * _header.block_width * cell_size;
        if (row_offset > block_buffer.size() || static_cast<size_t>(actual_block_width) * cell_size > block_buffer.size() - row_offset) {
            _last_error = "Corrupted block data: row offset exceeds block buffer.";
            return false;
        }
        const char* row_start = block_buffer.data() + row_offset;
        std::copy(row_start, row_start + static_cast<size_t>(actual_block_width) * cell_size, buffer.begin() + dest_offset);
    }
    return true;
}

/**
 * @brief Read row data for given name
 * 
 * @param row_name Row name
 * @param buffer Buffer to store the row data
 * @param compressed_buffer Optional compressed buffer to store the compressed row data
 * @return true If the row data is read successfully, false otherwise.
 */
bool biomxt::BiomxtFile::read_row_data(std::string row_name, std::vector<char>& buffer, std::vector<char>* compressed_buffer) {
    auto it = _row_map.find(row_name);
    if (it == _row_map.end()) {
        _last_error = "Row name not found: " + row_name;
        return false;
    }
    return this->read_row_data(it->second, buffer, compressed_buffer);
}