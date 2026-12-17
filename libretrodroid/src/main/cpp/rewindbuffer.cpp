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

#include "rewindbuffer.h"

namespace libretrodroid {

void RewindBuffer::setCapacity(size_t bytes) {
    capacity = bytes;
    if (capacity == 0) clear();
}

void RewindBuffer::clear() {
    history.clear();
    current.clear();
    current.shrink_to_fit();
    used = 0;
}

void RewindBuffer::push(const std::vector<uint64_t>& state) {
    if (!isEnabled()) return;

    if (current.size() != state.size()) {
        clear();
        current = state;
        return;
    }

    history.push_back(encode(state, current));
    used += history.back().size() * sizeof(uint64_t);
    current = state;

    while (used > capacity && !history.empty()) {
        used -= history.front().size() * sizeof(uint64_t);
        history.pop_front();
    }
}

bool RewindBuffer::stepBack() {
    if (history.empty()) return false;

    apply(history.back(), current);
    used -= history.back().size() * sizeof(uint64_t);
    history.pop_back();
    return true;
}

// Runs of [unchanged words (high 32 bits) | changed words (low 32 bits)] followed by the changed words.
std::vector<uint64_t> RewindBuffer::encode(const std::vector<uint64_t>& from, const std::vector<uint64_t>& to) {
    std::vector<uint64_t> delta;
    size_t size = from.size();
    size_t i = 0;
    while (i < size) {
        size_t start = i;
        while (i < size && from[i] == to[i]) i++;
        if (i == size) break;
        uint64_t unchanged = i - start;

        size_t header = delta.size();
        delta.push_back(0);
        while (i < size && from[i] != to[i]) {
            delta.push_back(from[i] ^ to[i]);
            i++;
        }
        uint64_t changed = delta.size() - header - 1;
        delta[header] = (unchanged << 32u) | changed;
    }
    delta.shrink_to_fit();
    return delta;
}

void RewindBuffer::apply(const std::vector<uint64_t>& delta, std::vector<uint64_t>& state) {
    size_t position = 0;
    size_t i = 0;
    while (i < delta.size()) {
        uint64_t header = delta[i++];
        position += header >> 32u;
        uint64_t changed = header & 0xFFFFFFFFu;
        for (uint64_t j = 0; j < changed; j++) state[position++] ^= delta[i++];
    }
}

} // namespace libretrodroid
