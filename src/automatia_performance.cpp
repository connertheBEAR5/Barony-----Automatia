#include "automatia_performance.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "sam/framework/nlohmann/json.hpp"

namespace AutomatiaPerformance
{
namespace
{
const char* metricName(const Metric metric)
{
	switch (metric)
	{
	case Metric::SNAPSHOT_BUILD: return "snapshot_build";
	case Metric::SNAPSHOT_HASH: return "snapshot_hash";
	case Metric::JSON_SERIALIZE: return "json_serialize";
	case Metric::TIMELINE_WRITE: return "timeline_write";
	case Metric::STATE_WRITE: return "state_write";
	case Metric::LOG_WRITE: return "log_write";
	case Metric::EVENT_APPEND: return "event_append";
	case Metric::PRESENT_CALL: return "present_call";
	case Metric::SCREENSHOT_READBACK: return "screenshot_readback";
	case Metric::SCREENSHOT_ENCODE_AND_WRITE: return "screenshot_encode_and_write";
	case Metric::COUNT: break;
	}
	return "unknown";
}
}

void Collector::setEnabled(const bool enabled)
{
	*this = Collector{};
	enabled_ = enabled;
}

bool Collector::enabled() const
{
	return enabled_;
}

void Collector::recordSimulationTicks(const std::uint32_t count)
{
	if (enabled_) simulationTicks_ += count;
}

void Collector::recordCatchUp(const CatchUpPlan& plan, const bool activeSimulation)
{
	if (!enabled_) return;
	if (plan.discardedSteps > 0) ++catchUpCapOccurrences_;
	maximumPendingFixedSteps_ = std::max(maximumPendingFixedSteps_, plan.elapsedSteps);
	discardedFixedSteps_ += plan.discardedSteps;
	if (activeSimulation) discardedSimulationSteps_ += plan.discardedSteps;
	maximumAccumulatorRemainderMilliseconds_ = std::max(
		maximumAccumulatorRemainderMilliseconds_, plan.remainderMilliseconds);
}

void Collector::record(const Metric metric, const std::uint64_t nanoseconds)
{
	if (!enabled_ || metric == Metric::COUNT) return;
	auto& total = metrics_[static_cast<std::size_t>(metric)];
	++total.count;
	total.totalNanoseconds += nanoseconds;
	total.maximumNanoseconds = std::max(total.maximumNanoseconds, nanoseconds);
}

double Collector::percentile(
	const std::array<std::uint64_t, FRAME_SAMPLE_CAPACITY>& values,
	const std::size_t count, const double fraction)
{
	if (count == 0) return 0.0;
	auto sorted = values;
	std::sort(sorted.begin(), sorted.begin() + count);
	const auto rank = static_cast<std::size_t>(std::ceil(fraction * count));
	return static_cast<double>(sorted[std::max<std::size_t>(1, rank) - 1]) / 1.0e6;
}

void Collector::resetWindow(const Clock::time_point now)
{
	windowStart_ = now;
	hasWindowStart_ = true;
	frameSampleCount_ = 0;
	nextFrameSample_ = 0;
	frameCount_ = 0;
	frameTotalNanoseconds_ = 0;
	frameMaximumNanoseconds_ = 0;
	simulationTicks_ = 0;
	catchUpCapOccurrences_ = 0;
	discardedFixedSteps_ = 0;
	discardedSimulationSteps_ = 0;
	maximumPendingFixedSteps_ = 0;
	maximumAccumulatorRemainderMilliseconds_ = 0.0;
	metrics_ = {};
}

Summary Collector::currentSummary(const double elapsedSeconds) const
{
	Summary summary;
	summary.frameCount = frameCount_;
	summary.frameSampleCount = frameSampleCount_;
	summary.elapsedSeconds = elapsedSeconds;
	summary.renderedFps = elapsedSeconds > 0.0 ? frameCount_ / elapsedSeconds : 0.0;
	summary.frameAverageMilliseconds = frameCount_
		? static_cast<double>(frameTotalNanoseconds_) / frameCount_ / 1.0e6 : 0.0;
	summary.frameP50Milliseconds = percentile(frameSamples_, frameSampleCount_, 0.50);
	summary.frameP95Milliseconds = percentile(frameSamples_, frameSampleCount_, 0.95);
	summary.frameP99Milliseconds = percentile(frameSamples_, frameSampleCount_, 0.99);
	summary.frameMaximumMilliseconds = static_cast<double>(frameMaximumNanoseconds_) / 1.0e6;
	summary.simulationTicks = simulationTicks_;
	summary.simulationTicksPerSecond = elapsedSeconds > 0.0
		? simulationTicks_ / elapsedSeconds : 0.0;
	summary.catchUpCapOccurrences = catchUpCapOccurrences_;
	summary.discardedFixedSteps = discardedFixedSteps_;
	summary.discardedSimulationSteps = discardedSimulationSteps_;
	summary.maximumPendingFixedSteps = maximumPendingFixedSteps_;
	summary.maximumAccumulatorRemainderMilliseconds = maximumAccumulatorRemainderMilliseconds_;
	summary.metrics = metrics_;
	return summary;
}

std::optional<Summary> Collector::recordFrame(const std::uint64_t frameNanoseconds,
	const Clock::time_point now)
{
	if (!enabled_) return std::nullopt;
	if (!hasWindowStart_) resetWindow(now);
	frameSamples_[nextFrameSample_] = frameNanoseconds;
	nextFrameSample_ = (nextFrameSample_ + 1) % FRAME_SAMPLE_CAPACITY;
	frameSampleCount_ = std::min(frameSampleCount_ + 1, FRAME_SAMPLE_CAPACITY);
	++frameCount_;
	frameTotalNanoseconds_ += frameNanoseconds;
	frameMaximumNanoseconds_ = std::max(frameMaximumNanoseconds_, frameNanoseconds);

	const double elapsedSeconds = std::chrono::duration<double>(now - windowStart_).count();
	if (elapsedSeconds < SUMMARY_INTERVAL.count()) return std::nullopt;

	Summary summary = currentSummary(elapsedSeconds);
	resetWindow(now);
	return summary;
}

std::optional<Summary> Collector::recordPresentedFrame(const Clock::time_point now)
{
	if (!enabled_) return std::nullopt;
	if (!hasLastPresent_)
	{
		lastPresent_ = now;
		hasLastPresent_ = true;
		resetWindow(now);
		return std::nullopt;
	}
	const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(now - lastPresent_).count();
	lastPresent_ = now;
	return recordFrame(elapsed > 0 ? static_cast<std::uint64_t>(elapsed) : 0, now);
}

Collector& collector()
{
	static Collector value;
	return value;
}

std::string serializeSummary(const Summary& summary)
{
	nlohmann::json record = {
		{"type", "AUTOMATIA_PERF_SUMMARY"},
		{"frame_count", summary.frameCount},
		{"frame_percentile_samples", summary.frameSampleCount},
		{"frame_percentile_sample_complete", summary.frameCount == summary.frameSampleCount},
		{"window_seconds", summary.elapsedSeconds},
		{"rendered_fps", summary.renderedFps},
		{"frame_ms_avg", summary.frameAverageMilliseconds},
		{"frame_ms_p50", summary.frameP50Milliseconds},
		{"frame_ms_p95", summary.frameP95Milliseconds},
		{"frame_ms_p99", summary.frameP99Milliseconds},
		{"frame_ms_max", summary.frameMaximumMilliseconds},
		{"simulation_ticks", summary.simulationTicks},
		{"simulation_ticks_per_second", summary.simulationTicksPerSecond},
		{"catch_up_cap_occurrences", summary.catchUpCapOccurrences},
		{"discarded_fixed_steps", summary.discardedFixedSteps},
		{"discarded_simulation_steps", summary.discardedSimulationSteps},
		{"maximum_pending_fixed_steps", summary.maximumPendingFixedSteps},
		{"maximum_accumulator_remainder_ms", summary.maximumAccumulatorRemainderMilliseconds}
	};
	return record.dump();
}

std::string serializeCostSummary(const Summary& summary)
{
	nlohmann::json costs = nlohmann::json::object();
	for (std::size_t index = 0; index < summary.metrics.size(); ++index)
	{
		const MetricTotal& total = summary.metrics[index];
		if (total.count == 0) continue;
		costs[metricName(static_cast<Metric>(index))] = {
			{"count", total.count},
			{"average_ms", static_cast<double>(total.totalNanoseconds) / total.count / 1.0e6},
			{"max_ms", static_cast<double>(total.maximumNanoseconds) / 1.0e6}
		};
	}
	return nlohmann::json{
		{"type", "AUTOMATIA_PERF_COSTS"},
		{"costs", std::move(costs)}
	}.dump();
}

ScopedMeasurement::ScopedMeasurement(const Metric metric)
	: metric_(metric), active_(collector().enabled())
{
	if (active_) started_ = Collector::Clock::now();
}

ScopedMeasurement::~ScopedMeasurement()
{
	finish();
}

void ScopedMeasurement::finish()
{
	if (!active_) return;
	const auto ended = Collector::Clock::now();
	const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(ended - started_).count();
	collector().record(metric_, elapsed > 0 ? static_cast<std::uint64_t>(elapsed) : 0);
	active_ = false;
}

} // namespace AutomatiaPerformance
