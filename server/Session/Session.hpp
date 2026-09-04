#pragma once

#include <cstddef>

#include "../RingBuffer/RingBuffer.hpp"
#include "SessionState.hpp"

class Session
{
public:
    Session(int fd, std::size_t rxCapacity, std::size_t txCapacity);

    int getFd() const noexcept;

    RingBuffer& getRxBuffer() noexcept;
    RingBuffer& getTxBuffer() noexcept;

    SessionState getState() const noexcept;
    void setState(SessionState state) noexcept;
    
private:
    int fd_;
    RingBuffer rxBuffer_;
    RingBuffer txBuffer_;

    SessionState state_ = SessionState::Handshaking;
};