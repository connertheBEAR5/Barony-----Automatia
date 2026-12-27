#include "automatia_restore_lifecycle.hpp"
#include "../src/automatia_ui.hpp"
#include "../src/sam/framework/nlohmann/json.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>

namespace
{
bool expect(bool condition, const char* expression)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << expression << '\n';
    }
    return condition;
}

#define EXPECT(expression) do { if (!expect((expression), #expression)) return false; } while (false)

std::string readSource(const char* relative)
{
    std::ifstream input(std::filesystem::path(BARONY_SOURCE_DIR) / relative);
    std::ostringstream text;
    text << input.rdbuf();
    return input ? text.str() : std::string{};
}

std::string section(
    const std::string& source,
    const std::string& begin,
    const std::string& end
)
{
    const std::size_t first = source.find(begin);
    if (first == std::string::npos)
    {
        return {};
    }
    const std::size_t last = source.find(end, first + begin.size());
    if (last == std::string::npos)
    {
        return {};
    }
    return source.substr(first, last - first);
}

bool contains(const std::string& text, const std::string& token)
{
    return text.find(token) != std::string::npos;
}

bool testDeletionBatchAccounting()
{
    std::size_t batch = 99;
    EXPECT(AutomatiaRestore::bootstrapDeletionBatchSize(0, 3, batch));
    EXPECT(batch == 3);
    EXPECT(AutomatiaRestore::bootstrapDeletionBatchSize(2, 5, batch));
    EXPECT(batch == 3);
    EXPECT(AutomatiaRestore::bootstrapDeletionBatchSize(5, 5, batch));
    EXPECT(batch == 0);
    EXPECT(!AutomatiaRestore::bootstrapDeletionBatchSize(5, 4, batch));
    EXPECT(batch == 0);
    return true;
}

bool testSerializedVelocityValidation()
{
    using Status = AutomatiaRestore::SerializedVelocityStatus;
    const nlohmann::json valid = {0.0, 0.0, 0.0};
    EXPECT(AutomatiaRestore::validateSerializedVelocity(true, valid) == Status::Valid);
    EXPECT(AutomatiaRestore::validateSerializedVelocity(false, valid) == Status::Missing);
    EXPECT(AutomatiaRestore::validateSerializedVelocity(
        true, nlohmann::json::array({0.0, 0.0})) == Status::InvalidShape);
    EXPECT(AutomatiaRestore::validateSerializedVelocity(
        true, nlohmann::json::array({0.0, "bad", 0.0})) == Status::InvalidComponent);
    EXPECT(AutomatiaRestore::validateSerializedVelocity(
        true, nlohmann::json::array({0.0,
            std::numeric_limits<double>::infinity(), 0.0}))
        == Status::InvalidComponent);
    return true;
}

bool testCanonicalCategoryHashValidation()
{
    nlohmann::json expected = nlohmann::json::object();
    const char* const baseCategories[] = {
        "PLAYER", "WORLD", "ENTITIES", "INVENTORY",
        "PLAYABLE_Z", "RNG", "MAP", "GAMEPLAY_TIMERS"
    };
    for (const char* category : baseCategories)
    {
        expected[category] = std::string("captured-") + category;
    }

    nlohmann::json actual = expected;
    std::string error = "stale error";
    EXPECT(AutomatiaRestore::validateCanonicalCategoryHashes(
        expected, actual, 1, error));
    EXPECT(error.empty());

    expected["PLAYER_RUNTIME"] = "captured-player-runtime";
    actual = expected;
    error = "stale error";
    EXPECT(AutomatiaRestore::validateCanonicalCategoryHashes(
        expected, actual, 2, error));
    EXPECT(error.empty());

    actual.erase("PLAYER_RUNTIME");
    EXPECT(!AutomatiaRestore::validateCanonicalCategoryHashes(
        expected, actual, 2, error));
    EXPECT(error.find("PLAYER_RUNTIME") != std::string::npos);

    actual = expected;
    actual["WORLD"] = "different-world-hash";
    EXPECT(!AutomatiaRestore::validateCanonicalCategoryHashes(
        expected, actual, 2, error));
    EXPECT(error.find("WORLD") != std::string::npos);

    actual = expected;
    actual.erase("INVENTORY");
    EXPECT(!AutomatiaRestore::validateCanonicalCategoryHashes(
        expected, actual, 2, error));
    EXPECT(error.find("INVENTORY") != std::string::npos);

    EXPECT(!AutomatiaRestore::validateCanonicalCategoryHashes(
        expected, expected, 0, error));
    EXPECT(error.find("version") != std::string::npos);
    return true;
}

bool testBootstrapQuiescentOrderingAndScopedCleanup()
{
    const std::string game = readSource("src/game.cpp");
    const std::string menu = readSource("src/menu.cpp");
    const std::string restore = section(
        game,
        "bool restoreAutomatiaSavedPlayerInstances()",
        "bool prepareAutomatiaLateJoinPlayer("
    );
    EXPECT(!game.empty() && !menu.empty() && !restore.empty());

    const std::size_t reset = menu.find("resetPersistentWorldSession();");
    const std::size_t begin = menu.find("beginAutomatiaBugCapsuleBootstrapMapSetup();", reset);
    const std::size_t mapLoad = menu.find("physfsLoadMapFile(currentlevel", begin);
    EXPECT(reset != std::string::npos && begin != std::string::npos && mapLoad != std::string::npos);
    EXPECT(reset < begin && begin < mapLoad);

    const std::size_t spawnMask = menu.find("bool savedPlayerSpawnMask[MAXPLAYERS] = {};");
    const std::size_t assign = menu.find("assignActions(", spawnMask);
    const std::size_t mechanisms = menu.find("applyPersistentMechanismStates();", assign);
    const std::size_t paths = menu.find("generatePathMaps();", mechanisms);
    const std::size_t restoreCall = menu.find("restoreAutomatiaSavedPlayerInstances();", paths);
    EXPECT(spawnMask != std::string::npos && assign != std::string::npos);
    EXPECT(mechanisms != std::string::npos && paths != std::string::npos);
    EXPECT(restoreCall != std::string::npos);
    EXPECT(assign < mechanisms && mechanisms < paths && paths < restoreCall);

    const std::size_t activeCheck = restore.find("if (automatiaBugCapsuleRestoreActive)");
    const std::size_t baselineCheck = restore.find("bootstrapDeletionBaselineValid", activeCheck);
    const std::size_t batchPolicy = restore.find("bootstrapDeletionBatchSize(", baselineCheck);
    const std::size_t suffixRemoval = restore.find("for (std::size_t i = 0; i < bootstrapDeletionCount; ++i)", batchPolicy);
    const std::size_t nullMarker = restore.find("entitiesdeleted.last->element = nullptr;", suffixRemoval);
    const std::size_t removeNode = restore.find("list_RemoveNode(entitiesdeleted.last);", nullMarker);
    EXPECT(activeCheck != std::string::npos && baselineCheck != std::string::npos);
    EXPECT(batchPolicy != std::string::npos && suffixRemoval != std::string::npos);
    EXPECT(nullMarker != std::string::npos && removeNode != std::string::npos);
    EXPECT(restore.find("list_FreeAll(&entitiesdeleted)") == std::string::npos);
    EXPECT(contains(restore, "preserving all pending deletion markers"));
    return true;
}

