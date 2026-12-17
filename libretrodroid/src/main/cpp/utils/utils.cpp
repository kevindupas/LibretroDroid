/*
 *     Copyright (C) 2019  Filippo Scognamiglio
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

#include <iostream>
#include <fstream>
#include <stdexcept>
#include <unistd.h>

#include "utils.h"
#include "../log.h"

namespace libretrodroid {

std::vector<char> Utils::readFileAsBytes(const std::string &filePath) {
    std::ifstream fileStream(filePath, std::ios::binary | std::ios::ate);
    std::streamoff size = fileStream ? (std::streamoff) fileStream.tellg() : -1;
    if (size < 0) throw std::runtime_error("Cannot open file");

    std::vector<char> bytes(size);
    fileStream.seekg(0, std::ios::beg);
    if (!fileStream.read(bytes.data(), size)) throw std::runtime_error("Cannot read file");
    return bytes;
}

std::vector<char> Utils::readFileAsBytes(const int fileDescriptor) {
    FILE* file = fdopen(fileDescriptor, "r");
    if (file == nullptr) {
        close(fileDescriptor);
        throw std::runtime_error("Cannot open file descriptor");
    }

    std::vector<char> bytes(getFileSize(file));
    size_t read = fread(bytes.data(), sizeof(char), bytes.size(), file);
    // Closes the descriptor too.
    fclose(file);
    if (read != bytes.size()) throw std::runtime_error("Cannot read file descriptor");
    return bytes;
}

size_t Utils::getFileSize(FILE* file) {
    fseek(file, 0, SEEK_SET);
    fseek(file, 0, SEEK_END);
    size_t size = ftell(file);
    fseek(file, 0, SEEK_SET);
    return size;
}

} //namespace libretrodroid
