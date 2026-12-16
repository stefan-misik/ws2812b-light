#include "support/sysmem.h"
#include "driver/base.hpp"
#include "driver/systick.hpp"
#include "tools/periodic_timer.hpp"
#include "app/lights.hpp"


constexpr std::uint32_t LED_UPDATE_PERIOD_MS = 8;

driver::Systick system_time;
PeriodicTimer led_update_timer;
PeriodicTimer dump_stats_timer;

Lights lights;


void dumpCpuUsage()
{
    using LogToken = Logger::LevelToken<Logger::Level::TRACE>;
    if constexpr (!LogToken::ENABLED)
        return;
    auto & cpu_usage = lights.io().cpuUsage();

    const auto & stats = cpu_usage.stats();
    const auto & irq_stats = cpu_usage.irqStats();
    // At 1 MHz, ticks divided by the nominal period in milliseconds gives permille.
    const bool success = lights.logger().log<LogToken,
        "⏱️  APP min/max: %u/%u ‰, IRQ: %u/%u ‰">(
        stats.min / LED_UPDATE_PERIOD_MS, stats.max / LED_UPDATE_PERIOD_MS,
        irq_stats.min / LED_UPDATE_PERIOD_MS, irq_stats.max / LED_UPDATE_PERIOD_MS);

    if (success)
        cpu_usage.clearStats();
}

int main()
{
    {
        const std::size_t heap_pos = heap_end();
        driver::Base::init();
        lights.initializeCpuUsage();  // Needs to be done before any interrupt is enabled
        driver::Systick::initialize();
        lights.initialize();

        lights.logger().log<Logger::Level::INFO, "Application started 🎄, mem_usage: %u">(
            heap_end() - heap_pos);
    }


    while (true)
    {
        const std::uint32_t current_time = system_time.currentTime();

        if (led_update_timer.shouldRun(current_time, LED_UPDATE_PERIOD_MS))
        {
            lights.io().cpuUsage().startPeriod();
            lights.step(current_time);
            lights.io().cpuUsage().endPeriod();
        }

        if (dump_stats_timer.shouldRun(current_time, 1000))
        {
            dumpCpuUsage();
        }

        lights.runBackgroundTasks(current_time);
    }

    return 0;
}

extern "C" void SysTick_Handler()
{
    const driver::CpuUsage::InterruptScope irq_scope(lights.io().cpuUsage());
    system_time.handleInterrupt();
}

extern "C" void DMA1_Channel1_IRQHandler()
{
    const driver::CpuUsage::InterruptScope irq_scope(lights.io().cpuUsage());
    lights.io().ledController().maybeHandleDmaInterrupt();
}

extern "C" void DMA1_Channel4_5_6_7_DMAMUX_DMA2_Channel1_2_3_4_5_IRQHandler()
{
    const driver::CpuUsage::InterruptScope irq_scope(lights.io().cpuUsage());
    lights.io().debugUart().maybeHandleDmaInterrupt();
}

extern "C" void I2C1_IRQHandler()
{
    const driver::CpuUsage::InterruptScope irq_scope(lights.io().cpuUsage());
    lights.io().i2cBus().maybeHandleI2cInterrupt();
}