bool testDetachedMapGuardRemainsStrict()
{
    const std::string world = readSource("src/world_state.cpp");
    const std::string load = section(
        world,
        "bool WorldState::loadDetachedMap(",
        "bool WorldState::loadDetachedGeneratedLevel("
    );
    EXPECT(!load.empty());
    EXPECT(contains(load, "|| entitiesdeleted.first"));
    EXPECT(contains(load, "entity deletion is pending"));
    EXPECT(contains(load, "existingInstance && !restoringUnloadedInstance"));
    return true;
}

bool testRestoredPlayerEntityValidation()
{
    const std::string game = readSource("src/game.cpp");
    const std::string world = readSource("src/world_state.cpp");
    const std::string validation = section(
        game,
        "bool automatiaValidateRestoredBugCapsule(std::string& error)",
        "AutomatiaEvidence::InventoryState automatiaEvidenceItemState("
    );
    const std::string finish = section(
        game,
        "bool automatiaFinishBugCapsuleRestore(std::string& error)",
        "bool automatiaArmBugCapsuleCheckpoint("
    );
    const std::string activate = section(
        world,
        "bool WorldState::activate(",
        "const MapInstance* WorldState::activeInstance() const"
    );
    EXPECT(!validation.empty() && !finish.empty() && !activate.empty());
    EXPECT(contains(activate, "AutomatiaWorldStateStorage::playerEntityForActivation"));
    EXPECT(contains(activate, "preparedPlayerBindings"));
    EXPECT(contains(activate, "mapListContainsEntityPointer(destinationStorage->entities, entity)"));
    EXPECT(contains(activate, "players[playerIndex]->entity ="));
    EXPECT(contains(validation, "!players[clientnum] || !players[clientnum]->entity"));
    EXPECT(contains(validation, "std::isfinite(players[clientnum]->entity->x)"));
    EXPECT(contains(validation, "std::isfinite(players[clientnum]->entity->y)"));
    EXPECT(contains(validation, "std::isfinite(players[clientnum]->entity->z)"));
    EXPECT(contains(validation, "playableFloor"));
    EXPECT(contains(validation, "structuralMapLayer()"));
    EXPECT(contains(validation, "AutomatiaEvidence::hashSnapshot"));
    EXPECT(contains(validation, "AutomatiaEvidence::hashToHex"));
    EXPECT(contains(validation,
        "AutomatiaRestore::validateCanonicalCategoryHashes"));
    const std::size_t itemUidCursorRestore = finish.find(
        "itemuids = restoredItemUidCursor");
    const std::size_t canonicalRestoreValidation = finish.find(
        "automatiaValidateRestoredBugCapsule(error)");
    EXPECT(itemUidCursorRestore != std::string::npos
        && canonicalRestoreValidation != std::string::npos
        && itemUidCursorRestore < canonicalRestoreValidation);
    EXPECT(contains(finish, "capsule serialized player velocity"));
    EXPECT(contains(finish, "restored Player object is missing"));
    EXPECT(contains(finish, "restored Player map association"));
    EXPECT(contains(finish, "saved capsule map has no registered entity"));
    EXPECT(contains(finish, "ownsEntityPointer"));
    EXPECT(contains(finish, "worldState.activate(expectedPlayerMap)"));
    EXPECT(contains(finish, "failed to reactivate the saved capsule player map"));
    EXPECT(contains(finish, "registered capsule player entity is not present"));
    return true;
}

bool testAdditionalPlayerHashValidationUsesDeclaredVersion()
{
    const std::string detached = readSource("src/automatia_detached_world.cpp");
    const std::string projection = section(
        detached,
        "bool restoreAdditionalPlayerProjection(",
        "bool capturePlayerRuntimeProjection("
    );
    EXPECT(!projection.empty());
    EXPECT(contains(projection,
        "AutomatiaEvidence::hashSnapshot(snapshot, hashVersion)"));
    EXPECT(contains(projection,
        "hashVersion < 2\n            && !slotCanonicalHashes.contains(category)"));
    EXPECT(!contains(projection,
        "AutomatiaEvidence::hashSnapshot(snapshot);"));
    return true;
}

bool testLegacyPlayerRosterRequiresRuntimeHash()
{
    const std::string capsule = readSource("src/automatia_bug_capsule.cpp");
    const std::string validator = section(
        capsule,
        "bool validateFullRuntimeState(",
        "bool parseFullRuntimePlayerSlotStates("
    );
    EXPECT(!validator.empty());
    const std::size_t v1RosterGate = validator.find(
        "!state[\"player_slots\"].empty() && hashVersion == 1");
    const std::size_t rosterValidation = validator.find(
        "std::set<std::int32_t> playerSlots");
    EXPECT(v1RosterGate != std::string::npos
        && rosterValidation != std::string::npos
        && v1RosterGate < rosterValidation);
    EXPECT(contains(validator,
        "hash v1 cannot authenticate a per-slot Player roster"));
    EXPECT(contains(validator, "canonicalCategoriesV1"));
    EXPECT(!contains(section(validator,
        "static constexpr std::array<const char*, 8> canonicalCategoriesV1",
        "static constexpr std::array<const char*, 9> canonicalCategoriesV2"),
        "PLAYER_RUNTIME"));
    return true;
}

