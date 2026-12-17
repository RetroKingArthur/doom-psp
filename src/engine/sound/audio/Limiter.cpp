// SPDX-License-Identifier: GPL-2.0-or-later
#include "sound/audio/Limiter.h"

#include <algorithm>

namespace engine::audio {

// A frame leaves the delay two chunks after it came in. When a chunk has
// come in whole, the gain for the chunk to go out next is planned: a
// straight ramp from where the last one ended to the lower of the gains
// that chunk and the one after it need. Every frame then goes out at or
// under the gain its own chunk needs, and the gain never jumps (a step,
// even down, is a click). Going up again it moves 1/32 of the way a chunk
// (about 50 ms to recover).
void Limiter::process(std::int32_t* frames, int count, bool /*input*/)
{
    constexpr int kReleaseShift = 5;
    for (int f = 0; f < count; ++f) {
        std::int32_t* io = frames + f * 2;
        const std::int32_t left = io[0];
        const std::int32_t right = io[1];
        std::int32_t* slot = &delay_[static_cast<std::size_t>(delayPos_) * 2];
        for (int c = 0; c < 2; ++c) {
            const auto v = static_cast<int>((static_cast<std::int64_t>(slot[c]) * gain_) >> 16);
            io[c] = std::clamp(v, -32768, 32767); // (never acts: under the ceiling)
        }
        slot[0] = left;
        slot[1] = right;
        delayPos_ = (delayPos_ + 1) % kDelayFrames;
        gain_ += gainStep_;

        const int absLeft = static_cast<int>(left < 0 ? -left : left);
        const int absRight = static_cast<int>(right < 0 ? -right : right);
        chunkPeak_ = std::max({chunkPeak_, absLeft, absRight});
        if (++chunkCount_ < kChunkFrames)
            continue;
        const int target =
            chunkPeak_ <= kCeiling
                ? kGainUnity
                : static_cast<int>((static_cast<std::int64_t>(kCeiling) << 16) / chunkPeak_);
        gain_ = gainEnd_; // exactly where the ramp was to end
        int end = std::min(waitingTarget_, target);
        if (end > gain_)
            end = gain_ + ((end - gain_) >> kReleaseShift);
        gainEnd_ = end;
        gainStep_ = (end - gain_) / kChunkFrames;
        waitingTarget_ = target;
        chunkPeak_ = 0;
        chunkCount_ = 0;
    }
}

} // namespace engine::audio
