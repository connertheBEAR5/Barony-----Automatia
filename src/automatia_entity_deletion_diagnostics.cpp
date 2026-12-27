#include "automatia_entity_deletion_diagnostics.hpp"

#include <algorithm>
#include <cstring>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <execinfo.h>
#endif

namespace
{
struct DiagnosticsState
{
    std::mutex mutex;
    AutomatiaDeletionDiagnostics::Phase phase =
        AutomatiaDeletionDiagnostics::Phase::Unclassified;
    AutomatiaDeletionDiagnostics::Snapshot snapshot;
};

DiagnosticsState& diagnosticsState()
{
    // Function-local construction guarantees the recorder is ready before the
    // first Entity destructor can call it, regardless of translation-unit
    // initialization order.
    static DiagnosticsState state;
    return state;
}

thread_local AutomatiaDeletionDiagnostics::Owner diagnosticsOwner =
    AutomatiaDeletionDiagnostics::Owner::Other;
thread_local AutomatiaDeletionDiagnostics::Operation diagnosticsOperation =
    AutomatiaDeletionDiagnostics::Operation::ProcessInitialization;
thread_local std::array<char, 96> diagnosticsMapIdentity{};

AutomatiaDeletionDiagnostics::Operation operationForPhase(
    const AutomatiaDeletionDiagnostics::Phase phase)
{
    using namespace AutomatiaDeletionDiagnostics;
    switch (phase)
    {
    case Phase::PersistentReset: return Operation::PersistentWorldReset;
    case Phase::WorldStateClear: return Operation::WorldStateClear;
    case Phase::MapTransition: return Operation::MapTransition;
    case Phase::CapsuleBootstrap: return Operation::CapsuleBootstrap;
    case Phase::NormalMapBootstrap: return Operation::NormalMapBootstrap;
    case Phase::Simulation: return Operation::EntitySimulation;
    case Phase::DetachedRestore: return Operation::DetachedMapRestore;
    case Phase::Shutdown: return Operation::Shutdown;
    case Phase::Unclassified:
    case Phase::Count:
    default: return Operation::ProcessInitialization;
    }
}
}

namespace AutomatiaDeletionDiagnostics
{
PhaseGuard::PhaseGuard(const Phase phase)
    : previous_(setPhase(phase))
    , previousOperation_(setOperation(operationForPhase(phase)))
{
}

PhaseGuard::~PhaseGuard()
{
    setPhase(previous_);
    setOperation(previousOperation_);
}

Phase currentPhase()
{
    DiagnosticsState& state = diagnosticsState();
    std::lock_guard<std::mutex> lock(state.mutex);
    return state.phase;
}

Phase setPhase(const Phase phase)
{
    DiagnosticsState& state = diagnosticsState();
    std::lock_guard<std::mutex> lock(state.mutex);
    const Phase previous = state.phase;
    state.phase = phase;
    return previous;
}

Operation currentOperation()
{
    return diagnosticsOperation;
}

Operation setOperation(const Operation operation)
{
    const Operation previous = diagnosticsOperation;
    diagnosticsOperation = operation;
    return previous;
}

OwnerGuard::OwnerGuard(const Owner owner)
    : previous_(setOwner(owner))
{
}

OwnerGuard::~OwnerGuard()
{
    setOwner(previous_);
}

Owner currentOwner()
{
    return diagnosticsOwner;
}

Owner setOwner(const Owner owner)
{
    const Owner previous = diagnosticsOwner;
    diagnosticsOwner = owner;
    return previous;
}

std::array<char, 96> currentMapIdentity()
{
    return diagnosticsMapIdentity;
}

void setMapIdentity(const char* identity)
{
    diagnosticsMapIdentity.fill('\0');
    if (identity)
    {
        const std::size_t length = std::min(
            std::strlen(identity), diagnosticsMapIdentity.size() - 1);
        std::memcpy(diagnosticsMapIdentity.data(), identity, length);
    }
}

void captureStartupCallsite(EntitySnapshot& entity)
{
    if (entity.operation != Operation::ProcessInitialization)
    {
        return;
    }
    DiagnosticsState& state = diagnosticsState();
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        if (state.snapshot.startupCallsiteCaptures
            >= MAX_STARTUP_CALLSITE_CAPTURES)
        {
            ++state.snapshot.startupCallsiteCaptureOverflow;
            return;
        }
        ++state.snapshot.startupCallsiteCaptures;
    }

