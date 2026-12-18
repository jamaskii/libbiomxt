#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>

#include "biomxt/utils/true_string.hpp"

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "CHECK failed: " #cond " at " << __FILE__ << ":" << __LINE__ << std::endl; \
        std::abort(); \
    } \
} while (0)

int main() {
    // Pure ASCII string reports ASCII encoding.
    {
        const TrueString::String s("abc");
        CHECK(s.get_encoding() == TrueString::Encoding::ASCII);
        CHECK(s.get_visual_width() == 3);
    }

    // ASCII prefix followed by UTF-8 is not a mixed-encoding string: no
    // warning should be emitted, encoding becomes UTF8, widths are visual.
    {
        std::ostringstream captured;
        std::streambuf* const old = std::cerr.rdbuf();
        std::cerr.rdbuf(captured.rdbuf());
        const TrueString::String s("abc" "\xE4\xB8\xAD" "x");
        std::cerr.rdbuf(old);

        CHECK(s.get_encoding() == TrueString::Encoding::UTF8);
        CHECK(s.get_visual_width() == 6);
        CHECK(captured.str().empty());
        const std::string padded = s.fix_width(8);
        CHECK(padded.size() == s.size() + 2);
        CHECK(padded.substr(padded.size() - 2) == "  ");
    }

    // UTF-8 prefix followed by ASCII is also fine.
    {
        std::ostringstream captured;
        std::streambuf* const old = std::cerr.rdbuf();
        std::cerr.rdbuf(captured.rdbuf());
        const TrueString::String s("\xE4\xB8\xAD" "ab");
        std::cerr.rdbuf(old);

        CHECK(s.get_encoding() == TrueString::Encoding::UTF8);
        CHECK(s.get_visual_width() == 4);
        CHECK(captured.str().empty());
    }

    std::cout << "All true_string tests passed." << std::endl;
    return 0;
}
