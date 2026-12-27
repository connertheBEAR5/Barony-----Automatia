#include "automatia_performance.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

#include "sam/framework/nlohmann/json.hpp"

namespace
{
int failures = 0;

#define CHECK(condition) do { \
	if (!(condition)) { \
		std::cerr << "FAILED: " << #condition << " at line " << __LINE__ << '\n'; \
		++failures; \
	} \
} while (false)

bool near(const double actual, const double expected, const double tolerance = 1e-9)
{
	return std::abs(actual - expected) <= tolerance;
}

void testNormalIntervalsPreserveFractionalAccumulator()
{
	double accumulator = 0.0;
	auto plan = AutomatiaPerformance::advanceFixedStepAccumulator(accumulator, 19.0, 1.0, 20.0, 5);
	CHECK(plan.elapsedSteps == 0);
	CHECK(plan.executedSteps == 0);
	CHECK(plan.discardedSteps == 0);
	CHECK(near(accumulator, 19.0));

	plan = AutomatiaPerformance::advanceFixedStepAccumulator(accumulator, 1.0, 1.0, 20.0, 5);
	CHECK(plan.elapsedSteps == 1);
	CHECK(plan.executedSteps == 1);
	CHECK(plan.discardedSteps == 0);
	CHECK(near(accumulator, 0.0));

	plan = AutomatiaPerformance::advanceFixedStepAccumulator(accumulator, 45.0, 1.0, 20.0, 5);
	CHECK(plan.elapsedSteps == 2);
	CHECK(plan.executedSteps == 2);
	CHECK(plan.discardedSteps == 0);
	CHECK(near(accumulator, 5.0));

	// A 20 FPS render interval at 50 Hz accrues only 2 or 3 fixed updates,
	// below the normal five-step cap, so it does not by itself discard time.
	accumulator = 0.0;
	plan = AutomatiaPerformance::advanceFixedStepAccumulator(accumulator, 50.0, 1.0, 20.0, 5);
	CHECK(plan.elapsedSteps == 2);
	CHECK(plan.executedSteps == 2);
	CHECK(plan.discardedSteps == 0);
	CHECK(near(accumulator, 10.0));
}

void testLongStallDropsWholeElapsedStepsAfterCapping()
{
	double accumulator = 0.0;
	const auto plan = AutomatiaPerformance::advanceFixedStepAccumulator(accumulator, 160.0, 1.0, 20.0, 5);
	CHECK(plan.elapsedSteps == 8);
	CHECK(plan.executedSteps == 5);
	CHECK(plan.discardedSteps == 3);
	CHECK(near(plan.remainderMilliseconds, 0.0));
	CHECK(near(accumulator, 0.0));
}

void testRepeatedStallsDoNotCarryDiscardedDebtForward()
{
	double accumulator = 7.0;
	auto first = AutomatiaPerformance::advanceFixedStepAccumulator(accumulator, 113.0, 1.0, 20.0, 5);
	CHECK(first.elapsedSteps == 6);
	CHECK(first.executedSteps == 5);
	CHECK(first.discardedSteps == 1);
	CHECK(near(accumulator, 0.0));

	auto second = AutomatiaPerformance::advanceFixedStepAccumulator(accumulator, 220.0, 1.0, 20.0, 5);
	CHECK(second.elapsedSteps == 11);
	CHECK(second.executedSteps == 5);
	CHECK(second.discardedSteps == 6);
	CHECK(near(accumulator, 0.0));
}

void testSimulationSpeedScaleAndMetricAggregation()
{
	double accumulator = 0.0;
	const auto plan = AutomatiaPerformance::advanceFixedStepAccumulator(accumulator, 20.0, 2.0, 20.0, 5);
	CHECK(plan.elapsedSteps == 2);
	CHECK(plan.executedSteps == 2);
	CHECK(plan.discardedSteps == 0);

	AutomatiaPerformance::Collector collector;
	collector.setEnabled(true);
	const auto base = AutomatiaPerformance::Collector::Clock::now();
	collector.recordFrame(10'000'000, base);
	collector.recordFrame(20'000'000, base);
	collector.recordSimulationTicks(6);
	collector.recordCatchUp({8, 5, 3, 4.0});
	collector.record(AutomatiaPerformance::Metric::SNAPSHOT_HASH, 2'000'000);
	collector.record(AutomatiaPerformance::Metric::SNAPSHOT_HASH, 4'000'000);

	const auto summary = collector.currentSummary(2.0);
	CHECK(summary.frameCount == 2);
	CHECK(summary.frameSampleCount == 2);
	CHECK(near(summary.renderedFps, 1.0));
	CHECK(near(summary.frameAverageMilliseconds, 15.0));
	CHECK(near(summary.frameP50Milliseconds, 10.0));
	CHECK(near(summary.frameP95Milliseconds, 20.0));
	CHECK(near(summary.frameP99Milliseconds, 20.0));
	CHECK(near(summary.frameMaximumMilliseconds, 20.0));
	CHECK(summary.simulationTicks == 6);
	CHECK(near(summary.simulationTicksPerSecond, 3.0));
	CHECK(summary.catchUpCapOccurrences == 1);
	CHECK(summary.discardedFixedSteps == 3);
	CHECK(summary.discardedSimulationSteps == 3);
	CHECK(summary.maximumPendingFixedSteps == 8);
	CHECK(near(summary.maximumAccumulatorRemainderMilliseconds, 4.0));
	const auto& hashMetric = summary.metrics[static_cast<std::size_t>(AutomatiaPerformance::Metric::SNAPSHOT_HASH)];
	CHECK(hashMetric.count == 2);
	CHECK(hashMetric.totalNanoseconds == 6'000'000);
	CHECK(hashMetric.maximumNanoseconds == 4'000'000);

	AutomatiaPerformance::Collector loadingCollector;
	loadingCollector.setEnabled(true);
	loadingCollector.recordCatchUp({8, 5, 3, 4.0}, false);
	const auto loadingSummary = loadingCollector.currentSummary(1.0);
	CHECK(loadingSummary.discardedFixedSteps == 3);
	CHECK(loadingSummary.discardedSimulationSteps == 0);
}

