#pragma once
#include <vector>
#include <iostream>
#include <stdint.h>


namespace TrueString {
    enum class Encoding {
        UNKNOWN,
        UTF8,
        UTF16,
        UTF32,
        ASCII,
        GBK
    };

    struct CharOffset {
        size_t offset;
        size_t length;
        uint8_t visual_width;

        CharOffset(size_t o, size_t l, uint8_t vw) : offset(o), length(l), visual_width(vw) {}
    };

    enum class EllipsisPos {
        LEFT,   // ...中国 (Keep right part)
        MIDDLE, // He...国 (Keep both parts)
        RIGHT   // Hell... (Keep left part)
    };

    enum class Alignment {
        LEFT,
        MIDDLE,
        RIGHT
    };

    class String {
        private:
            std::vector<uint8_t> _data;
            std::vector<CharOffset> _offsets;
            Encoding _encoding = Encoding::UNKNOWN;
            size_t _total_visual_width = 0;
        public:

            // Constructor
            String(const uint8_t* data, const size_t data_size) : _data(data, data + data_size) {
                _offsets.reserve(data_size);
                size_t i = 0;
                while (i < data_size) {
                    // Detect character and its encoding
                    size_t detected_char_size;
                    Encoding detected_encoding;
                    uint8_t visual_width = 1;
                    if(!detect_char(_data.data(), data_size, i, detected_char_size, detected_encoding) || detected_encoding == Encoding::UNKNOWN){
                        // Record the offset, even if the character is invalid
                        _offsets.emplace_back(i, 1, visual_width);
                        _total_visual_width += visual_width;
                        i++;
                        continue;
                    }

                    if (_encoding == Encoding::UNKNOWN){
                        _encoding = detected_encoding;
                    }

                    // ASCII is a subset of other encodings, so it is necessary to update only when a non-ASCII encoded character is detected.
                    // You it's unnecessary to worry about the case of a pure ASCII encoded string, 
                    // because when an ASCII character is detected for the first time, the encoding will be updated in the former part, 
                    // with the condition `encoding==Encoding::UNKNOWN` is satisfied.
                    else if (detected_encoding != Encoding::ASCII){
                        if (_encoding != detected_encoding) {
                            std::cerr << "TrueString::String: Warning: Multi-encoding string detected at offset " << i << std::endl;
                        }
                        _encoding = detected_encoding;
                    }

                    // Confirm visual width
                    if (detected_encoding == Encoding::GBK && detected_char_size == 2) {
                        visual_width = 2;
                    } else if (detected_encoding == Encoding::UTF8) {
                        // 3 bytes usually basic plane Chinese (BMP)
                        // 4 bytes usually Emoji or rare characters
                        if (detected_char_size >= 3) {
                            visual_width = 2; 
                        }
                    }

                    // Add character offset to the vector
                    _offsets.emplace_back(i, detected_char_size, visual_width);
                    _total_visual_width += visual_width;

                    // Move to the next character
                    i += detected_char_size;
                }
            }

            // Overrides of constructors
            String(const std::string& str) : String(reinterpret_cast<const uint8_t*>(str.data()), str.size()) {}
            String(const char* str, const size_t str_size) : String(reinterpret_cast<const uint8_t*>(str), str_size) {}
            template <typename T>
            String(const std::vector<T>& data) : String(reinterpret_cast<const uint8_t*>(data.data()), data.size()) {
                static_assert(sizeof(T) == 1, "TrueString::String: Hey! Only 1-byte element containers (char, uint8_t, etc.) are supported.");
            }

            // Accessors
            /**
             * @brief Get the encoding of the string.
             * 
             * @return The encoding of the string.
             * */
            Encoding get_encoding() const { return _encoding; }

            /**
             * @brief Get the total visual width of the string.
             * 
             * @return The total visual width of the string.
             * */
            size_t get_visual_width() const { return _total_visual_width; }
            
            /**
             * @brief Get the raw data of the string.
             * 
             * @return The raw data of the string.
             * */
            const uint8_t* data() const noexcept {
                return _data.data();
            }

            /**
             * @brief Convert the object to a std::string.
             * 
             * @return The std::string representation of the object.
             * */
            std::string to_string() const {
                return std::string(reinterpret_cast<const char*>(_data.data()), _data.size());
            }

            /**
             * @brief Get the size of the raw data.
             * 
             * @return The size of the raw data.
             * */
            size_t size() const noexcept {
                return _data.size();
            }

            /**
             * @brief Get the number of characters in the string.
             * 
             * @return The number of characters.
             * */
            size_t counts() const noexcept {
                return _offsets.size();
            }

