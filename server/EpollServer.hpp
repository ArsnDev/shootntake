#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>

#include "Session/Session.hpp"

class EpollServer
{
public:
    explicit EpollServer(std::uint16_t port);
    ~EpollServer();

    EpollServer(const EpollServer&) = delete;
    EpollServer& operator=(const EpollServer&) = delete;

    void run();

private:
    static constexpr int kMaxEvents = 64;
    static constexpr std::size_t kRxCapacity = 4096;
    static constexpr std::size_t kTxCapacity = 4096;

    static bool setNonBlocking(int fd);

    void acceptClients();
    void handleClientRead(int clientFd);
    void handleClientWrite(int clientFd);
    void closeClient(int clientFd);

    bool processSessionInput(int clientFd);
    bool processWebSocketFrames(int clientFd);

    void updateClientInterest(int clientFd);

    int listen_fd_ = -1;
    int epoll_fd_ = -1;

    std::unordered_map<int, Session> sessions_;
};