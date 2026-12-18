#pragma once
// #include <iostream>
#include <fstream>
#include <vector>
// #include <chrono>
// #include <functional>
// #include <typeinfo>
#include <algorithm>
#include <list>
#include <memory>
#include "./cache/block_cache.hpp"
// 
#include "./struct/file_header.hpp"
// #include "./struct/compress_algorithm.hpp"
// #include "./struct/uuid.hpp"
// #include "./struct/data_type.hpp"
#include "./struct/index_entry.hpp"


namespace biomxt {
    class BlockCache;
    struct FileHeader;
    
    class BiomxtFile {
        public:
            /**
             * @brief Constructor, with outer cache.
             * 
             * @param path The path to the Biomxt file to open.
             * @param block_cache The block cache instance to use. If nullptr, use the internal cache.
             */
            BiomxtFile(const std::string& path, BlockCache* block_cache);

            /**
             * @brief Constructor, without outer cache.
             * 
             * @param path The path to the Biomxt file to open.
             */
            BiomxtFile(const std::string& path);

            /**
             * @brief Destructor
             * 
             * @note Close file stream, clear memory buffers.
             */
            ~BiomxtFile();

            /**
             * @brief Move constructor
             * 
             * @param other The BiomxtFile instance to move from.
             */
            BiomxtFile(BiomxtFile&& other) noexcept;

            /**
             * @brief Move assignment operator
             * 
             * @param other The resources are moved from, invalidated after the move.
             * @return BiomxtFile& 
             */
            BiomxtFile& operator=(BiomxtFile&& other) noexcept;

            /**
             * @brief Get the file header.
             * 
             * @return Pointer to the file header, or nullptr if the file is not open.
             */
            biomxt::FileHeader* get_header();

             /**
             * @brief Get the maximum compressed block size.
             * 
             * @return uint32_t The maximum compressed block size.
             */
            uint32_t get_max_compressed_block_size() const noexcept;

             /**
             * @brief Get the maximum uncompressed block size.
             * 
             * @return uint32_t The maximum uncompressed block size.
             */
            uint32_t get_max_uncompressed_block_size() const noexcept;

            /**
             * @brief Get the memory limit of the block cache.
             * 
             * @return uint32_t The memory limit of the block cache, or 0 if no cache is available (e.g. the file failed to open).
             */
            uint32_t get_block_cache_memory_limit() const noexcept;

            /**
             * @brief Get the last error message.
             * 
             * @return std::string The last error message.
             */
            std::string get_error_message() const noexcept;

            /**
             * @brief Check if the file stream is open.
             * 
             * @return bool True if the file stream is open, false otherwise.
             */
            bool is_open() const noexcept;

            /**
             * @brief Close the file stream and release resources.
             */
            void close();

            /**
             * @brief Get row names
             * 
             * @return const std::vector<std::string>& Row names (empty if the file is not open).
             */
            const std::vector<std::string>& get_row_names() const noexcept;

            /**
             * @brief Get row names for given indices
             * 
             * @param row_indices Row indices
             * @param names_buffer Buffer to store the row names
             * @return true If all indices are valid, false otherwise.
             */
            bool get_row_names(const std::vector<uint32_t>& row_indices, std::vector<std::string>& names_buffer);

            /**
             * @brief Get row indices for given names
             * 
             * Duplicate row names are allowed; if a name appears more than once,
             * the index of its first occurrence is returned.
             * 
             * @param row_names Row names
             * @param indices_buffer Buffer to store the row indices
             * @return true If all names are found, false otherwise.
             */
            bool get_row_indices(const std::vector<std::string>& row_names, std::vector<uint32_t>& indices_buffer);

            /**
             * @brief Read block data from file.
             * 
             * @param index Block index.
             * @param buffer Result buffer to store block data (resized to the block's raw size).
             * @param compressed_buffer Optional compressed buffer to store compressed block data.
             * @return true if read successfully, false otherwise.
             */
            bool read_block(uint32_t index, std::vector<char>& buffer, std::vector<char>* compressed_buffer);