    std::array<std::uintptr_t, MAX_CALLSITE_FRAMES> frames{};
    std::size_t frameCount = 0;
#if defined(_WIN32)
    void* addresses[MAX_CALLSITE_FRAMES * 4]{};
    const USHORT captured = CaptureStackBackTrace(
        3, static_cast<DWORD>(MAX_CALLSITE_FRAMES * 4), addresses, nullptr);
    const auto moduleBase = reinterpret_cast<std::uintptr_t>(
        GetModuleHandleW(nullptr));
    for (USHORT index = 0;
        index < captured && frameCount < MAX_CALLSITE_FRAMES;
        ++index)
    {
        MEMORY_BASIC_INFORMATION memoryInfo{};
        if (!moduleBase
            || !VirtualQuery(addresses[index], &memoryInfo, sizeof(memoryInfo))
            || memoryInfo.AllocationBase != reinterpret_cast<void*>(moduleBase))
        {
            continue;
        }
        const auto address = reinterpret_cast<std::uintptr_t>(addresses[index]);
        if (address >= moduleBase)
        {
            frames[frameCount++] = address - moduleBase;
        }
    }
#elif defined(__linux__)
    void* addresses[MAX_CALLSITE_FRAMES + 2]{};
    const int captured = backtrace(addresses,
        static_cast<int>(MAX_CALLSITE_FRAMES + 2));
    for (int index = 2; index < captured && frameCount < MAX_CALLSITE_FRAMES; ++index)
    {
        frames[frameCount++] = reinterpret_cast<std::uintptr_t>(addresses[index]);
    }
#endif
    entity.callsiteFrames = frames;
    entity.callsiteFrameCount = frameCount;
    if (!frameCount)
    {
        DiagnosticsState& state = diagnosticsState();
        std::lock_guard<std::mutex> lock(state.mutex);
        ++state.snapshot.startupCallsiteNoImageFrames;
    }
}

void recordQueued(const EntitySnapshot& entity)
{
    DiagnosticsState& state = diagnosticsState();
    std::lock_guard<std::mutex> lock(state.mutex);
    Snapshot& current = state.snapshot;
    const std::size_t phaseIndex = static_cast<std::size_t>(entity.phase);
    const std::size_t operationIndex = static_cast<std::size_t>(entity.operation);
    const std::size_t ownerIndex = static_cast<std::size_t>(entity.owner);
    ++current.totalQueued;
    ++current.queuedByPhase[phaseIndex];
    ++current.queuedByOperation[operationIndex];
    ++current.queuedByPhaseAndOwner[phaseIndex][ownerIndex];
    if (entity.becameNonempty)
    {
        ++current.emptyToNonemptyTransitions;
        if (!current.hasFirstTransition)
        {
            current.firstTransition = entity;
            current.hasFirstTransition = true;
        }
    }
    if (current.sampleCount < current.samples.size())
    {
        current.samples[current.sampleCount++] = entity;
    }
    else
    {
        ++current.sampleOverflow;
    }
    if (entity.callsiteFrameCount)
    {
        auto sameFingerprint = [&entity](const CallsiteFingerprint& candidate)
        {
            return candidate.frameCount == entity.callsiteFrameCount
                && candidate.phase == entity.phase
                && candidate.operation == entity.operation
                && std::equal(candidate.frames.begin(),
                    candidate.frames.begin() + candidate.frameCount,
                    entity.callsiteFrames.begin());
        };
        auto fingerprint = std::find_if(current.startupCallsites.begin(),
            current.startupCallsites.begin() + current.startupCallsiteCount,
            sameFingerprint);
        if (fingerprint != current.startupCallsites.begin()
            + current.startupCallsiteCount)
        {
            ++fingerprint->occurrences;
        }
        else if (current.startupCallsiteCount < current.startupCallsites.size())
        {
            CallsiteFingerprint& added =
                current.startupCallsites[current.startupCallsiteCount++];
            added.frames = entity.callsiteFrames;
            added.frameCount = entity.callsiteFrameCount;
            added.phase = entity.phase;
            added.operation = entity.operation;
            added.occurrences = 1;
        }
        else
        {
            ++current.startupCallsiteOverflow;
        }
    }
}