bool testActivationPublicationIsPreparedBeforeMapSwap()
{
	const std::string world = readSource("src/world_state.cpp");
	const std::string candidateActivation = readSource(
		"src/automatia_world_activation.cpp");
	const std::string activate = section(
		world,
		"bool WorldState::activate(",
		"const MapInstance* WorldState::activeInstance() const");
	EXPECT(!activate.empty());
	const std::size_t candidateActivationStart = candidateActivation.find(
		"bool activateCandidateRuntime(");
	const std::size_t candidateConflict = candidateActivation.find(
		"if (const MapInstance* const conflict = state.find(candidateKey))",
		candidateActivationStart);
	const std::size_t captureCandidateTick = candidateActivation.find(
		"candidateSimulationTick = conflict->simulationTick;", candidateConflict);
	const std::size_t rekeyCandidateConflict = candidateActivation.find(
		"state.rekeyInstanceForCandidateActivation(", candidateConflict);
	const std::size_t registerCandidate = candidateActivation.find(
		"state.registerStagedCandidateInstance(", rekeyCandidateConflict);
	const std::size_t forwardCandidateTick = candidateActivation.find(
		"candidateSimulationTick))", registerCandidate);
	EXPECT(candidateActivationStart != std::string::npos
		&& candidateConflict != std::string::npos
		&& captureCandidateTick != std::string::npos
		&& rekeyCandidateConflict != std::string::npos
		&& registerCandidate != std::string::npos
		&& forwardCandidateTick != std::string::npos);
	EXPECT(candidateConflict < captureCandidateTick
		&& captureCandidateTick < rekeyCandidateConflict
		&& rekeyCandidateConflict < registerCandidate
		&& registerCandidate < forwardCandidateTick);
	EXPECT(contains(world,
		"preparedInstance.simulationTick = simulationTick;"));
	const std::size_t prepare = activate.find("publication.prepare(");
	const std::size_t publicationReady = activate.find("!publication.ready()", prepare);
	const std::size_t detachedTileIndexPrepare = activate.find(
		"activationPlan.prepareDetachedMap(");
	const std::size_t commonTileIndexPreflight = activate.find(
		"prepared destination tile-index ownership is stale or not ready");
	const std::size_t registryTransferPrepare = activate.find(
		"stagedRegistryNodeTransfer.prepare(");
	const std::size_t stagedActivationRegistryPreflight = activate.find(
		"candidate activation: map-registry return ownership became stale before payload mutation");
	const std::size_t stagedActivationPayloadMutation = activate.find(
		"exchangePayloadForTransaction(", stagedActivationRegistryPreflight);
	const std::size_t stagedDeactivationRegistryPreflight = activate.find(
		"candidate deactivation: map-registry return ownership became stale before payload mutation");
	const std::size_t stagedDeactivationPayloadReturn = activate.find(
		"returnPayloadToStagingForTransaction(", stagedDeactivationRegistryPreflight);
	const std::size_t stagedActivationLateRegistryPreflight = activate.find(
		"candidate map-registry return ownership became stale before publication commit");
	const std::size_t stagedDeactivationPublicationPreflight = activate.find(
		"candidate deactivation: map-registry publication identities became stale before payload mutation");
	const std::size_t stagedActivationPublicationPreflight = activate.find(
		"map-registry publication identities became stale before publication commit");
	const std::size_t ordinaryPublicationPreflight = activate.find(
		"map-registry publication identities became stale before map mutation");
	const std::size_t ordinaryLatePublicationPreflight = activate.find(
		"map-registry publication identities became stale before commit");
	const std::size_t ordinaryLateChunkCachePreflight = activate.find(
		"prepared destination chunk cache became stale before commit");
	const std::size_t shopArea = activate.find("std::calloc(width * height");
	const std::size_t ordinaryActivation = activate.find(
		"// Ordinary activation uses the same reversible visibility preparation");
	const std::size_t swapMap = activate.find(
		"swapLoadedMapState(map, *destinationStorage);", ordinaryActivation);
	const std::size_t firstMutation = activate.find(
		"clearEntityTileIndex(preparedCurrentReferences.entities);", swapMap);
	const std::size_t publish = activate.find(
		"publication.commit(activeKey);", firstMutation);
	const std::size_t registryTransferCommit = activate.find(
		"stagedRegistryNodeTransfer.commit();", publish);
	const std::size_t prepareReferences = activate.find("prepareRuntimeReferences(");
	const std::size_t publishReferences = activate.find(
		"publishRuntimeReferences(*current,", publish);
	const std::size_t preparedPlayers = activate.find("preparedPlayerBindings{}");
	const std::size_t publishPlayerBindings = activate.find("players[playerIndex]->entity =");
	const std::size_t tileIndexPublish = activate.find(
		"activationPlan.publishTileIndex(TileEntityList, map);");
	const std::size_t rollbackLambda = activate.find(
		"const auto rollbackPreparedCandidatePublication =");
	const std::size_t rollbackVisibilityRestore = activate.find(
		"stagedVisibilityEntry->second =", rollbackLambda);
	const std::size_t rollbackPayload = activate.find(
		"rollbackPayloadForTransaction()", rollbackLambda);
	const std::size_t stagedVisibilityReturnEntry = activate.find(
		"const auto visibilityReturnEntry =");
	const std::size_t stagedVisibilityTransfer = activate.find(
		"std::move(visibilityReturnEntry->second)", stagedVisibilityReturnEntry);
	const std::size_t retainedVisibilityFailure = activate.find(
		"AfterRetainedVisibilityTransferred", stagedVisibilityTransfer);
	const std::size_t stagedTileIndexPreflight = activate.find(
		"if (!activationPlan.tileIndexReadyFor(map))", stagedVisibilityReturnEntry);
	const std::size_t stagedPlayerBindingsPreflight = activate.find(
		"candidate Player/Stat/occupancy bindings became stale before publication commit");
	const std::size_t lateVisibilityLookup = activate.find(
		"const auto visibilityEntry = stagedCandidateVisibility.find(destinationStorage);");
	EXPECT(prepare != std::string::npos && shopArea != std::string::npos);
	EXPECT(ordinaryActivation != std::string::npos);
	EXPECT(firstMutation != std::string::npos && swapMap != std::string::npos);
	EXPECT(publish != std::string::npos && publishReferences != std::string::npos);
	EXPECT(prepare < swapMap && shopArea < swapMap);
	EXPECT(detachedTileIndexPrepare != std::string::npos
		&& commonTileIndexPreflight != std::string::npos);
	EXPECT(detachedTileIndexPrepare < commonTileIndexPreflight
		&& commonTileIndexPreflight < swapMap);
	EXPECT(publicationReady != std::string::npos && publicationReady < swapMap);
	EXPECT(registryTransferPrepare != std::string::npos
		&& registryTransferPrepare < swapMap);
	EXPECT(stagedActivationRegistryPreflight != std::string::npos
		&& stagedActivationPayloadMutation != std::string::npos
		&& stagedActivationRegistryPreflight < stagedActivationPayloadMutation);
	EXPECT(stagedDeactivationRegistryPreflight != std::string::npos
		&& stagedDeactivationPublicationPreflight != std::string::npos
		&& stagedDeactivationPayloadReturn != std::string::npos
		&& stagedDeactivationRegistryPreflight < stagedDeactivationPayloadReturn
		&& stagedDeactivationPublicationPreflight < stagedDeactivationPayloadReturn);
	EXPECT(stagedActivationLateRegistryPreflight != std::string::npos
		&& stagedActivationPublicationPreflight != std::string::npos
		&& rollbackLambda < stagedActivationLateRegistryPreflight
		&& stagedActivationLateRegistryPreflight < publish
		&& rollbackLambda < stagedActivationPublicationPreflight
		&& stagedActivationPublicationPreflight < publish);
	EXPECT(ordinaryPublicationPreflight != std::string::npos
		&& ordinaryPublicationPreflight < swapMap);
	EXPECT(ordinaryLatePublicationPreflight != std::string::npos
		&& swapMap < ordinaryLatePublicationPreflight
		&& ordinaryLatePublicationPreflight < firstMutation);
	EXPECT(ordinaryLateChunkCachePreflight != std::string::npos
		&& swapMap < ordinaryLateChunkCachePreflight
		&& ordinaryLateChunkCachePreflight < firstMutation);
	EXPECT(prepareReferences != std::string::npos && prepareReferences < swapMap);
	EXPECT(preparedPlayers != std::string::npos && preparedPlayers < swapMap);
	EXPECT(swapMap < firstMutation && firstMutation < publish && publish < publishReferences);
	EXPECT(registryTransferCommit != std::string::npos
		&& registryTransferCommit > publish);
	EXPECT(rollbackLambda != std::string::npos
		&& rollbackVisibilityRestore != std::string::npos
		&& rollbackPayload != std::string::npos
		&& rollbackVisibilityRestore < rollbackPayload);
	EXPECT(stagedVisibilityReturnEntry != std::string::npos
		&& stagedVisibilityTransfer != std::string::npos
		&& retainedVisibilityFailure != std::string::npos
		&& stagedTileIndexPreflight != std::string::npos
		&& stagedVisibilityReturnEntry < stagedVisibilityTransfer
		&& stagedVisibilityTransfer < retainedVisibilityFailure
		&& retainedVisibilityFailure < stagedPlayerBindingsPreflight
		&& stagedPlayerBindingsPreflight < stagedTileIndexPreflight);
	EXPECT(lateVisibilityLookup == std::string::npos);
	EXPECT(activate.find("loadedMaps.extract(destinationStorage)") == std::string::npos);
	EXPECT(publishPlayerBindings != std::string::npos && publishPlayerBindings > publish);
	EXPECT(tileIndexPublish != std::string::npos && tileIndexPublish > firstMutation);
	EXPECT(activate.find("loadedMaps.erase(") == std::string::npos);
	EXPECT(activate.find("loadedMaps[") == std::string::npos);
	EXPECT(contains(activate, "if (entitiesdeleted.first)"));
	return true;
}

