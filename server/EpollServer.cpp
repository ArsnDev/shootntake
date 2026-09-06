#include "EpollServer.hpp"

#include "WebSocket/WebSocketFrameCodec.hpp"
#include "WebSocket/WebSocketHandshake.hpp"

#include "Game/Protocol/GameProtocol.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <netinet/in.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <variant>
#include <chrono>
#include <vector>

EpollServer::EpollServer(std::uint16_t port)
{
    listen_fd_ = socket(AF_INET, SOCK_STREAM, 0);

    if (listen_fd_ == -1)
    {
        std::cerr << "Failed to create socket: "
                  << std::strerror(errno) << std::endl;
        std::exit(EXIT_FAILURE);
    }

    const int reuseAddress = 1;

    if (setsockopt(
            listen_fd_,
            SOL_SOCKET,
            SO_REUSEADDR,
            &reuseAddress,
            sizeof(reuseAddress)) == -1)
    {
        std::cerr << "Failed to set SO_REUSEADDR: "
                  << std::strerror(errno) << std::endl;

        close(listen_fd_);
        std::exit(EXIT_FAILURE);
    }

    if (!setNonBlocking(listen_fd_))
    {
        std::cerr << "Failed to set listen socket non-blocking: "
                  << std::strerror(errno) << std::endl;
        close(listen_fd_);
        std::exit(EXIT_FAILURE);
    }

    sockaddr_in serverAddr{};
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_addr.s_addr = INADDR_ANY;
    serverAddr.sin_port = htons(port);

    if (bind(
            listen_fd_,
            reinterpret_cast<sockaddr*>(&serverAddr),
            sizeof(serverAddr)) == -1)
    {
        std::cerr << "Failed to bind socket: "
                  << std::strerror(errno) << std::endl;
        close(listen_fd_);
        std::exit(EXIT_FAILURE);
    }

    if (listen(listen_fd_, SOMAXCONN) == -1)
    {
        std::cerr << "Failed to listen on socket: "
                  << std::strerror(errno) << std::endl;
        close(listen_fd_);
        std::exit(EXIT_FAILURE);
    }

    epoll_fd_ = epoll_create1(0);

    if (epoll_fd_ == -1)
    {
        std::cerr << "Failed to create epoll instance: "
                  << std::strerror(errno) << std::endl;
        close(listen_fd_);
        std::exit(EXIT_FAILURE);
    }
}

EpollServer::~EpollServer()
{
    for (const auto& [clientFd, session] : sessions_)
    {
        close(clientFd);
    }

    sessions_.clear();

    if (listen_fd_ != -1)
    {
        close(listen_fd_);
    }

    if (epoll_fd_ != -1)
    {
        close(epoll_fd_);
    }
}

void EpollServer::run()
{
    epoll_event listenEvent{};
    listenEvent.events = EPOLLIN;
    listenEvent.data.fd = listen_fd_;

    if (epoll_ctl(
            epoll_fd_,
            EPOLL_CTL_ADD,
            listen_fd_,
            &listenEvent) == -1)
    {
        std::cerr << "Failed to add listen socket to epoll: "
                  << std::strerror(errno) << std::endl;
        return;
    }

    epoll_event events[kMaxEvents];

    std::cout << "Server is running and listening for connections..."
              << std::endl;

    auto lastTick = std::chrono::steady_clock::now();

    while (true)
    {
        const auto nextTick = lastTick + std::chrono::milliseconds(kTickIntervalMs);
        const auto now = std::chrono::steady_clock::now();

        const int timeoutMs = now >= nextTick ? 0 : static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(nextTick - now).count());
        const int eventCount = epoll_wait(epoll_fd_, events, kMaxEvents, timeoutMs);
        
        if (eventCount == -1)
        {
            if (errno == EINTR)
            {
                continue;
            }

            std::cerr << "epoll_wait failed: "
                      << std::strerror(errno) << std::endl;
            break;
        }

        for (int i = 0; i < eventCount; ++i)
        {
            const int clientFd = events[i].data.fd;

            if (clientFd == listen_fd_)
            {
                acceptClients();
                continue;
            }

            if ((events[i].events & EPOLLIN) != 0)
            {
                handleClientRead(clientFd);
            }

            if (sessions_.find(clientFd) != sessions_.end() &&
                (events[i].events & EPOLLOUT) != 0)
            {
                handleClientWrite(clientFd);
            }
        }

        const auto tickNow = std::chrono::steady_clock::now();

        const float deltaSeconds = std::chrono::duration<float>(tickNow - lastTick).count();

        if (deltaSeconds >= static_cast<float>(kTickIntervalMs) / 1000.0f)
        {
            tickWorld(deltaSeconds);
            lastTick = tickNow;
        }
    }
}

