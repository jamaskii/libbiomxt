#include "biomxt/biomxt_converter.hpp"
#include "biomxt/utils/compress_block.hpp"

#include <limits>


namespace biomxt {

    namespace {
        inline bool is_supported_algo(biomxt::CompressAlgorithm algo) {
            return algo == biomxt::CompressAlgorithm::ZSTD ||
                   algo == biomxt::CompressAlgorithm::GZIP ||
                   algo == biomxt::CompressAlgorithm::LZ4;
        }
    }

    template <typename T> void flush_rows_buffer(
        const std::vector<std::vector<T>>& rows_buffer, 
        uint32_t block_width, 
        uint32_t actual_block_height,
        std::vector<biomxt::IndexEntry>& block_table,
        std::ofstream& out,
        std::vector<T>& block,
        std::vector<char>& compress_buffer,
        biomxt::CompressAlgorithm algo) 
    {
        // Check buffer validity
        if (rows_buffer.empty()) {
            throw std::invalid_argument("biomxt::flush_buffer: Buffer is empty.");
        }
        if (block_width == 0 || actual_block_height == 0) {
            throw std::invalid_argument("biomxt::flush_buffer: Block width and height must be greater than 0.");
        }
        if (rows_buffer.size() < actual_block_height) {
            throw std::invalid_argument("biomxt::flush_buffer: Rows buffer has fewer rows than actual_block_height.");
        }
        if (rows_buffer[0].size() > std::numeric_limits<uint32_t>::max()) {
            throw std::invalid_argument("biomxt::flush_buffer: Row has too many columns.");
        }
        const uint32_t row_buffer_size = static_cast<uint32_t>(rows_buffer[0].size());
        if (row_buffer_size == 0) {
            throw std::invalid_argument("biomxt::flush_buffer: Rows buffer has no columns.");
        }
        if (static_cast<uint64_t>(block_width) * static_cast<uint64_t>(actual_block_height) * sizeof(T) >
            std::numeric_limits<uint32_t>::max()) {
            throw std::invalid_argument("biomxt::flush_buffer: Block size exceeds format limit.");
        }
        for (uint32_t i = 0; i < actual_block_height; ++i) {
            if (rows_buffer[i].size() != rows_buffer[0].size()) {
                throw std::invalid_argument("biomxt::flush_buffer: Rows buffer contains rows with inconsistent sizes.");
            }
        }

        // Check algorithm support before touching the output stream
        if (!is_supported_algo(algo)) {
            throw std::invalid_argument("biomxt::flush_buffer: Unsupported compression algorithm.");
        }

        // Split rows buffer into blocks
        uint32_t steps = 0;
        uint32_t actual_block_width = 0;
        for (uint32_t pos = 0; pos < row_buffer_size; pos++) {
            // When goes into a new block, update actual block width.
            if (steps == 0) {
                actual_block_width = std::min(block_width, static_cast<uint32_t>(row_buffer_size - pos));
                const uint64_t block_cells = static_cast<uint64_t>(actual_block_width) * actual_block_height;
                if (block_cells > static_cast<uint64_t>(std::numeric_limits<uint32_t>::max()) / sizeof(T)) {
                    throw std::invalid_argument("biomxt::flush_buffer: Block size exceeds format limit.");
                }
                if (block.size() != static_cast<size_t>(block_cells)) {
                    block.resize(static_cast<size_t>(block_cells));
                }
            }

            // Fill the block with current column.
            for (uint32_t i = 0; i < actual_block_height; i++) {
                block[static_cast<size_t>(actual_block_width) * i + steps] = rows_buffer[i][pos];
            }
            steps++;

            // When block is full filled, compress it and write to file.
            if (steps == actual_block_width) {
                biomxt::IndexEntry entry;
                entry.offset = static_cast<uint64_t>(out.tellp());
                entry.raw_size = static_cast<uint32_t>(block.size() * sizeof(T));

                // Compress
                size_t dst_size = 0;
                std::string compress_error;
                if (!biomxt::compress_block(algo, block.data(), entry.raw_size, compress_buffer, dst_size, &compress_error)) {
                    throw std::runtime_error("biomxt::flush_buffer: " + compress_error);
                }
                entry.size = static_cast<uint32_t>(dst_size);

                // Write to file
                out.write(compress_buffer.data(), entry.size);
                if (!out) {
                    throw std::runtime_error("biomxt::flush_buffer: Failed to write compressed block.");
                }
                block_table.push_back(entry);

                // Next should go to new block.
                steps = 0;
            }
        }
    }