bool testVersionTwoPreflightValidatesGraphBeforeWorldMutation()
{
    const std::string game = readSource("src/game.cpp");
    const std::string prepare = section(
        game,
        "bool automatiaPrepareBugCapsuleRestore(",
        "bool automatiaFinishBugCapsuleRestore("
    );
    EXPECT(!prepare.empty());
    const std::size_t v2 = prepare.find(
        "checkpointVersion == AutomatiaBugCapsule::FULL_STATE_CHECKPOINT_VERSION");
    const std::size_t graph = prepare.find(
        "validateRegisteredObjectGraphPayload(", v2);
    const std::size_t candidate = prepare.find(
        "prepareCheckpointCandidate(runtimeState,", graph);
    const std::size_t adoptOwner = prepare.find(
        "CandidateRuntimeOwner::adopt(", candidate);
    const std::size_t retainOwner = prepare.find(
        "worldState.retainCandidate(candidateOwner)", adoptOwner);
    const std::size_t startupServices = prepare.find(
        "startupServices.initialize(", retainOwner);
    const std::size_t teardownServices = prepare.find(
        "startupServices.teardown();", startupServices);
    const std::size_t takeOwner = prepare.find(
        "worldState.takeCandidate(", teardownServices);
    const std::size_t retainPendingOwner = prepare.find(
        "pendingAutomatiaBugCapsule.nativeCandidate = std::move(reconstructedCandidate)");
    const std::size_t worldStage = prepare.find(
        "stageAutomatiaPersistentWorldSnapshot(", v2);
    EXPECT(v2 != std::string::npos && graph != std::string::npos);
    EXPECT(adoptOwner != std::string::npos && retainOwner != std::string::npos);
    EXPECT(startupServices != std::string::npos && teardownServices != std::string::npos);
    EXPECT(takeOwner != std::string::npos && retainPendingOwner != std::string::npos);
    EXPECT(worldStage != std::string::npos);
    EXPECT(candidate != std::string::npos);
    EXPECT(graph < candidate && candidate < adoptOwner && adoptOwner < retainOwner);
    EXPECT(retainOwner < startupServices && startupServices < teardownServices);
    EXPECT(teardownServices < takeOwner && takeOwner < worldStage);
    EXPECT(worldStage < retainPendingOwner);
    EXPECT(contains(prepare, "runtimeState[\"engine_object_graph\"]"));

    const std::string finish = section(
        game,
        "bool automatiaFinishBugCapsuleRestore(std::string& error)",
        "bool automatiaArmBugCapsuleCheckpoint("
    );
    const std::size_t preflightCandidate = finish.find(
        "pendingAutomatiaBugCapsule.nativeCandidate.validate(error)");
    const std::size_t activateCandidate = finish.find(
        "activateCandidateRuntime(worldState,");
    const std::size_t replayPublication = finish.find(
        "automatiaReplayPlayback.active = !automatiaReplayPlayback.log.frames.empty();");
    EXPECT(preflightCandidate != std::string::npos);
    EXPECT(activateCandidate != std::string::npos);
    EXPECT(replayPublication != std::string::npos);
    EXPECT(preflightCandidate < activateCandidate);
    EXPECT(activateCandidate < replayPublication);
    return true;
}

bool testFailureCleanupAndNormalSaveIsolation()
{
    const std::string game = readSource("src/game.cpp");
    const std::string menu = readSource("src/menu.cpp");
    const std::string cleanup = section(
        game,
        "struct AutomatiaBugCapsuleRestoreFailureCleanup",
        "using AutomatiaJson = AutomatiaSave::Json;"
    );
    const std::string begin = section(
        game,
        "void beginAutomatiaBugCapsuleBootstrapMapSetup()",
        "bool restoreAutomatiaSavedPlayerInstances()"
    );
    const std::string finish = section(
        game,
        "bool automatiaFinishBugCapsuleRestore(std::string& error)",
        "bool automatiaArmBugCapsuleCheckpoint("
    );
    EXPECT(!cleanup.empty() && !begin.empty() && !finish.empty());
    EXPECT(contains(cleanup, "if (!succeeded)"));
    EXPECT(contains(cleanup, "pendingAutomatiaBugCapsule = PendingAutomatiaBugCapsule{}"));
    EXPECT(contains(cleanup, "automatiaReplayPlayback = AutomatiaReplayPlayback{}"));
    EXPECT(contains(cleanup, "automatiaBugCapsuleRestoreActive = false"));
    EXPECT(contains(cleanup, "AutomatiaUI::setDiagnosticNativeRestoreStatus(false,"));
    EXPECT(contains(finish, "AutomatiaBugCapsuleRestoreFailureCleanup failureCleanup"));
    EXPECT(contains(finish, "failureCleanup.succeeded = true"));
    EXPECT(contains(begin, "!automatiaBugCapsuleRestoreActive"));

    const std::string ui = readSource("src/automatia_ui.cpp");
    const std::string failureReporter = section(
        ui,
        "void reportStartupRestoreFailure(const std::string& detail)",
        "bool setSessionId(const std::string& value)");
    EXPECT(!failureReporter.empty());
    EXPECT(contains(failureReporter, "gKeyboardEnabled = false"));
    EXPECT(contains(failureReporter, "gMouseEnabled = false"));
    EXPECT(contains(failureReporter, "gPendingActionStreamPlayback = false"));
    EXPECT(contains(failureReporter, "LifecycleStage::FAILED"));
    EXPECT(contains(failureReporter, "!gUiReadyEmitted"));
    const std::size_t restoreFailure = game.find(
        "if ( !automatiaFinishBugCapsuleRestore(capsuleError) )");
    EXPECT(restoreFailure != std::string::npos);
    const std::string failureBranch = section(
        game,
        "if ( !automatiaFinishBugCapsuleRestore(capsuleError) )",
        "// play splash sound");
    EXPECT(!failureBranch.empty());
    EXPECT(contains(failureBranch, "mainloop = 0"));
    EXPECT(contains(failureBranch, "AutomatiaEvidence::ResultStatus::ERROR"));

    const std::size_t restorePrepareFailure = game.find(
        "!automatiaPrepareBugCapsuleRestore(", restoreFailure - 3000);
    EXPECT(restorePrepareFailure != std::string::npos);
    EXPECT(contains(game.substr(restorePrepareFailure, 900), "reportStartupRestoreFailure("));
    EXPECT(contains(game.substr(restorePrepareFailure, 1200), "mainloop = 0"));

    const std::size_t restoreStart = menu.find("restoreAutomatiaSavedPlayerInstances();");
    EXPECT(restoreStart != std::string::npos);
    EXPECT(contains(menu.substr(restoreStart - 120, 120), "if ( loadingsavegame )"));
    return true;
}