bool EpollServer::setNonBlocking(int fd)
{
    const int flags = fcntl(fd, F_GETFL, 0);

    if (flags == -1)
    {
        return false;
    }

    return fcntl(fd, F_SETFL, flags | O_NONBLOCK) != -1;
}

void EpollServer::acceptClients()
{
    while (true)
    {
        sockaddr_in clientAddr{};
        socklen_t clientAddrLen = sizeof(clientAddr);

        const int clientFd = accept(
            listen_fd_,
            reinterpret_cast<sockaddr*>(&clientAddr),
            &clientAddrLen);

        if (clientFd == -1)
        {
            if (errno == EINTR)
            {
                continue;
            }

            if (errno == EAGAIN || errno == EWOULDBLOCK)
            {
                break;
            }

            std::cerr << "Failed to accept client: "
                      << std::strerror(errno) << std::endl;
            break;
        }

        if (!setNonBlocking(clientFd))
        {
            std::cerr << "Failed to set client socket non-blocking: "
                      << std::strerror(errno) << std::endl;
            close(clientFd);
            continue;
        }

        const bool inserted = sessions_.try_emplace(
            clientFd,
            clientFd,
            kRxCapacity,
            kTxCapacity).second;

        if (!inserted)
        {
            close(clientFd);
            continue;
        }

        epoll_event clientEvent{};
        clientEvent.events = EPOLLIN;
        clientEvent.data.fd = clientFd;

        if (epoll_ctl(
                epoll_fd_,
                EPOLL_CTL_ADD,
                clientFd,
                &clientEvent) == -1)
        {
            std::cerr << "Failed to add client fd to epoll: "
                      << std::strerror(errno) << std::endl;

            closeClient(clientFd);
            continue;
        }

        std::cout << "Accepted new client fd: "
                  << clientFd << std::endl;
    }
}

void EpollServer::handleClientRead(int clientFd)
{
    auto it = sessions_.find(clientFd);

    if (it == sessions_.end())
    {
        return;
    }

    Session& session = it->second;
    RingBuffer& rxBuffer = session.getRxBuffer();

    while (true)
    {
        if (session.getState() == SessionState::Closing)
        {
            break;
        }

        if (rxBuffer.writableSize() == 0)
        {
            if (!processSessionInput(clientFd))
            {
                return;
            }

            if (session.getState() == SessionState::Closing ||
                rxBuffer.writableSize() == 0)
            {
                break;
            }
        }

        const std::span<std::byte> writable =
            rxBuffer.getWritableSpan();

        const ssize_t bytesRead = read(
            clientFd,
            writable.data(),
            writable.size());

        if (bytesRead > 0)
        {
            rxBuffer.commitWrite(
                static_cast<std::size_t>(bytesRead));

            if (!processSessionInput(clientFd))
            {
                return;
            }

            continue;
        }

        if (bytesRead == 0)
        {
            closeClient(clientFd);
            return;
        }

        if (errno == EINTR)
        {
            continue;
        }

        if (errno == EAGAIN || errno == EWOULDBLOCK)
        {
            break;
        }

        closeClient(clientFd);
        return;
    }

    updateClientInterest(clientFd);
}

