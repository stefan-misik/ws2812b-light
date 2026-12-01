#include "app/animation/lights.hpp"

#include <cstdlib>
#include <utility>

#include "app/animation/tools/animation_serdes.hpp"
#include "tools/bit_array.hpp"
#include "app/tools/animation_parameter.hpp"
#include "app/tools/color.hpp"

namespace
{

using LedFlags = LightsAnimation::LedFlags;
constexpr std::uint8_t CONFIG_VERSION = 1u;

const std::uint16_t FULL_STATE = 0xFFFFul;

template <typename... Ts>
inline std::size_t findResetBit(const LedFlags * begin, const LedFlags * const end, std::size_t reset_bit_count,
    Ts &&... args)
{
    const auto * it = begin;
    for (; it != end; ++it)
    {
        if (it->isDone(std::forward<Ts>(args)...))
        {
            if (0u == reset_bit_count)
                break;
            --reset_bit_count;
        }
    }
    return it - begin;
}

template <typename... Ts>
inline std::size_t countAvailableLeds(const LedFlags * begin, const LedFlags * const end, Ts &&... args)
{
    std::size_t count = 0;
    const auto * it = begin;
    for (; it != end; ++it)
    {
        if (it->isDone(std::forward<Ts>(args)...))
            count += 1;
    }
    return count;
}

}  // namespace


bool LightsAnimation::render(AbstractLedStrip * strip, Flags<RenderFlag> flags)
{
    if (strip->led_count > MAX_STRIP_SIZE)
        return false;  // Can not render this

    // Render individual lights
    {
        auto flags = flags_.begin();
        for (auto & led: *strip)
        {
            const auto pos = flags->position();
            led = config_.theme[pos];
            ++flags;
        }
    }

    // Handle transitions and locate unused transition state
    Transition * free_transition = nullptr;
    bool is_transitioning = false;
    for (auto & transition : transitions_)
    {
        if (!transition.isValid())
        {
            free_transition = &transition;
            continue;
        }
        LedState & led = strip->leds[transition.ledId()];
        LedFlags & flags = flags_[transition.ledId()];

        // Blend the colors
        const auto next_pos_value = flags.nextValue(config_.theme_length);
        const LedState & next_color = config_.theme[next_pos_value];
        transition.step(static_cast<std::uint16_t>(config_.speed) << 8, FULL_STATE);
        blendColors(&led, next_color, transition.state(), FULL_STATE);

        // Check whether we are done
        if (transition.state() == FULL_STATE)
        {
            flags.reset(next_pos_value);
            transition.reset();
            free_transition = &transition;
        }
        else
        {
            is_transitioning = true;
        }
    }

    spawn_counter_.step(static_cast<std::uint16_t>(config_.speed) << 10, FULL_STATE);

    // Add new LED in case there are available LEDs and transitions
    const auto * const flags_end = flags_.cbegin() + strip->led_count;
    const std::size_t available_led_cnt = config_.synchronized ?
        countAvailableLeds(flags_.cbegin(), flags_end, state_.synchronized_pos) :
        countAvailableLeds(flags_.cbegin(), flags_end);
    if (0 != available_led_cnt && nullptr != free_transition)
    {
        if (spawn_counter_.value() == FULL_STATE)
        {
            spawn_counter_.reset();
            const std::size_t led_offset = static_cast<std::size_t>(std::rand()) % available_led_cnt;
            const LedSize new_led_pos = config_.synchronized ?
                findResetBit(flags_.cbegin(), flags_end, led_offset, state_.synchronized_pos) :
                findResetBit(flags_.cbegin(), flags_end, led_offset);
            if (new_led_pos < strip->led_count)
            {
                flags_[new_led_pos].startTransitioning();
                free_transition->start(new_led_pos);
            }
        }
    }

    // Advance synchronized position if we are in synchronized mode
    if (config_.synchronized && 0 == available_led_cnt && !is_transitioning)
    {
        // This code might be called multiple times when switching from not synchronized to synchronized, when LEDs are
        // in random states. But it will stabilize and once it has, this works fine, as by switching to next position
        // here, all LEDs suddenly become available, and this code is not executed until next transition.
        state_.synchronized_pos = LedFlags::next(state_.synchronized_pos, config_.theme_length);
    }

    return true;
    (void)flags;
}

bool LightsAnimation::setParamater(std::uint32_t param_id, int value, ChangeType type)
{
    switch (param_id)
    {
    case Animation::ParamId::COLOR_THEME_LENGTH:
        if (ChangeType::ABSOLUTE != type)
            return false;
        if (static_cast<std::size_t>(value) > COLOR_THEME_MAX_LENGTH)
            return false;
        config_.theme_length = static_cast<std::uint8_t>(value);
        return true;

    case Animation::ParamId::COLOR_THEME_FIRST...Animation::ParamId::COLOR_THEME_FIRST + COLOR_THEME_MAX_LENGTH:
        if (ChangeType::ABSOLUTE != type)
            return false;
        config_.theme[param_id - Animation::ParamId::COLOR_THEME_FIRST] = ColorParam::parse(value);
        return true;

    case Animation::ParamId::SECONDARY:
    case ParamId::SPEED:
        config_.speed = setCyclicParameter<decltype(config_.speed), 16, 1>(
            config_.speed, value, type);
        return true;

    case ParamId::SYNCHRONIZED:
        config_.synchronized = setCyclicParameter<unsigned, 1>(
            config_.synchronized, value, type);
        state_.synchronized_pos = 0ul;
        return true;

    default:
        return false;
    }
    return false;
    (void)value; (void)type;
}

std::optional<int> LightsAnimation::getParameter(std::uint32_t param_id)
{
    switch (param_id)
    {
    case Animation::ParamId::COLOR_THEME_LENGTH:
        return static_cast<int>(config_.theme_length);

    case Animation::ParamId::COLOR_THEME_FIRST...Animation::ParamId::COLOR_THEME_FIRST + COLOR_THEME_MAX_LENGTH:
        return ColorParam::make(config_.theme[param_id - Animation::ParamId::COLOR_THEME_FIRST]);

    case Animation::ParamId::SECONDARY:
    case ParamId::SPEED:
        return static_cast<int>(config_.speed);

    case ParamId::SYNCHRONIZED:
        return static_cast<int>(config_.synchronized);

    default:
        return {};
    }
}

std::size_t LightsAnimation::store(void * buffer, std::size_t capacity, std::size_t * config_size) const
{
    return storeAnimation(buffer, capacity, config_size, CONFIG_VERSION, config_, state_);
}

std::size_t LightsAnimation::restore(const void * buffer, std::size_t max_size, DataType type)
{
    return restoreAnimation(buffer, max_size, type, CONFIG_VERSION, &config_, &state_,
        [](const Configuration & config)
        {
            return config.theme_length > 0 && config.theme_length <= config.theme.size() &&
                config.synchronized <= 1;
        });
}
