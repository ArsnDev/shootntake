#include "GameProtocol.hpp"

#include <limits>

namespace
{
    constexpr std::size_t kInputStateMessageSize = 2;
    constexpr std::size_t kShootMessageSize = 5;

    constexpr std::uint8_t kKnownInputFlagMask = 0x0F;

    constexpr std::size_t kWorldSnapshotHeaderSize = 3;
    constexpr std::size_t kPlayerSnapshotSize = 9;

    void appendUint16(std::vector<std::byte>& output, std::uint16_t value)
    {
        output.push_back(static_cast<std::byte>((value >> 8) & 0xFF));

        output.push_back(static_cast<std::byte>(value & 0xFF));
    }

    void appendUint32(std::vector<std::byte>& output, std::uint32_t value)
    {
        output.push_back(static_cast<std::byte>((value >> 24) & 0xFF));

        output.push_back(static_cast<std::byte>((value >> 16) & 0xFF));

        output.push_back(static_cast<std::byte>((value >> 8) & 0xFF));

        output.push_back(static_cast<std::byte>(value & 0xFF));
    }
}
bool GameProtocol::decodeClientCommand(std::span<const std::byte> payload, ClientCommand& command)
{
    if (payload.empty())
    {
        return false;
    }

    const auto rawType = std::to_integer<std::uint8_t>(payload[0]);

    const auto clientMsgType = static_cast<ClientMessageType>(rawType);

    switch(clientMsgType)
    {
        case ClientMessageType::InputState:
        {
            if (payload.size() != kInputStateMessageSize)
            {
                return false;
            }

            const auto rawFlags = std::to_integer<std::uint8_t>(payload[1]);

            if((rawFlags & ~kKnownInputFlagMask) != 0)
            {
                return false;
            }

            command = InputStateCommand{
                static_cast<InputFlags>(rawFlags)
            };

            return true;
        }

        case ClientMessageType::Shoot:
        {
            if (payload.size() != kShootMessageSize)
            {
                return false;
            }

            const auto targetX = static_cast<std::uint16_t>((static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(payload[1])) << 8) | static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(payload[2])));
            const auto targetY = static_cast<std::uint16_t>((static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(payload[3])) << 8) | static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(payload[4])));

            command = ShootCommand{targetX, targetY};

            return true;
        }
        default:
            return false;
    }
}

std::vector<std::byte> GameProtocol::encodePlayerAssigned(
    std::uint32_t playerId)
{
    std::vector<std::byte> output;

    output.reserve(5);

    output.push_back(
        static_cast<std::byte>(
            static_cast<std::uint8_t>(
                ServerMessageType::PlayerAssigned
            )
        )
    );

    appendUint32(output, playerId);

    return output;
}

std::vector<std::byte> GameProtocol::encodeWorldSnapshot(
    std::span<const PlayerSnapshot> players)
{
    if (players.size() >
        std::numeric_limits<std::uint16_t>::max())
    {
        return {};
    }

    std::vector<std::byte> output;

    output.reserve(
        kWorldSnapshotHeaderSize
        + players.size() * kPlayerSnapshotSize
    );

    output.push_back(
        static_cast<std::byte>(
            static_cast<std::uint8_t>(
                ServerMessageType::WorldSnapshot
            )
        )
    );

    appendUint16(
        output,
        static_cast<std::uint16_t>(players.size())
    );

    for (const PlayerSnapshot& player : players)
    {
        appendUint32(output, player.playerId);
        appendUint16(output, player.x);
        appendUint16(output, player.y);

        output.push_back(
            static_cast<std::byte>(
                player.alive ? 1 : 0
            )
        );
    }

    return output;
}