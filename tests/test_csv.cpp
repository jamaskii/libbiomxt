#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "biomxt/utils/csv_parser.hpp"


#define CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "CHECK failed: " #cond " at " << __FILE__ << ":" << __LINE__ << std::endl; \
        std::abort(); \
    } \
} while (0)

static void parse_and_check(const std::string& line, char sep, const std::vector<std::string>& expected) {
    // Count-only overload must agree with the cells overload.
    const uint32_t count = biomxt::csv_parse_line(line, sep);
    CHECK(count == expected.size());

    std::vector<std::string> cells(expected.size());
    const uint32_t parsed = biomxt::csv_parse_line(line, cells, sep);
    CHECK(parsed == expected.size());
    CHECK(cells == expected);
}

int main() {
    // Basic cases
    parse_and_check("a,b,c", ',', {"a", "b", "c"});
    parse_and_check("a,b,", ',', {"a", "b", ""});
    parse_and_check(",", ',', {"", ""});
    parse_and_check("a;b;c", ';', {"a", "b", "c"});
    parse_and_check("a\tb\tc", '\t', {"a", "b", "c"});
    parse_and_check("a,b\r\n", ',', {"a", "b"});

    // Empty line yields 0 cells
    CHECK(biomxt::csv_parse_line("", ',') == 0);
    CHECK(biomxt::csv_parse_line("\r\n", ',') == 0);

    // Quoted fields, escaped quotes, separators inside quotes
    parse_and_check(
        "\"Gene A\",1.23,\"Cell, \"\"Alpha\"\"\",-0.5e-10",
        ',',
        {"Gene A", "1.23", "Cell, \"Alpha\"", "-0.5e-10"});
    parse_and_check("\"\"", ',', {""});

    // Unclosed quote must throw std::invalid_argument (both overloads)
    {
        std::vector<std::string> cells(4);
        bool threw = false;
        try {
            (void)biomxt::csv_parse_line("a,\"unclosed,3", cells, ',');
        } catch (const std::invalid_argument&) {
            threw = true;
        }
        CHECK(threw);

        threw = false;
        try {
            (void)biomxt::csv_parse_line("a,\"unclosed", ',');
        } catch (const std::invalid_argument&) {
            threw = true;
        }
        CHECK(threw);
    }

    // Too many cells for the provided buffer must throw std::out_of_range
    {
        std::vector<std::string> small(2);
        bool threw = false;
        try {
            (void)biomxt::csv_parse_line("a,b,c", small, ',');
        } catch (const std::out_of_range&) {
            threw = true;
        }
        CHECK(threw);

        // Empty cells buffer with a non-empty line is also out of range
        std::vector<std::string> none;
        threw = false;
        try {
            (void)biomxt::csv_parse_line("a", none, ',');
        } catch (const std::out_of_range&) {
            threw = true;
        }
        CHECK(threw);
    }

    // Numeric conversions
    CHECK(biomxt::string_to<int16_t>("-123") == -123);
    CHECK(biomxt::string_to<int32_t>("123456") == 123456);
    CHECK(biomxt::string_to<int64_t>("1234567890123") == 1234567890123LL);
    CHECK(biomxt::string_to<float>("-1.25e2") == -125.0f);
    CHECK(biomxt::string_to<double>("3.141592653589793") == 3.141592653589793);

    std::cout << "test_csv: all tests passed." << std::endl;
    return 0;
}
