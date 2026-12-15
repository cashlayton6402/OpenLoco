#include <OpenLoco/Core/ParallelFor.hpp>
#include <array>
#include <atomic>
#include <gtest/gtest.h>
#include <stdexcept>

TEST(ParallelFor, RunsEachJobExactlyOnceAcrossRepeatedFrames)
{
    OpenLoco::Core::ParallelFor workers(3);
    std::array<std::atomic_int, 1024> visits{};
    for (int frame = 0; frame < 50; ++frame)
    {
        workers.run(visits.size(), [&](size_t i) { ++visits[i]; });
    }
    for (const auto& count : visits)
    {
        EXPECT_EQ(count.load(), 50);
    }
}

TEST(ParallelFor, PropagatesFailureAndCanRenderTheNextFrame)
{
    OpenLoco::Core::ParallelFor workers(2);
    EXPECT_THROW(workers.run(1000, [](size_t i) { if (i == 17){ throw std::runtime_error("frame failed");
} }), std::runtime_error);
    std::atomic_int count{ 0 };
    workers.run(1000, [&](size_t) { ++count; });
    EXPECT_EQ(count.load(), 1000);
}

TEST(ParallelFor, SupportsEmptyWorkAndCallingThreadOnly)
{
    OpenLoco::Core::ParallelFor workers(0);
    int count = 0;
    workers.run(0, [&](size_t) { ++count; });
    EXPECT_EQ(count, 0);
    workers.run(20, [&](size_t) { ++count; });
    EXPECT_EQ(count, 20);
}
