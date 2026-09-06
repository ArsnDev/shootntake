#pragma once

#include <cstdint>
#include <random>
#include <unordered_map>
#include <vector>

#include "../Protocol/GameProtocol.hpp"

using PlayerId = std::uint32_t;

struct PlayerView
{
    PlayerId playerId = 0;
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    bool alive = false;
};

class World
{
public:
    World(
        std::uint16_t width,
        std::uint16_t height);

    PlayerId addPlayer();

    bool removePlayer(PlayerId playerId);

    bool setInputState(
        PlayerId playerId,
        InputFlags inputFlags);

    bool shoot(PlayerId shooterId, std::uint16_t targetX, std::uint16_t targetY);

    void tick(float deltaSeconds);

    std::vector<PlayerView> getPlayers() const;

private:
    struct Player
    {
        PlayerId playerId = 0;
        float x = 0.0f;
        float y = 0.0f;
        float nextShotTime = 0.0f;
        InputFlags inputFlags = InputFlags::None;
        bool alive = true;
    };

    std::uint16_t width_;
    std::uint16_t height_;

    float elapsedSeconds_ = 0.0f;

    PlayerId nextPlayerId_ = 1;

    std::unordered_map<PlayerId, Player> players_;

    std::mt19937 randomEngine_;
};