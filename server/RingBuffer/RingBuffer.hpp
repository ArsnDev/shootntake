#pragma once

#include <cstddef>
#include <span>
#include <vector>
#include <optional>

class RingBuffer
{
    public:
        explicit RingBuffer(std::size_t capacity);
        ~RingBuffer() = default;

        RingBuffer(RingBuffer&&) noexcept= default;
        RingBuffer(const RingBuffer&) = delete;
        RingBuffer& operator=(const RingBuffer&) = delete;
        RingBuffer& operator=(RingBuffer&&) noexcept = default;

        std::size_t capacity() const;
        std::size_t readableSize() const;
        std::size_t writableSize() const;

        std::span<std::byte> getWritableSpan();
        void commitWrite(std::size_t bytesWritten);

        std::span<const std::byte> getReadableSpan() const;
        void consumeRead(std::size_t bytesRead);

        std::optional<std::byte> peek(std::size_t offset) const noexcept;

    private:
        std::vector<std::byte> buffer_;
        std::size_t readIndex_ = 0;
        std::size_t writeIndex_ = 0;
        std::size_t usedSize_ = 0;
        std::size_t mask_ = 0;
};