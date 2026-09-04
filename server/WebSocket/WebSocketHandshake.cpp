#include "WebSocketHandshake.hpp"

#include <array>
#include <cctype>
#include <openssl/evp.h>
#include <algorithm>
#include <cstring>

namespace
{
    std::string_view trim(std::string_view value)
    {
        const std::size_t first = value.find_first_not_of(" \t");
        if (first == std::string_view::npos)
        {
            return {};
        }

        const std::size_t last = value.find_last_not_of(" \t");
        return value.substr(first, last - first + 1);
    }

    bool equalsIgnoreCase(std::string_view left, std::string_view right)
    {
        if (left.size() != right.size())
        {
            return false;
        }

        for (std::size_t i = 0; i < left.size(); ++i)
        {
            if (std::tolower(static_cast<unsigned char>(left[i])) !=
                std::tolower(static_cast<unsigned char>(right[i])))
            {
                return false;
            }
        }

        return true;
    }

    bool containsTokenIgnoreCase(std::string_view value, std::string_view expectedToken)
    {
        while (!value.empty())
        {
            const std::size_t comma = value.find(',');
            const std::string_view token = trim(value.substr(0, comma));

            if (equalsIgnoreCase(token, expectedToken))
            {
                return true;
            }

            if (comma == std::string_view::npos)
            {
                break;
            }

            value.remove_prefix(comma + 1);
        }

        return false;
    }

    constexpr std::string_view kWebSocketGuid = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
}

HandshakeResult WebSocketHandshake::tryUpgrade(
    RingBuffer& rxBuffer,
    RingBuffer& txBuffer)
{
    const auto headerEnd = findHeaderEnd(rxBuffer);

    if (!headerEnd.has_value())
    {
        if (rxBuffer.readableSize() == rxBuffer.capacity())
        {
            return HandshakeResult::Rejected;
        }

        return HandshakeResult::NeedMoreData;
    }

    const auto header = copyHeader(rxBuffer, *headerEnd);

    if (!header.has_value())
    {
        return HandshakeResult::Rejected;
    }

    const auto webSocketKey = extractWebSocketKey(*header);

    if (!webSocketKey.has_value())
    {
        return HandshakeResult::Rejected;
    }

    const auto acceptValue = makeAcceptValue(*webSocketKey);

    if (!acceptValue.has_value())
    {
        return HandshakeResult::Rejected;
    }

    const std::string response = buildUpgradeResponse(*acceptValue);

    if (!appendToBuffer(txBuffer, response))
    {
        return HandshakeResult::Rejected;
    }
    
    rxBuffer.consumeRead(*headerEnd);
    return HandshakeResult::Accepted;
}

std::optional<std::size_t> WebSocketHandshake::findHeaderEnd(const RingBuffer& rxBuffer)
{
    constexpr std::size_t headerEndSize = 4; // Size of "\r\n\r\n"

    if (rxBuffer.readableSize() < headerEndSize)
    {
        return std::nullopt; // Not enough data to find the header end
    }

    for (std::size_t offset = 0; offset <= rxBuffer.readableSize() - headerEndSize; ++offset)
    {
        if (rxBuffer.peek(offset) == std::byte{0x0D} && // '\r'
            rxBuffer.peek(offset + 1) == std::byte{0x0A} && // '\n'
            rxBuffer.peek(offset + 2) == std::byte{0x0D} && // '\r'
            rxBuffer.peek(offset + 3) == std::byte{0x0A})   // '\n'
        {
            return offset + headerEndSize; // Return the position after "\r\n\r\n"
        }
    }

    return std::nullopt; // Header end not found
}

std::optional<std::string> WebSocketHandshake::copyHeader(const RingBuffer& rxBuffer, std::size_t headerSize)
{
    if (headerSize > rxBuffer.readableSize())
    {
        return std::nullopt; // Not enough data to copy the header
    }

    std::string header;
    header.reserve(headerSize);

    for (std::size_t offset = 0; offset < headerSize; ++offset)
    {
        const auto byte = rxBuffer.peek(offset);

        if (!byte.has_value())
        {
            return std::nullopt; // Failed to peek the byte
        }

        header.push_back(static_cast<char>(std::to_integer<unsigned char>(*byte)));
    }

    return header;
}

