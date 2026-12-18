#include <bstream/incremental_bit_reader.hh>
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <random>

namespace {
    using bstream::bit_order;
    using bstream::bit_read_status;
    using bstream::endian;
    using bstream::incremental_bit_reader;

    TEST_CASE("Incremental reader distinguishes starvation, invalid widths and zero") {
        incremental_bit_reader<> reader;
        const uint8_t* cursor = nullptr;
        uint32_t value = 123;
        CHECK_FALSE(reader.try_read_bits(cursor, cursor, 1, value));
        CHECK(reader.status() == bit_read_status::need_input);
        CHECK(value == 123);
        const uint8_t bytes[] = {0xab, 0xcd};
        cursor = bytes;
        CHECK_FALSE(reader.try_peek_bits(cursor, bytes + 2, 33, value));
        CHECK(reader.status() == bit_read_status::invalid_width);
        CHECK(value == 123);
        CHECK(cursor == &bytes[0]);
        CHECK(reader.try_read_bits(cursor, bytes + 2, 0, value));
        CHECK(value == 0);
        CHECK(cursor == &bytes[0]);
        CHECK(reader.status() == bit_read_status::ok);
        REQUIRE(reader.try_peek_bits(cursor, bytes + 2, 12, value));
        CHECK(value == 0xabc);
        CHECK_FALSE(reader.remove_bits(17));
        CHECK(reader.bits_in_buffer() == 16);
        REQUIRE(reader.remove_bits(3));
        REQUIRE(reader.try_read_bits(cursor, bytes + 2, 9, value));
        CHECK(value == 0xbc);
        CHECK(reader.bits_in_buffer() == 4);
    }

    TEST_CASE("Incremental reader retries a word using new storage") {
        incremental_bit_reader<16> reader;
        uint8_t first[] = {0x34};
        const uint8_t second[] = {0x12, 0x78};
        const uint8_t* cursor = first;
        uint32_t value = 77;
        CHECK_FALSE(reader.try_read_bits(cursor, first + 1, 8, value));
        CHECK(cursor == first + 1);
        CHECK(reader.pending_bytes() == 1);
        CHECK(reader.bits_in_buffer() == 0);
        first[0] = 0;
        cursor = second;
        CHECK_FALSE(reader.try_peek_bits(cursor, second + 2, 17, value));
        CHECK(value == 77);
        CHECK(reader.pending_bytes() == 1);
        REQUIRE(reader.try_read_bits(cursor, cursor, 8, value));
        CHECK(value == 0x12);
        REQUIRE(reader.try_peek_bits(cursor, cursor, 8, value));
        CHECK(value == 0x34);
        reader.align_to_word();
        CHECK(reader.bits_in_buffer() == 0);
        CHECK(reader.pending_bytes() == 1);
        reader.reset();
        CHECK(reader.pending_bytes() == 0);
        CHECK(reader.bits_in_buffer() == 0);
        CHECK(reader.status() == bit_read_status::ok);
    }

    TEST_CASE("Alignment preserves complete words fetched by a peek") {
        incremental_bit_reader<16> reader;
        const uint8_t data[] = {0x34, 0x12, 0x78, 0x56};
        const uint8_t* cursor = data;
        uint32_t field{};
        REQUIRE(reader.try_peek_bits(cursor, data + 4, 32, field));
        reader.align_to_word();
        CHECK(reader.bits_in_buffer() == 32);
        REQUIRE(reader.remove_bits(3));
        reader.align_to_byte();
        REQUIRE(reader.try_peek_bits(cursor, cursor, 8, field));
        CHECK(field == 0x34);
        reader.align_to_word();
        REQUIRE(reader.try_read_bits(cursor, cursor, 16, field));
        CHECK(field == 0x5678);
        CHECK(reader.bits_in_buffer() == 0);
    }

