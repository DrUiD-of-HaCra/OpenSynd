/*
 *  FreeSynd - a remake of the classic Bullfrog game "Syndicate".
 *
 *   Copyright (C) 2005  Stuart Binge  <skbinge@gmail.com>
 *   Copyright (C) 2005  Joost Peters  <joostp@users.sourceforge.net>
 *   Copyright (C) 2006  Trent Waddington <qg@biodome.org>
 *   Copyright (C) 2025  Benoit Blancard <benblan@users.sourceforge.net>
 *
 *   This program is free software: you can redistribute it and/or
 *  modify it under the terms of the GNU General Public License as 
 *  published by the Free Software Foundation, either version 3 of the
 *  License, or (at your option) any later version.
 *
 *   This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of 
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *  See the GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <https://www.gnu.org/licenses/>. 
 * 
 */

#include "fs-utils/io/dernc.h"

namespace RNC_INTERNAL {
    //! "RNC\001"
    const uint32_t kRncSignature = 0x524E4301;

    struct BitStream {
        const uint8_t* end;
        uint32_t bit_buffer;      // Holds between 16 and 32 bits
        int bit_count;          // How many bits does bitbuf hold?
    };

    struct HuffmanTable {
        int node_count;         // Number of nodes in the tree
        struct {
            uint32_t code;
            int code_length;
            int value;
        } table[32];
    };

    static uint16_t crc_table[256];
    static bool is_crc_setup = false;

    void setupCRCTable() {
        uint16_t temp;

        for (uint16_t i = 0; i < 256; ++i) {
            temp = i;

            for (int j = 0; j < 8; ++j)
                temp = (temp & 1 ? (temp >> 1) ^ 0xA001 : temp >> 1);

            crc_table[i] = temp;
        } is_crc_setup = true;
    }

    uint32_t mirror(uint32_t value, int count) {
        uint32_t top = 1 << (count - 1), bottom = 1;

        while (top > bottom) {
            uint32_t mask = top | bottom;
            uint32_t masked = value & mask;

            if (masked != 0 && masked != mask)
                value ^= mask;

            top >>= 1;
            bottom <<= 1;
        }

        return value;
    }

    uint32_t bitPeek(BitStream &bit_stream, uint32_t mask) {
        return bit_stream.bit_buffer &mask;
    }

    static void bitAdvance(BitStream &bit_stream, int count,
            uint8_t *&packed_data) {
        bit_stream.bit_buffer >>= count;
        bit_stream.bit_count -= count;
        if (bit_stream.bit_count < 16) {
            if ( packed_data > bit_stream.end )
            {
                throw rnc::kFileSizeMismatch;
            }
            const auto remaining = bit_stream.end - packed_data;
            packed_data += remaining >= 2 ? 2 : remaining;
            uint32_t lookahead = 0;
            if ( packed_data < bit_stream.end )
            {
                lookahead = packed_data[0];
            }
            if ( bit_stream.end - packed_data >= 2 )
            {
                lookahead |= uint32_t( packed_data[1] ) << 8;
            }
            bit_stream.bit_buffer |= lookahead << bit_stream.bit_count;
            bit_stream.bit_count += 16;
        }
    }

    static void bitAdvance8(BitStream &bit_stream, int count,
            uint8_t *&packed_data, uint8_t *packed_data_end) {
        ( void )packed_data_end;
        bitAdvance( bit_stream, count, packed_data );
    }

    uint32_t bitRead(BitStream &bit_stream, uint32_t mask, int count,
            uint8_t *&packed_data) {
        uint32_t result = bitPeek(bit_stream, mask);
        bitAdvance(bit_stream, count, packed_data);
        return result;
    }

    uint32_t bitRead8(BitStream &bit_stream, uint32_t mask, int count,
            uint8_t *&packed_data, uint8_t *packed_data_end) {
        uint32_t result = bitPeek(bit_stream, mask);
        bitAdvance8(bit_stream, count, packed_data, packed_data_end);
        return result;
    }

