#include "EpollServer.hpp"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <cstdlib>

EpollServer::EpollServer(std::uint16_t port)
{
    listen_fd_ = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd_ == -1)
    {
        std::cerr << "Failed to create socket: " << std::strerror(errno) << std::endl;
        std::exit(EXIT_FAILURE);
    }

    sockaddr_in server_addr{};
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(port);

    if (bind(listen_fd_, reinterpret_cast<sockaddr*>(&server_addr), sizeof(server_addr)) == -1)
    {
        std::cerr << "Failed to bind socket: " << std::strerror(errno) << std::endl;
        close(listen_fd_);
        std::exit(EXIT_FAILURE);
    }

    if (listen(listen_fd_, SOMAXCONN) == -1)
    {
        std::cerr << "Failed to listen on socket: " << std::strerror(errno) << std::endl;
        close(listen_fd_);
        std::exit(EXIT_FAILURE);
    }

    epoll_fd_ = epoll_create1(0);
    if (epoll_fd_ == -1)
    {
        std::cerr << "Failed to create epoll instance: " << std::strerror(errno) << std::endl;
        close(listen_fd_);
        std::exit(EXIT_FAILURE);
    }
}

EpollServer::~EpollServer()
{
    if (listen_fd_ != -1)
    {
        close(listen_fd_);
    }
    if (epoll_fd_ != -1)
    {
        close(epoll_fd_);
    }
}

void EpollServer::closeClient(int client_fd)
{
    sessions_.erase(client_fd);
    close(client_fd);

    std::cout << "Closed connection with client fd: " << client_fd << std::endl;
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
            &listenEvent
        ) == -1)
    {
        std::cerr << "Failed to add listen socket to epoll: "
                  << std::strerror(errno) << std::endl;
        return;
    }

    epoll_event events[MAX_EVENTS];

    std::cout << "Server is running and listening for connections..."
              << std::endl;

    while (true)
    {
        const int eventCount = epoll_wait(
            epoll_fd_,
            events,
            MAX_EVENTS,
            -1
        );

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
            const int fd = events[i].data.fd;

            if (fd == listen_fd_)
            {
                sockaddr_in clientAddr{};
                socklen_t clientAddrLen = sizeof(clientAddr);

                const int clientFd = accept(
                    listen_fd_,
                    reinterpret_cast<sockaddr*>(&clientAddr),
                    &clientAddrLen
                );

                if (clientFd == -1)
                {
                    std::cerr << "Failed to accept client: "
                              << std::strerror(errno) << std::endl;
                    continue;
                }

                auto [it, inserted] = sessions_.try_emplace(
                    clientFd,
                    clientFd,
                    Rx_Capacity,
                    Tx_Capacity
                );

                if (!inserted)
                {
                    std::cerr << "Session already exists for client fd: "
                              << clientFd << std::endl;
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
                        &clientEvent
                    ) == -1)
                {
                    std::cerr << "Failed to add client fd to epoll: "
                              << std::strerror(errno) << std::endl;

                    closeClient(clientFd);
                    continue;
                }

                std::cout << "Accepted new client fd: "
                          << clientFd << std::endl;
                continue;
            }

            auto sessionIt = sessions_.find(fd);
            if (sessionIt == sessions_.end())
            {
                std::cerr << "Event for unknown client fd: "
                          << fd << std::endl;
                close(fd);
                continue;
            }

            RingBuffer& rxBuffer = sessionIt->second.getRxBuffer();
            const auto writable = rxBuffer.getWritableSpan();

            if (writable.empty())
            {
                std::cerr << "RX buffer is full, fd: "
                          << fd << std::endl;

                closeClient(fd);
                continue;
            }

            const ssize_t bytesRead = read(
                fd,
                writable.data(),
                writable.size()
            );

            if (bytesRead == -1)
            {
                if (errno == EINTR)
                {
                    continue;
                }

                std::cerr << "Failed to read from client fd "
                          << fd << ": "
                          << std::strerror(errno) << std::endl;

                closeClient(fd);
                continue;
            }

            if (bytesRead == 0)
            {
                std::cout << "Client disconnected, fd: "
                          << fd << std::endl;

                closeClient(fd);
                continue;
            }

            rxBuffer.commitWrite(
                static_cast<std::size_t>(bytesRead)
            );

            std::cout << "Read " << bytesRead
                      << " bytes from client fd: "
                      << fd << std::endl;
        }
    }
}