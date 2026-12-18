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

#include "clipbuffer.h"

#include <algorithm>
#include <cstring>
#include <zlib.h>

#include "libretro/libretro-common/include/libretro.h"

namespace libretrodroid {

void ClipBuffer::setEnabled(bool value) {
    if (enabled == value) return;
    enabled = value;
    if (!enabled) {
        clear();
        audioRing = std::vector<int16_t>();
    } else {
        setSampleRate(audioRate);
    }
}

void ClipBuffer::setSampleRate(unsigned rate) {
    audioRate = rate;
    audioWrite = 0;
    audioFilled = 0;
    // One second more than the video, so the start of the clip always has its sound.
    if (enabled && rate > 0) audioRing.assign((size_t) rate * 2 * (DURATION_US / 1000000 + 1), 0);
}

void ClipBuffer::clear() {
    frames.clear();
    storedBytes = 0;
    hasPending = false;
    playClockUs = 0;
    lastKeptUs = -FRAME_INTERVAL_US;
    ticked = false;
    audioWrite = 0;
    audioFilled = 0;
}

void ClipBuffer::onFrame(const void* data, unsigned width, unsigned height, size_t pitch, int format) {
    if (!enabled || data == nullptr || data == RETRO_HW_FRAME_BUFFER_VALID || width == 0 || height == 0) return;
    if (format != RETRO_PIXEL_FORMAT_RGB565 && format != RETRO_PIXEL_FORMAT_XRGB8888) return;

    pending.resize((size_t) width * height);
    pendingWidth = width;
    pendingHeight = height;
    const auto* source = static_cast<const uint8_t*>(data);
    for (unsigned y = 0; y < height; y++) {
        uint16_t* target = pending.data() + (size_t) y * width;
        if (format == RETRO_PIXEL_FORMAT_RGB565) {
            std::memcpy(target, source + y * pitch, (size_t) width * 2);
        } else {
            const auto* row = reinterpret_cast<const uint32_t*>(source + y * pitch);
            for (unsigned x = 0; x < width; x++) {
                uint32_t pixel = row[x];
                target[x] = (uint16_t) (((pixel >> 8) & 0xF800) | ((pixel >> 5) & 0x07E0) | ((pixel >> 3) & 0x001F));
            }
        }
    }
    hasPending = true;
}

void ClipBuffer::tick() {
    if (!enabled) return;
    auto now = std::chrono::steady_clock::now();
    if (ticked) {
        int64_t elapsed = std::chrono::duration_cast<std::chrono::microseconds>(now - lastTick).count();
        // A long gap is a pause: the clip resumes where it stopped.
        playClockUs += std::min<int64_t>(elapsed, 100000);
    }
    ticked = true;
    lastTick = now;

    // Two milliseconds of tolerance: at 60 Hz every second frame is kept, without drifting to every third.
    if (!hasPending || playClockUs - lastKeptUs < FRAME_INTERVAL_US - 2000) return;
    hasPending = false;
    lastKeptUs = playClockUs;

    uLong sourceSize = (uLong) (pending.size() * sizeof(uint16_t));
    scratch.resize(compressBound(sourceSize));
    uLongf deflatedSize = (uLongf) scratch.size();
    if (compress2(scratch.data(), &deflatedSize, reinterpret_cast<const Bytef*>(pending.data()), sourceSize, Z_BEST_SPEED) != Z_OK) return;

    frames.push_back(Frame { playClockUs, pendingWidth, pendingHeight, std::vector<uint8_t>(scratch.begin(), scratch.begin() + deflatedSize) });
    storedBytes += deflatedSize;
    while (frames.size() > 1 && (playClockUs - frames.front().timeUs > DURATION_US || storedBytes > MAX_BYTES)) {
        storedBytes -= frames.front().deflated.size();
        frames.pop_front();
    }
}

void ClipBuffer::onAudio(const int16_t* data, size_t count) {
    if (!enabled || audioRing.empty() || data == nullptr) return;
    size_t samples = count * 2;
    if (samples > audioRing.size()) {
        data += samples - audioRing.size();
        samples = audioRing.size();
    }
    size_t first = std::min(samples, audioRing.size() - audioWrite);
    std::memcpy(audioRing.data() + audioWrite, data, first * sizeof(int16_t));
    std::memcpy(audioRing.data(), data + first, (samples - first) * sizeof(int16_t));
    audioWrite = (audioWrite + samples) % audioRing.size();
    audioFilled = std::min(audioFilled + samples, audioRing.size());
}

int64_t ClipBuffer::readFrame(size_t index, uint8_t* out, size_t capacity) const {
    if (index >= frames.size() || out == nullptr) return -1;
    const Frame &frame = frames[index];
    size_t size = (size_t) frame.width * frame.height * 2;
    if (frame.width != width() || frame.height != height() || capacity < size) return -1;
    uLongf inflated = (uLongf) size;
    if (uncompress(out, &inflated, frame.deflated.data(), (uLong) frame.deflated.size()) != Z_OK || inflated != size) return -1;
    return frame.timeUs - frames.front().timeUs;
}

size_t ClipBuffer::readAudio(int16_t* out, size_t maxFrames) const {
    if (out == nullptr || audioRing.empty()) return 0;
    size_t samples = std::min(maxFrames * 2, audioFilled);
    samples -= samples % 2;
    size_t start = (audioWrite + audioRing.size() - samples) % audioRing.size();
    size_t first = std::min(samples, audioRing.size() - start);
    std::memcpy(out, audioRing.data() + start, first * sizeof(int16_t));
    std::memcpy(out + first, audioRing.data(), (samples - first) * sizeof(int16_t));
    return samples / 2;
}

} //namespace libretrodroid