    void readHuffmanTable(HuffmanTable &huffman_table,
            BitStream &bit_stream, uint8_t *&packed_data) {
        uint32_t count = bitRead(bit_stream, 0x1f, 5, packed_data);
        huffman_table.node_count = 0;
        if ( !count )
        {
            return;
        }

        int leaf_max = 1;
        int leaf_length[32];
        for (uint32_t i = 0; i < count; ++i) {
            leaf_length[i] = bitRead(bit_stream, 0x0f, 4, packed_data);
            if (leaf_max < leaf_length[i])
                leaf_max = leaf_length[i];
        }

        uint32_t code_b = 0;
        int node_count = 0;
        for (int i = 1; i <= leaf_max; ++i) {
            for ( uint32_t j = 0; j < count; ++j )
            {
                if (leaf_length[j] == i) {
                    huffman_table.table[node_count].code =
                        mirror(code_b, i);
                    huffman_table.table[node_count].code_length = i;
                    huffman_table.table[node_count].value = static_cast<int>( j );
                    ++code_b;
                    ++node_count;
                }
            }
            code_b <<= 1;
        }

        huffman_table.node_count = node_count;
    }

    int readHuffmanData(HuffmanTable &huffman_table,
            BitStream &bit_stream, uint8_t *&packed_data,
            uint8_t *packed_data_end) {
        int i;
        uint32_t mask;

        for (i = 0; i < huffman_table.node_count; ++i) {
            mask = (1u << huffman_table.table[i].code_length) - 1;
            if (bitPeek(bit_stream, mask) == huffman_table.table[i].code)
                break;
        }

        if (i == huffman_table.node_count)
            return -1;
        if ( packed_data_end - packed_data > 2 )
        {
            bitAdvance(bit_stream, huffman_table.table[i].code_length,
                   packed_data);
        }
        else
            bitAdvance8(bit_stream, huffman_table.table[i].code_length,
                   packed_data, packed_data_end);

        uint32_t result = huffman_table.table[i].value;

        if (result >= 2) {
            result = 1u << (result-1);
            int remaining = huffman_table.table[i].value - 1;
            int shift = 0;
            while ( remaining )
            {
                const int bits = remaining > 16 ? 16 : remaining;
                result |= bitRead( bit_stream, (1u << bits) - 1, bits, packed_data ) << shift;
                remaining -= bits;
                shift += bits;
            }
        }

        return result;
    }

    void bitReadInit(BitStream &bit_stream, uint8_t *&packed_data) {
        bit_stream.bit_buffer = fs_utl::READ_LE_UINT16(packed_data);
        bit_stream.bit_count = 16;
    }

    void bitReadFix(BitStream &bit_stream, uint8_t *&packed_data) {
        bit_stream.bit_count -= 16;
        // Remove the top 16 bits
        bit_stream.bit_buffer &= (1u << bit_stream.bit_count) - 1;
        // Replace with the data at the current input position
        bit_stream.bit_buffer |=
            (((uint32_t) fs_utl::READ_LE_UINT16(packed_data)) << bit_stream.bit_count);
        bit_stream.bit_count += 16;
    }

    void bitReadFix8(BitStream &bit_stream, uint8_t *&packed_data) {
        bit_stream.bit_count -= 16;
        // Remove the top 16 bits
        bit_stream.bit_buffer &= (1u << bit_stream.bit_count) - 1;
        // Replace with the data at the current input position
        bit_stream.bit_buffer |=
            ((uint32_t)(*packed_data) << bit_stream.bit_count);
        bit_stream.bit_count += 16;
    }

}



/*!
 *
 * \param data const uint8_t*
 * \return bool
 */
bool rnc::isRncCompressed(const uint8_t *data) {
    return fs_utl::READ_BE_UINT32(data) == RNC_INTERNAL::kRncSignature;
}

const char * rnc::errorString(RncRetCode retCode) {
    using namespace RNC_INTERNAL;

    static const char * errors[] = {
        "No error",
        "File is not RNC-1 format",
        "Huffman decode error",
        "File size mismatch",
        "CRC error in packed data",
        "CRC error in unpacked data",
        "Unknown error"
    };
    static const int maxError = sizeof(errors) / sizeof(*errors) - 1;

    int error_code = -retCode;
    return errors[error_code <
                  0 ? 0 : (error_code > maxError ? maxError : error_code)];
}

rnc::RncRetCode rnc::unpackedLength(const uint8_t *packed_data, size_t &length) {
    using namespace RNC_INTERNAL;

    if (!isRncCompressed(packed_data))
        return kFileIsNotRNC;

    length = fs_utl::READ_BE_UINT32(packed_data + 4);

    return kOk;
}

uint16_t rnc::crc(uint8_t*data, size_t data_length) {
    using namespace RNC_INTERNAL;
    if (!is_crc_setup)
        setupCRCTable();

    uint16_t result = 0;
    while ( data_length-- )
    {
        result ^= *data++;
        result = (result >> 8) ^ crc_table[result & 0xff];
    }

    return result;
}

