/**
 * @file incremental_bit_reader.hh
 * @brief Non-throwing bit input from successive byte ranges.
 * @ingroup bit_io
 */
#pragma once

#include <bstream/bit_reader.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace bstream {

    /// Result of the most recent incremental read or peek.
    enum class bit_read_status {
        ok,            ///< The complete field was available.
        need_input,    ///< Retry with more bytes. No field bits were consumed.
        invalid_width  ///< The requested field exceeds 32 bits.
    };

    /**
     * @brief Read fields of up to 32 bits from a sequence of input chunks.
     * @ingroup bit_io
     * @tparam WordBits Number of bits per input word (8, 16 or 32).
     * @tparam ByteOrder Order of bytes within each word.
     * @tparam BitOrder Which end of a decoded word supplies the first field bit.
     * @details Input cursors advance for every byte copied, including on failed
     * reads and peeks. No pointer into a chunk survives the call. Only complete
     * words supply bits. The caller decides when a short input is final.
     * @see bit_guide
     */
    template<unsigned WordBits = 8, endian ByteOrder = endian::little,
             bit_order BitOrder = bit_order::msb_first>
    class incremental_bit_reader {
        static_assert(WordBits == 8 || WordBits == 16 || WordBits == 32);
        using word_type = std::conditional_t<WordBits == 32, uint32_t,
                          std::conditional_t<WordBits == 16, uint16_t, uint8_t>>;
        static constexpr bool msb = BitOrder == bit_order::msb_first;

    public:
        /// @return Status of the last read or peek, initially ok.
        [[nodiscard]] constexpr bit_read_status status() const noexcept { return status_; }

        /// @return Unread bits from complete words, including lookahead.
        [[nodiscard]] constexpr unsigned bits_in_buffer() const noexcept { return count_; }

        /// @return Bytes copied from an incomplete word, excluded from bits_in_buffer().
        [[nodiscard]] constexpr unsigned pending_bytes() const noexcept { return filled_; }

        /// Discard all buffered input and clear the status.
        constexpr void reset() noexcept { *this = {}; }

        /**
         * @brief Inspect the next field without consuming it.
         * @param ptr First unread byte. Advanced by the number of bytes copied.
         * @param end One past the last byte of this input range.
         * @param n Field width in bits, from zero through 32.
         * @param out Right-aligned field value on success. Unchanged on failure.
         * @return True on success. On failure consult status() for the reason.
         */
        [[nodiscard]] bool try_peek_bits(const uint8_t*& ptr, const uint8_t* end,
                                         unsigned n, uint32_t& out) noexcept {
            if (n > 32) {
                status_ = bit_read_status::invalid_width;
                return false;
            }
            while (count_ < n) {
                word_type word;
                if (!read_word(ptr, end, word)) {
                    status_ = bit_read_status::need_input;
                    return false;
                }
                // At most 31 bits remain before refill. The next word fits
                // even when a 32-bit field straddles two 32-bit words.
                const uint64_t value = from_endian(word, ByteOrder);
                bits_ |= value << (msb ? 64 - WordBits - count_ : count_);
                count_ += WordBits;
            }

            status_ = bit_read_status::ok;
            if (n == 0) {
                out = 0;
            } else if constexpr (msb) {
                out = static_cast<uint32_t>(bits_ >> (64 - n));
            } else {
                out = static_cast<uint32_t>(bits_ & ((uint64_t{1} << n) - 1));
            }
            return true;
        }

        /**
         * @brief Read as with try_peek_bits(), consuming the field only on success.
         * @param ptr First unread byte. Advanced for each byte copied.
         * @param end One past this range.
         * @param n Width in bits, from zero through 32.
         * @param out Right-aligned result. Unchanged on failure.
         * @return True on success, false for a short input or invalid width.
         */
        [[nodiscard]] bool try_read_bits(const uint8_t*& ptr, const uint8_t* end,
                                         unsigned n, uint32_t& out) noexcept {
            return try_peek_bits(ptr, end, n, out) && remove_bits(n);
        }

        /**
         * @brief Consume a previously buffered prefix without fetching input.
         * @param n Number of bits to discard.
         * @return False, with state unchanged, if insufficient bits are buffered.
         */
        constexpr bool remove_bits(unsigned n) noexcept {
            if (n > count_) return false;
            if constexpr (msb) bits_ <<= n;
            else bits_ >>= n;
            count_ -= n;
            return true;
        }

        /// Discard only the remainder of the current byte.
        constexpr void align_to_byte() noexcept { remove_bits(count_ % 8); }
        /// Discard only the remainder of the current word.
        constexpr void align_to_word() noexcept { remove_bits(count_ % WordBits); }

    private:
        bool read_word(const uint8_t*& ptr, const uint8_t* end, word_type& word) noexcept {
            if (ptr == end) return false;
            if (filled_ == 0 && static_cast<std::size_t>(end - ptr) >= sizeof(word)) {
                std::memcpy(&word, ptr, sizeof(word));
                ptr += sizeof(word);
                return true;
            }
            while (filled_ < sizeof(word)) {
                if (ptr == end) return false;
                partial_[filled_++] = *ptr++;
            }
            std::memcpy(&word, partial_.data(), sizeof(word));
            filled_ = 0;
            return true;
        }

        uint64_t bits_{};
        unsigned count_{};
        std::array<uint8_t, sizeof(word_type)> partial_{};
        unsigned filled_{};
        bit_read_status status_{bit_read_status::ok};
    };

} // namespace bstream