void recordDrained(
    const std::size_t count,
    const Operation operation,
    const std::size_t before,
    const std::size_t after)
{
    DiagnosticsState& state = diagnosticsState();
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        const std::size_t phaseIndex = static_cast<std::size_t>(state.phase);
        const std::size_t operationIndex = static_cast<std::size_t>(operation);
        state.snapshot.totalDrained += count;
        state.snapshot.drainedByPhase[phaseIndex] += count;
        state.snapshot.drainedByOperation[operationIndex] += count;
    }
    recordBoundary(operation, before, after);
}

void recordBoundary(
    const Operation operation,
    const std::size_t before,
    const std::size_t after)
{
    DiagnosticsState& state = diagnosticsState();
    std::lock_guard<std::mutex> lock(state.mutex);
    Snapshot& current = state.snapshot;
    if (current.boundaryCount < current.boundaries.size())
    {
        QueueBoundary& boundary = current.boundaries[current.boundaryCount++];
        boundary.before = before;
        boundary.after = after;
        boundary.phase = state.phase;
        boundary.operation = operation;
    }
    else
    {
        ++current.boundaryOverflow;
    }
}

Snapshot snapshot()
{
    DiagnosticsState& state = diagnosticsState();
    std::lock_guard<std::mutex> lock(state.mutex);
    return state.snapshot;
}

bool claimReport()
{
    DiagnosticsState& state = diagnosticsState();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.snapshot.reports >= MAX_REPORTS)
    {
        return false;
    }
    ++state.snapshot.reports;
    return true;
}

