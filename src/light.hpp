/*-------------------------------------------------------------------------------

	BARONY
	File: light.hpp
	Desc: prototypes for light.cpp, light-related types and prototypes

	Copyright 2013-2016 (c) Turning Wheel LLC, all rights reserved.
	See LICENSE for details.

-------------------------------------------------------------------------------*/
#pragma once

#include <cstdint>
// ============================================================
// LAYERED LIGHTMAP HELPERS
//
// Lightmap data is stored one complete 2D layer after another:
//
// layer 0: width * height entries
// layer 1: width * height entries
// layer 2: width * height entries
// ...
//
// Keeping layer 0 first preserves compatibility with code that
// still treats the lightmap as an ordinary 2D array.
// ============================================================

static inline int clampLightmapLayer(int layer)
{
	return std::max(
		0,
		std::min(layer, MAPLAYERS - 1)
	);
}

static inline size_t lightmapLayerArea(
	int width,
	int height
)
{
	return static_cast<size_t>(width)
		* static_cast<size_t>(height);
}

static inline size_t lightmapIndex3D(
	int x,
	int y,
	int layer,
	int width,
	int height
)
{
	layer = clampLightmapLayer(layer);

	return static_cast<size_t>(y)
		+ static_cast<size_t>(x) * height
		+ static_cast<size_t>(layer)
			* lightmapLayerArea(width, height);
}

static inline size_t lightmapSize3D(
	int width,
	int height
)
{
	return lightmapLayerArea(width, height)
		* MAPLAYERS;
}

static inline size_t lightmapSmoothedIndex3D(
	int x,
	int y,
	int layer,
	int width,
	int height
)
{
	const size_t paddedLayerArea =
		static_cast<size_t>(width + 2)
		* static_cast<size_t>(height + 2);

	return static_cast<size_t>(y)
		+ static_cast<size_t>(x) * (height + 2)
		+ static_cast<size_t>(clampLightmapLayer(layer))
			* paddedLayerArea;
}

static inline size_t lightmapSmoothedSize3D(
	int width,
	int height
)
{
	return static_cast<size_t>(width + 2)
		* static_cast<size_t>(height + 2)
		* MAPLAYERS;
}
static inline int entityZToLightmapLayer(real_t z)
{
	const int layer = static_cast<int>(
		std::round(-z / 16.0)
	);

	return clampLightmapLayer(layer);
}

// Z3.3C: layer-authored playable floors share the legacy global 3D light
// volume because they are one continuous authored structure. Only legacy
// explicit FLOR geometry keeps independent raw/smoothed lightmap buffers.
struct PlayableFloorLightmapBuffers
{
	std::vector<vec4_t> lightmap[MAXPLAYERS + 1];
	std::vector<vec4_t> lightmapSmoothed[MAXPLAYERS + 1];
};

using AdditionalPlayableFloorLightmaps =
	std::unordered_map<PlayableFloorId, PlayableFloorLightmapBuffers>;

extern AdditionalPlayableFloorLightmaps additionalPlayableFloorLightmaps;

std::vector<vec4_t>& lightmapForPlayableFloor(
	int index,
	PlayableFloorId playableFloor,
	int width,
	int height);
std::vector<vec4_t>& lightmapSmoothedForPlayableFloor(
	int index,
	PlayableFloorId playableFloor,
	int width,
	int height);
void clearAdditionalPlayableFloorLightmaps();
void swapAdditionalPlayableFloorLightmaps(
	AdditionalPlayableFloorLightmaps& other);