            /**
             * @brief Read row data for given index
             * 
             * @param row_index Row index
             * @param buffer Buffer to store the row data
             * @param compressed_buffer Optional compressed buffer to store the compressed row data
             * @return true If the row data is read successfully, false otherwise.
             */
            bool read_row_data(uint32_t row_index, std::vector<char>& buffer, std::vector<char>* compressed_buffer);
            
            /**
             * @brief Read row data for given name
             * 
             * Duplicate row names are allowed; the row at the first matching
             * occurrence is returned.
             * 
             * @param row_name Row name
             * @param buffer Buffer to store the row data
             * @param compressed_buffer Optional compressed buffer to store the compressed row data
             * @return true If the row data is read successfully, false otherwise.
             */
            bool read_row_data(std::string row_name, std::vector<char>& buffer, std::vector<char>* compressed_buffer);

            /**
             * @brief Get column names
             * 
             * @return const std::vector<std::string>& Column names
             */
            const std::vector<std::string>& get_column_names() const noexcept;

            /**
             * @brief Get column names for given indices
             * 
             * @param column_indices Column indices
             * @param names_buffer Buffer to store the column names
             * @return true If all indices are valid, false otherwise.
             */
            bool get_column_names(const std::vector<uint32_t>& column_indices, std::vector<std::string>& names_buffer);

            /**
             * @brief Get column indices for given names
             * 
             * Duplicate column names are allowed; if a name appears more than once,
             * the index of its first occurrence is returned.
             * 
             * @param column_names Column names
             * @param indices_buffer Buffer to store the column indices
             * @return true If all names are found, false otherwise.
             */
            bool get_column_indices(const std::vector<std::string>& column_names, std::vector<uint32_t>& indices_buffer);

            /**
             * @brief Read column data for given index
             * 
             * @param column_index Column index
             * @param buffer Buffer to store the column data
             * @param compressed_buffer Optional compressed buffer to store the compressed column data
             * @return true If the operation is successful, false otherwise.
             */
            bool read_column_data(const uint32_t column_index, std::vector<char>& buffer, std::vector<char>* compressed_buffer);

            /**
             * @brief Read column data for given name
             * 
             * Duplicate column names are allowed; the column at the first matching
             * occurrence is returned.
             * 
             * @param column_name Column name
             * @param buffer Buffer to store the column data
             * @param compressed_buffer Optional compressed buffer to store the compressed column data
             * @return true If the operation is successful, false otherwise.
             */
            bool read_column_data(std::string column_name, std::vector<char>& buffer, std::vector<char>* compressed_buffer);
            
            

        private:
            // Assets
            std::ifstream _ifile;
            FileHeader _header;
            std::vector<IndexEntry> _block_table;
            std::vector<std::string> _row_names;
            std::vector<std::string> _column_names;
            std::unordered_map<std::string, uint32_t> _row_map;
            std::unordered_map<std::string, uint32_t> _column_map;

            // Block cache
            uint32_t _max_compressed_block_size = 0;
            uint32_t _max_uncompressed_block_size = 0;
            std::unique_ptr<biomxt::BlockCache> _owned_block_cache = nullptr;
            BlockCache* _block_cache = nullptr;

            // Flags
            bool _is_outer_cache = false;
            std::string _last_error;
            bool _open = false;

            /**
             * @brief Close the file stream, clear data and release memory.
             */
            void _release_resources() {
                // Close the file if it is open
                if (_ifile.is_open()) _ifile.close();
                
                // Clear the chunk table and release memory
                _block_table.clear();
                _block_table.shrink_to_fit();
                
                // Clear row and column names and release memory
                _row_names.clear();
                _row_names.shrink_to_fit();
                
                // Clear column names and release memory
                _column_names.clear();
                _column_names.shrink_to_fit();

                // Release memory of mapping of row and column names by swapping with empty maps
                std::unordered_map<std::string, uint32_t>().swap(_row_map);
                std::unordered_map<std::string, uint32_t>().swap(_column_map);

                // Release memory of block cache if it is not outer
                if (!_is_outer_cache) {
                    _owned_block_cache.reset();
                    _block_cache = nullptr;
                }
            }
    };
}