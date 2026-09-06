#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <variant>
#include <vector>

enum class ClientMessageType : std::uint8_t
{
    InputState = 0x01,
    Shoot = 0x02
};

enum class ServerMessageType : std::uint8_t
{
    PlayerAssigned = 0x80,
    WorldSnapshot = 0x81
};

enum class InputFlags : std::uint8_t
{
    None = 0,
    Up = 1 << 0,
    Down = 1 << 1,
    Left = 1 << 2,
    Right = 1 << 3
};

struct InputStateCommand
{
    InputFlags flags = InputFlags::None;
};

struct ShootCommand
{
    std::uint16_t targetX = 0;
    std::uint16_t targetY = 0;
};

using ClientCommand = std::variant<
    InputStateCommand,
    ShootCommand
>;

struct PlayerSnapshot
{
    std::uint32_t playerId = 0;
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    bool alive = false;
};

class GameProtocol
{
    public:
    static bool decodeClientCommand(
        std::span<const std::byte> payload,
        ClientCommand& command);
    
    static std::vector<std::byte> encodePlayerAssigned(std::uint32_t playerId);
    static std::vector<std::byte> encodeWorldSnapshot(std::span<const PlayerSnapshot> players);
};