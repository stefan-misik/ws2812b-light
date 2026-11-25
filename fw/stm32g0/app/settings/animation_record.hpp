/** @file Animation settings record format. */

#ifndef APP_SETTINGS_ANIMATION_RECORD_HPP_
#define APP_SETTINGS_ANIMATION_RECORD_HPP_

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>

#include "app/animation_storage.hpp"

namespace settings
{

// Version and animation ID (one byte each), followed by configuration bytes.
constexpr std::uint8_t VERSION = 1u;
constexpr std::size_t HEADER_SIZE = 2u;

inline bool read(std::span<const std::uint8_t> data, AnimationStorage::Register * slot)
{
    if (data.size() < HEADER_SIZE || data[0] != VERSION)
        return false;

    const auto id = static_cast<AnimationStorage::Register::AnimationId>(data[1]);
    if (!AnimationStorage::isAnimationIdSupported(id))
        return false;

    const auto config = data.subspan(HEADER_SIZE);
    const bool loaded = slot->setConfigData(config.data(), config.size());
    if (!loaded)
        return false;
    slot->setAnimationId(id);
    return true;
}

inline std::size_t write(std::span<std::uint8_t> buffer, const AnimationStorage::Register * slot)
{
    const auto [data, size] = slot->configData();
    if (buffer.size() < HEADER_SIZE || size > buffer.size() - HEADER_SIZE)
        return 0;

    const auto id = slot->animationId();
    if (id > std::numeric_limits<std::uint8_t>::max())
        return 0;
    buffer[0] = VERSION;
    buffer[1] = static_cast<std::uint8_t>(id);
    std::memcpy(buffer.data() + HEADER_SIZE, data, size);
    return HEADER_SIZE + size;
}

}  // namespace settings

#endif  // APP_SETTINGS_ANIMATION_RECORD_HPP_