void EpollServer::handleClientWrite(int clientFd)
{
    auto it = sessions_.find(clientFd);

    if (it == sessions_.end())
    {
        return;
    }

    Session& session = it->second;
    RingBuffer& txBuffer = session.getTxBuffer();

    while (txBuffer.readableSize() > 0)
    {
        const std::span<const std::byte> readable =
            txBuffer.getReadableSpan();

        const ssize_t bytesWritten = write(
            clientFd,
            readable.data(),
            readable.size());

        if (bytesWritten > 0)
        {
            txBuffer.consumeRead(
                static_cast<std::size_t>(bytesWritten));

            continue;
        }

        if (errno == EINTR)
        {
            continue;
        }

        if (errno == EAGAIN || errno == EWOULDBLOCK)
        {
            break;
        }

        closeClient(clientFd);
        return;
    }

    if (txBuffer.readableSize() == 0 &&
        session.getState() == SessionState::Closing)
    {
        closeClient(clientFd);
        return;
    }

    updateClientInterest(clientFd);
}

bool EpollServer::processSessionInput(int clientFd)
{
    auto it = sessions_.find(clientFd);

    if (it == sessions_.end())
    {
        return false;
    }

    Session& session = it->second;

    if (session.getState() == SessionState::Open)
    {
        return processWebSocketFrames(clientFd);
    }

    if (session.getState() == SessionState::Closing)
    {
        return true;
    }

    const HandshakeResult result = WebSocketHandshake::tryUpgrade(
        session.getRxBuffer(),
        session.getTxBuffer());

    if (result == HandshakeResult::NeedMoreData)
    {
        return true;
    }

    if (result == HandshakeResult::Rejected)
    {
        closeClient(clientFd);
        return false;
    }

    session.setState(SessionState::Open);

    addPlayerForClient(clientFd);

    std::cout << "WebSocket handshake completed for client fd: "
              << clientFd << std::endl;

    return processWebSocketFrames(clientFd);
}

bool EpollServer::processWebSocketFrames(int clientFd)
{
    auto it = sessions_.find(clientFd);

    if (it == sessions_.end())
    {
        return false;
    }

    Session& session = it->second;

    while (true)
    {
        WebSocketFrame frame;

        const FrameParseResult result =
            WebSocketFrameCodec::tryParseFrame(
                session.getRxBuffer(),
                frame);

        if (result == FrameParseResult::NeedMoreData)
        {
            return true;
        }

        if (result == FrameParseResult::ProtocolError)
        {
            closeClient(clientFd);
            return false;
        }

        switch (frame.opcode)
        {
            case WebSocketOpcode::Text:
            {
                break;
            }
            case WebSocketOpcode::Binary:
            {
                if (!processGameCommand(clientFd, frame.payload))
                {
                    closeClient(clientFd);
                    return false;
                }

                break;
            }

            case WebSocketOpcode::Ping:
            {
                if (!WebSocketFrameCodec::appendFrame(
                        session.getTxBuffer(),
                        WebSocketOpcode::Pong,
                        frame.payload))
                {
                    closeClient(clientFd);
                    return false;
                }

                break;
            }

            case WebSocketOpcode::Pong:
                break;

            case WebSocketOpcode::Close:
            {
                if (!WebSocketFrameCodec::appendFrame(
                        session.getTxBuffer(),
                        WebSocketOpcode::Close,
                        frame.payload))
                {
                    closeClient(clientFd);
                    return false;
                }

                session.setState(SessionState::Closing);
                return true;
            }
        }
    }
}

void EpollServer::updateClientInterest(int clientFd)
{
    auto it = sessions_.find(clientFd);

    if (it == sessions_.end())
    {
        return;
    }

    epoll_event event{};
    event.data.fd = clientFd;
    event.events = EPOLLIN;

    if (it->second.getTxBuffer().readableSize() > 0)
    {
        event.events |= EPOLLOUT;
    }

    if (epoll_ctl(
            epoll_fd_,
            EPOLL_CTL_MOD,
            clientFd,
            &event) == -1)
    {
        std::cerr << "Failed to update client event: "
                  << std::strerror(errno) << std::endl;

        closeClient(clientFd);
    }
}