std::optional<std::string> WebSocketHandshake::extractWebSocketKey(
    std::string_view header)
{
    const std::size_t requestLineEnd = header.find("\r\n");

    if (requestLineEnd == std::string_view::npos)
    {
        return std::nullopt;
    }

    const std::string_view requestLine = header.substr(0, requestLineEnd);

    if (!requestLine.starts_with("GET ") ||
        !requestLine.ends_with(" HTTP/1.1"))
    {
        return std::nullopt;
    }

    bool hasUpgrade = false;
    bool hasConnectionUpgrade = false;
    bool hasVersion13 = false;
    std::optional<std::string> webSocketKey;

    std::size_t lineStart = requestLineEnd + 2;

    while (lineStart < header.size())
    {
        const std::size_t lineEnd = header.find("\r\n", lineStart);

        if (lineEnd == std::string_view::npos)
        {
            return std::nullopt;
        }

        if (lineEnd == lineStart)
        {
            break;
        }

        const std::string_view line =
            header.substr(lineStart, lineEnd - lineStart);

        const std::size_t colon = line.find(':');

        if (colon == std::string_view::npos)
        {
            return std::nullopt;
        }

        const std::string_view name = trim(line.substr(0, colon));
        const std::string_view value = trim(line.substr(colon + 1));

        if (equalsIgnoreCase(name, "Upgrade"))
        {
            hasUpgrade = equalsIgnoreCase(value, "websocket");
        }
        else if (equalsIgnoreCase(name, "Connection"))
        {
            hasConnectionUpgrade =
                containsTokenIgnoreCase(value, "Upgrade");
        }
        else if (equalsIgnoreCase(name, "Sec-WebSocket-Version"))
        {
            hasVersion13 = value == "13";
        }
        else if (equalsIgnoreCase(name, "Sec-WebSocket-Key"))
        {
            if (webSocketKey.has_value() || value.empty())
            {
                return std::nullopt;
            }

            webSocketKey = std::string(value);
        }

        lineStart = lineEnd + 2;
    }

    if (!hasUpgrade ||
        !hasConnectionUpgrade ||
        !hasVersion13 ||
        !webSocketKey.has_value())
    {
        return std::nullopt;
    }

    return webSocketKey;
}

std::optional<std::string> WebSocketHandshake::makeAcceptValue(
    std::string_view webSocketKey)
{
    std::string source;
    source.reserve(webSocketKey.size() + kWebSocketGuid.size());
    source.append(webSocketKey);
    source.append(kWebSocketGuid);

    std::array<unsigned char, EVP_MAX_MD_SIZE> digest{};
    unsigned int digestSize = 0;

    if (EVP_Digest(
            source.data(),
            source.size(),
            digest.data(),
            &digestSize,
            EVP_sha1(),
            nullptr) != 1)
    {
        return std::nullopt;
    }

    const int encodedSize =
        4 * ((static_cast<int>(digestSize) + 2) / 3);

    std::string acceptValue(encodedSize + 1, '\0');

    const int written = EVP_EncodeBlock(
        reinterpret_cast<unsigned char*>(acceptValue.data()),
        digest.data(),
        static_cast<int>(digestSize));

    if (written != encodedSize)
    {
        return std::nullopt;
    }

    acceptValue.resize(written);
    return acceptValue;
}

std::string WebSocketHandshake::buildUpgradeResponse(
    std::string_view acceptValue)
{
    std::string response;
    response.reserve(128 + acceptValue.size());

    response.append("HTTP/1.1 101 Switching Protocols\r\n");
    response.append("Upgrade: websocket\r\n");
    response.append("Connection: Upgrade\r\n");
    response.append("Sec-WebSocket-Accept: ");
    response.append(acceptValue);
    response.append("\r\n\r\n");

    return response;
}

bool WebSocketHandshake::appendToBuffer(
    RingBuffer& buffer,
    std::string_view data)
{
    if (buffer.writableSize() < data.size())
    {
        return false;
    }

    std::size_t copiedSize = 0;

    while (copiedSize < data.size())
    {
        const std::span<std::byte> writable = buffer.getWritableSpan();

        const std::size_t chunkSize = std::min(
            writable.size(),
            data.size() - copiedSize);

        std::memcpy(
            writable.data(),
            data.data() + copiedSize,
            chunkSize);

        buffer.commitWrite(chunkSize);
        copiedSize += chunkSize;
    }

    return true;
}