bool testReplaySnapshotPublishesPreparedValuesAfterInputUpdate()
{
    const std::string game = readSource("src/game.cpp");
    const std::size_t gameLogic = game.find("void gameLogic(void)");
    const std::size_t replayApply = game.find(
        "automatiaApplyLogicalReplayForCurrentTick();", gameLogic);
    const std::size_t recordInput = game.find(
        "automatiaRecordLogicalInputFrame();", replayApply);
    EXPECT(gameLogic != std::string::npos && replayApply != std::string::npos);
    EXPECT(recordInput != std::string::npos && recordInput > replayApply);
    const std::string inputFlow = game.substr(replayApply,
        recordInput - replayApply);
    const std::size_t prepare = inputFlow.find(
        "input.prepareReplaySnapshot(snapshot,");
    const std::size_t update = inputFlow.find("input.update();", prepare);
    const std::size_t consume = inputFlow.find(
        "input.consumeBindingsSharedWithFaceHotbar();", update);
    const std::size_t publish = inputFlow.find(
        "preparedSnapshot.publish()", consume);
    EXPECT(prepare != std::string::npos && update != std::string::npos);
    EXPECT(consume != std::string::npos && publish != std::string::npos);
    EXPECT(prepare < update && update < consume && consume < publish);
    EXPECT(inputFlow.find("input.applyReplaySnapshot(") == std::string::npos);
    return true;
}

bool testCheckpointLogicalInputSnapshotLifecycle()
{
    const std::string game = readSource("src/game.cpp");
    const std::string capture = section(
        game,
        "bool automatiaCaptureBugCapsuleCheckpoint(",
        "bool automatiaCaptureLogicalInputSnapshot(");
    EXPECT(!capture.empty());
    const std::string inputCapture = section(
        game,
        "bool automatiaCaptureLogicalInputSnapshot(",
        "bool automatiaParseCheckpointLogicalInputSnapshot(");
    EXPECT(!inputCapture.empty());
    EXPECT(contains(capture, "automatiaCaptureLogicalInputSnapshot("));
    EXPECT(contains(inputCapture, "std::sort(actions.begin(), actions.end()"));
    EXPECT(contains(inputCapture, "{\"disabled\", input.isDisabled()}"));
    EXPECT(contains(inputCapture, "{\"held_ticks\", action.heldTicks}"));

    const std::string inputParse = section(
        game,
        "bool automatiaParseCheckpointLogicalInputSnapshot(",
        "bool automatiaParseRngStreams(");
    EXPECT(!inputParse.empty());
    EXPECT(contains(inputParse,
        "if (!checkpoint.contains(\"logical_input_snapshot\"))"));
    EXPECT(contains(inputParse, "error.clear();\n\t\treturn true;"));
    EXPECT(contains(inputParse, "version != 1"));
    EXPECT(contains(inputParse, "seenActions.emplace(actionName)"));
    EXPECT(contains(inputParse, "heldTicks > std::numeric_limits<Uint32>::max()"));

    const std::string prepare = section(
        game,
        "bool automatiaPrepareBugCapsuleRestore(",
        "bool automatiaFinishBugCapsuleRestore(");
    EXPECT(!prepare.empty());
    const std::size_t parseInput = prepare.find(
        "automatiaParseCheckpointLogicalInputSnapshot(");
    const std::size_t candidateRebuild = prepare.find(
        "prepareCheckpointCandidate(");
    const std::size_t worldStage = prepare.find(
        "stageAutomatiaPersistentWorldSnapshot(");
    EXPECT(parseInput != std::string::npos && candidateRebuild != std::string::npos);
    EXPECT(worldStage != std::string::npos);
    EXPECT(parseInput < candidateRebuild && parseInput < worldStage);
    EXPECT(contains(prepare,
        "pendingAutomatiaBugCapsule.logicalInputActions = std::move(logicalInputActions)"));

    const std::string finish = section(
        game,
        "bool automatiaFinishBugCapsuleRestore(std::string& error)",
        "bool automatiaArmBugCapsuleCheckpoint(");
    EXPECT(!finish.empty());
    const std::size_t prepareToken = finish.find(
        "input.prepareReplaySnapshot(");
    const std::size_t tokenReady = finish.find(
        "preparedCheckpointInputSnapshot.readyForPublication()");
    const std::size_t activate = finish.find(
        "activateCandidateRuntime(worldState,");
    const std::size_t retainToken = finish.find(
        "automatiaReplayPlayback.checkpointInputSnapshot =");
    EXPECT(prepareToken != std::string::npos && tokenReady != std::string::npos);
    EXPECT(activate != std::string::npos && retainToken != std::string::npos);
    EXPECT(prepareToken < tokenReady && tokenReady < activate);
    EXPECT(activate < retainToken);

    const std::size_t gameLogic = game.find("void gameLogic(void)");
    const std::size_t replayApply = game.find(
        "automatiaApplyLogicalReplayForCurrentTick();", gameLogic);
    const std::size_t recordInput = game.find(
        "automatiaRecordLogicalInputFrame();", replayApply);
    EXPECT(gameLogic != std::string::npos && replayApply != std::string::npos);
    EXPECT(recordInput != std::string::npos && recordInput > replayApply);
    const std::string inputFlow = game.substr(replayApply,
        recordInput - replayApply);
    const std::size_t selectCheckpoint = inputFlow.find(
        "checkpointInputSnapshotPending");
    const std::size_t update = inputFlow.find("input.update();", selectCheckpoint);
    const std::size_t consume = inputFlow.find(
        "input.consumeBindingsSharedWithFaceHotbar();", update);
    const std::size_t publish = inputFlow.find(
        "replayPlayback.checkpointInputSnapshot.publish()", consume);
    EXPECT(selectCheckpoint != std::string::npos && update != std::string::npos);
    EXPECT(consume != std::string::npos && publish != std::string::npos);
    EXPECT(selectCheckpoint < update && update < consume && consume < publish);
    EXPECT(contains(inputFlow, "replayPlayback.checkpointInputSnapshotPending = false"));
    return true;
}

