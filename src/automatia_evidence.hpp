#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "sam/framework/nlohmann/json.hpp"

class Entity;

namespace AutomatiaEvidence
{

using Json = nlohmann::json;

constexpr std::uint32_t RESULT_VERSION = 1;
constexpr std::uint32_t HASH_VERSION = 14;
constexpr std::uint32_t CANONICAL_DIAGNOSTICS_VERSION = 13;
constexpr std::uint64_t DEFAULT_SAMPLE_INTERVAL = 1;

enum class ResultStatus
{
	PASS,
	FAIL,
	ERROR,
	INCOMPATIBLE,
	TIMEOUT,
	ABORTED
};

const char* resultStatusName(ResultStatus status);

struct InventoryState
{
	std::string stableId;
	std::int32_t type = 0;
	std::int32_t status = 0;
	std::int32_t beatitude = 0;
	std::int32_t count = 0;
	std::uint32_t appearance = 0;
	std::uint32_t uid = 0;
	std::int32_t x = 0;
	std::int32_t y = 0;
	bool identified = false;
	// Native restore metadata, included in the version-2 PLAYER_RUNTIME hash.
	std::uint32_t ownerUid = 0;
	std::uint32_t interactNpcUid = 0;
	bool forcedPickup = false;
	bool droppable = true;
	bool soldToShop = false;
	bool hiddenFromShop = false;
	bool notifyIcon = false;
	bool spellNotifyIcon = false;
	std::uint8_t tradingSkillRequirement = 0;
	bool specialShopConsumable = false;
};

enum class NonPlayerItemContainer : std::uint8_t
{
	NONE,
	INVENTORY,
	VOID_CHEST,
	DETACHED_EQUIPMENT
};

struct NonPlayerEquipmentBindingState
{
	NonPlayerItemContainer container = NonPlayerItemContainer::NONE;
	std::uint64_t ordinal = 0;
};

struct LootbagState
{
	std::uint32_t key = 0;
	std::int32_t spawnX = 0;
	std::int32_t spawnY = 0;
	bool spawnedOnGround = false;
	bool looted = false;
	std::vector<InventoryState> items;
};

// Pointer-free subset of a production active Spell graph. Node/list backlinks
// are intentionally omitted and rebuilt from ownership when a candidate Stat
// is constructed. Sustained/channelled spells are rejected because their
// sustain_node belongs to the process-global channeledSpells lists.
struct SpellElementState
{
	std::int32_t damage = 0;
	std::int32_t damageSecondary = 0;
	std::int32_t durationSecondary = 0;
	double damageMultiplier = 1.0;
	double damageSecondaryMultiplier = 1.0;
	double channeledManaMultiplier = 1.0;
	double durationMultiplier = 0.0;
	double durationSecondaryMultiplier = 0.0;
	std::int32_t channeledManaDuration = 0;
	std::int32_t duration = 0;
	std::string internalName;
	std::int32_t elementId = 0;
	bool canBeLearned = false;
	std::int32_t channeledMana = 0;
	bool fociSpell = false;
	std::vector<SpellElementState> elements;
};

struct ActiveSpellState
{
	std::int32_t id = 0;
	std::string internalName;
	std::int32_t difficulty = 0;
	bool sustain = false;
	bool magicstaff = false;
	bool spellbook = false;
	bool magicGrimoire = false;
	double magicGrimoirePotency = 0.0;
	double magicGrimoireManaReduction = 0.0;
	bool hideFromUi = false;
	std::int32_t rangefinder = 0;
	std::uint32_t casterUid = 0;
	double distance = 0.0;
	double distanceMultiplier = 1.0;
	std::int32_t skillId = 0;
	double castTime = 1.0;
	double castTimeMultiplier = 1.0;
	std::int32_t mana = 1;
	std::int32_t radius = 0;
	double radiusMultiplier = 0.0;
	std::int32_t dropTable = -1;
	std::int32_t lifeTime = 0;
	double lifeTimeMultiplier = 1.0;
	std::int32_t sustainEffectDissipate = -1;
	std::int32_t channelDuration = 0;
	std::int32_t channelEffectStrength = 1;
	std::vector<SpellElementState> elements;
};

struct PlayerSpellMechanicsState
{
	bool complete = false;
	std::array<std::int32_t, 3> sustainedSpellMpUsed{};
	std::array<std::int32_t, 3> baseSpellMpUsed{};
	std::vector<std::pair<std::int32_t, double>> sustainedSpellIdCounters;
	std::vector<std::pair<std::int32_t, std::int32_t>> baseSpellLevelUpProcs;
	std::vector<std::pair<std::int32_t, std::int32_t>> escalatingSpellRngRolls;
};

struct PlayerCompendiumProgressState
{
	bool complete = false;
	std::map<std::string, std::map<std::int32_t, std::int32_t>> itemEvents;
	std::map<std::int32_t,
		std::map<std::string, std::map<std::int32_t, std::int32_t>>> floorEvents;
	double playerDistAccum = 0.0;
	std::uint32_t playerSneakTime = 0;
	std::uint32_t playerAliveTimeMoving = 0;
	std::uint32_t playerAliveTimeStopped = 0;
	std::uint32_t playerAliveTimeTotal = 0;
	std::uint32_t playerGameTimeTotal = 0;
	std::map<std::int32_t, std::uint32_t> playerEquipSlotTime;
	std::map<std::int32_t, std::uint32_t> allyTimeSpent;
};

struct PlayerState
{
	struct RuntimeStatState
	{
		bool complete = false;
		std::int32_t type = 0;
		std::int32_t sex = 0;
		std::uint32_t appearance = 0;
		std::string name;
		std::string customDialogueId;
		std::int32_t maxHp = 0;
		std::int32_t oldHp = 0;
		std::int32_t maxMp = 0;
		std::int32_t experience = 0;
		std::int32_t level = 0;
		std::int32_t gold = 0;
		std::int32_t hunger = 0;
		std::array<std::int32_t, 6> randomAttributes{};
		std::array<std::int32_t, 4> randomVitals{};
		std::int32_t randomLevel = 0;
		std::int32_t randomGold = 0;
		std::vector<std::int32_t> miscFlags;
		std::vector<std::int32_t> levelStatBonuses;
		std::vector<std::int32_t> levelStatTimers;
		std::vector<std::int32_t> proficiencies;
		std::vector<std::uint32_t> effectAccretionTimes;
		std::map<std::string, std::string, std::less<>> attributes;
		bool defending = false;
		std::uint32_t parrying = 0;
		std::uint32_t rangedAccuracyLastTarget = 0;
		double rangedAccuracy = 0.0;
		std::uint32_t rangedAccuracyLastTick = 0;
		std::uint32_t leaderUid = 0;
		std::uint32_t poisonKillerUid = 0;
		std::uint32_t killerUid = 0;
		std::int32_t killerKind = 0;
		std::int32_t killerMonster = 0;
		std::int32_t killerItem = 0;
		std::string killerName;
		std::string obituary;
		std::vector<std::uint32_t> followerUids;
		std::vector<ActiveSpellState> activeSpells;
		// Channelled Spells have two production owners: an Entity child with
		// spellDeconstructor and an alias node in channeledSpells[slot]. The
		// runtime graph records the Entity-child position and slot/index binding;
		// this projection records the pointer-free simulation state.
		std::vector<ActiveSpellState> channeledSpells;
		std::int32_t monsterIdleVar = 0;
		std::vector<std::pair<std::int32_t, std::uint32_t>> itemLastDegradeTicks;
		std::vector<InventoryState> voidChestInventory;
		std::vector<LootbagState> playerLootbags;
	};
	std::int32_t slot = 0;
	double x = 0.0;
	double y = 0.0;
	double z = 0.0;
	double yaw = 0.0;
	double pitch = 0.0;
	double roll = 0.0;
	double velocityX = 0.0;
	double velocityY = 0.0;
	double velocityZ = 0.0;
	std::int32_t hp = 0;
	std::int32_t mp = 0;
	std::int32_t strength = 0;
	std::int32_t dexterity = 0;
	std::int32_t constitution = 0;
	std::int32_t intelligence = 0;
	std::int32_t perception = 0;
	std::int32_t charisma = 0;
	std::int32_t selectedHotbar = -1;
	std::int32_t normalHotbarSelectedSlot = 0;
	std::int32_t magicHotbarSelectedSlot = 0;
	bool magicHotbarActive = false;
	bool magicHotbarToggleLatched = false;
	bool shootMode = false;
	double movementQuickTurnRotation = 0.0;
	std::uint32_t movementQuickTurnStartTicks = 0;
	bool movementDoingQuickTurn = false;
	std::int32_t quickTurnDirection = 1;
	double quickTurnSpeed = 0.20943951023931953;
	bool controlEnabled = true;
	std::int32_t playableFloor = 0;
	std::int32_t authoredMapLayer = 0;
	std::uint32_t entityUid = 0;
	double playerLastX = 0.0;
	double playerLastY = 0.0;
	RuntimeStatState runtimeStat;
	PlayerSpellMechanicsState spellMechanics;
	PlayerCompendiumProgressState compendiumProgress;
	std::vector<std::int32_t> effects;
	std::vector<std::int32_t> effectTimers;
	std::vector<InventoryState> inventory;
	std::vector<InventoryState> equipment;
	// Parallel to equipment; records actual engine slots rather than inferring
	// slot ownership from a compressed list with empty slots omitted.
	std::vector<std::string> equipmentSlots;
	std::vector<std::uint32_t> normalHotbarItemUids;
	std::vector<std::uint32_t> magicHotbarItemUids;
	std::vector<std::vector<std::uint32_t>> alternateHotbarItemUids;
};

// Pointer-free projection of the non-player Stat owned by an actMonster Entity.
// It includes validated value state for inventory, void-chest items, detached
// equipment, active spells, lootbag values, and slot aliases, but omits other
// linked resources and full reconstruction ownership metadata. `complete`
// therefore remains false and this data must never be accepted as native-restorable state.
struct NonPlayerStatProjection
{
	bool present = false;
	bool complete = false;
	bool captureTruncated = false;
	bool editorTemplatesTruncated = false;
	std::string source;
	std::int32_t type = 0;
	std::int32_t sex = 0;
	std::uint32_t appearance = 0;
	std::string name;
	std::string customDialogueId;
	std::int32_t hp = 0;
	std::int32_t maxHp = 0;
	std::int32_t oldHp = 0;
	std::int32_t mp = 0;
	std::int32_t maxMp = 0;
	std::array<std::int32_t, 6> primaryAttributes{};
	std::int32_t experience = 0;
	std::int32_t level = 0;
	std::int32_t gold = 0;
	std::int32_t hunger = 0;
	std::array<std::int32_t, 6> randomAttributes{};
	std::array<std::int32_t, 4> randomVitals{};
	std::int32_t randomLevel = 0;
	std::int32_t randomGold = 0;
	std::vector<std::int32_t> editorItems;
	std::vector<std::string> editorItemStableIds;
	std::vector<std::uint32_t> followerUids;
	bool followerUidsCaptureValid = false;
	bool followerUidsCaptureTruncated = false;
	std::uint32_t rangedAccuracyLastTarget = 0;
	double rangedAccuracy = 0.0;
	std::uint32_t rangedAccuracyLastTick = 0;
	std::vector<std::pair<std::int32_t, std::uint32_t>> itemLastDegradeTicks;
	bool itemLastDegradeTicksCaptureValid = false;
	bool itemLastDegradeTicksCaptureTruncated = false;
	// Diagnostic-only observation of the audio backend channel. The pointer and
	// playback state are never canonical hash inputs or restorable native state.
	bool monsterSoundObservationAvailable = false;
	bool monsterSoundHandlePresent = false;
	bool monsterSoundPlaying = false;
	// Owned Item values preserve list order. Equipment slots bind to exact list
	// ordinals or unique detached-item ordinals without storing addresses.
	// Repeated Item pointers across equipment slots invalidate owned-item capture.
	std::vector<InventoryState> inventory;
	std::vector<InventoryState> voidChestInventory;
	std::vector<InventoryState> detachedEquipment;
	std::array<NonPlayerEquipmentBindingState, 10> equipmentBindings{};
	std::uint64_t inventoryItemCount = 0;
	std::uint64_t voidChestItemCount = 0;
	bool ownedItemsCaptureValid = false;
	bool ownedItemsCaptureTruncated = false;
	std::uint64_t lootbagCount = 0;
	// Number of Item values represented in `lootbags`, not an inferred global UID
	// ownership count. Lootbag Items are copied values and can temporarily share a
	// UID with a source container during a death/drop transfer.
	std::uint64_t lootbagItemCount = 0;
	bool lootbagsCaptureValid = false;
	bool lootbagsCaptureTruncated = false;
	std::vector<LootbagState> lootbags;
	std::uint64_t activeSpellCount = 0;
	bool activeSpellsCaptureValid = false;
	bool activeSpellsCaptureTruncated = false;
	std::vector<ActiveSpellState> activeSpells;
	std::vector<std::int32_t> miscFlags;
	std::vector<std::int32_t> levelStatBonuses;
	std::vector<std::int32_t> levelStatTimers;
	std::vector<std::int32_t> proficiencies;
	std::vector<std::uint8_t> effects;
	std::vector<std::int32_t> effectTimers;
	std::vector<std::uint32_t> effectAccretionTimes;
	bool defending = false;
	std::uint32_t parrying = 0;
	std::uint32_t leaderUid = 0;
	std::uint32_t poisonKillerUid = 0;
	std::uint32_t killerUid = 0;
	std::int32_t killerKind = 0;
	std::int32_t killerMonster = 0;
	std::int32_t killerItem = 0;
	std::string killerName;
	std::string obituary;
	std::int32_t monsterIdleVar = 0;
	std::map<std::string, std::string, std::less<>> attributes;
};

// Versioned, owner-bound value DTO for the future native graph payload. This is
// deliberately a distinct envelope around the diagnostic value projection:
// `NonPlayerStatProjection::complete` remains false and this type alone does
// not grant candidate-restoration capability.
struct OwnedStatWireV1
{
	static constexpr std::uint32_t VERSION = 1;
	std::uint32_t ownerEntityUid = 0;
	NonPlayerStatProjection state;
};

struct EntityState
{
	std::uint32_t uid = 0;
	std::int32_t persistentId = 0;
	std::string kind;
	std::int32_t sprite = 0;
	std::int32_t playableFloor = 0;
	std::int32_t authoredMapLayer = 0;
	std::uint64_t ticks = 0;
	double x = 0.0;
	double y = 0.0;
	double z = 0.0;
	double yaw = 0.0;
	double pitch = 0.0;
	double roll = 0.0;
	double velocityX = 0.0;
	double velocityY = 0.0;
	double velocityZ = 0.0;
	std::uint32_t parentUid = 0;
	std::int32_t parentPersistentId = 0;
	std::vector<std::int32_t> skills;
	std::vector<double> floatingSkills;
	std::vector<std::uint8_t> flags;
	std::string text;
	bool textCaptureTruncated = false;
	std::uint64_t textOriginalSize = 0;
	// Runtime map-list order distinguishes production Entities that intentionally
	// share Barony's reserved UID -3 sentinel. This is not part of canonical
	// gameplay hashing, but is required for lossless graph restoration.
	std::uint64_t registrationOrder = 0;
	// Callback identity is populated only for explicitly supported runtime
	// sentinels. Other callbacks remain governed by the engine graph validator.
	std::string callbackIdentity;
	// Present only for non-player Entity-owned Stat data. This projection is
	// intentionally not part of the native capsule payload until all owned lists
	// and pointer relationships can be reconstructed losslessly.
	NonPlayerStatProjection nonPlayerStat;
};

struct RngState
{
	std::string name;
	bool seeded = false;
	std::uint32_t seedSize = 0;
	std::uint32_t index1 = 0;
	std::uint32_t index2 = 0;
	std::uint64_t bytesRead = 0;
	std::array<std::uint8_t, 256> seed{};
	std::array<std::uint8_t, 256> buffer{};
};

struct Snapshot
{
	std::uint64_t tick = 0;
	std::string map;
	std::string mapInstance;
	std::int32_t level = 0;
	std::uint32_t mapSeed = 0;
	PlayerState player;
	// Deterministically ordered, fully captured Player/Stat projections for every
	// active map-owned slot. Empty preserves legacy synthetic snapshot fixtures.
	std::vector<PlayerState> playerSlots;
	std::vector<EntityState> entities;
	std::vector<std::string> mapFeatures;
	std::vector<std::string> playableZFeatures;
	std::vector<std::pair<std::string, std::uint64_t>> gameplayTimers;
	std::vector<RngState> rng;
};

enum class SnapshotPhase
{
	// Captured at the end of gameLogic() for the fixed simulation step whose
	// current logical tick is still in `ticks`; handleEvents increments ticks
	// only after gameLogic() returns. Input dispatch/consumption are separate
	// event records and are not implied by this phase name.
	POST_SIMULATION,
	// Captured after capsule restore validation and player/map binding, before
	// the first post-restore gameLogic() step. This is not interchangeable with
	// CHECKPOINT_BOUNDARY: map/entity materialization can still differ here.
	CHECKPOINT_RESTORE,
	// Captured from a live, already-running source world while arming its
	// checkpoint, before recording begins and before the next gameLogic() step.
	CHECKPOINT_BOUNDARY
};

const char* snapshotPhaseName(SnapshotPhase phase);

struct Hashes
{
	std::uint64_t root = 0;
	std::uint64_t diagnosticRoot = 0;
	std::map<std::string, std::uint64_t> categories;
	std::map<std::string, std::uint64_t> diagnosticCategories;
};

Hashes hashSnapshot(const Snapshot& snapshot,
	std::uint32_t hashVersion = HASH_VERSION);
Json snapshotToJson(const Snapshot& snapshot, const Hashes* hashes = nullptr,
	bool includeRuntimeDiagnostics = false);
Json canonicalDiagnosticsToJson(const Snapshot& snapshot, SnapshotPhase phase);
bool makeOwnedStatWireV1(std::uint32_t ownerEntityUid,
	const NonPlayerStatProjection& projection, OwnedStatWireV1& output,
	std::string& error);
bool ownedStatWireV1FromJson(const Json& value, OwnedStatWireV1& output,
	std::string& error);
Json ownedStatWireV1ToJson(const OwnedStatWireV1& wire);
bool captureOwnedStatWireV1FromEntity(const ::Entity& entity,
	std::uint32_t ownerEntityUid, OwnedStatWireV1& output, std::string& error);
std::string hashToHex(std::uint64_t hash);

struct RunConfig
{
	std::string outputRoot;
	std::string runId;
	std::string testName = "automatia_run";
	std::string build;
	std::string map;
	std::string platform = "windows";
	std::uint32_t replayVersion = 0;
	std::uint32_t capsuleVersion = 0;
	std::string vrProvider = "LIVE";
	std::uint32_t vrReplayVersion = 0;
	std::string vrTrackingSpace;
	std::uint32_t resolutionWidth = 0;
	std::uint32_t resolutionHeight = 0;
	std::string gameMode;
	std::uint64_t sampleInterval = DEFAULT_SAMPLE_INTERVAL;
	bool screenshots = false;
};

struct Assertion
{
	std::string kind;
	std::string value;
};

bool parseAssertion(const std::string& expression, Assertion& assertion,
	std::string& error);

class Controller
{
public:
	bool begin(const RunConfig& config, std::string& error);
	bool loadReferenceTimeline(const std::string& path, std::string& error);
	void addAssertion(const Assertion& assertion);
	void recordEvent(const std::string& event, const Json& fields = Json::object());
	void recordSnapshot(const Snapshot& snapshot, bool force = false,
		SnapshotPhase phase = SnapshotPhase::POST_SIMULATION);
	void recordUiState(const Json& state, std::uint64_t tick);
	void recordVrState(const Json& state, std::uint64_t tick);
	void requestScreenshot(const std::string& reason, std::uint64_t tick);
	bool consumeScreenshot(std::string& path, std::string& reason);
	void recordScreenshot(const std::string& path, const std::string& reason,
		std::uint64_t tick, bool captured);
	void complete(ResultStatus requestedStatus, const std::string& message = "");
	void fail(ResultStatus status, const std::string& category,
		const std::string& message);
	bool enabled() const;
	bool screenshotsEnabled() const;
	bool completed() const;
	const std::string& runDirectory() const;
	ResultStatus status() const;

private:
	struct ReferenceState
	{
		std::map<std::string, std::uint64_t> categories;
		std::map<std::string, std::uint64_t> diagnosticCategories;
		std::uint64_t root = 0;
	};

