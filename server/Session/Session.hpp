#pragma once

#include <cstddef>

#include "../RingBuffer/RingBuffer.hpp"

class Session
{
public:
    Session(int fd, std::size_t rxCapacity, std::size_t txCapacity);

    int getFd() const noexcept;

    RingBuffer& getRxBuffer() noexcept;
    RingBuffer& getTxBuffer() noexcept;

private:
    int fd_;
    RingBuffer rxBuffer_;
    RingBuffer txBuffer_;
};