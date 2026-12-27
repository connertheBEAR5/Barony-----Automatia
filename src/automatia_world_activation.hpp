#pragma once

#include <memory>
#include <string>

struct map_t;
class TileEntityListHandler;
class VerticalNavigationGraph;
class CandidatePathRuntimeBinding;
class WorldState;
struct CandidatePathMaps;
struct CandidateGateGraphs;
namespace AutomatiaDetachedWorld
{
class CandidateMap;
class CandidateRuntimeOwner;
}
struct WorldInstanceIdentity;

// WorldState is the only publisher of this receipt. Its fields are populated
// only after the corresponding production ownership/readiness tokens have been
// checked for one synchronous candidate activation transaction. In particular,
// a locally prepared tile index alone is never sufficient for publication.
class WorldPublicationReadinessReceipt
{
public:
    WorldPublicationReadinessReceipt() = default;

private:
    friend class WorldState;
    friend class PreparedWorldActivationPlan;

    bool mapStorageAndRegistry = false;
    bool runtimeReferences = false;
    bool playerStatOwnership = false;
    bool playerOccupancy = false;
    bool pathRuntime = false;
    bool visibility = false;
    bool runtimeLights = false;
    bool rendererResources = false;
    bool rngStreams = false;
    bool tileIndex = false;
    bool ambienceToken = false;
    bool noFailAuthoritativeCommitTail = false;

    bool complete() const noexcept;
};

// Prepares the engine's entity tile index and candidate-local grounded/flying
// path-zone arrays for one detached map. Local preparation alone never claims
// that map activation is fully prepared or transaction-safe. WorldState may
// record a complete staged-candidate readiness receipt only after checking the
// other production ownership tokens and reversible precommit services. This
// scoped readiness is not final Phase 3E acceptance or proof for ordinary map
// transitions.
class PreparedWorldActivationPlan
{
public:
    PreparedWorldActivationPlan();
    ~PreparedWorldActivationPlan();
    PreparedWorldActivationPlan(PreparedWorldActivationPlan&&) noexcept;
    PreparedWorldActivationPlan& operator=(PreparedWorldActivationPlan&&) noexcept;
    PreparedWorldActivationPlan(const PreparedWorldActivationPlan&) = delete;
    PreparedWorldActivationPlan& operator=(const PreparedWorldActivationPlan&) = delete;

    bool prepareDetachedMap(map_t& candidate, const map_t& active, std::string& error);
    bool prepareDetachedCandidate(AutomatiaDetachedWorld::CandidateMap& candidate,
        const map_t& active,
        std::string& error);
    bool tileIndexReady() const noexcept;
    // Confirms that the prepared Entity tile nodes still belong to this exact
    // map payload and the same floor/tile buckets captured during preparation.
    bool tileIndexReadyFor(const map_t& candidate) const noexcept;
    bool preparePathMaps(const map_t& candidate, CandidatePathMaps& result,
        std::string& error);
    bool prepareGateGraphs(const map_t& candidate,
        const CandidatePathMaps& pathMaps, CandidateGateGraphs& result,
        std::string& error);
    // True only while this exact candidate still has a complete WorldState
    // precommit receipt. A tile index prepared in isolation is insufficient.
    bool completeForWorldPublication() const noexcept;
    void publishTileIndex(TileEntityListHandler& destination,
        const map_t& publishedMap) noexcept;

    enum class FailurePoint
    {
        None,
        HandlerAllocation,
        EntityInsertion
    };
#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
	void setFailurePoint(FailurePoint point) noexcept;
#endif

private:
    friend class WorldState;
    void recordWorldPublicationReadiness(const map_t& candidate,
        const WorldPublicationReadinessReceipt& receipt) noexcept;

    struct Impl;
    std::unique_ptr<Impl> impl;
};

// Owns a non-publishing candidate-local startup subset: a retained WorldState
// lease, the production entity tile index, vertical-navigation graph, and
// grounded/flying path-zone arrays. This does not make gameLogic() safe or claim
// full engine startup, because GateGraph publication, renderer/audio resources,
// and other legacy global services are intentionally not redirected by this scope.
class AutomatiaIsolatedStartupServices
{
public:
    AutomatiaIsolatedStartupServices();
    ~AutomatiaIsolatedStartupServices();
    AutomatiaIsolatedStartupServices(AutomatiaIsolatedStartupServices&&) noexcept;
    AutomatiaIsolatedStartupServices& operator=(AutomatiaIsolatedStartupServices&&) noexcept;
    AutomatiaIsolatedStartupServices(const AutomatiaIsolatedStartupServices&) = delete;
    AutomatiaIsolatedStartupServices& operator=(const AutomatiaIsolatedStartupServices&) = delete;

    bool initialize(WorldState& state, const map_t& candidateMap,
        const map_t& activeMap, std::string& error);
    // Publishes only the candidate's recorded global Player/Stat slot while
    // this service retains the candidate lease. teardown() restores the
    // displaced slot before releasing the candidate. This does not publish a
    // map or authorize simulation by itself.
    bool publishPlayerStatBinding(std::string& error);
    // Called only after the candidate map payload has been activated. Path-map
    // arrays and GateGraph state remain reversible until teardown.
    bool publishPathRuntime(const map_t& activeCandidate, std::string& error);
    std::unique_ptr<CandidatePathRuntimeBinding> takePathRuntimeBinding();
    bool pathRuntimePublished() const noexcept;
    void teardown() noexcept;
    bool ready() const noexcept;
    const map_t* map() const noexcept;
    const VerticalNavigationGraph* navigationGraph() const noexcept;
    const CandidatePathMaps* pathMaps() const noexcept;
    const CandidateGateGraphs* gateGraphs() const noexcept;
    const class Player* player() const noexcept;
    const class Stat* stats() const noexcept;

#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
    void setFailurePointForTesting(PreparedWorldActivationPlan::FailurePoint point) noexcept;
#endif

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
// One-shot fault injection for production candidate activation tests. These
// points run only after the real WorldState candidate publication stages below.
enum class CandidateRuntimeActivationFailurePointForTesting
{
    None,
    AfterCandidateRegistration,
    AfterPathRuntimeStaging
};

struct CandidateRuntimeActivationFailureEvidenceForTesting
{
    bool injected = false;
    CandidateRuntimeActivationFailurePointForTesting point =
        CandidateRuntimeActivationFailurePointForTesting::None;
    bool candidateValid = false;
    bool candidateOwned = false;
    bool candidateRegistered = false;
    bool candidatePathRuntimeAvailable = false;
    std::string candidateValidationError;
};

void setCandidateRuntimeActivationFailurePointForTesting(
    CandidateRuntimeActivationFailurePointForTesting point) noexcept;
CandidateRuntimeActivationFailureEvidenceForTesting
getCandidateRuntimeActivationFailureEvidenceForTesting() noexcept;
#endif

// Carries a reconstructed, move-only native candidate through the same
// production startup services and WorldState activation transaction used by
// the game restore path. Existing same-key bootstrap state is rekeyed intact
// before candidate registration and restored if any preparation/publication
// stage fails.
bool activateCandidateRuntime(
    WorldState& state,
    AutomatiaDetachedWorld::CandidateRuntimeOwner& candidateOwner,
    WorldInstanceIdentity identity,
    const map_t& activeMap,
    std::string& error);
