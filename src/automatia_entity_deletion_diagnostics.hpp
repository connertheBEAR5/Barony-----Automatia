/*-------------------------------------------------------------------------------

    BARONY AUTOMATIA
    File: automatia_entity_deletion_diagnostics.hpp
    Desc: Bounded, pointer-free snapshots of deferred entity deletion lifecycle.

-------------------------------------------------------------------------------*/

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace AutomatiaDeletionDiagnostics
{
enum class Phase : std::uint8_t
{
    Unclassified,
    PersistentReset,
    WorldStateClear,
    MapTransition,
    CapsuleBootstrap,
    NormalMapBootstrap,
    Simulation,
    DetachedRestore,
    Shutdown,
    Count
};

enum class Operation : std::uint8_t
{
    ProcessInitialization,
    PersistentWorldReset,
    WorldStateClear,
    MapTransition,
    CapsuleBootstrap,
    NormalMapBootstrap,
    EntitySimulation,
    DetachedMapRestore,
    DetachedStorageTeardown,
    Shutdown,
    Count
};

enum class Owner : std::uint8_t
{
    Other,
    MapEntities,
    MapCreatures,
    MapWorldUI,
    Count
};

class PhaseGuard
{
public:
    explicit PhaseGuard(Phase phase);
    ~PhaseGuard();
    PhaseGuard(const PhaseGuard&) = delete;
    PhaseGuard& operator=(const PhaseGuard&) = delete;

private:
    Phase previous_;
    Operation previousOperation_;
};

class OwnerGuard
{
public:
    explicit OwnerGuard(Owner owner);
    ~OwnerGuard();
    OwnerGuard(const OwnerGuard&) = delete;
    OwnerGuard& operator=(const OwnerGuard&) = delete;

private:
    Owner previous_;
};

constexpr std::size_t MAX_SAMPLES = 16;
constexpr std::size_t MAX_BOUNDARIES = 16;
constexpr std::size_t MAX_REPORTS = 12;
constexpr std::size_t MAX_CALLSITE_FRAMES = 6;
constexpr std::size_t MAX_CALLSITE_GROUPS = 16;
constexpr std::size_t MAX_STARTUP_CALLSITE_CAPTURES = 4096;
constexpr std::size_t MAX_LOG_RECORD_BYTES = 900;

using LogFunction = void (*)(const char*, ...);

struct EntitySnapshot
{
    std::uint32_t uid = 0;
    std::uint32_t sprite = 0;
    std::uint64_t persistentId = 0;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    std::size_t queuedBefore = 0;
    std::size_t queuedAfter = 0;
    Phase phase = Phase::Unclassified;
    Operation operation = Operation::ProcessInitialization;
    Owner owner = Owner::Other;
    std::array<char, 96> mapIdentity{};
    std::array<std::uintptr_t, MAX_CALLSITE_FRAMES> callsiteFrames{};
    std::size_t callsiteFrameCount = 0;
    bool becameNonempty = false;
    bool loading = false;
    bool referencedByPlayer = false;
};

struct CallsiteFingerprint
{
    std::array<std::uintptr_t, MAX_CALLSITE_FRAMES> frames{};
    std::size_t frameCount = 0;
    Phase phase = Phase::Unclassified;
    Operation operation = Operation::ProcessInitialization;
    std::uint64_t occurrences = 0;
};

struct QueueBoundary
{
    std::size_t before = 0;
    std::size_t after = 0;
    Phase phase = Phase::Unclassified;
    Operation operation = Operation::ProcessInitialization;
};

struct Snapshot
{
    std::uint64_t totalQueued = 0;
    std::uint64_t totalDrained = 0;
    std::uint64_t emptyToNonemptyTransitions = 0;
    std::array<std::uint64_t, static_cast<std::size_t>(Phase::Count)> queuedByPhase{};
    std::array<std::uint64_t, static_cast<std::size_t>(Phase::Count)> drainedByPhase{};
    std::array<std::uint64_t, static_cast<std::size_t>(Operation::Count)> queuedByOperation{};
    std::array<std::uint64_t, static_cast<std::size_t>(Operation::Count)> drainedByOperation{};
    std::array<std::array<std::uint64_t, static_cast<std::size_t>(Owner::Count)>,
        static_cast<std::size_t>(Phase::Count)> queuedByPhaseAndOwner{};
    std::array<EntitySnapshot, MAX_SAMPLES> samples{};
    std::array<CallsiteFingerprint, MAX_CALLSITE_GROUPS> startupCallsites{};
    std::array<QueueBoundary, MAX_BOUNDARIES> boundaries{};
    EntitySnapshot firstTransition{};
    std::size_t sampleCount = 0;
    std::size_t startupCallsiteCount = 0;
    std::uint64_t startupCallsiteCaptures = 0;
    std::uint64_t startupCallsiteCaptureOverflow = 0;
    std::uint64_t startupCallsiteNoImageFrames = 0;
    std::uint64_t startupCallsiteOverflow = 0;
    std::size_t boundaryCount = 0;
    std::uint64_t sampleOverflow = 0;
    std::uint64_t boundaryOverflow = 0;
    std::size_t reports = 0;
    bool hasFirstTransition = false;
};

Phase currentPhase();
Phase setPhase(Phase phase);
Operation currentOperation();
Operation setOperation(Operation operation);
Owner currentOwner();
Owner setOwner(Owner owner);
std::array<char, 96> currentMapIdentity();
void setMapIdentity(const char* identity);
void recordQueued(const EntitySnapshot& entity);
void captureStartupCallsite(EntitySnapshot& entity);
void recordDrained(std::size_t count, Operation operation, std::size_t before, std::size_t after);
void recordBoundary(Operation operation, std::size_t before, std::size_t after);
Snapshot snapshot();
bool claimReport();
bool emitReport(const char* boundary, std::size_t queuedCount, LogFunction logger);
const char* phaseName(Phase phase);
const char* operationName(Operation operation);
const char* ownerName(Owner owner);
}
