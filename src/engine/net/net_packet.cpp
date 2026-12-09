// SPDX-License-Identifier: GPL-2.0-or-later
//
// Copyright (C) 2005-2014 Simon Howard (Chocolate Doom's net_packet.c)
#include "net/net_packet.h"

namespace engine {

NetPacket::NetPacket(const void* data, std::size_t size)
    : data_(static_cast<const std::uint8_t*>(data), static_cast<const std::uint8_t*>(data) + size)
{}

bool NetPacket::readU8(unsigned& value)
{
    if (remaining() < 1)
        return false;
    value = data_[pos_];
    pos_ += 1;
    return true;
}

bool NetPacket::readU16(unsigned& value)
{
    if (remaining() < 2)
        return false;
    value = (static_cast<unsigned>(data_[pos_]) << 8) | data_[pos_ + 1];
    pos_ += 2;
    return true;
}

bool NetPacket::readU32(unsigned& value)
{
    if (remaining() < 4)
        return false;
    value = (static_cast<unsigned>(data_[pos_]) << 24) |
            (static_cast<unsigned>(data_[pos_ + 1]) << 16) |
            (static_cast<unsigned>(data_[pos_ + 2]) << 8) | data_[pos_ + 3];
    pos_ += 4;
    return true;
}

bool NetPacket::readS8(int& value)
{
    unsigned u = 0;
    if (!readU8(u))
        return false;
    value = static_cast<std::int8_t>(u);
    return true;
}

bool NetPacket::readS16(int& value)
{
    unsigned u = 0;
    if (!readU16(u))
        return false;
    value = static_cast<std::int16_t>(u);
    return true;
}

bool NetPacket::readS32(int& value)
{
    unsigned u = 0;
    if (!readU32(u))
        return false;
    value = static_cast<std::int32_t>(u);
    return true;
}

bool NetPacket::readBytes(std::uint8_t* out, std::size_t size)
{
    if (remaining() < size)
        return false;
    for (std::size_t i = 0; i < size; ++i)
        out[i] = data_[pos_ + i];
    pos_ += size;
    return true;
}

bool NetPacket::readString(std::string& text)
{
    std::size_t end = pos_;
    while (end < data_.size() && data_[end] != 0)
        ++end;
    if (end >= data_.size())
        return false;
    text.assign(data_.begin() + static_cast<std::ptrdiff_t>(pos_),
                data_.begin() + static_cast<std::ptrdiff_t>(end));
    pos_ = end + 1;
    return true;
}

bool NetPacket::readSafeString(std::string& text)
{
    std::string raw;
    if (!readString(raw))
        return false;
    text.clear();
    for (const char c : raw) {
        const auto u = static_cast<unsigned char>(c);
        if ((u >= 0x20 && u < 0x7f) || c == '\n')
            text += c;
    }
    return true;
}

void NetPacket::writeU8(unsigned value)
{
    data_.push_back(static_cast<std::uint8_t>(value));
}

void NetPacket::writeU16(unsigned value)
{
    data_.push_back(static_cast<std::uint8_t>(value >> 8));
    data_.push_back(static_cast<std::uint8_t>(value));
}

void NetPacket::writeU32(unsigned value)
{
    data_.push_back(static_cast<std::uint8_t>(value >> 24));
    data_.push_back(static_cast<std::uint8_t>(value >> 16));
    data_.push_back(static_cast<std::uint8_t>(value >> 8));
    data_.push_back(static_cast<std::uint8_t>(value));
}

void NetPacket::writeBytes(const std::uint8_t* bytes, std::size_t size)
{
    data_.insert(data_.end(), bytes, bytes + size);
}

void NetPacket::writeString(const std::string& text)
{
    data_.insert(data_.end(), text.begin(), text.end());
    data_.push_back(0);
}

} // namespace engine
