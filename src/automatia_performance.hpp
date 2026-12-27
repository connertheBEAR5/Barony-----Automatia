#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>

namespace AutomatiaPerformance
{

// Mirrors the legacy handleEvents accumulator policy exactly: account for all
// elapsed fixed steps, execute at most maxSteps, and discard excess whole steps.
struct CatchUpPlan
{
	std::uint64_t elapsedSteps = 0;
	std::uint32_t executedSteps = 0;
	std::uint64_t discardedSteps = 0;
	double remainderMilliseconds = 0.0;
};

template <typename Accumulator>
CatchUpPlan advanceFixedStepAccumulator(Accumulator& accumulatorMilliseconds,
	double elapsedMilliseconds, double timeScale, double stepMilliseconds,
	std::uint32_t maxSteps)
{
	CatchUpPlan plan;
	accumulatorMilliseconds += elapsedMilliseconds * timeScale;
	if (!(stepMilliseconds > 0.0) || !std::isfinite(stepMilliseconds)
		|| !std::isfinite(static_cast<double>(accumulatorMilliseconds))
		|| accumulatorMilliseconds < stepMilliseconds)
	{
		plan.remainderMilliseconds = static_cast<double>(accumulatorMilliseconds);
		return plan;
	}
	while (accumulatorMilliseconds >= stepMilliseconds
		&& plan.elapsedSteps < std::numeric_limits<std::uint64_t>::max())
	{
		accumulatorMilliseconds -= stepMilliseconds;
		++plan.elapsedSteps;
	}
	plan.executedSteps = static_cast<std::uint32_t>(
		std::min(plan.elapsedSteps, static_cast<std::uint64_t>(maxSteps)));
	plan.discardedSteps = plan.elapsedSteps - plan.executedSteps;
	plan.remainderMilliseconds = static_cast<double>(accumulatorMilliseconds);
	return plan;
}

enum class Metric : std::size_t
{
	SNAPSHOT_BUILD,
	SNAPSHOT_HASH,
	JSON_SERIALIZE,
	TIMELINE_WRITE,
	STATE_WRITE,
	LOG_WRITE,
	EVENT_APPEND,
	PRESENT_CALL,
	SCREENSHOT_READBACK,
	SCREENSHOT_ENCODE_AND_WRITE,
	COUNT
};

struct MetricTotal
{
	std::uint64_t count = 0;
	std::uint64_t totalNanoseconds = 0;
	std::uint64_t maximumNanoseconds = 0;
};

struct Summary
{
	std::uint64_t frameCount = 0;
	std::uint64_t frameSampleCount = 0;
	double elapsedSeconds = 0.0;
	double renderedFps = 0.0;
	double frameAverageMilliseconds = 0.0;
	double frameP50Milliseconds = 0.0;
	double frameP95Milliseconds = 0.0;
	double frameP99Milliseconds = 0.0;
	double frameMaximumMilliseconds = 0.0;
	std::uint64_t simulationTicks = 0;
	double simulationTicksPerSecond = 0.0;
	std::uint64_t catchUpCapOccurrences = 0;
	std::uint64_t discardedFixedSteps = 0;
	std::uint64_t discardedSimulationSteps = 0;
	std::uint64_t maximumPendingFixedSteps = 0;
	double maximumAccumulatorRemainderMilliseconds = 0.0;
	std::array<MetricTotal, static_cast<std::size_t>(Metric::COUNT)> metrics{};
};

class ScopedMeasurement;

class Collector
{
public:
	using Clock = std::chrono::steady_clock;
	static constexpr std::size_t FRAME_SAMPLE_CAPACITY = 4096;
	static constexpr std::chrono::seconds SUMMARY_INTERVAL{10};

	void setEnabled(bool enabled);
	bool enabled() const;
	void recordSimulationTicks(std::uint32_t count);
	void recordCatchUp(const CatchUpPlan& plan, bool activeSimulation = true);
	void record(Metric metric, std::uint64_t nanoseconds);
	Summary currentSummary(double elapsedSeconds) const;
	std::optional<Summary> recordFrame(std::uint64_t frameNanoseconds,
		Clock::time_point frameEnd);
	std::optional<Summary> recordPresentedFrame(Clock::time_point presentCompleted);

private:
	friend class ScopedMeasurement;
	void resetWindow(Clock::time_point now);
	static double percentile(const std::array<std::uint64_t, FRAME_SAMPLE_CAPACITY>& values,
		std::size_t count, double fraction);

	bool enabled_ = false;
	Clock::time_point windowStart_{};
	bool hasWindowStart_ = false;
	Clock::time_point lastPresent_{};
	bool hasLastPresent_ = false;
	std::array<std::uint64_t, FRAME_SAMPLE_CAPACITY> frameSamples_{};
	std::size_t frameSampleCount_ = 0;
	std::size_t nextFrameSample_ = 0;
	std::uint64_t frameCount_ = 0;
	std::uint64_t frameTotalNanoseconds_ = 0;
	std::uint64_t frameMaximumNanoseconds_ = 0;
	std::uint64_t simulationTicks_ = 0;
	std::uint64_t catchUpCapOccurrences_ = 0;
	std::uint64_t discardedFixedSteps_ = 0;
	std::uint64_t discardedSimulationSteps_ = 0;
	std::uint64_t maximumPendingFixedSteps_ = 0;
	double maximumAccumulatorRemainderMilliseconds_ = 0.0;
	std::array<MetricTotal, static_cast<std::size_t>(Metric::COUNT)> metrics_{};
};

Collector& collector();
std::string serializeSummary(const Summary& summary);
std::string serializeCostSummary(const Summary& summary);

class ScopedMeasurement
{
public:
	explicit ScopedMeasurement(Metric metric);
	~ScopedMeasurement();
	ScopedMeasurement(const ScopedMeasurement&) = delete;
	ScopedMeasurement& operator=(const ScopedMeasurement&) = delete;
	void finish();

private:
	Metric metric_;
	Collector::Clock::time_point started_{};
	bool active_ = false;
};

} // namespace AutomatiaPerformance
