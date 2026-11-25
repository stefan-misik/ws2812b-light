/**
 * @file
 */

#ifndef APP_ANIMATION_TOOLS_ANIMATION_SERDES_HPP_
#define APP_ANIMATION_TOOLS_ANIMATION_SERDES_HPP_

#include <cstddef>
#include <cstdint>

#include "app/animation.hpp"
#include "tools/serdes.hpp"

template <typename Config, typename State>
std::size_t storeAnimation(void * buffer, std::size_t capacity, std::size_t * config_size,
    std::uint8_t version, const Config & config, const State & state)
{
    if (config_size)
        *config_size = 0;
    Serializer ser(buffer, capacity);
    const bool version_stored = ser.serialize(&version);
    if (!version_stored)
        return 0;
    const bool config_stored = ser.serialize(&config);
    if (!config_stored)
        return 0;
    if (config_size)
    {
        const auto size = ser.processed(buffer);
        const bool state_stored = ser.serialize(&state);
        if (!state_stored)
            return 0;
        *config_size = size;
    }
    return ser.processed(buffer);
}

template <typename Config, typename State, typename Validate>
std::size_t restoreAnimation(const void * buffer, std::size_t max_size, Animation::DataType type,
    std::uint8_t expected_version, Config * config, State * state, Validate validate)
{
    Deserializer de_ser(buffer, max_size);
    std::uint8_t version = 0;
    const bool version_read = de_ser.deserialize(&version);
    if (!version_read || version != expected_version)
        return 0;
    Config new_config{};
    const bool config_read = de_ser.deserialize(&new_config);
    if (!config_read)
        return 0;
    const bool valid = validate(new_config);
    if (!valid)
        return 0;
    State new_state{};
    if (type == Animation::DataType::BOTH)
    {
        const bool state_read = de_ser.deserialize(&new_state);
        if (!state_read)
            return 0;
        *state = new_state;
    }
    *config = new_config;
    return de_ser.processed(buffer);
}

#endif  // APP_ANIMATION_TOOLS_ANIMATION_SERDES_HPP_