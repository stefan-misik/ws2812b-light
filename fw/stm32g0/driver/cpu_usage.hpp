/**
 * @file
 */

#ifndef DRIVER_CPU_USAGE_HPP_
#define DRIVER_CPU_USAGE_HPP_

#include <cstdint>

#include "tools/hidden.hpp"
#include "driver/common.hpp"


namespace driver
{

/**
 * @brief Simple driver to measure CPU usage
 */
class CpuUsage
{
private:
    using TimerType = std::uint16_t;

    /**
     * @brief Helper class to measure time spent in interrupts
     */
    class IrqTime
    {
    public:
        using TimerType = CpuUsage::TimerType;

        void enter(TimerType now)
        {
            if (depth_++ == 0)
                start_ = now;
        }

        void leave(TimerType now)
        {
            if (--depth_ == 0)
                total_ticks_ += static_cast<TimerType>(now - start_);
        }

        TimerType takeTicks()
        {
            const auto ticks = total_ticks_;
            total_ticks_ = 0;
            return ticks;
        }

    private:
        TimerType total_ticks_ = 0;
        TimerType start_ = 0;
        std::uint8_t depth_ = 0;
    };

public:
    struct Stats
    {
        TimerType min;
        TimerType max;
        TimerType last;
    };

    class InterruptScope
    {
    public:
        explicit InterruptScope(CpuUsage & usage);
        ~InterruptScope();

        InterruptScope(const InterruptScope &) = delete;
        InterruptScope & operator=(const InterruptScope &) = delete;

    private:
        CpuUsage * const usage_ = nullptr;
    };

    CpuUsage();
    ~CpuUsage();

    bool initialize(TimerId tim_id);

    void startPeriod();
    void endPeriod();

    /**
     * @brief Get the statistics for the last measured period
     *
     * Both sets of statistics are in timer ticks, not scaled units. Elapsed
     * time and accumulated IRQ time wrap at 65536 ticks.
     *
     * @return Reference to the statistics
     */
    const Stats & stats() const
    {
        return stats_;
    }

    /**
     * @brief Get the IRQ statistics
     *
     * IRQ time is measured between consecutive endPeriod() calls, including
     * interrupts outside the work measured by startPeriod()/endPeriod(). The
     * first complete IRQ sample is available after the second endPeriod().
     *
     * @return Reference to the statistics
     */
    const Stats & irqStats() const
    {
        return irq_stats_;
    }

    void clearStats()
    {
        clear_stats_ = true;
    }

private:
    struct Private;
    Hidden<Private, sizeof(void *)> p_;

    TimerType previous_start_;

    Stats stats_;
    Stats irq_stats_;
    bool clear_stats_ = false;

    IrqTime irq_time_;
    bool irq_period_started_ = false;
};

}  // driver


#endif  // DRIVER_CPU_USAGE_HPP_
