#include "Session.hpp"

Session::Session(int fd, std::size_t rxCapacity, std::size_t txCapacity)
    : fd_(fd)
    , rxBuffer_(rxCapacity)
    , txBuffer_(txCapacity)
{
}

int Session::getFd() const noexcept
{
    return fd_;
}

RingBuffer& Session::getRxBuffer() noexcept
{
    return rxBuffer_;
}

RingBuffer& Session::getTxBuffer() noexcept
{
    return txBuffer_;
}

SessionState Session::getState() const noexcept
{
    return state_;
}

void Session::setState(SessionState state) noexcept
{
    state_ = state;
}