	bool evaluateAssertions(const Snapshot& snapshot, const Hashes& hashes);
	void writeResult();
	void writeMetadata(const RunConfig& config);
	void writeJsonLine(const std::string& serializedDocument);
	void writeState(const Snapshot& snapshot, const Hashes& hashes,
		SnapshotPhase phase, std::uint32_t sampleOrdinal);
	void compareReference(const Snapshot& snapshot, const Hashes& hashes,
		SnapshotPhase phase, std::uint32_t sampleOrdinal);
	void addFailureCategory(const std::string& category);

	bool active = false;
	bool resultWritten = false;
	RunConfig config;
	std::string directory;
	std::string timelinePath;
	std::string logPath;
	ResultStatus currentStatus = ResultStatus::PASS;
	std::string message;
	std::uint64_t startTick = 0;
	std::uint64_t endTick = 0;
	bool hasStartTick = false;
	std::uint64_t firstDivergenceTick = 0;
	std::string firstDivergencePhase;
	std::uint32_t firstDivergenceSampleOrdinal = 0;
	bool hasDivergence = false;
	std::uint64_t replayDispatchedEvents = 0;
	std::uint64_t replayConsumedEvents = 0;
	std::uint64_t lastReplayInputTick = 0;
	bool hasReplayInputTick = false;
	std::vector<std::string> failureCategories;
	std::vector<std::string> assertionFailures;
	std::map<std::pair<std::uint64_t, std::string>, ReferenceState> reference;
	std::map<std::uint64_t, std::uint32_t> tickSampleOrdinals;
	std::vector<Assertion> assertions;
	Snapshot lastSnapshot;
	Hashes lastHashes;
	bool hasLastSnapshot = false;
	Json lastUiState = Json::object();
	bool hasUiState = false;
	Json lastVrState = Json::object();
	bool hasVrState = false;
	std::deque<std::pair<std::string, std::uint64_t>> screenshotQueue;
};

Controller& controller();

} // namespace AutomatiaEvidence
