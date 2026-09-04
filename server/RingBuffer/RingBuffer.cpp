#include "RingBuffer.hpp"

#include <algorithm>
#include <bit>
#include <cassert>
#include <stdexcept>

namespace
{
    std::size_t validateCapacity(std::size_t capacity)
    {
        if (!std::has_single_bit(capacity))
        {
            throw std::invalid_argument("RingBuffer capacity must be a power of two");
        }
        return capacity;
    }
}

RingBuffer::RingBuffer(std::size_t capacity)
    : buffer_(validateCapacity(capacity)), mask_(buffer_.size() - 1)
{
}

std::size_t RingBuffer::capacity() const
{
    return buffer_.size();
}

std::size_t RingBuffer::readableSize() const
{
    return usedSize_;
}

std::size_t RingBuffer::writableSize() const
{
    return capacity() - usedSize_;
}

std::span<std::byte> RingBuffer::getWritableSpan()
{
    const std::size_t contiguousWritable = std::min(writableSize(), capacity() - writeIndex_);

    return std::span<std::byte>(buffer_.data() + writeIndex_, contiguousWritable);
}

void RingBuffer::commitWrite(std::size_t bytesWritten)
{
    const std::size_t contiguousWritable = std::min(writableSize(), capacity() - writeIndex_);

    assert(bytesWritten <= contiguousWritable);

    writeIndex_ = (writeIndex_ + bytesWritten) & mask_;
    usedSize_ += bytesWritten;
}

std::span<const std::byte> RingBuffer::getReadableSpan() const
{
    const std::size_t contiguousReadable =
        std::min(readableSize(), capacity() - readIndex_);

    return {buffer_.data() + readIndex_, contiguousReadable};
}

void RingBuffer::consumeRead(std::size_t bytesRead)
{
    const std::size_t contiguousReadable =
        std::min(readableSize(), capacity() - readIndex_);

    assert(bytesRead <= contiguousReadable);

    readIndex_ = (readIndex_ + bytesRead) & mask_;
    usedSize_ -= bytesRead;
}

std::optional<std::byte> RingBuffer::peek(std::size_t offset) const noexcept
{
    if (offset >= readableSize())
    {
        return std::nullopt;
    }

    const std::size_t index = (readIndex_ + offset) & mask_;
    return buffer_[index];
}