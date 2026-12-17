/*
 *     Copyright (C) 2020  Filippo Scognamiglio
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

#ifndef LIBRETRODROID_REWINDBUFFER_H
#define LIBRETRODROID_REWINDBUFFER_H

#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

namespace libretrodroid {

/**
 * NewGBA: bounded history of core states, newest first.
 *
 * Only the most recent state is kept in full. Each older one is stored as the difference (XOR) with
 * its successor, run-length encoded: two consecutive states are nearly identical, so a step usually
 * costs a few kilobytes. The oldest steps are dropped once the capacity is reached.
 */
class RewindBuffer {
public:
    /** Maximum size of the encoded history, in bytes. 0 disables it and frees its memory. */
    void setCapacity(size_t bytes);
    bool isEnabled() const { return capacity > 0; }

    void clear();

    /** Records a state. A state of a different size restarts the history. */
    void push(const std::vector<uint64_t>& state);

    /** Moves back one step; false when the oldest state is reached. */
    bool stepBack();

    bool hasState() const { return !current.empty(); }
    const std::vector<uint64_t>& state() const { return current; }

    size_t steps() const { return history.size(); }
    size_t usedBytes() const { return used; }

private:
    static std::vector<uint64_t> encode(const std::vector<uint64_t>& from, const std::vector<uint64_t>& to);
    static void apply(const std::vector<uint64_t>& delta, std::vector<uint64_t>& state);

    size_t capacity = 0;
    size_t used = 0;
    std::vector<uint64_t> current;
    std::deque<std::vector<uint64_t>> history;
};

} // namespace libretrodroid

#endif //LIBRETRODROID_REWINDBUFFER_H