            /**
             * @brief Get the character at the given index.
             * 
             * @param index The index of the character.
             * @return The character at the given index.
             * */
            std::string_view operator[](size_t index) const {
                if (index >= _offsets.size()) throw std::out_of_range("TrueString::String: Index out of range.");
                const auto& off = _offsets[index];
                return std::string_view(
                    reinterpret_cast<const char*>(_data.data() + off.offset), 
                    off.length
                );
            }

            /**
             * @brief Get the substring from the given index.
             * 
             * @param index The index of the substring.
             * @param count The number of characters to get.
             * @return The substring from the given index.
             * */
            std::string_view substr(size_t index, size_t count) const {
                const size_t total_chars = _offsets.size();

                // Check index boundary
                if (index >= total_chars) {
                    throw std::out_of_range("TrueString::String: Index out of range.");
                }

                // Fix count boundary
                if (index + count > total_chars) {
                    count = total_chars - index;
                }

                if (count == 0) return "";

                // Calculate byte length
                const auto& first_char = _offsets[index];
                const auto& last_char  = _offsets[index + count - 1];
                
                size_t byte_length = (last_char.offset + last_char.length) - first_char.offset;

                return std::string_view(
                    reinterpret_cast<const char*>(_data.data() + first_char.offset),
                    byte_length
                );
            }

            /** @brief Limit the visual width of the string and add ellipsis.
             *  @details If the total visual width is less than or equal to the max_width, the original string is returned.
             *  @param max_width The maximum visual width.
             *  @param epos The ellipsis position.
             *  @return The limited string with ellipsis.
             * */
            std::string limit_width(size_t max_width, EllipsisPos epos = EllipsisPos::RIGHT) const {
                size_t total_w = get_visual_width();
                if (total_w <= max_width) return to_string();
                if (max_width <= 3) return "...";

                size_t target_body_width = max_width - 3;
                std::string dot = "...";

                switch (epos) {
                    case EllipsisPos::RIGHT: {
                        size_t current_w = 0;
                        size_t char_count = 0;
                        for (const auto& off : _offsets) {
                            if (current_w + off.visual_width > target_body_width) break;
                            current_w += off.visual_width;
                            char_count++;
                        }
                        return std::string(substr(0, char_count)) + dot;
                    }

                    case EllipsisPos::LEFT: {
                        size_t current_w = 0;
                        size_t start_idx = _offsets.size();
                        for (int i = _offsets.size() - 1; i >= 0; --i) {
                            if (current_w + _offsets[i].visual_width > target_body_width) break;
                            current_w += _offsets[i].visual_width;
                            start_idx = i;
                        }
                        return dot + std::string(substr(start_idx, _offsets.size() - start_idx));
                    }

                    case EllipsisPos::MIDDLE: {
                        size_t left_target = target_body_width / 2;
                        size_t right_target = target_body_width - left_target;

                        // Calculate left half index
                        size_t left_w = 0, left_count = 0;
                        for (const auto& off : _offsets) {
                            if (left_w + off.visual_width > left_target) break;
                            left_w += off.visual_width;
                            left_count++;
                        }

                        // Calculate right half index
                        size_t right_w = 0, right_start = _offsets.size();
                        for (int i = _offsets.size() - 1; i >= 0; --i) {
                            if (right_w + _offsets[i].visual_width > right_target) break;
                            right_w += _offsets[i].visual_width;
                            right_start = i;
                        }

                        return std::string(substr(0, left_count)) + dot + 
                            std::string(substr(right_start, _offsets.size() - right_start));
                    }
                }
                return to_string();
            }

            std::string fix_width(size_t width, EllipsisPos epos = EllipsisPos::RIGHT, Alignment align = Alignment::LEFT) const {
                if (_total_visual_width >= width) {
                    return limit_width(width, epos);
                }
                std::string result = to_string();
                const size_t left_padding = align == Alignment::LEFT ? 0 : (align == Alignment::MIDDLE ? (width - _total_visual_width) / 2 : width - _total_visual_width);
                const size_t right_padding = width - _total_visual_width - left_padding;
                result = std::string(left_padding, ' ') + result + std::string(right_padding, ' ');
                return result;
            }

            // Iterator
            class ConstIterator {
                const String* _ptr;
                size_t _char_idx;
            public:
                ConstIterator(const String* p, size_t i) : _ptr(p), _char_idx(i) {}

                // Dereference operator
                std::string_view operator*() const {
                    return (*_ptr)[_char_idx]; 
                }

                ConstIterator& operator++() { _char_idx++; return *this; }
                bool operator!=(const ConstIterator& other) const { return _char_idx != other._char_idx; }
            };
            ConstIterator begin() const noexcept { return ConstIterator(this, 0); }
            ConstIterator end() const noexcept { return ConstIterator(this, _offsets.size()); }

