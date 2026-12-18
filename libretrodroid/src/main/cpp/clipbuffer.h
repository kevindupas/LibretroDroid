/*
 *     Copyright (C) 2026  NewGBA contributors
 *
 *     This program is free software: you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation, either version 3 of the License, or
 *     (at your option) any later version.
 *
 *     This program is distributed in the hope that it will be useful,
 *     but WITHOUT ANY WARRANTY; without even the implied warranty of
 *     MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *     GNU General Public License for more details.
 *
 *     You should have received a copy of the GNU General Public License
 *     along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef LIBRETRODROID_CLIPBUFFER_H
#define LIBRETRODROID_CLIPBUFFER_H

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

namespace libretrodroid {

/**
 * NewGBA: the last seconds of the game, kept to be exported as a video clip.
 *
 * Frames are taken thirty times a second at the resolution of the console, stored as RGB565 and
 * deflated one by one: a few megabytes for most games, never more than [MAX_BYTES]. Sound is kept
 * raw. Time only advances while the game runs, so a pause leaves no hole in the clip.
 *
 * Not thread safe: every call happens under the core lock.
 */
class ClipBuffer {
public:
    void setEnabled(bool value);
    bool isEnabled() const { return enabled; }
    void setSampleRate(unsigned rate);
    void clear();

    /** The frame the core just drew. [format] is its libretro pixel format. */
    void onFrame(const void* data, unsigned width, unsigned height, size_t pitch, int format);
    /** Once per displayed frame: keeps the latest frame when a thirtieth of a second has passed. */
    void tick();
    /** Interleaved stereo. */
    void onAudio(const int16_t* data, size_t frames);

    size_t frameCount() const { return frames.size(); }
    unsigned width() const { return frames.empty() ? 0 : frames.back().width; }
    unsigned height() const { return frames.empty() ? 0 : frames.back().height; }
    unsigned sampleRate() const { return audioRate; }
    size_t audioFrames() const { return audioFilled / 2; }

    /**
     * Inflates frame [index] (oldest first) as RGB565 into [out]. Returns its time in microseconds
     * since the first kept frame, or -1 when the frame has another size than the newest one or
     * [capacity] is too small.
     */
    int64_t readFrame(size_t index, uint8_t* out, size_t capacity) const;
    /** Copies the newest [maxFrames] stereo frames, oldest first. Returns how many were written. */
    size_t readAudio(int16_t* out, size_t maxFrames) const;

    static constexpr int64_t DURATION_US = 30LL * 1000 * 1000;
    static constexpr int64_t FRAME_INTERVAL_US = 1000 * 1000 / 30;
    static constexpr size_t MAX_BYTES = 40u * 1024 * 1024;

private:
    struct Frame {
        int64_t timeUs;
        unsigned width;
        unsigned height;
        std::vector<uint8_t> deflated;
    };

    bool enabled = false;

    std::deque<Frame> frames;
    size_t storedBytes = 0;

    std::vector<uint16_t> pending;
    unsigned pendingWidth = 0;
    unsigned pendingHeight = 0;
    bool hasPending = false;

    int64_t playClockUs = 0;
    int64_t lastKeptUs = -FRAME_INTERVAL_US;
    std::chrono::steady_clock::time_point lastTick {};
    bool ticked = false;

    unsigned audioRate = 0;
    std::vector<int16_t> audioRing;
    size_t audioWrite = 0;
    size_t audioFilled = 0;
    std::vector<uint8_t> scratch;
};

} //namespace libretrodroid

#endif //LIBRETRODROID_CLIPBUFFER_H
