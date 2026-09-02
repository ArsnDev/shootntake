#pragma once

#include <cstdint>
#include <cstddef>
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
        static constexpr int MAX_EVENTS = 64;
        static constexpr std::size_t Rx_Capacity = 4096;
        static constexpr std::size_t Tx_Capacity = 4096;

        void acceptClients();
        void handleClientRead(int client_fd);
        void closeClient(int client_fd);

        int listen_fd_ = -1;
        int epoll_fd_ = -1;

        std::unordered_map<int, Session> sessions_;
};