bool testProductionStartupCallsRestoreCompletionAfterNewGame()
{
    const std::string game = readSource("src/game.cpp");
    const std::string menu = readSource("src/menu.cpp");
    const std::size_t startup = game.find(
        "else if ( automatiaBugCapsuleRestoreRequested() )");
    EXPECT(startup != std::string::npos);
    const std::string startupFlow = game.substr(startup, 2400);
    const std::size_t prepare = startupFlow.find(
        "automatiaPrepareBugCapsuleRestore(");
    const std::size_t newGame = startupFlow.find("doNewGame(false);");
    const std::size_t finish = startupFlow.find(
        "automatiaFinishBugCapsuleRestore(capsuleError)");
    EXPECT(prepare != std::string::npos);
    EXPECT(newGame != std::string::npos);
    EXPECT(finish != std::string::npos);
    EXPECT(prepare < newGame && newGame < finish);
    EXPECT(contains(startupFlow.substr(newGame, 512),
        "if ( !automatiaFinishBugCapsuleRestore(capsuleError) )"));

    const std::string doNewGame = section(
        menu,
        "void doNewGame(bool makeHighscore)",
        "void doCredits()");
    EXPECT(!doNewGame.empty());
    const std::size_t clearWorld = doNewGame.find("worldState.clear();");
    const std::size_t bootstrap = doNewGame.find(
        "beginAutomatiaBugCapsuleBootstrapMapSetup();");
    EXPECT(clearWorld != std::string::npos && bootstrap != std::string::npos);
    EXPECT(clearWorld < bootstrap);

    const std::string prepareFlow = section(
        game,
        "bool automatiaPrepareBugCapsuleRestore(",
        "bool automatiaFinishBugCapsuleRestore(");
    EXPECT(!prepareFlow.empty());
    const std::size_t freshWorldGuard = prepareFlow.find(
        "automatiaRequireFreshWorldForCapsuleRestore(worldState, error)");
    const std::size_t capsuleLoad = prepareFlow.find("AutomatiaBugCapsule::load(");
    EXPECT(freshWorldGuard != std::string::npos && capsuleLoad != std::string::npos);
    EXPECT(freshWorldGuard < capsuleLoad);
    const std::size_t retainOutsideWorldState = prepareFlow.find(
        "pendingAutomatiaBugCapsule.nativeCandidate = std::move(reconstructedCandidate)");
    EXPECT(retainOutsideWorldState != std::string::npos);
    EXPECT(retainOutsideWorldState > prepareFlow.find(
        "worldState.takeCandidate("));

    const std::string finishFlow = section(
        game,
        "bool automatiaFinishBugCapsuleRestore(std::string& error)",
        "bool automatiaArmBugCapsuleCheckpoint(");
    EXPECT(!finishFlow.empty());
    const std::size_t activate = finishFlow.find(
        "activateCandidateRuntime(worldState,");
    const std::size_t replay = finishFlow.find(
        "automatiaReplayPlayback.active = !automatiaReplayPlayback.log.frames.empty();");
    EXPECT(activate != std::string::npos && replay != std::string::npos);
    EXPECT(activate < replay);
    return true;
}

bool testHudWeaponAnimationStateIsPlayerOwned()
{
	const std::string player = readSource("src/player.hpp");
	const std::string weapon = readSource("src/acthudweapon.cpp");
	const std::string runtime = readSource("src/automatia_runtime_graph.cpp");
	const std::string weaponCallback = section(
		weapon,
		"void actHudWeapon(Entity* my)",
		"void actHudShield(Entity* my)"
	);
	const std::string flailCallback = section(
		weapon,
		"void actHudAdditional2(Entity* my)",
		"void actHudAdditional(Entity* my)"
	);
	const std::string hudCapture = section(
		runtime,
		"bool capturePlayerHudCallbackState(",
		"bool validatePlayerHudCallbackState("
	);
	const std::string hudRestore = section(
		runtime,
		"bool restorePlayerHudCallbackState(",
		"bool captureLiveMapGeometryObservation("
	);
	EXPECT(!player.empty() && !weaponCallback.empty() && !flailCallback.empty());
	EXPECT(!hudCapture.empty() && !hudRestore.empty());
	EXPECT(contains(player, "FlailAnimation_t flailAnimation;"));
	EXPECT(contains(player, "BolasAnimation_t bolasAnimation;"));
	EXPECT(contains(weaponCallback, "playerHud.flailAnimation"));
	EXPECT(contains(weaponCallback, "playerHud.bolasAnimation"));
	EXPECT(contains(flailCallback, "&playerObject->hud.flailAnimation"));
	EXPECT(!contains(weapon, "HUDFlail[MAXPLAYERS]"));
	EXPECT(!contains(weapon, "bolasSpinVars[MAXPLAYERS]"));
	EXPECT(!contains(weapon, "bolasSpinVars2[MAXPLAYERS]"));
	EXPECT(contains(hudCapture, "{\"flail_animation\""));
	EXPECT(contains(hudCapture, "{\"bolas_animation\""));
	EXPECT(contains(hudRestore, "player.hud.flailAnimation.rollSpin"));
	EXPECT(contains(hudRestore, "player.hud.bolasAnimation.spinScale"));
	return true;
}

bool testItemUidAllocatorRejectsExhaustedCursor()
{
	const std::string capsule = readSource("src/automatia_bug_capsule.cpp");
	const std::string graph = readSource("src/automatia_runtime_graph.cpp");
	EXPECT(!capsule.empty() && !graph.empty());
	EXPECT(contains(capsule,
		"nextItemUid == std::numeric_limits<std::uint32_t>::max()"));
	EXPECT(contains(capsule,
		"state[\"allocators\"][\"item_uids_next\"].get<std::uint64_t>()"));
	EXPECT(contains(capsule,
		">= std::numeric_limits<std::uint32_t>::max()"));
	EXPECT(contains(graph, "rawNextItem == 0 || rawNextItem >= UINT32_MAX"));
	return true;
}

bool testWorldStateClearPreparesRetirementStorageBeforeMutation()
{
	const std::string world = readSource("src/world_state.cpp");
	const std::string clear = section(
		world,
		"bool WorldState::clear()",
		"AutomatiaDeletionDiagnostics::emitReport(\n        \"world-state-clear-exit\"");
	EXPECT(!clear.empty());
	const std::size_t reservePathMaps = clear.find(
		"retiredPathMaps.reserve(instances.size() * 2)");
	const std::size_t reserveShopAreas = clear.find(
		"retiredShopAreas.reserve(instances.size())");
	const std::size_t stageActiveKey = clear.find(
		"restoredActiveKey =");
	const std::size_t activeTileIndexDetach = clear.find(
		"clearEntityTileIndex(map.entities)");
	const std::size_t payloadRollback = clear.find(
		"rollbackPayloadForTransaction()");
	const std::size_t swapActiveKey = clear.find(
		"activeKey.swap(restoredActiveKey)");
	const std::size_t collectPathMap = clear.find(
		"retiredPathMaps.push_back(pathMap)");
	const std::size_t collectShopArea = clear.find(
		"retiredShopAreas.push_back(instance.shopArea)");
	const std::size_t retirePathMaps = clear.find(
		"for (int* pathMap : retiredPathMaps)");
	const std::size_t retireShopAreas = clear.find(
		"for (bool* shopArea : retiredShopAreas)");
	EXPECT(reservePathMaps != std::string::npos
		&& reserveShopAreas != std::string::npos);
	EXPECT(stageActiveKey != std::string::npos
		&& swapActiveKey != std::string::npos);
	EXPECT(activeTileIndexDetach != std::string::npos
		&& payloadRollback != std::string::npos);
	EXPECT(reservePathMaps < activeTileIndexDetach
		&& reserveShopAreas < activeTileIndexDetach);
	EXPECT(reservePathMaps < payloadRollback
		&& reserveShopAreas < payloadRollback);
	EXPECT(stageActiveKey < activeTileIndexDetach
		&& payloadRollback < swapActiveKey);
	EXPECT(!contains(clear, "refreshActiveContext();"));
	EXPECT(contains(clear, "captureLegacySimulationContext(*active)"));
	EXPECT(collectPathMap != std::string::npos
		&& collectShopArea != std::string::npos);
	EXPECT(retirePathMaps != std::string::npos
		&& retireShopAreas != std::string::npos);
	EXPECT(collectPathMap < retirePathMaps
		&& collectShopArea < retireShopAreas);
	EXPECT(!contains(clear, "std::unordered_set<int*> freedPathMaps"));
	EXPECT(!contains(clear, "std::unordered_set<bool*> freedShopAreas"));
	return true;
}

