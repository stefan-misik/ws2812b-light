/**
 * @file
 */

#ifndef APP_LIGHTS_LED_INTENSITY_HPP_
#define APP_LIGHTS_LED_INTENSITY_HPP_

#include <cstdint>


/**
 * @brief Cycle through a predefined set of LED intensities
 *
 * @param current_intensity Current intensity value
 *
 * @return Next intensity value
 */
std::uint8_t cycleLedIntensity(std::uint8_t current_intensity);


#endif  // APP_LIGHTS_LED_INTENSITY_HPP_