    TEST_CASE("Incremental 32-bit fields span words at each possible input split") {
        const uint8_t bytes[] = {0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0x80};
        for (unsigned split = 0; split < 4; ++split) {
            incremental_bit_reader<32> reader;
            const uint8_t* cursor = bytes;
            uint32_t value = 0;
            CHECK_FALSE(reader.try_read_bits(cursor, bytes + split, 1, value));
            CHECK(reader.pending_bytes() == split);
            REQUIRE(reader.try_peek_bits(cursor, bytes + 8, 32, value));
            CHECK(value == 0x12345678);
            REQUIRE(reader.remove_bits(1));
            REQUIRE(reader.try_read_bits(cursor, bytes + 8, 32, value));
            CHECK(value == 0x2468acf1);
            CHECK(reader.bits_in_buffer() == 31);
        }
    }

    // Determine each physical bit directly from the absolute bit position.
    // This oracle has no word assembly, buffer or endian conversion in common
    // with the implementation.
    template<unsigned Width, endian Order, bit_order Bits>
    void compare_fields() {
        constexpr bool msb = Bits == bit_order::msb_first;
        constexpr unsigned total = 1024;
        for (unsigned seed = 0; seed < 50; ++seed) {
            INFO("width " << Width << " msb " << msb << " little " << (Order == endian::little) << " seed " << seed);
            std::mt19937 random(seed);
            std::array<uint8_t, total / 8> bytes{};
            for (auto& b : bytes) b = static_cast<uint8_t>(random());
            incremental_bit_reader<Width, Order, Bits> reader;
            const uint8_t* cursor = bytes.data();
            const uint8_t* end = cursor;
            unsigned pos = 0;
            while (pos < total) {
                const unsigned n = std::min(total - pos, 1U + static_cast<unsigned>(random() % 32));
                uint32_t expected = 0;
                for (unsigned i = 0; i < n; ++i) {
                    const unsigned bit = (pos + i) % Width;
                    const unsigned significance = msb ? Width - 1 - bit : bit;
                    const unsigned lane = Order == endian::little ? significance / 8 : (Width - 1 - significance) / 8;
                    const unsigned offset = (pos + i) / Width * (Width / 8) + lane;
                    const uint32_t next = (static_cast<uint32_t>(bytes[offset]) >> (significance % 8)) & 1U;
                    expected |= next << (msb ? n - 1 - i : i);
                }
                uint32_t result = 42;
                while (!reader.try_peek_bits(cursor, end, n, result)) {
                    REQUIRE(reader.status() == bit_read_status::need_input);
                    REQUIRE(cursor == end);
                    REQUIRE(result == 42);
                    REQUIRE(end != bytes.data() + bytes.size());
                    ++end;
                }
                REQUIRE(result == expected);
                if (random() % 3 == 0) {
                    REQUIRE(reader.remove_bits(n));
                } else {
                    REQUIRE(reader.try_read_bits(cursor, end, n, result));
                    REQUIRE(result == expected);
                }
                pos += n;
                if (random() % 5 == 0) {
                    const bool word = (random() % 2 == 0);
                    if (word) reader.align_to_word();
                    else reader.align_to_byte();
                    const unsigned unit = word ? Width : 8;
                    pos = (pos + unit - 1) / unit * unit;
                }
                CHECK(pos + reader.bits_in_buffer() + 8 * reader.pending_bytes() ==
                      static_cast<unsigned>(cursor - bytes.data()) * 8);
            }
        }
    }

    template<unsigned Width>
    void compare_orders() {
        compare_fields<Width, endian::little, bit_order::msb_first>();
        compare_fields<Width, endian::big, bit_order::msb_first>();
        compare_fields<Width, endian::little, bit_order::lsb_first>();
        compare_fields<Width, endian::big, bit_order::lsb_first>();
    }

    TEST_CASE("Incremental words agree with individual physical bits") {
        compare_orders<8>();
        compare_orders<16>();
        compare_orders<32>();
    }
}