void testBoundedFrameSamplesReportIncompletePercentiles()
{
	AutomatiaPerformance::Collector collector;
	collector.setEnabled(true);
	const auto base = AutomatiaPerformance::Collector::Clock::now();
	for (std::size_t i = 0; i < AutomatiaPerformance::Collector::FRAME_SAMPLE_CAPACITY + 1; ++i)
	{
		collector.recordFrame(16'000'000, base);
	}
	const auto summary = collector.currentSummary(10.0);
	CHECK(summary.frameCount == AutomatiaPerformance::Collector::FRAME_SAMPLE_CAPACITY + 1);
	CHECK(summary.frameSampleCount == AutomatiaPerformance::Collector::FRAME_SAMPLE_CAPACITY);
	CHECK(summary.frameCount != summary.frameSampleCount);
	CHECK(near(summary.frameP50Milliseconds, 16.0));
	CHECK(near(summary.frameP95Milliseconds, 16.0));
}

void testPresentedFrameIntervalsUseActualSwapTimes()
{
	AutomatiaPerformance::Collector collector;
	collector.setEnabled(true);
	const auto start = AutomatiaPerformance::Collector::Clock::time_point{};
	CHECK(!collector.recordPresentedFrame(start));
	std::optional<AutomatiaPerformance::Summary> finalSummary;
	for (int frame = 1; frame <= 100; ++frame)
	{
		collector.recordSimulationTicks(5);
		finalSummary = collector.recordPresentedFrame(start + std::chrono::milliseconds(frame * 100));
	}
	CHECK(finalSummary.has_value());
	if (finalSummary)
	{
		CHECK(finalSummary->frameCount == 100);
		CHECK(near(finalSummary->renderedFps, 10.0));
		CHECK(near(finalSummary->frameAverageMilliseconds, 100.0));
		CHECK(finalSummary->simulationTicks == 500);
		CHECK(near(finalSummary->simulationTicksPerSecond, 50.0));
	}
}

void testDisabledCollectorDoesNotAccumulateAndRecordsFitLoggerBudget()
{
	AutomatiaPerformance::Collector collector;
	collector.setEnabled(false);
	collector.recordFrame(18'000'000, AutomatiaPerformance::Collector::Clock::now());
	collector.recordSimulationTicks(5);
	collector.recordCatchUp({8, 5, 3, 1.0});
	collector.record(AutomatiaPerformance::Metric::EVENT_APPEND, 1'000'000);
	const auto disabled = collector.currentSummary(10.0);
	CHECK(disabled.frameCount == 0);
	CHECK(disabled.simulationTicks == 0);
	CHECK(disabled.discardedSimulationSteps == 0);

	AutomatiaPerformance::Summary populated;
	populated.frameCount = 4097;
	populated.frameSampleCount = 4096;
	populated.elapsedSeconds = 10.0;
	populated.renderedFps = 409.7;
	populated.frameAverageMilliseconds = 2.4;
	populated.frameP50Milliseconds = 2.0;
	populated.frameP95Milliseconds = 4.0;
	populated.frameP99Milliseconds = 6.0;
	populated.frameMaximumMilliseconds = 12.0;
	populated.simulationTicks = 500;
	populated.simulationTicksPerSecond = 50.0;
	populated.catchUpCapOccurrences = 2;
	populated.discardedFixedSteps = 7;
	populated.discardedSimulationSteps = 7;
	populated.maximumPendingFixedSteps = 8;
	populated.maximumAccumulatorRemainderMilliseconds = 19.0;
	for (auto& metric : populated.metrics) metric = {100, 123456, 4567};
	const auto frameRecord = AutomatiaPerformance::serializeSummary(populated);
	const auto costRecord = AutomatiaPerformance::serializeCostSummary(populated);
	CHECK(frameRecord.size() < 900);
	CHECK(costRecord.size() < 900);
	const auto parsedFrame = nlohmann::json::parse(frameRecord);
	const auto parsedCosts = nlohmann::json::parse(costRecord);
	CHECK(parsedFrame["frame_percentile_sample_complete"] == false);
	CHECK(parsedFrame["discarded_simulation_steps"] == 7);
	CHECK(parsedFrame["discarded_fixed_steps"] == 7);
	CHECK(parsedCosts["costs"].contains("snapshot_hash"));
}
} // namespace

int main()
{
	testNormalIntervalsPreserveFractionalAccumulator();
	testLongStallDropsWholeElapsedStepsAfterCapping();
	testRepeatedStallsDoNotCarryDiscardedDebtForward();
	testSimulationSpeedScaleAndMetricAggregation();
	testBoundedFrameSamplesReportIncompletePercentiles();
	testPresentedFrameIntervalsUseActualSwapTimes();
	testDisabledCollectorDoesNotAccumulateAndRecordsFitLoggerBudget();
	if (failures != 0) return EXIT_FAILURE;
	std::cout << "Performance and fixed-step timing tests passed.\n";
	return EXIT_SUCCESS;
}
