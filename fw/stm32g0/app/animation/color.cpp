#include "app/animation/color.hpp"

#include "app/animation/tools/animation_serdes.hpp"
#include "app/tools/animation_parameter.hpp"
#include "app/tools/color.hpp"

namespace
{

const inline std::size_t MY_COLOR_COUNT = COLOR_COUNT - ColorAnimation::FIRST_COLOR;
constexpr std::uint8_t CONFIG_VERSION = 1u;

}  // namespace


bool ColorAnimation::render(AbstractLedStrip * strip, Flags<RenderFlag> flags)
{
    LedState color;
    getColor(&color, static_cast<ColorId>(FIRST_COLOR + config_.color));
    for (auto & led: *strip)
        led = color;

    return true;
    (void)flags;
}

bool ColorAnimation::setParamater(std::uint32_t param_id, int value, ChangeType type)
{
    switch (param_id)
    {
    case Animation::ParamId::SECONDARY:
    case ParamId::COLOR_ID:
        config_.color = setCyclicParameter<decltype(config_.color), MY_COLOR_COUNT - 1>(
            config_.color, value, type);
        return true;

    default:
        return false;
    }
    return false;
}

std::optional<int> ColorAnimation::getParameter(std::uint32_t param_id)
{
    switch (param_id)
    {
    case Animation::ParamId::SECONDARY:
    case ParamId::COLOR_ID:
        return static_cast<int>(config_.color);

    default:
        return {};
    }
}

std::size_t ColorAnimation::store(void * buffer, std::size_t capacity, std::size_t * config_size) const
{
    return storeAnimation(buffer, capacity, config_size, CONFIG_VERSION, config_, state_);
}

std::size_t ColorAnimation::restore(const void * buffer, std::size_t max_size, DataType type)
{
    return restoreAnimation(buffer, max_size, type, CONFIG_VERSION, &config_, &state_,
        [](const Configuration & config) { return config.color < MY_COLOR_COUNT; });
}