bool testMapExclusionStorageReleasedByEveryOwner()
{
	const std::string detached = readSource("src/automatia_detached_world.cpp");
	const std::string storage = readSource("src/world_state_storage.cpp");
	const std::string candidateDestroy = section(
		detached,
		"void destroy() noexcept",
		"CandidateMap::CandidateMap("
	);
	const std::string stagedReset = section(
		detached,
		"void StagedCandidateMapOwner::reset() noexcept",
		"CandidateMap* StagedCandidateMapOwner::candidateForWorldState()"
	);
	const std::string exclusionCleanup = section(
		storage,
		"void freeMapExclusionStorage(map_t& storage) noexcept",
		"void destroyOwnedMapStorage(map_t* storage)"
	);
	const std::string ownedMapDestroy = section(
		storage,
		"void destroyOwnedMapStorage(map_t* storage)",
		"\n}\n}"
	);
	EXPECT(!candidateDestroy.empty() && !stagedReset.empty());
	EXPECT(!exclusionCleanup.empty() && !ownedMapDestroy.empty());
	EXPECT(contains(candidateDestroy,
		"AutomatiaWorldStateStorage::freeMapExclusionStorage(map)"));
	EXPECT(contains(stagedReset,
		"AutomatiaWorldStateStorage::freeMapExclusionStorage(*mapStorage)"));
	EXPECT(contains(ownedMapDestroy, "freeMapExclusionStorage(*storage)"));
	EXPECT(contains(exclusionCleanup,
		"std::free(storage.trapexcludelocations)"));
	EXPECT(contains(exclusionCleanup,
		"storage.trapexcludelocations = nullptr"));
	EXPECT(contains(exclusionCleanup,
		"std::free(storage.monsterexcludelocations)"));
	EXPECT(contains(exclusionCleanup,
		"storage.monsterexcludelocations = nullptr"));
	EXPECT(contains(exclusionCleanup,
		"std::free(storage.lootexcludelocations)"));
	EXPECT(contains(exclusionCleanup,
		"storage.lootexcludelocations = nullptr"));
	return true;
}

bool testProgressedRestoreUsesOneSimulationHorizon()
{
	const std::string harness = readSource(
		"tests/automatia_player_stat_binding_tests.cpp");
	const std::string game = readSource("src/game.cpp");
	EXPECT(!harness.empty() && !game.empty());

	const std::string childDispatcher = section(
		harness,
		"int runProductionStartupChild(",
		"int runProductionSourceFirstTickDriver("
	);
	const std::string captureChild = section(
		childDispatcher,
		"if (mode == \"--production-capture-child\")",
		"else if (mode == \"--production-restore-child\""
	);
	const std::string restoreChild = section(
		childDispatcher,
		"else if (mode == \"--production-restore-child\"",
		"else if (mode == \"--production-source-first-tick-child\""
	);
	EXPECT(!captureChild.empty() && !restoreChild.empty());
	EXPECT(contains(captureChild,
		"--automatia-test-simulation-updates="));
	EXPECT(contains(captureChild,
		"--automatia-test-logical-input-fixture"));
	EXPECT(contains(captureChild, "args.push_back(argv[index]);"));
	EXPECT(contains(restoreChild,
		"--automatia-test-simulation-updates="));
	EXPECT(contains(restoreChild,
		"--automatia-test-logical-input-fixture"));
	EXPECT(contains(restoreChild, "args.push_back(argv[index]);"));

	const std::string pairedDriver = section(
		harness,
		"int runProductionSourceRestoreFirstTickEquivalenceDriver(",
		"void testCapsuleRestoreRequiresFreshWorld()"
	);
	const std::string captureCommand = section(
		pairedDriver,
		"const bool captureRan = runStartupDriverChild(",
		"Json captureEvidence;"
	);
	const std::string restoreCommand = section(
		pairedDriver,
		"const bool restoreRan = runStartupDriverChild(",
		"Json restoreEvidence;"
	);
	EXPECT(!captureCommand.empty() && !restoreCommand.empty());
	EXPECT(contains(captureCommand,
		"+ lightballArgument + multiSlotArgument + logicalInputArgument"));
	EXPECT(contains(captureCommand, "+ progressArgument + simulationArgument,"));
	EXPECT(contains(restoreCommand,
		"+ logicalInputArgument + simulationArgument,"));
	EXPECT(contains(pairedDriver,
		"simulation_update_logical_input_snapshots"));

	const std::string simulationParser = section(
		game,
		"constexpr char simulationArgument[] =",
		"if (!strncmp(argv[c], \"--automatia-test-restore-failure=\""
	);
	EXPECT(!simulationParser.empty());
	EXPECT(contains(simulationParser, "5U, automatiaTestSimulationUpdates"));
	EXPECT(contains(simulationParser, "automatiaTestSimulationUpdates == 0U"));
	EXPECT(contains(game, "update < automatiaTestSimulationUpdates; ++update"));
	EXPECT(contains(game, "appendSimulationProgressionSample(update);"));
	EXPECT(contains(game, "--automatia-test-logical-input-fixture"));
	EXPECT(contains(game, "Input::inputs[0].bind(\"Attack\", \"F\");"));
	EXPECT(contains(game, "automatiaCaptureLogicalInputSnapshot("));

	const std::string tickValidator = section(
		harness,
		"bool hasValidTickEvidence(",
		"bool hasValidTorchCallbackEvidence("
	);
	const std::string rosterValidator = section(
		harness,
		"bool hasRequiredRestoredPlayerSlotRoster(",
		"bool hasValidProductionMultiSlotCapture("
	);
	EXPECT(contains(tickValidator, "post_shutdown_active_world"));
	EXPECT(contains(tickValidator, "post_shutdown_world_instance_count"));
	EXPECT(contains(tickValidator, "post_shutdown_player_slots_null"));
	EXPECT(contains(rosterValidator, "if (multiSlotPlayerFixture)"));
	EXPECT(contains(rosterValidator, "return hasValidRestoredPlayerSlotRoster(report)"));
	EXPECT(contains(rosterValidator, "expectedPlayerBindings"));
	EXPECT(contains(rosterValidator,
		"expectedConnectedSlots == AutomatiaBugCapsule::Json::array({0})"));
	EXPECT(contains(rosterValidator, "return slots.size() == 1"));
	return true;
}