bool emitReport(
    const char* boundary,
    const std::size_t queuedCount,
    const LogFunction logger)
{
    if (!logger || !claimReport())
    {
        return false;
    }
    const Snapshot current = snapshot();
    const std::size_t reportId = current.reports;
    const bool fingerprintComplete = !current.startupCallsiteCaptureOverflow
        && !current.startupCallsiteNoImageFrames
        && !current.startupCallsiteOverflow;
    const bool sampleComplete = !current.sampleOverflow && !current.boundaryOverflow;
    auto safeLabel = [](const char* text, const std::size_t limit)
    {
        std::string result;
        if (!text)
        {
            return std::string("unknown");
        }
        for (std::size_t index = 0; text[index] && index < limit; ++index)
        {
            const unsigned char ch = static_cast<unsigned char>(text[index]);
            result.push_back(ch >= 0x20 && ch <= 0x7e ? static_cast<char>(ch) : '_');
        }
        return result.empty() ? std::string("unknown") : result;
    };
    const std::string safeBoundary = safeLabel(boundary, 80);
    std::vector<std::string> records;
    records.reserve(4 + current.boundaryCount + current.sampleCount
        + current.startupCallsiteCount + current.queuedByOperation.size()
        + current.queuedByPhase.size());
    auto add = [&records](std::ostringstream& line)
    {
        records.push_back(line.str());
    };

    {
        std::ostringstream line;
        line << "[Entity Deletion Report] boundary=" << safeBoundary
            << " phase=" << phaseName(currentPhase()) << " pending=" << queuedCount
            << " total_queued=" << current.totalQueued
            << " total_drained=" << current.totalDrained
            << " empty_to_nonempty=" << current.emptyToNonemptyTransitions
            << " samples=" << current.sampleCount
            << " sample_overflow=" << current.sampleOverflow
            << " samples_complete=" << (sampleComplete ? 1 : 0)
            << " boundaries=" << current.boundaryCount
            << " boundary_overflow=" << current.boundaryOverflow
            << " boundaries_complete=" << (current.boundaryOverflow ? 0 : 1)
            << " callsite_captures=" << current.startupCallsiteCaptures
            << " callsite_capture_overflow=" << current.startupCallsiteCaptureOverflow
            << " callsite_groups=" << current.startupCallsiteCount
            << " callsite_group_overflow=" << current.startupCallsiteOverflow
            << " callsite_no_image_frames=" << current.startupCallsiteNoImageFrames
            << " fingerprint_capture_complete=" << (fingerprintComplete ? 1 : 0);
        add(line);
    }
    for (std::size_t operation = 0; operation < current.queuedByOperation.size(); ++operation)
    {
        if (current.queuedByOperation[operation] || current.drainedByOperation[operation])
        {
            std::ostringstream line;
            line << "[Entity Deletion Operation] operation="
                << operationName(static_cast<Operation>(operation))
                << " queued=" << current.queuedByOperation[operation]
                << " drained=" << current.drainedByOperation[operation];
            add(line);
        }
    }
    for (std::size_t phase = 0; phase < current.queuedByPhase.size(); ++phase)
    {
        if (!current.queuedByPhase[phase] && !current.drainedByPhase[phase])
        {
            continue;
        }
        std::ostringstream line;
        line << "[Entity Deletion Phase] phase=" << phaseName(static_cast<Phase>(phase))
            << " queued=" << current.queuedByPhase[phase]
            << " drained=" << current.drainedByPhase[phase];
        for (std::size_t owner = 0;
            owner < current.queuedByPhaseAndOwner[phase].size(); ++owner)
        {
            const std::uint64_t owned = current.queuedByPhaseAndOwner[phase][owner];
            if (owned)
            {
                line << ' ' << ownerName(static_cast<Owner>(owner)) << '=' << owned;
            }
        }
        add(line);
    }
    for (std::size_t index = 0; index < current.boundaryCount; ++index)
    {
        const QueueBoundary& item = current.boundaries[index];
        std::ostringstream line;
        line << "[Entity Deletion Boundary] operation=" << operationName(item.operation)
            << " phase=" << phaseName(item.phase) << " before=" << item.before
            << " after=" << item.after << " survivors=" << item.after;
        add(line);
    }
    for (std::size_t index = 0; index < current.sampleCount; ++index)
    {
        const EntitySnapshot& item = current.samples[index];
        std::ostringstream line;
        line << "[Entity Deletion Sample] producer=Entity::~Entity"
            << " operation=" << operationName(item.operation)
            << " phase=" << phaseName(item.phase)
            << " owner=" << ownerName(item.owner)
            << " map=" << safeLabel(item.mapIdentity.data(), item.mapIdentity.size() - 1)
            << " uid=" << item.uid << " sprite=" << item.sprite
            << " persistent_id=" << item.persistentId
            << " queue_before=" << item.queuedBefore
            << " queue_after=" << item.queuedAfter
            << " first_empty_transition=" << (item.becameNonempty ? 1 : 0)
            << " loading=" << (item.loading ? 1 : 0)
            << " player_reference=" << (item.referencedByPlayer ? 1 : 0);
        add(line);
    }
    if (current.startupCallsiteCaptures || current.startupCallsiteCaptureOverflow
        || current.startupCallsiteNoImageFrames || current.startupCallsiteOverflow)
    {
        std::ostringstream line;
        line << "[Entity Deletion Callsite Summary] captures="
            << current.startupCallsiteCaptures
            << " distinct=" << current.startupCallsiteCount
            << " ungrouped_fingerprints=" << current.startupCallsiteOverflow
            << " captures_without_image_frames=" << current.startupCallsiteNoImageFrames
            << " skipped_after_capture_cap=" << current.startupCallsiteCaptureOverflow
            << " sample_overflow=" << current.sampleOverflow
            << " sample_incomplete=" << (fingerprintComplete ? 0 : 1);
        add(line);
        for (std::size_t group = 0; group < current.startupCallsiteCount; ++group)
        {
            const CallsiteFingerprint& fingerprint = current.startupCallsites[group];
            std::ostringstream line;
            line << "[Entity Deletion Callsite] occurrences=" << fingerprint.occurrences
                << " phase=" << phaseName(fingerprint.phase)
                << " operation=" << operationName(fingerprint.operation);
#if defined(_WIN32)
            line << " module=main-executable address_kind=rva offsets=";
#elif defined(__linux__)
            line << " module=unresolved address_kind=absolute offsets=";
#else
            line << " module=unresolved address_kind=unknown offsets=";
#endif
            for (std::size_t frame = 0; frame < fingerprint.frameCount; ++frame)
            {
                if (frame)
                {
                    line << ',';
                }
                line << "0x" << std::hex << fingerprint.frames[frame] << std::dec;
            }
            add(line);
        }
    }
    if (current.hasFirstTransition)
    {
        const EntitySnapshot& item = current.firstTransition;
        std::ostringstream line;
        line << "[Entity Deletion First Queue Transition] from=empty to=nonempty"
            << " operation=" << operationName(item.operation)
            << " phase=" << phaseName(item.phase)
            << " owner=" << ownerName(item.owner)
            << " map=" << safeLabel(item.mapIdentity.data(), item.mapIdentity.size() - 1)
            << " uid=" << item.uid << " sprite=" << item.sprite
            << " persistent_id=" << item.persistentId
            << " queue_before=" << item.queuedBefore
            << " queue_after=" << item.queuedAfter << " callsite_offsets=";
        if (!item.callsiteFrameCount)
        {
            line << "unavailable";
        }
        for (std::size_t frame = 0; frame < item.callsiteFrameCount; ++frame)
        {
            if (frame)
            {
                line << ',';
            }
            line << "0x" << std::hex << item.callsiteFrames[frame] << std::dec;
        }
        add(line);
    }

    bool recordsComplete = true;
    for (const std::string& record : records)
    {
        if (record.size() > MAX_LOG_RECORD_BYTES)
        {
            recordsComplete = false;
            break;
        }
    }
    if (!recordsComplete)
    {
        logger("%s", "[Entity Deletion Report] records_complete=0 reason=record-limit");
        return false;
    }
    std::vector<std::string> framedRecords;
    framedRecords.reserve(records.size());
    for (std::size_t index = 0; index < records.size(); ++index)
    {
        std::ostringstream framed;
        framed << records[index] << " report=" << reportId
            << " record=" << (index + 1) << '/' << records.size()
            << " records_complete=1 fingerprint_capture_complete="
            << (fingerprintComplete ? 1 : 0);
        if (framed.str().size() > MAX_LOG_RECORD_BYTES)
        {
            logger("%s", "[Entity Deletion Report] records_complete=0 reason=frame-limit");
            return false;
        }
        framedRecords.push_back(framed.str());
    }
    for (const std::string& record : framedRecords)
    {
        logger("%s", record.c_str());
    }
    return true;
}

