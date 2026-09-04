#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "../RingBuffer/RingBuffer.hpp"

enum class WebSocketOpcode : std::uint8_t
{
    Text = 0x1,
    Binary = 0x2,
    Close = 0x8,
    Ping = 0x9,
    Pong = 0xA
};

struct WebSocketFrame
{
    WebSocketOpcode opcode;
    std::vector<std::byte> payload;
};

enum class FrameParseResult
{
    NeedMoreData,
    FrameReady,
    ProtocolError
};

class WebSocketFrameCodec
{
    public:
        static FrameParseResult tryParseFrame(
            RingBuffer& rxBuffer,
            WebSocketFrame& frame);

        static bool appendFrame(
            RingBuffer& txBuffer,
            WebSocketOpcode opcode,
            std::span<const std::byte> payload);
};
