/**
 * @file
 */

#ifndef APP_LIGHTS_HPP_
#define APP_LIGHTS_HPP_

#include <array>

#include "app/tools/flip_controller.hpp"
#include "app/io.hpp"
#include "app/animation_storage.hpp"
#include "app/event_queue.hpp"
#include "app/input.hpp"
#include "led_strip.hpp"
#include "app/music.hpp"
#include "app/led_strip_modifier.hpp"
#include "app/status_leds.hpp"
#include "app/logger.hpp"
#include "app/records.hpp"
#include "app/settings_store.hpp"


/**
 * @brief Class managing main application of the LED lights
 */
class Lights
{
public:
    Lights();

    /**
     * @brief Initialize the CPU usage measurement
     *
     * @warning CPU Usage needs to be initialized before all other drivers that
     *          may use interrupts, otherwise undefined behavior may occur.
     *
     * @return Success
     */
    bool initializeCpuUsage()
    {
        return io_.initializeCpuUsage();
    }

    /**
     * @brief Initialize the application
     *
     * @return Success
     */
    bool initialize();

    /**
     * @brief Led lights application step
     *
     * Call every 8 ms.
     *
     * @param current_time Current time in milliseconds
     */
    void step(std::uint32_t current_time);

    /**
     * @brief Perform background tasks
     *
     * @param current_time Current time in milliseconds
     */
    void runBackgroundTasks(std::uint32_t current_time);

    Io & io() { return io_; }

    /**
     * @brief Get a logger instance
     *
     * @return Logger
     */
    Logger logger() { return Logger{&(io_.debugUart())}; }

    /**
     * @brief Get the status LEDs
     *
     * @return Status LEDs
     */
    StatusLeds & statusLeds() { return status_leds_; }

private:
    Io io_;

    AnimationStorage animation_;

    EventQueue event_queue_;
    Input input_;

    FlipController flip_controller_;
    LedStrip<100> leds_[FlipController::BUFFER_COUNT];

    Music music_;

    LedStripModifier modifier_;

    StatusLeds status_leds_;

    Records records_;
    SettingsStore settings_store_;

    void handleEvents();
    Music::Result handleMusic();
    bool handleInputEvent(const Input::EventParam & e);
    void handleStatusLeds();
    std::size_t handleSettingsOperation(SettingsStore::PendingOperation op, SettingsStore::RecordId record_id);

    void switchAnimation(int dir);
};



#endif  // APP_LIGHTS_HPP_
