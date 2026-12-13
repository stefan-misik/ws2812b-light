#include "app/lights/led_intensity.hpp"

#include "driver/led_controller.hpp"


namespace
{

static_assert(driver::LedController::DEFAULT_INTENSITY == 0x5Fu, "Check default intensity value");

const std::uint8_t INTENSITY_TABLE[] = {
    0x0F, 0x1F, 0x2F, 0x3F,
    0x5F,
    0x8F, 0xBF, 0xFF };

}  // namespace

std::uint8_t cycleLedIntensity(std::uint8_t current_intensity)
{
    static constexpr std::size_t TABLE_SIZE = sizeof(INTENSITY_TABLE) / sizeof(INTENSITY_TABLE[0]);

    for (std::size_t n = 0; n != TABLE_SIZE; ++n)
    {
        if (current_intensity <= INTENSITY_TABLE[n])
        {
            const std::size_t next_index = n == (TABLE_SIZE - 1) ? 0 : n + 1;
            return INTENSITY_TABLE[next_index];
        }
    }

    return driver::LedController::DEFAULT_INTENSITY;
}

