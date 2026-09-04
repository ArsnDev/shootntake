#include "EpollServer.hpp"

#include "WebSocket/WebSocketFrameCodec.hpp"
#include "WebSocket/WebSocketHandshake.hpp"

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

EpollServer::EpollServer(std::uint16_t port)
{
    listen_fd_ = socket(AF_INET, SOCK_STREAM, 0);

    if (listen_fd_ == -1)
    {
        std::cerr << "Failed to create socket: "
                  << std::strerror(errno) << std::endl;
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

    while (true)
    {
        const int eventCount = epoll_wait(
            epoll_fd_,
            events,
            kMaxEvents,
            -1);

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
            case WebSocketOpcode::Binary:
            {
                if (!WebSocketFrameCodec::appendFrame(
                        session.getTxBuffer(),
                        frame.opcode,
                        frame.payload))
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

    close(clientFd);
    sessions_.erase(it);

    std::cout << "Closed client fd: "
              << clientFd << std::endl;
}