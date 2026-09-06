#include "World.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace
{
    constexpr float kPlayerSpeedPixelsPerSecond = 180.0f;
    constexpr float kMaxDeltaSeconds = 0.1f;
    constexpr float kDiagonalScale = 0.70710678f;

    constexpr float kShootRange = 250.0f;
    constexpr float kHitRadius = 18.0f;
    constexpr float kShotCooldownSeconds = 0.5f;

    constexpr std::uint8_t kUpFlag = static_cast<std::uint8_t>(InputFlags::Up);
    constexpr std::uint8_t kDownFlag = static_cast<std::uint8_t>(InputFlags::Down);
    constexpr std::uint8_t kLeftFlag = static_cast<std::uint8_t>(InputFlags::Left);
    constexpr std::uint8_t kRightFlag = static_cast<std::uint8_t>(InputFlags::Right);
}

World::World(std::uint16_t width, std::uint16_t height) : width_(width), height_(height), randomEngine_(std::random_device{}())
{
    if (width_ == 0 || height_ == 0)
    {
        throw std::invalid_argument("World width and height must be greater than zero");
    }
}

PlayerId World::addPlayer()
{
    std::uniform_int_distribution<std::uint16_t> xDistribution(
        0,
        static_cast<std::uint16_t>(width_ - 1)
    );

    std::uniform_int_distribution<std::uint16_t> yDistribution(
        0,
        static_cast<std::uint16_t>(height_ - 1)
    );

    const PlayerId playerId = nextPlayerId_;

    ++nextPlayerId_;

    if (nextPlayerId_ == 0)
    {
        nextPlayerId_ = 1;
    }

    const Player player{
        playerId,
        static_cast<float>(xDistribution(randomEngine_)),
        static_cast<float>(yDistribution(randomEngine_)),
        0.0f,
        InputFlags::None,
        true
    };

    players_.emplace(playerId, player);

    return playerId;
}

bool World::removePlayer(PlayerId playerId)
{
    return players_.erase(playerId) > 0;
}

bool World::setInputState(
    PlayerId playerId,
    InputFlags inputFlags)
{
    const auto it = players_.find(playerId);

    if (it == players_.end())
    {
        return false;
    }

    it->second.inputFlags = inputFlags;

    return true;
}

void World::tick(float deltaSeconds)
{
    if (deltaSeconds <= 0.0f)
    {
        return;
    }

    const float clampedDeltaSeconds = std::min(
        deltaSeconds,
        kMaxDeltaSeconds
    );

    elapsedSeconds_ += clampedDeltaSeconds;

    for (auto& [playerId, player] : players_)
    {
        if (!player.alive)
        {
            continue;
        }

        const auto rawFlags =
            static_cast<std::uint8_t>(player.inputFlags);

        float directionX = 0.0f;
        float directionY = 0.0f;

        if ((rawFlags & kLeftFlag) != 0)
        {
            directionX -= 1.0f;
        }

        if ((rawFlags & kRightFlag) != 0)
        {
            directionX += 1.0f;
        }

        if ((rawFlags & kUpFlag) != 0)
        {
            directionY -= 1.0f;
        }

        if ((rawFlags & kDownFlag) != 0)
        {
            directionY += 1.0f;
        }

        if (directionX != 0.0f && directionY != 0.0f)
        {
            directionX *= kDiagonalScale;
            directionY *= kDiagonalScale;
        }

        player.x +=
            directionX
            * kPlayerSpeedPixelsPerSecond
            * clampedDeltaSeconds;

        player.y +=
            directionY
            * kPlayerSpeedPixelsPerSecond
            * clampedDeltaSeconds;

        player.x = std::clamp(
            player.x,
            0.0f,
            static_cast<float>(width_ - 1)
        );

        player.y = std::clamp(
            player.y,
            0.0f,
            static_cast<float>(height_ - 1)
        );
    }
}

std::vector<PlayerView> World::getPlayers() const
{
    std::vector<PlayerView> playerViews;

    playerViews.reserve(players_.size());

    for (const auto& [playerId, player] : players_)
    {
        playerViews.push_back(PlayerView{
            player.playerId,
            static_cast<std::uint16_t>(player.x),
            static_cast<std::uint16_t>(player.y),
            player.alive
        });
    }

    return playerViews;
}

bool World::shoot(
    PlayerId shooterId,
    std::uint16_t targetX,
    std::uint16_t targetY)
{
    const auto shooterIt = players_.find(shooterId);

    if (shooterIt == players_.end())
    {
        return false;
    }

    Player& shooter = shooterIt->second;

    if (!shooter.alive ||
        elapsedSeconds_ < shooter.nextShotTime)
    {
        return false;
    }

    if (targetX >= width_ || targetY >= height_)
    {
        return false;
    }

    const float targetXFloat = static_cast<float>(targetX);
    const float targetYFloat = static_cast<float>(targetY);

    const float shooterToTargetX = targetXFloat - shooter.x;
    const float shooterToTargetY = targetYFloat - shooter.y;

    const float distanceToTargetSquared =
        shooterToTargetX * shooterToTargetX
        + shooterToTargetY * shooterToTargetY;

    if (distanceToTargetSquared >
        kShootRange * kShootRange)
    {
        return false;
    }

    shooter.nextShotTime =
        elapsedSeconds_ + kShotCooldownSeconds;

    Player* hitPlayer = nullptr;
    float closestDistanceSquared =
        kHitRadius * kHitRadius;

    for (auto& [playerId, player] : players_)
    {
        if (playerId == shooterId || !player.alive)
        {
            continue;
        }

        const float playerToTargetX = player.x - targetXFloat;
        const float playerToTargetY = player.y - targetYFloat;

        const float distanceSquared =
            playerToTargetX * playerToTargetX
            + playerToTargetY * playerToTargetY;

        if (distanceSquared <= closestDistanceSquared)
        {
            hitPlayer = &player;
            closestDistanceSquared = distanceSquared;
        }
    }

    if (hitPlayer == nullptr)
    {
        return false;
    }

    std::uniform_int_distribution<std::uint16_t>
        xDistribution(
            0,
            static_cast<std::uint16_t>(width_ - 1)
        );

    std::uniform_int_distribution<std::uint16_t>
        yDistribution(
            0,
            static_cast<std::uint16_t>(height_ - 1)
        );

    hitPlayer->x =
        static_cast<float>(xDistribution(randomEngine_));

    hitPlayer->y =
        static_cast<float>(yDistribution(randomEngine_));

    hitPlayer->alive = true;

    return true;
}