void EpollServer::closeClient(int clientFd)
{
    auto it = sessions_.find(clientFd);

    if (it == sessions_.end())
    {
        return;
    }

    removePlayerForClient(clientFd);

    close(clientFd);
    sessions_.erase(it);

    std::cout << "Closed client fd: "
              << clientFd << std::endl;
}

void EpollServer::addPlayerForClient(int clientFd)
{
    if (playerIds_.contains(clientFd))
    {
        return;
    }

    const auto sessionIt = sessions_.find(clientFd);

    if (sessionIt == sessions_.end())
    {
        return;
    }

    const PlayerId playerId = world_.addPlayer();

    playerIds_.emplace(clientFd, playerId);

    const std::vector<std::byte> payload =
        GameProtocol::encodePlayerAssigned(playerId);

    if (!WebSocketFrameCodec::appendFrame(
            sessionIt->second.getTxBuffer(),
            WebSocketOpcode::Binary,
            payload))
    {
        closeClient(clientFd);
        return;
    }

    updateClientInterest(clientFd);

    std::cout << "Added player " << playerId
              << " for client fd: " << clientFd
              << std::endl;
}

void EpollServer::removePlayerForClient(int clientFd)
{
    const auto playerIt = playerIds_.find(clientFd);

    if (playerIt == playerIds_.end())
    {
        return;
    }

    world_.removePlayer(playerIt->second);
    playerIds_.erase(playerIt);
}

bool EpollServer::processGameCommand(
    int clientFd,
    std::span<const std::byte> payload)
{
    const auto playerIt = playerIds_.find(clientFd);

    if (playerIt == playerIds_.end())
    {
        return false;
    }

    ClientCommand command;

    if (!GameProtocol::decodeClientCommand(payload, command))
    {
        return false;
    }

    if (const auto* inputCommand =
            std::get_if<InputStateCommand>(&command))
    {
        return world_.setInputState(
            playerIt->second,
            inputCommand->flags
        );
    }

    if (const auto* shootCommand =
            std::get_if<ShootCommand>(&command))
    {
        world_.shoot(
            playerIt->second,
            shootCommand->targetX,
            shootCommand->targetY
        );
        return true;
    }

    return false;
}

void EpollServer::tickWorld(float deltaSeconds)
{
    world_.tick(deltaSeconds);
    broadcastWorldSnapshot();
}

void EpollServer::broadcastWorldSnapshot()
{
    const std::vector<PlayerView> playerViews =
        world_.getPlayers();

    std::vector<PlayerSnapshot> playerSnapshots;

    playerSnapshots.reserve(playerViews.size());

    for (const PlayerView& player : playerViews)
    {
        playerSnapshots.push_back(PlayerSnapshot{
            player.playerId,
            player.x,
            player.y,
            player.alive
        });
    }

    const std::vector<std::byte> payload =
        GameProtocol::encodeWorldSnapshot(playerSnapshots);

    if (payload.empty() && !playerSnapshots.empty())
    {
        std::cerr << "Failed to encode world snapshot"
                  << std::endl;
        return;
    }

    std::vector<int> clientsToClose;
    std::vector<int> clientsToUpdate;

    for (auto& [clientFd, session] : sessions_)
    {
        if (session.getState() != SessionState::Open)
        {
            continue;
        }

        if (!WebSocketFrameCodec::appendFrame(
                session.getTxBuffer(),
                WebSocketOpcode::Binary,
                payload))
        {
            clientsToClose.push_back(clientFd);
            continue;
        }

        clientsToUpdate.push_back(clientFd);
    }

    for (const int clientFd : clientsToClose)
    {
        closeClient(clientFd);
    }

    for (const int clientFd : clientsToUpdate)
    {
        if (sessions_.contains(clientFd))
        {
            updateClientInterest(clientFd);
        }
    }
}