/*!
 *  https://github.com/CorsixTH/CorsixTH/wiki/RNC
 * \param packed_data uint8_t*
 * \param unpacked_data uint8_t*
 * \param outLength size_t&
 * \return rnc::RncRetCode
 *
 */
rnc::RncRetCode rnc::unpack( uint8_t* packed_data, size_t packed_size, uint8_t* unpacked_data,
                             size_t capacity, size_t& outLength )
try
{
    using namespace RNC_INTERNAL;

    outLength = 0;
    if ( !packed_data || !unpacked_data || packed_size < 18 )
    {
        return kFileSizeMismatch;
    }
    if ( !isRncCompressed( packed_data ) )
    {
        return kFileIsNotRNC;
    }

    size_t output_length = fs_utl::READ_BE_UINT32(packed_data + 4);
    size_t input_length = fs_utl::READ_BE_UINT32(packed_data + 8);

    if ( !output_length || output_length > capacity || input_length < 2 || input_length > packed_size - 18 )
    {
        return kFileSizeMismatch;
    }

    uint16_t unpacked_crc = fs_utl::READ_BE_UINT16(packed_data + 12);
    uint16_t packed_crc = fs_utl::READ_BE_UINT16(packed_data + 14);

    uint8_t *input = packed_data + 18;    // Skip the header
    uint8_t *output = unpacked_data;

    uint8_t *input_end = input + input_length;
    uint8_t *output_end = output + output_length;

    // Check the packed data's CRC
    if (crc(input, input_end - input) != packed_crc)
        return kPackedCrcError;

    BitStream bit_stream{ };
    bit_stream.end = input_end;

    bitReadInit(bit_stream, input);
    bitAdvance(bit_stream, 2, input);   // Discard first two bits

    // Process compressed chunks
    HuffmanTable raw_huff_tbl{ };
    HuffmanTable dist_huff_tbl{ };
    HuffmanTable len_huff_tbl{ };
    int length, position;
    uint32_t ch_count;
    while (output < output_end) {
        const auto* chunkStart = output;
        readHuffmanTable(raw_huff_tbl, bit_stream, input);
        readHuffmanTable(dist_huff_tbl, bit_stream, input);
        readHuffmanTable(len_huff_tbl, bit_stream, input);

        ch_count = bitRead(bit_stream, 0xffff, 16, input);
        if ( !ch_count )
        {
            return kHufDecodeError;
        }

        while (1) {
            length = readHuffmanData(raw_huff_tbl, bit_stream, input,
                input_end);
            if (length == -1)
                return kHufDecodeError;

            if (length) {
                if ( input > input_end ||
                     static_cast<size_t>( length ) > static_cast<size_t>( input_end - input ) ||
                     static_cast<size_t>( length ) > static_cast<size_t>( output_end - output ) )
                {
                    return kFileSizeMismatch;
                }
                while (length--)
                    *output++ = *input++;
                if ( input_end - input >= 2 )
                {
                    bitReadFix(bit_stream, input);
                }
                else if ( input < input_end )
                {
                    bitReadFix8(bit_stream, input);
                }
            }

            if (--ch_count <= 0)
                break;

            position = readHuffmanData(dist_huff_tbl, bit_stream, input,
                input_end);
            if (position == -1)
                return kHufDecodeError;

            length = readHuffmanData(len_huff_tbl, bit_stream, input,
                input_end);
            if (length == -1)
                return kHufDecodeError;

            if ( position < 0 || length < 0 ||
                 static_cast<size_t>( position ) >= static_cast<size_t>( output - unpacked_data ) ||
                 static_cast<size_t>( length ) + 2 > static_cast<size_t>( output_end - output ) )
            {
                return kFileSizeMismatch;
            }
            position += 1;
            length += 2;

            while (length--) {
                *output = output[-position];
                output++;
            }
        }
        if ( output == chunkStart )
        {
            return kHufDecodeError;
        }
    }

    // Check to see if the unpacked data is the correct length
    if (output != output_end)
        return kFileSizeMismatch;

    // Finally check our unpacked data's CRC
    if (crc(output_end - output_length, output_length) != unpacked_crc)
        return kUnpackedCrcError;

    outLength = output_length;

    return kOk;
}
catch ( rnc::RncRetCode error )
{
    outLength = 0;
    return error;
}