enum LightSourceTag : Uint8
{
	LIGHT_SOURCE_UNKNOWN = 0,
	LIGHT_SOURCE_NPC_TORCH,
	LIGHT_SOURCE_NPC_LANTERN,
	LIGHT_SOURCE_NPC_SHARD,
	LIGHT_SOURCE_NPC_BURNING,
	LIGHT_SOURCE_PLAYER_BURNING,
	LIGHT_SOURCE_PLAYER_TORCH,
	LIGHT_SOURCE_PLAYER_LANTERN,
	LIGHT_SOURCE_PLAYER_SHARD,
	LIGHT_SOURCE_PLAYER_FOCI_RED,
	LIGHT_SOURCE_PLAYER_FOCI_BLUE,
	LIGHT_SOURCE_PLAYER_FOCI_PURPLE,
	LIGHT_SOURCE_PLAYER_FOCI_YELLOW,
	LIGHT_SOURCE_PLAYER_FOCI_BROWN,
	LIGHT_SOURCE_PLAYER_FOCI_DARK,
	LIGHT_SOURCE_PLAYER_FOCI_LIGHT,
	LIGHT_SOURCE_PLAYER_SNEAKING,
	LIGHT_SOURCE_PLAYER_AMBIENT,
	LIGHT_SOURCE_PLAYER_AMBIENT_ENSEMBLE,
	LIGHT_SOURCE_PLAYER_AMBIENT_RAT,
	LIGHT_SOURCE_PLAYER_AMBIENT_RAT_SNEAKING,
	LIGHT_SOURCE_PLAYER_AMBIENT_SPIDER,
	LIGHT_SOURCE_PLAYER_AMBIENT_SPIDER_SNEAKING,
	LIGHT_SOURCE_PLAYER_AMBIENT_TROLL,
	LIGHT_SOURCE_PLAYER_AMBIENT_TROLL_SNEAKING,
	LIGHT_SOURCE_PLAYER_AMBIENT_IMP,
	LIGHT_SOURCE_PLAYER_AMBIENT_IMP_SNEAKING,
	LIGHT_SOURCE_MISTFORM_GLOW,
	LIGHT_SOURCE_ORB_BLUE,
	LIGHT_SOURCE_ORB_RED,
	LIGHT_SOURCE_ORB_PURPLE,
	LIGHT_SOURCE_ORB_GREEN,
	LIGHT_SOURCE_GHOST_YELLOW,
	LIGHT_SOURCE_GHOST_GREEN,
	LIGHT_SOURCE_GHOST_RED,
	LIGHT_SOURCE_GHOST_PINK,
	LIGHT_SOURCE_GHOST_WHITE,
	LIGHT_SOURCE_GHOST_YELLOW_SNEAKING_AMBIENT,
	LIGHT_SOURCE_GHOST_GREEN_SNEAKING_AMBIENT,
	LIGHT_SOURCE_GHOST_RED_SNEAKING_AMBIENT,
	LIGHT_SOURCE_GHOST_PINK_SNEAKING_AMBIENT,
	LIGHT_SOURCE_GHOST_WHITE_SNEAKING_AMBIENT,
	// Keep new source tags at the end so existing in-memory identifiers remain stable
	// while callback-owned magic Light resources gain typed IDs.
	LIGHT_SOURCE_MAGIC_LIGHT,
		LIGHT_SOURCE_MAGIC_LIGHT_FLICKER,
		LIGHT_SOURCE_MAGIC_SHADE,
		LIGHT_SOURCE_MAGIC_SHADE_FLICKER,
		LIGHT_SOURCE_ASSIST_SHRINE,
		LIGHT_SOURCE_WALL_TORCH,
		LIGHT_SOURCE_WALL_TORCH_FLICKER
};

LightSourceTag lightSourceTagForName(const char* name);
// Returns the canonical LightDef key for a source tag, or nullptr when the
// tag is unknown or has no stable authored definition. This is a name lookup,
// not permission to recreate a runtime light without its map-affine ownership.
const char* lightSourceNameForTag(LightSourceTag sourceTag);

typedef struct light_t
{
	Sint32 x, y;
	Sint32 radius;
	Sint32 layer;
	/*
	 * One authored-stack light can contribute to several structural slices.
	 * Slice zero is always `layer`, preserving the legacy light->tiles access
	 * used by torch repair code. Remaining slices are attenuated, geometry-
	 * gated spill into adjacent authored layers; explicit FLOR worlds retain a
	 * single isolated slice.
	 */
	Sint32 contributionLayerCount;
	Sint32 contributionLayers[MAPLAYERS];
	PlayableFloorId playableFloor;
	vec4_t* tiles; // layer-major: contribution slice, then local x/y tile
	int index; // which lightmap this actually exists in
	Uint8 sourceTag; // stable identifier for callers that can reuse a light field

	// a pointer to the light's location in a list
	node_t* node;
} light_t;