            /**
             * @brief Detect the character encoding at the given offset.
             * 
             * @param data The character data.
             * @param data_size The size of the character data.
             * @param offset The offset of the character to detect.
             * @param detected_char_size The size of the detected character.
             * @param detected_encoding The detected character encoding.
             * @return true if the character encoding is detected, false otherwise.
             * */
            static bool detect_char(
                const uint8_t* data, 
                const size_t data_size,
                const size_t offset, 
                size_t& detected_char_size, 
                Encoding& detected_encoding
            ) noexcept {
                // Rules for ASCII encoding
                const unsigned char ASCII_MAX =         0x7F;   // 0 ~ 127

                // Rules for UTF-8 encoding
                const unsigned char MASK_M2SB =        0xC0;
                const unsigned char MASK_M3SB =        0xE0;
                const unsigned char MASK_M4SB =        0xF0;
                const unsigned char MASK_M5SB =        0xF8;
                const unsigned char UTF8_HEAD_2_BYTES = 0xC0;   // 110x xxxxb
                const unsigned char UTF8_HEAD_3_BYTES = 0xE0;   // 1110 xxxxb
                const unsigned char UTF8_HEAD_4_BYTES = 0xF0;   // 1111 0xxxb
                const unsigned char UTF8_TAIL_BYTES =   0x80;   // 10xx xxxxb
                
                // Rules for GBK encoding
                const unsigned char GBK_HEAD_MIN =      0x81;
                const unsigned char GBK_HEAD_MAX =      0xFE;
                const unsigned char GBK_TAIL_MIN =      0x40;
                const unsigned char GBK_TAIL_MAX =      0xFE;
                const unsigned char GBK_TAIL_INVALID =  0x7F;   // 0x7F is a control character, invalid for GBK encoding

                // Invalid offset
                if (offset >= data_size) return false;

                const uint8_t c1 = data[offset];

                // ASCII
                if(c1 <= ASCII_MAX) {
                    detected_char_size = 1;
                    detected_encoding = Encoding::ASCII;
                    return true;
                }

                // UTF-8
                size_t utf8_length = 0;
                if((c1 & MASK_M5SB) == UTF8_HEAD_4_BYTES) {
                    utf8_length = 4;
                } else if((c1 & MASK_M4SB) == UTF8_HEAD_3_BYTES) {
                    utf8_length = 3;
                } else if((c1 & MASK_M3SB) == UTF8_HEAD_2_BYTES) {
                    utf8_length = 2;
                }
                if (utf8_length > 0 && offset + utf8_length <= data_size) {
                    // Check tail bytes
                    bool utf8_valid = true;
                    for(size_t i = 1; i < utf8_length; i++) {
                        const uint8_t c = data[offset + i];
                        if((c & MASK_M2SB) != UTF8_TAIL_BYTES) {
                            utf8_valid = false;
                            break;
                        }
                    }
                    if(utf8_valid) {
                        detected_char_size = utf8_length;
                        detected_encoding = Encoding::UTF8;
                        return true;
                    }
                }

                // GBK
                if((c1 >= GBK_HEAD_MIN) && (c1 <= GBK_HEAD_MAX)) {
                    if(offset + 1 >= data_size) return false;
                    const uint8_t c2 = data[offset + 1];
                    if((c2 >= GBK_TAIL_MIN) && (c2 <= GBK_TAIL_MAX) && (c2 != GBK_TAIL_INVALID)) {
                        detected_char_size = 2;
                        detected_encoding = Encoding::GBK;
                        return true;
                    }
                }

                // Invalid character
                detected_char_size = 1;
                detected_encoding = Encoding::UNKNOWN;
                return false;

            }

            // Some overrides
            static bool detect_char(const char* data, const size_t data_size, const size_t offset, size_t& detected_char_size, Encoding& detected_encoding) noexcept {
                return detect_char(reinterpret_cast<const uint8_t*>(data), data_size, offset, detected_char_size, detected_encoding);
            }
            static bool detect_char(const std::string& data, const size_t offset, size_t& detected_char_size, Encoding& detected_encoding) noexcept {
                return detect_char(data.data(), static_cast<size_t>(data.size()), offset, detected_char_size, detected_encoding);
            }
            template <typename T>
            static bool detect_char(const std::vector<T>& data, const size_t offset, size_t& detected_char_size, Encoding& detected_encoding) noexcept {
                static_assert(sizeof(T) == 1, "TrueString::String::detect_char: Hey! Only 1-byte element containers (char, uint8_t, etc.) are supported.");
                return detect_char(reinterpret_cast<const uint8_t*>(data.data()), data.size(), offset, detected_char_size, detected_encoding);
            }

    };
}