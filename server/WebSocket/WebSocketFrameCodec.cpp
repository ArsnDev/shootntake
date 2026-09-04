#include "WebSocketFrameCodec.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace
{
    constexpr std::uint8_t kFinMask = 0x80;
    constexpr std::uint8_t kRsvMask = 0x70;
    constexpr std::uint8_t kOpcodeMask = 0x0F;
    constexpr std::uint8_t kMaskBitMask = 0x80;
    constexpr std::uint8_t kPayloadLengthMask = 0x7F;

    constexpr std::size_t kBaseHeaderSize = 2;
    constexpr std::size_t kMaskKeySize = 4;

    std::uint8_t toUInt8(std::byte value)
    {
        return std::to_integer<std::uint8_t>(value);
    }

    bool isSupportedOpcode(std::uint8_t opcode)
    {
        return opcode == static_cast<std::uint8_t>(WebSocketOpcode::Text) ||
               opcode == static_cast<std::uint8_t>(WebSocketOpcode::Binary) ||
               opcode == static_cast<std::uint8_t>(WebSocketOpcode::Close) ||
               opcode == static_cast<std::uint8_t>(WebSocketOpcode::Ping) ||
               opcode == static_cast<std::uint8_t>(WebSocketOpcode::Pong);
    }

    bool isControlOpcode(std::uint8_t opcode)
    {
        return opcode >= static_cast<std::uint8_t>(WebSocketOpcode::Close);
    }

    void appendBytes(RingBuffer& buffer, std::span<const std::byte> data)
    {
        std::size_t copiedSize = 0;

        while (copiedSize < data.size())
        {
            const std::span<std::byte> writable = buffer.getWritableSpan();
            const std::size_t chunkSize = std::min(writable.size(), data.size() - copiedSize);

            std::memcpy(writable.data(), data.data() + copiedSize, chunkSize);
            buffer.commitWrite(chunkSize);
            copiedSize += chunkSize;
        }
    }
}

FrameParseResult WebSocketFrameCodec::tryParseFrame(
    RingBuffer& rxBuffer,
    WebSocketFrame& frame)
{
    if (rxBuffer.readableSize() < kBaseHeaderSize)
    {
        return FrameParseResult::NeedMoreData;
    }

    const std::uint8_t firstByte = toUInt8(*rxBuffer.peek(0));
    const std::uint8_t secondByte = toUInt8(*rxBuffer.peek(1));

    const bool isFinal = (firstByte & kFinMask) != 0;
    const std::uint8_t rsvBits = firstByte & kRsvMask;
    const std::uint8_t opcode = firstByte & kOpcodeMask;

    if (!isFinal || rsvBits != 0 || !isSupportedOpcode(opcode))
    {
        return FrameParseResult::ProtocolError;
    }

    const bool isMasked = (secondByte & kMaskBitMask) != 0;

    if (!isMasked)
    {
        return FrameParseResult::ProtocolError;
    }

    const std::uint8_t payloadLengthCode = secondByte & kPayloadLengthMask;

    std::size_t headerSize = kBaseHeaderSize;
    std::size_t payloadLength = 0;

    if (payloadLengthCode <= 125)
    {
        payloadLength = payloadLengthCode;
    }
    else if (payloadLengthCode == 126)
    {
        if (rxBuffer.readableSize() < headerSize + 2)
        {
            return FrameParseResult::NeedMoreData;
        }

        payloadLength = (static_cast<std::size_t>(toUInt8(*rxBuffer.peek(2))) << 8) |
                        static_cast<std::size_t>(toUInt8(*rxBuffer.peek(3)));
        headerSize += 2;
    }
    else
    {
        return FrameParseResult::ProtocolError;
    }

    if (isControlOpcode(opcode) && payloadLength > 125)
    {
        return FrameParseResult::ProtocolError;
    }

    if (rxBuffer.readableSize() < headerSize + kMaskKeySize)
    {
        return FrameParseResult::NeedMoreData;
    }

    std::array<std::byte, kMaskKeySize> maskKey{};

    for (std::size_t i = 0; i < kMaskKeySize; ++i)
    {
        maskKey[i] = *rxBuffer.peek(headerSize + i);
    }

    headerSize += kMaskKeySize;

    if (headerSize > rxBuffer.capacity() ||
        payloadLength > rxBuffer.capacity() - headerSize)
    {
        return FrameParseResult::ProtocolError;
    }

    if (rxBuffer.readableSize() < headerSize + payloadLength)
    {
        return FrameParseResult::NeedMoreData;
    }

    frame.opcode = static_cast<WebSocketOpcode>(opcode);
    frame.payload.resize(payloadLength);

    for (std::size_t i = 0; i < payloadLength; ++i)
    {
        frame.payload[i] = *rxBuffer.peek(headerSize + i) ^ maskKey[i % kMaskKeySize];
    }

    rxBuffer.consumeRead(headerSize + payloadLength);
    return FrameParseResult::FrameReady;
}

bool WebSocketFrameCodec::appendFrame(
    RingBuffer& txBuffer,
    WebSocketOpcode opcode,
    std::span<const std::byte> payload)
{
    const std::uint8_t opcodeValue =
        static_cast<std::uint8_t>(opcode);

    if (!isSupportedOpcode(opcodeValue))
    {
        return false;
    }

    if (isControlOpcode(opcodeValue) && payload.size() > 125)
    {
        return false;
    }

    if (payload.size() > 65535)
    {
        return false;
    }

    const std::size_t headerSize =
        payload.size() <= 125 ? 2 : 4;

    if (txBuffer.writableSize() < headerSize + payload.size())
    {
        return false;
    }

    std::array<std::byte, 4> header{};
    header[0] = static_cast<std::byte>(kFinMask | opcodeValue);

    if (payload.size() <= 125)
    {
        header[1] = static_cast<std::byte>(payload.size());
    }
    else
    {
        header[1] = std::byte{126};
        header[2] = static_cast<std::byte>((payload.size() >> 8) & 0xFF);
        header[3] = static_cast<std::byte>(payload.size() & 0xFF);
    }

    appendBytes(
        txBuffer,
        std::span<const std::byte>(header.data(), headerSize));

    appendBytes(txBuffer, payload);

    return true;
}