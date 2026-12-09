// SPDX-License-Identifier: GPL-2.0-or-later
//
// Copyright (C) 2005-2014 Simon Howard (Chocolate Doom's net_packet.c)
//
// A network packet as Chocolate Doom's protocol writes it: integers most
// significant byte first, strings ending in a NUL. Reading past the end
// fails (and reads nothing), so a short or malformed packet is refused,
// never read beyond.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace engine {

class NetPacket
{
public:
    NetPacket() = default;
    NetPacket(const void* data, std::size_t size);

    const std::vector<std::uint8_t>& bytes() const { return data_; }
    const std::uint8_t* data() const { return data_.data(); }
    std::size_t size() const { return data_.size(); }
    // Where reading has got to, and the bytes not read yet.
    std::size_t position() const { return pos_; }
    std::size_t remaining() const { return data_.size() - pos_; }

    bool readU8(unsigned& value);
    bool readU16(unsigned& value);
    bool readU32(unsigned& value);
    bool readS8(int& value);
    bool readS16(int& value);
    bool readS32(int& value);
    bool readBytes(std::uint8_t* out, std::size_t size);
    // To the NUL; false if there is none.
    bool readString(std::string& text);
    // As readString, keeping only printable characters and newlines
    // (NET_ReadSafeString: names and messages from strangers).
    bool readSafeString(std::string& text);

    void writeU8(unsigned value);
    void writeU16(unsigned value);
    void writeU32(unsigned value);
    void writeBytes(const std::uint8_t* bytes, std::size_t size);
    void writeString(const std::string& text);

private:
    std::vector<std::uint8_t> data_;
    std::size_t pos_ = 0;
};

} // namespace engine
