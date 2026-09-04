#pragma once

#include "../RingBuffer/RingBuffer.hpp"
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

enum class HandshakeResult
{
    NeedMoreData,
    Accepted,
    Rejected
};

class WebSocketHandshake
{
    public:
        static HandshakeResult tryUpgrade(
            RingBuffer& rxBuffer,
            RingBuffer& txBuffer);

    private:
        static std::optional<std::size_t> findHeaderEnd(const RingBuffer& rxBuffer);
        static std::optional<std::string> copyHeader(const RingBuffer& rxBuffer, std::size_t headerEnd);
        static std::optional<std::string> extractWebSocketKey(std::string_view header);
        static std::optional<std::string> makeAcceptValue(std::string_view webSocketKey);
        static std::string buildUpgradeResponse(std::string_view acceptValue);
        static bool appendToBuffer(RingBuffer& buffer, std::string_view data);
};