// Stable within a matching production build. Covers all value fields and the
// generated per-tile contribution payload, but intentionally excludes pointers.
std::uint64_t runtimeLightFieldFingerprint(const light_t& light) noexcept;

// Replaces a reconstructed Light's cached contribution slices with the exact
// captured runtime field without changing shared lightmap sums. Candidate restore
// applies all validated cached fields once, in their captured Light-list order,
// after reconstruction is complete. The caller must have bound the candidate map
// and floor lightmaps as the active runtime context. Ownership and fingerprint
// validation remain mandatory at the caller.
bool restoreRuntimeLightContributionField(
	light_t& light,
	const Sint32* contributionLayers,
	Sint32 contributionLayerCount,
	const vec4_t* contributions,
	std::size_t contributionCount
);

// Builds the production Light field for candidate activation without adding the
// generated field to shared lightmaps. The captured field is installed separately
// before the ordered aggregate is applied.
light_t* buildRuntimeLightFieldOnPlayableFloor(
	int index,
	Sint32 x,
	Sint32 y,
	PlayableFloorId playableFloor,
	Sint32 layer,
	Sint32 radius,
	float r,
	float g,
	float b,
	float a,
	float exp,
	bool shadows
);

// Applies already-validated runtime Light fields to the active candidate's raw
// lightmaps in the exact list order supplied by the captured graph.
bool applyRuntimeLightContributionFieldsInOrder(
	const std::vector<const light_t*>& orderedLights
);

light_t* lightSphereShadow(
	int index,
	Sint32 x,
	Sint32 y,
	Sint32 radius,
	float r,
	float g,
	float b,
	float a,
	float exp
);

light_t* lightSphereShadow(
	int index,
	Sint32 x,
	Sint32 y,
	Sint32 layer,
	Sint32 radius,
	float r,
	float g,
	float b,
	float a,
	float exp
);

light_t* lightSphere(
	int index,
	Sint32 x,
	Sint32 y,
	Sint32 radius,
	float r,
	float g,
	float b,
	float a,
	float exp
);

light_t* lightSphere(
	int index,
	Sint32 x,
	Sint32 y,
	Sint32 layer,
	Sint32 radius,
	float r,
	float g,
	float b,
	float a,
	float exp
);

light_t* newLight(
	int index,
	Sint32 x,
	Sint32 y,
	Sint32 radius
);

light_t* newLight(
	int index,
	Sint32 x,
	Sint32 y,
	Sint32 layer,
	Sint32 radius
);
light_t* newLightOnPlayableFloor(
	int index,
	Sint32 x,
	Sint32 y,
	PlayableFloorId playableFloor,
	Sint32 layer,
	Sint32 radius
);

light_t* lightSphereShadowOnPlayableFloor(
	int index,
	Sint32 x,
	Sint32 y,
	PlayableFloorId playableFloor,
	Sint32 layer,
	Sint32 radius,
	float r,
	float g,
	float b,
	float a,
	float exp
);

light_t* lightSphereOnPlayableFloor(
	int index,
	Sint32 x,
	Sint32 y,
	PlayableFloorId playableFloor,
	Sint32 layer,
	Sint32 radius,
	float r,
	float g,
	float b,
	float a,
	float exp
);

bool loadLights(bool forceLoadBaseDirectory = false);
light_t* addLight(
	Sint32 x,
	Sint32 y,
	const char* name,
	int range_bonus = 0,
	int index = 0
);
light_t* addLight(
	Sint32 x,
	Sint32 y,
	Sint32 layer,
	const char* name,
	int range_bonus = 0,
	int index = 0
);
light_t* addLightOnPlayableFloor(
	Sint32 x,
	Sint32 y,
	PlayableFloorId playableFloor,
	Sint32 layer,
	const char* name,
	int range_bonus = 0,
	int index = 0
);

struct LightDef {
    int radius = 0;
    float r = 0.f;
    float g = 0.f;
    float b = 0.f;
	float a = 0.f;
    float falloff_exp = 1.f;
    bool shadows = false;
};
extern std::unordered_map<std::string, LightDef> lightDefs;