bool testPlaybackCompletionWaitsForSimulationTick()
{
	AutomatiaUI::PlaybackCompletionBarrier barrier;
	EXPECT(!barrier.isPending());
	barrier.begin();
	EXPECT(barrier.isPending());
	EXPECT(barrier.afterDrainedPoll(true, true, false)
		== AutomatiaUI::PlaybackCompletionBarrier::Result::WAITING);
	EXPECT(barrier.isPending());
	EXPECT(barrier.afterDrainedPoll(true, true, true)
		== AutomatiaUI::PlaybackCompletionBarrier::Result::COMPLETE);
	EXPECT(!barrier.isPending());
	barrier.begin();
	EXPECT(barrier.afterDrainedPoll(false, true, false)
		== AutomatiaUI::PlaybackCompletionBarrier::Result::FAILED);
	EXPECT(!barrier.isPending());
	return true;
}

bool testActionReplayDispatchPrecedesInputAndSimulation()
{
	const std::string game = readSource("src/game.cpp");
	const std::string ui = readSource("src/automatia_ui.cpp");
	const std::string uiHeader = readSource("src/automatia_ui.hpp");
	const std::string handleEvents = section(
		game,
		"bool handleEvents(void)",
		"void pauseGame("
	);
	const std::string uiFrame = section(
		ui,
		"void processFrameBeforeGui()",
		"bool processActionStreamPlaybackBeforeInput()"
	);
	const std::string playbackHook = section(
		ui,
		"bool processActionStreamPlaybackBeforeInput()",
		"void processFrameAfterGui()"
	);
	const std::string playbackDispatchSection = section(
		ui,
		"void dispatchActionPlaybackFrame()",
		"void activatePendingActionStreamPlayback()"
	);
	const std::string playbackCleanup = section(
		ui,
		"void cancelPlaybackWithCleanup()",
		"void emitActionPlaybackTerminalIfReady(const bool simulationAdvanced)"
	);
	EXPECT(!handleEvents.empty() && !uiFrame.empty() && !playbackHook.empty()
		&& !playbackDispatchSection.empty() && !playbackCleanup.empty());
	const std::size_t playbackDispatch = handleEvents.find(
		"AutomatiaUI::processActionStreamPlaybackBeforeInput();");
	const std::size_t fixedStepPlanning = handleEvents.find(
		"advanceFixedStepAccumulator(");
	const std::size_t eventPoll = handleEvents.find("while ( SDL_PollEvent(&event) )");
	const std::size_t simulationTick = handleEvents.find("gameLogic();", eventPoll);
	const std::size_t playbackAcknowledgement = handleEvents.find(
		"AutomatiaUI::processPlaybackAcknowledgementBoundary(actualSimulationTicks > 0);");
	EXPECT(playbackDispatch != std::string::npos
		&& fixedStepPlanning != std::string::npos
		&& eventPoll != std::string::npos
		&& simulationTick != std::string::npos
		&& playbackAcknowledgement != std::string::npos);
	EXPECT(playbackDispatch < fixedStepPlanning
		&& fixedStepPlanning < eventPoll && eventPoll < simulationTick
		&& simulationTick < playbackAcknowledgement);
	EXPECT(contains(handleEvents,
		"const int max_frames = actionStreamPlaybackForTick"));
	EXPECT(contains(handleEvents,
		"? 1 : SAMSpeed::maxTicksPerFrame(5)"));
	EXPECT(contains(handleEvents,
		"static std::uint64_t actionStreamPlaybackDeferredSteps = 0;"));
	EXPECT(contains(handleEvents,
		"actionStreamPlaybackDeferredSteps > stepLimit - newElapsedSteps"));
	EXPECT(contains(handleEvents, "catchUpPlan.discardedSteps = 0;"));
	EXPECT(contains(handleEvents, "actionStreamPlaybackDeferredSteps = pendingSteps - catchUpPlan.executedSteps;"));
	EXPECT(!contains(handleEvents, "actionStreamPlaybackDeferredMilliseconds"));
	EXPECT(contains(playbackHook, "activatePendingActionStreamPlayback();"));
	EXPECT(contains(playbackHook, "dispatchActionPlaybackFrame();"));
	EXPECT(contains(playbackHook, "return playbackWasActive;"));
	EXPECT(contains(playbackDispatchSection,
		"AutomatiaReplay::MAX_ACTION_STREAM_EVENTS"));
	const std::size_t cancelledStatus = playbackCleanup.find("gPlaybackTerminalStatus = \"CANCELLED\";");
	const std::size_t pendingFlagReset = playbackCleanup.find("gPendingActionStreamPlayback = false;");
	const std::size_t pendingStreamReset = playbackCleanup.find(
		"gPendingActionStream = AutomatiaReplay::ActionStream{};");
	const std::size_t pendingBuildReset = playbackCleanup.find("gPendingActionStreamBuild.clear();");
	const std::size_t playbackCursorCancel = playbackCleanup.find("gActionStreamPlayback.cancel();");
	EXPECT(cancelledStatus != std::string::npos
		&& pendingFlagReset != std::string::npos
		&& pendingStreamReset != std::string::npos
		&& pendingBuildReset != std::string::npos
		&& playbackCursorCancel != std::string::npos);
	EXPECT(cancelledStatus < playbackCursorCancel
		&& playbackCursorCancel < pendingFlagReset
		&& pendingFlagReset < pendingStreamReset
		&& pendingStreamReset < pendingBuildReset);
	EXPECT(contains(uiHeader,
		"if (!simulationAdvanced) return Result::WAITING;"));
	EXPECT(contains(uiHeader, "bool simulationAdvanced"));
	EXPECT(!contains(uiFrame, "activatePendingActionStreamPlayback();"));
	EXPECT(!contains(uiFrame, "dispatchActionPlaybackFrame();"));
	return true;
}
}

int main()
{
    if (!testDeletionBatchAccounting()) return 1;
    if (!testSerializedVelocityValidation()) return 1;
    if (!testCanonicalCategoryHashValidation()) return 1;
    if (!testBootstrapQuiescentOrderingAndScopedCleanup()) return 1;
    if (!testDetachedMapGuardRemainsStrict()) return 1;
    if (!testRestoredPlayerEntityValidation()) return 1;
    if (!testAdditionalPlayerHashValidationUsesDeclaredVersion()) return 1;
    if (!testLegacyPlayerRosterRequiresRuntimeHash()) return 1;
    if (!testActivationPublicationIsPreparedBeforeMapSwap()) return 1;
    if (!testVersionTwoPreflightValidatesGraphBeforeWorldMutation()) return 1;
    if (!testFailureCleanupAndNormalSaveIsolation()) return 1;
    if (!testReplaySnapshotPublishesPreparedValuesAfterInputUpdate()) return 1;
    if (!testCheckpointLogicalInputSnapshotLifecycle()) return 1;
    if (!testProductionStartupCallsRestoreCompletionAfterNewGame()) return 1;
    if (!testItemUidAllocatorRejectsExhaustedCursor()) return 1;
    if (!testHudWeaponAnimationStateIsPlayerOwned()) return 1;
	if (!testWorldStateClearPreparesRetirementStorageBeforeMutation()) return 1;
	if (!testMapExclusionStorageReleasedByEveryOwner()) return 1;
	if (!testActionReplayDispatchPrecedesInputAndSimulation()) return 1;
	if (!testPlaybackCompletionWaitsForSimulationTick()) return 1;
	if (!testProgressedRestoreUsesOneSimulationHorizon()) return 1;
    std::cout << "Automatia restore lifecycle contracts passed.\n";
    return 0;
}
