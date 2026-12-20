#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>

#include "app/event_queue.hpp"

namespace
{
struct TestParam
{
    static constexpr EventType TYPE = EventType::KEY_EVENT;
    std::uint32_t value;
};

void push(EventQueue & queue, std::uint32_t value)
{
    const bool pushed = queue.pushEvent<TestParam>(value);
    REQUIRE(pushed);
}
}

TEST_CASE("EventQueue stores and releases events in FIFO order", "[event_queue]")
{
    EventQueue queue;
    REQUIRE(queue.peek().second == 0);

    push(queue, 10);
    push(queue, 20);
    push(queue, 30);

    const auto [events, count] = queue.peek();
    REQUIRE(count == 3);
    REQUIRE(events[0].type() == TestParam::TYPE);
    REQUIRE(events[0].param<TestParam>().value == 10);
    REQUIRE(events[1].param<TestParam>().value == 20);
    REQUIRE(events[2].param<TestParam>().value == 30);

    queue.release(1);
    const auto [remaining, remaining_count] = queue.peek();
    REQUIRE(remaining_count == 2);
    REQUIRE(remaining[0].param<TestParam>().value == 20);
    REQUIRE(remaining[1].param<TestParam>().value == 30);
    queue.release(remaining_count);
    REQUIRE(queue.peek().second == 0);
}

TEST_CASE("EventQueue handles a full queue and wraparound", "[event_queue]")
{
    EventQueue queue;
    // One slot remains unused to distinguish a full queue from an empty one.
    for (std::size_t i = 0; i < EventQueue::CAPACITY - 1; ++i)
        push(queue, static_cast<std::uint32_t>(i));

    const bool pushed_when_full = queue.pushEvent<TestParam>(999);
    REQUIRE_FALSE(pushed_when_full);
    const auto [full, full_count] = queue.peek();
    REQUIRE(full_count == EventQueue::CAPACITY - 1);
    for (std::size_t i = 0; i < full_count; ++i)
        REQUIRE(full[i].param<TestParam>().value == i);

    queue.release(EventQueue::CAPACITY - 2);
    push(queue, static_cast<std::uint32_t>(EventQueue::CAPACITY - 1));
    push(queue, static_cast<std::uint32_t>(EventQueue::CAPACITY));

    // Wrapped events are exposed in two contiguous batches.
    const auto [first, first_count] = queue.peek();
    REQUIRE(first_count == 2);
    REQUIRE(first[0].param<TestParam>().value == EventQueue::CAPACITY - 2);
    REQUIRE(first[1].param<TestParam>().value == EventQueue::CAPACITY - 1);
    queue.release(first_count);

    const auto [second, second_count] = queue.peek();
    REQUIRE(second_count == 1);
    REQUIRE(second[0].param<TestParam>().value == EventQueue::CAPACITY);
    queue.release(second_count);
    REQUIRE(queue.peek().second == 0);
}

TEST_CASE("EventQueue discard clears events and allows reuse", "[event_queue]")
{
    EventQueue queue;
    push(queue, 1);
    push(queue, 2);
    queue.discard();
    REQUIRE(queue.peek().second == 0);

    push(queue, 3);
    const auto [events, count] = queue.peek();
    REQUIRE(count == 1);
    REQUIRE(events[0].param<TestParam>().value == 3);
}