// Copyright 2024 | Jake Rose
//
// This file is part of project eclipse-os
// See readme.md for full license details.

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace ecore
{
    namespace log
    {
        /* @brief The last few kilobytes of log text, oldest dropped first.
        *
        * Plain old data, so one can live in RAM a reset does not clear and be
        * read back after a watchdog reboot: validate() keeps what is there when
        * it is a ring and wipes it when it is power-on noise.
        *
        *     static LogRing<8192> ring;     // or in an uninitialized section
        *     ring.validate();               // once, before the first write
        *     ring.write("hello\n", 6);
        *     std::string all = ring.snapshot();
        */
        template<size_t Size>
        struct LogRing
        {
            static constexpr uint32_t kMagic = 0xEC11B5E5u;

            uint32_t magic;
            uint32_t boot;      ///< How many times validate() has run since the ring was last wiped.
            uint32_t head;      ///< Where the next byte goes.
            uint32_t used;      ///< Bytes held, up to Size.
            char text[Size];

            /// Keeps the contents if they look like a ring, wipes them if not. Counts a boot.
            /// @return true if earlier contents survived.
            bool validate()
            {
                const bool kept = magic == kMagic && head < Size && used <= Size;
                if (!kept)
                {
                    clear();
                    boot = 0;
                }
                ++boot;
                return kept;
            }

            void clear()
            {
                magic = kMagic;
                head = 0;
                used = 0;
            }

            void write(const char* bytes, size_t length)
            {
                if (length > Size)
                {
                    bytes += length - Size;
                    length = Size;
                }
                const size_t first = std::min<size_t>(length, Size - head);
                std::memcpy(text + head, bytes, first);
                std::memcpy(text, bytes + first, length - first);
                head = static_cast<uint32_t>((head + length) % Size);
                used = static_cast<uint32_t>(std::min<size_t>(used + length, Size));
            }

            /// Everything held, oldest first.
            std::string snapshot() const
            {
                // Until it first wraps the ring is text[0, used).
                if (used < Size)
                {
                    return std::string(text, used);
                }
                std::string out(text + head, Size - head);
                out.append(text, head);
                return out;
            }
        };
    }
}