const char* phaseName(const Phase phase)
{
    switch (phase)
    {
    case Phase::PersistentReset: return "persistent-reset";
    case Phase::WorldStateClear: return "world-state-clear";
    case Phase::MapTransition: return "map-transition";
    case Phase::CapsuleBootstrap: return "capsule-bootstrap";
    case Phase::NormalMapBootstrap: return "normal-map-bootstrap";
    case Phase::Simulation: return "simulation";
    case Phase::DetachedRestore: return "detached-restore";
    case Phase::Shutdown: return "shutdown";
    case Phase::Unclassified:
    case Phase::Count:
    default: return "unclassified";
    }
}

const char* operationName(const Operation operation)
{
    switch (operation)
    {
    case Operation::ProcessInitialization: return "process-initialization";
    case Operation::PersistentWorldReset: return "persistent-world-reset";
    case Operation::WorldStateClear: return "world-state-clear";
    case Operation::MapTransition: return "map-transition";
    case Operation::CapsuleBootstrap: return "capsule-bootstrap";
    case Operation::NormalMapBootstrap: return "normal-map-bootstrap";
    case Operation::EntitySimulation: return "entity-simulation";
    case Operation::DetachedMapRestore: return "detached-map-restore";
    case Operation::DetachedStorageTeardown: return "detached-storage-teardown";
    case Operation::Shutdown: return "shutdown";
    case Operation::Count:
    default: return "unknown";
    }
}

const char* ownerName(const Owner owner)
{
    switch (owner)
    {
    case Owner::MapEntities: return "map-entities";
    case Owner::MapCreatures: return "map-creatures";
    case Owner::MapWorldUI: return "map-world-ui";
    case Owner::Other:
    case Owner::Count:
    default: return "other";
    }
}
}
