/**
 * @file bstream.hh
 * @brief Umbrella header exposing the complete public bstream API.
 * @see setup, serialization, bit_guide, stream_adapters
 */

#pragma once

#include <bstream/detail/platform.hh>

#include <bstream/types.hh>
#include <bstream/byte_order.hh>
#include <bstream/error.hh>
#include <bstream/pfr_adapter.hh>
#include <bstream/span_reader.hh>
#include <bstream/stream_reader.hh>
#include <bstream/bit_reader.hh>
#include <bstream/incremental_bit_reader.hh>
#include <bstream/bit_stream_reader.hh>
#include <bstream/span_writer.hh>
#include <bstream/stream_writer.hh>
#include <bstream/memory_stream.hh>
#include <bstream/stream_copier.hh>
#include <bstream/tee_stream.hh>
#include <bstream/bit_writer.hh>
#include <bstream/bit_stream_writer.hh>
