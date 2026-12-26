#pragma once

#include <Windows.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace esp::data
{
    template <std::size_t Capacity, std::size_t MaximumFieldBytes = 64>
    class PreservedScatterReads
    {
        struct Request {
            void* output = nullptr;
            DWORD* callerOutput = nullptr;
            std::array<uint8_t, MaximumFieldBytes> previous = {};
            DWORD bytes = 0, expected = 0;
        };
        std::array<Request, Capacity> requests_ = {};
        std::size_t count_ = 0;
        bool setupFailed_ = false;

    public:
        void Reset() noexcept { count_ = 0; setupFailed_ = false; }

        template <typename Reader, typename Handle>
        void Add(Reader& reader, Handle handle, uintptr_t address, void* output,
            std::size_t size, DWORD* completed = nullptr)
        {
            if (completed) *completed = 0;
            if (!address || !output || !size || size > MaximumFieldBytes || size > (std::numeric_limits<DWORD>::max)() ||
                address > (std::numeric_limits<uintptr_t>::max)() - (size - 1)) {
                setupFailed_ = true;
                return;
            }
            if (count_ == Capacity) {
                setupFailed_ = true;
                return;
            }
            auto& request = requests_[count_++];
            request.output = output;
            request.callerOutput = completed;
            request.bytes = 0;
            request.expected = static_cast<DWORD>(size);
            std::memcpy(request.previous.data(), output, size);
            reader.AddScatterReadRequest(handle, address, output, size, &request.bytes);
        }

        template <typename Reader, typename Handle>
        bool Execute(Reader& reader, Handle handle)
        {
            const bool succeeded = reader.ExecuteReadScatter(handle) && !setupFailed_;
            for (std::size_t i = 0; i < count_; ++i) {
                auto& request = requests_[i];
                if (request.bytes != request.expected)
                    std::memcpy(request.output, request.previous.data(), request.expected);
                if (request.callerOutput)
                    *request.callerOutput = request.bytes <= request.expected ? request.bytes : 0;
            }
            Reset();
            return succeeded;
        }
    };

    template <std::size_t Capacity>
    class CheckedScatterBatch
    {
        struct Request {
            uintptr_t address = 0;
            void* output = nullptr;
            std::size_t size = 0;
            DWORD bytes = 0;
        };
        std::array<Request, Capacity> requests_ = {};
        std::size_t count_ = 0;
        bool executed_ = false;

    public:
        static constexpr std::size_t invalid = Capacity;

        std::size_t Add(uintptr_t address, void* output, std::size_t size)
        {
            if (executed_ || count_ == Capacity || !address || !output || !size ||
                size > (std::numeric_limits<DWORD>::max)() ||
                address > (std::numeric_limits<uintptr_t>::max)() - (size - 1))
                return invalid;
            requests_[count_] = {address, output, size, 0};
            return count_++;
        }

        template <typename Reader, typename Handle>
        void Execute(Reader& reader, Handle handle)
        {
            if (executed_ || count_ == 0)
                return;
            executed_ = true;
            for (std::size_t i = 0; i < count_; ++i) {
                auto& request = requests_[i];
                reader.AddScatterReadRequest(handle, request.address, request.output,
                    request.size, &request.bytes);
            }
            reader.ExecuteReadScatter(handle);
        }

        bool Complete(std::size_t index) const
        {
            return executed_ && index < count_ &&
                requests_[index].bytes == requests_[index].size;
        }
    };
}
