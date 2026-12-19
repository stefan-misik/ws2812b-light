/**
 * @file
 */

#ifndef APP_LIGHTS_STATUS_LEDS_HPP_
#define APP_LIGHTS_STATUS_LEDS_HPP_

#include "app/status_leds.hpp"


namespace lights
{

inline constexpr std::size_t BLINK_PATTERN_LENGTH = 8ul * sizeof(StatusLeds::LedPatternUint);

inline constexpr StatusLeds::LedPatternUint makeBlinks(std::size_t count)
{
    StatusLeds::LedPatternUint pattern = 0ul;
    while (0 != count)
    {
        pattern >>= 4u;
        pattern |= (0b1100ul << (BLINK_PATTERN_LENGTH - 4u));
        --count;
    }
    return pattern;
}

inline constexpr auto ERROR_1_PATTERN = makeBlinks(1u);
inline constexpr auto ERROR_2_PATTERN = makeBlinks(2u);
inline constexpr auto ERROR_3_PATTERN = makeBlinks(3u);
inline constexpr auto ERROR_4_PATTERN = makeBlinks(4u);
inline constexpr auto ERROR_5_PATTERN = makeBlinks(5u);
inline constexpr auto ERROR_6_PATTERN = makeBlinks(6u);
inline constexpr auto ERROR_7_PATTERN = makeBlinks(7u);

inline constexpr auto LED_IR_RECEIVER = StatusLeds::LedId::LED_GREEN;
inline constexpr auto LED_STORAGE = StatusLeds::LedId::LED_YELLOW;

inline constexpr std::size_t STORAGE_PATTERN_LENGTH = 3u;
inline constexpr StatusLeds::LedPatternUint STORAGE_READING_PATTERN = 0x4ul;
inline constexpr StatusLeds::LedPatternUint STORAGE_WRITING_PATTERN = 0x6ul;

inline constexpr std::size_t IR_RECEIVER_PATTERN_LENGTH = 3u;
inline constexpr StatusLeds::LedPatternUint IR_RECEIVER_PATTERN = 0x7ul;


inline void storageLedUpdate(StatusLeds * status_leds, bool reading, bool writing)
{
    if (writing)
    {
        if (!status_leds->isOneShotActive(LED_STORAGE))
            status_leds->setOneShotPattern(LED_STORAGE, STORAGE_WRITING_PATTERN, STORAGE_PATTERN_LENGTH);
    }
    else if (reading)
    {
        if (!status_leds->isOneShotActive(LED_STORAGE))
            status_leds->setOneShotPattern(LED_STORAGE, STORAGE_READING_PATTERN, STORAGE_PATTERN_LENGTH);
    }
}

inline void playIrReceiverLed(StatusLeds * status_leds)
{
    if (!status_leds->isOneShotActive(LED_IR_RECEIVER))
        status_leds->setOneShotPattern(LED_IR_RECEIVER, IR_RECEIVER_PATTERN, IR_RECEIVER_PATTERN_LENGTH);
}

}  // namespace lights


#endif  // APP_LIGHTS_STATUS_LEDS_HPP_