    template <typename T> biomxt::FileHeader csv_to_bmxt(
        const std::string& input_file, 
        const std::string& output_file, 
        uint32_t block_width, 
        uint32_t block_height, 
        char separator, 
        biomxt::CompressAlgorithm algo,
        std::vector<std::string>& warnings) {

        static_assert(biomxt::dtype_from_type<T>::valid, "biomxt::csv_to_bmxt: Invalid data type.");
        warnings.clear();

        // Validate arguments before creating any output file
        if (block_height == 0 || block_width == 0) {
            throw std::invalid_argument("biomxt::csv_to_bmxt: Block width or height must be greater than 0.");
        }
        if (static_cast<uint64_t>(block_width) * static_cast<uint64_t>(block_height) * sizeof(T) >
            std::numeric_limits<uint32_t>::max()) {
            throw std::invalid_argument("biomxt::csv_to_bmxt: Block size (width * height * sizeof(T)) exceeds format limit.");
        }
        if (!is_supported_algo(algo)) {
            throw std::invalid_argument(
                "biomxt::csv_to_bmxt: Unsupported compression algorithm [" +
                std::to_string(static_cast<int>(algo)) + "].");
        }

        // Open input file before creating the output file
        std::ifstream in_file(input_file);
        if (!in_file.is_open()) {
            throw std::runtime_error("biomxt::csv_to_bmxt: Failed to open input file: " + input_file);
        }

        std::string line;
        uint32_t cur_file_line = 0;
        std::vector<std::string> colnames;

        // Read the header line (first non-empty, non-comment line)
        while (std::getline(in_file, line)) {
            cur_file_line++;
            if (line.empty() || line[0] == '#') {
                continue;
            }

            uint32_t ncol = 0;
            try {
                ncol = biomxt::csv_parse_line(line, separator);
            } catch (const std::exception& e) {
                throw std::runtime_error("biomxt::csv_to_bmxt: Header line " + std::to_string(cur_file_line) + " has error: " + e.what());
            }
            if (ncol < 2) {
                throw std::runtime_error("biomxt::csv_to_bmxt: Header line " + std::to_string(cur_file_line) + " must contain a row name column and at least one data column.");
            }
            colnames.resize(ncol);
            try {
                biomxt::csv_parse_line(line, colnames, separator);
            } catch (const std::exception& e) {
                throw std::runtime_error("biomxt::csv_to_bmxt: Header line " + std::to_string(cur_file_line) + " has error: " + e.what());
            }
            colnames.erase(colnames.begin());
            break;
        }
        if (colnames.empty()) {
            throw std::runtime_error("biomxt::csv_to_bmxt: Input file is empty or has no header line: " + input_file);
        }

        // Create file header and fill basic information
        biomxt::FileHeader header;
        header.dtype = biomxt::dtype_from_type<T>::value;
        header.algo = algo;
        header.block_width = block_width;
        header.block_height = block_height;
        header.uuid = biomxt::UUID::generate();

        // Create output file
        std::ofstream out_file(output_file, std::ios::binary);
        if (!out_file.is_open()) {
            throw std::runtime_error("biomxt::csv_to_bmxt: Failed to open output file: " + output_file);
        }

        // Reserve space for header
        out_file.seekp(sizeof(biomxt::FileHeader));
        if (!out_file) {
            throw std::runtime_error("biomxt::csv_to_bmxt: Failed to reserve header space in output file: " + output_file);
        }

        auto write_checked = [&out_file](const void* data, size_t bytes, const char* what) {
            if (bytes == 0) return;
            out_file.write(static_cast<const char*>(data), bytes);
            if (!out_file) {
                throw std::runtime_error(std::string("biomxt::csv_to_bmxt: Failed to write ") + what + ".");
            }
        };

        std::vector<std::string> rownames;
        std::vector<std::vector<T>> rows_buffer(block_height);
        for (std::vector<T>& row : rows_buffer) {
            row.resize(colnames.size());
        }
        std::vector<std::string> parse_buffer(colnames.size() + 1);
        size_t actual_block_height = 0;
        std::vector<T> block;
        std::vector<biomxt::IndexEntry> block_table;
        std::vector<char> compress_buffer;
        std::vector<T> block_buffer;

        // Streamly read and write remaining data lines
        while (std::getline(in_file, line)) {
            cur_file_line++;

            // Skip empty line
            if (line.empty() || line[0] == '#') {
                continue;
            }

            size_t ncell = 0;
            try {
                ncell = biomxt::csv_parse_line(line, parse_buffer, separator);
            } catch (const std::exception& e) {
                throw std::runtime_error("biomxt::csv_to_bmxt: Line " + std::to_string(cur_file_line) + " has error: " + e.what());
            }
            if (ncell != colnames.size() + 1) {
                const size_t got = ncell > 0 ? ncell - 1 : 0;
                throw std::runtime_error("biomxt::csv_to_bmxt: Line " + std::to_string(cur_file_line) + " has " + std::to_string(got) + " cells (rowname excluded), expected " + std::to_string(colnames.size()) + " cells.");
            }

            // First cell is row name
            rownames.push_back(parse_buffer[0]);

            // Convert cells and add to rows buffer
            for (size_t i = 1; i < parse_buffer.size(); i++) {
                if (parse_buffer[i].empty()) {
                    warnings.push_back("Line " + std::to_string(cur_file_line) + " has empty cell " + std::to_string(i) + ".");
                }
                try {
                    rows_buffer[actual_block_height][i - 1] = biomxt::string_to<T>(parse_buffer[i]);
                } catch (const std::exception& e) {
                    throw std::runtime_error("biomxt::csv_to_bmxt: Line " + std::to_string(cur_file_line) + " cell " + std::to_string(i) + " has error: " + e.what());
                }
            }
            actual_block_height++;

            // Flush rows buffer when it is full
            if (actual_block_height == block_height) {
                flush_rows_buffer(rows_buffer, block_width, static_cast<uint32_t>(actual_block_height), block_table, out_file, block_buffer, compress_buffer, algo);
                actual_block_height = 0;
            }
        }

        // Input file read done
        in_file.close();

        // Catch the last partial block
        if (actual_block_height > 0) {
            flush_rows_buffer(rows_buffer, block_width, static_cast<uint32_t>(actual_block_height), block_table, out_file, block_buffer, compress_buffer, algo);
        }

        if (rownames.size() > std::numeric_limits<uint32_t>::max()) {
            throw std::runtime_error("biomxt::csv_to_bmxt: Row count exceeds format limit.");
        }
        if (block_table.size() > std::numeric_limits<uint32_t>::max()) {
            throw std::runtime_error("biomxt::csv_to_bmxt: Block count exceeds format limit.");
        }

        header.nrow = static_cast<uint32_t>(rownames.size());
        header.ncol = static_cast<uint32_t>(colnames.size());

        // Write names to output file
        std::vector<biomxt::IndexEntry> names_table;
        names_table.reserve(rownames.size() + colnames.size());
        for (const std::string& name : rownames) {
            names_table.push_back({static_cast<uint64_t>(out_file.tellp()), (uint32_t)name.size(), (uint32_t)name.size()});
            write_checked(name.data(), name.size(), "row name");
        }
        for (const std::string& name : colnames) {
            names_table.push_back({static_cast<uint64_t>(out_file.tellp()), (uint32_t)name.size(), (uint32_t)name.size()});
            write_checked(name.data(), name.size(), "column name");
        }

        // Write block count and table 
        header.block_count = static_cast<uint32_t>(block_table.size());
        header.block_table_offset = static_cast<uint64_t>(out_file.tellp());
        if (!out_file) {
            throw std::runtime_error("biomxt::csv_to_bmxt: Failed to get block table offset.");
        }
        write_checked(block_table.data(), block_table.size() * sizeof(biomxt::IndexEntry), "block table");

        // Write names table
        header.name_table_offset = static_cast<uint64_t>(out_file.tellp());
        if (!out_file) {
            throw std::runtime_error("biomxt::csv_to_bmxt: Failed to get name table offset.");
        }
        write_checked(names_table.data(), names_table.size() * sizeof(biomxt::IndexEntry), "name table");

        // Write header to output file
        out_file.seekp(0);
        if (!out_file) {
            throw std::runtime_error("biomxt::csv_to_bmxt: Failed to seek to header position.");
        }
        write_checked(&header, sizeof(biomxt::FileHeader), "file header");

        // Write done
        out_file.close();
        if (out_file.fail()) {
            throw std::runtime_error("biomxt::csv_to_bmxt: Failed to close output file: " + output_file);
        }
        return header;
    }

    template biomxt::FileHeader csv_to_bmxt<int16_t>(const std::string&, const std::string&, uint32_t, uint32_t, char, CompressAlgorithm, std::vector<std::string>&);
    template biomxt::FileHeader csv_to_bmxt<int32_t>(const std::string&, const std::string&, uint32_t, uint32_t, char, CompressAlgorithm, std::vector<std::string>&);
    template biomxt::FileHeader csv_to_bmxt<int64_t>(const std::string&, const std::string&, uint32_t, uint32_t, char, CompressAlgorithm, std::vector<std::string>&);
    template biomxt::FileHeader csv_to_bmxt<float>(const std::string&, const std::string&, uint32_t, uint32_t, char, CompressAlgorithm, std::vector<std::string>&);
    template biomxt::FileHeader csv_to_bmxt<double>(const std::string&, const std::string&, uint32_t, uint32_t, char, CompressAlgorithm, std::vector<std::string>&);
}
