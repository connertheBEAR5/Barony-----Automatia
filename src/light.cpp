/*-------------------------------------------------------------------------------

	BARONY
	File: light.cpp
	Desc: light spawning code

	Copyright 2013-2016 (c) Turning Wheel LLC, all rights reserved.
	See LICENSE for details.

-------------------------------------------------------------------------------*/

#include "main.hpp"
#include "light.hpp"
#include "draw.hpp"

AdditionalPlayableFloorLightmaps additionalPlayableFloorLightmaps;

namespace
{
void ensurePlayableFloorLightmapDimensions(
	PlayableFloorLightmapBuffers& buffers,
	int width,
	int height)
{
	const std::size_t rawSize = lightmapSize3D(width, height);
	const std::size_t smoothedSize = lightmapSmoothedSize3D(width, height);
	for ( int index = 0; index < MAXPLAYERS + 1; ++index )
	{
		if ( buffers.lightmap[index].size() != rawSize )
		{
			buffers.lightmap[index].assign(rawSize, vec4_t{});
		}
		if ( buffers.lightmapSmoothed[index].size() != smoothedSize )
		{
			buffers.lightmapSmoothed[index].assign(smoothedSize, vec4_t{});
		}
	}
}

struct LightFalloffCache
{
	std::vector<float> values;
	std::vector<unsigned int> generations;
	unsigned int generation = 0;

	void begin(const std::size_t requiredSize)
	{
		if ( values.size() < requiredSize )
		{
			values.resize(requiredSize);
			generations.resize(requiredSize, 0);
		}
		++generation;
		if ( generation == 0 )
		{
			std::fill(generations.begin(), generations.end(), 0);
			generation = 1;
		}
	}

	float get(
		const std::size_t index,
		const int distanceSquared,
		const float exponent,
		const float inverseRadius)
	{
		if ( generations[index] != generation )
		{
			const float distance = powf(
				static_cast<float>(distanceSquared), exponent);
			values[index] = std::min<float>(
				distance * inverseRadius, 1.0f);
			generations[index] = generation;
		}
		return values[index];
	}
};

static thread_local LightFalloffCache lightFalloffCache;
}

std::uint64_t runtimeLightFieldFingerprint(const light_t& light) noexcept
{
	if (light.radius <= 0 || light.radius > 128
		|| light.contributionLayerCount <= 0
		|| light.contributionLayerCount > MAPLAYERS || !light.tiles)
	{
		return 0;
	}
	std::uint64_t hash = UINT64_C(14695981039346656037);
	const auto mixBytes = [&hash](const auto& value) {
		const auto* const bytes = reinterpret_cast<const unsigned char*>(&value);
		for (std::size_t index = 0; index < sizeof(value); ++index)
		{
			hash ^= bytes[index];
			hash *= UINT64_C(1099511628211);
		}
	};
	mixBytes(light.x);
	mixBytes(light.y);
	mixBytes(light.radius);
	mixBytes(light.layer);
	mixBytes(light.contributionLayerCount);
	for (int index = 0; index < light.contributionLayerCount; ++index)
	{
		if (light.contributionLayers[index] < 0
			|| light.contributionLayers[index] >= MAPLAYERS)
		{
			return 0;
		}
		mixBytes(light.contributionLayers[index]);
	}
	mixBytes(light.playableFloor);
	mixBytes(light.index);
	mixBytes(light.sourceTag);
	const std::size_t diameter = static_cast<std::size_t>(light.radius) * 2 + 1;
	const std::size_t tilesPerLayer = diameter * diameter;
	for (int layer = 0; layer < light.contributionLayerCount; ++layer)
	{
		for (std::size_t tileIndex = 0; tileIndex < tilesPerLayer; ++tileIndex)
		{
			const vec4_t& tile = light.tiles[
				static_cast<std::size_t>(layer) * tilesPerLayer + tileIndex];
			mixBytes(tile.x);
			mixBytes(tile.y);
			mixBytes(tile.z);
			mixBytes(tile.w);
		}
	}
	return hash == 0 ? UINT64_C(1) : hash;
}

bool restoreRuntimeLightContributionField(
	light_t& light,
	const Sint32* const contributionLayers,
	const Sint32 contributionLayerCount,
	const vec4_t* const contributions,
	const std::size_t contributionCount)
{
	if (!contributionLayers || !contributions
		|| light.radius <= 0 || light.radius > 128
		|| light.x < 0 || light.y < 0
		|| light.x >= static_cast<Sint32>(map.width)
		|| light.y >= static_cast<Sint32>(map.height)
		|| light.layer < 0 || light.layer >= MAPLAYERS
		|| !map.playableFloors.hasFloor(light.playableFloor)
		|| light.index < 0 || light.index > MAXPLAYERS
		|| contributionLayerCount <= 0
		|| contributionLayerCount > MAPLAYERS
		|| contributionLayers[0] != light.layer
		|| !light.tiles
		|| light.contributionLayerCount <= 0
		|| light.contributionLayerCount > MAPLAYERS)
	{
		return false;
	}
	const std::size_t diameter = static_cast<std::size_t>(light.radius) * 2U + 1U;
	const std::size_t tilesPerLayer = diameter * diameter;
	if (tilesPerLayer > std::numeric_limits<std::size_t>::max()
		/ static_cast<std::size_t>(contributionLayerCount)
		|| contributionCount != tilesPerLayer
			* static_cast<std::size_t>(contributionLayerCount)
		|| contributionCount > std::numeric_limits<std::size_t>::max()
			/ sizeof(vec4_t))
	{
		return false;
	}
	bool seenLayers[MAPLAYERS] = {};
	for (Sint32 index = 0; index < contributionLayerCount; ++index)
	{
		const Sint32 layer = contributionLayers[index];
		if (layer < 0 || layer >= MAPLAYERS || seenLayers[layer])
		{
			return false;
		}
		seenLayers[layer] = true;
	}
	for (std::size_t index = 0; index < contributionCount; ++index)
	{
		const vec4_t& value = contributions[index];
		if (!std::isfinite(value.x) || !std::isfinite(value.y)
			|| !std::isfinite(value.z) || !std::isfinite(value.w))
		{
			return false;
		}
	}
	const std::size_t oldCount = tilesPerLayer
		* static_cast<std::size_t>(light.contributionLayerCount);
	for (std::size_t index = 0; index < oldCount; ++index)
	{
		const vec4_t& value = light.tiles[index];
		if (!std::isfinite(value.x) || !std::isfinite(value.y)
			|| !std::isfinite(value.z) || !std::isfinite(value.w))
		{
			return false;
		}
	}
	for (Sint32 index = 0; index < light.contributionLayerCount; ++index)
	{
		const Sint32 layer = light.contributionLayers[index];
		if (layer < 0 || layer >= MAPLAYERS)
		{
			return false;
		}
	}
	const std::size_t newBytes = contributionCount * sizeof(vec4_t);
	auto* const replacement = static_cast<vec4_t*>(std::malloc(newBytes));
	if (!replacement)
	{
		return false;
	}
	std::memcpy(replacement, contributions, newBytes);

	std::free(light.tiles);
	light.tiles = replacement;
	light.contributionLayerCount = contributionLayerCount;
	std::fill(std::begin(light.contributionLayers),
		std::end(light.contributionLayers), 0);
	std::copy(contributionLayers,
		contributionLayers + contributionLayerCount, light.contributionLayers);
	return true;
}

std::vector<vec4_t>& lightmapForPlayableFloor(
	int index,
	PlayableFloorId playableFloor,
	int width,
	int height)
{
	index = std::max(0, std::min(index, MAXPLAYERS));
	if ( playableFloor == DEFAULT_PLAYABLE_FLOOR
		|| map.playableFloorUsesAuthoredLayerStack(playableFloor) )
	{
		/*
		 * Layer-authored floors share one world-space light volume. A floor
		 * transition changes collision height, not which lights exist. Legacy
		 * explicit FLOR geometry keeps its isolated light buffers.
		 */
		const std::size_t expected = lightmapSize3D(width, height);
		if ( lightmaps[index].size() != expected )
		{
			lightmaps[index].assign(expected, vec4_t{});
		}
		return lightmaps[index];
	}

	auto& buffers = additionalPlayableFloorLightmaps[playableFloor];
	ensurePlayableFloorLightmapDimensions(buffers, width, height);
	return buffers.lightmap[index];
}

std::vector<vec4_t>& lightmapSmoothedForPlayableFloor(
	int index,
	PlayableFloorId playableFloor,
	int width,
	int height)
{
	index = std::max(0, std::min(index, MAXPLAYERS));
	if ( playableFloor == DEFAULT_PLAYABLE_FLOOR
		|| map.playableFloorUsesAuthoredLayerStack(playableFloor) )
	{
		const std::size_t expected = lightmapSmoothedSize3D(width, height);
		if ( lightmapsSmoothed[index].size() != expected )
		{
			lightmapsSmoothed[index].assign(expected, vec4_t{});
		}
		return lightmapsSmoothed[index];
	}

	auto& buffers = additionalPlayableFloorLightmaps[playableFloor];
	ensurePlayableFloorLightmapDimensions(buffers, width, height);
	return buffers.lightmapSmoothed[index];
}

void clearAdditionalPlayableFloorLightmaps()
{
	additionalPlayableFloorLightmaps.clear();
}

void swapAdditionalPlayableFloorLightmaps(
	AdditionalPlayableFloorLightmaps& other)
{
	additionalPlayableFloorLightmaps.swap(other);
}

/*-------------------------------------------------------------------------------

	lightSphereShadow

	Adds a circle of light to the lightmap at x and y with the supplied
	radius and color; casts shadows against walls

-------------------------------------------------------------------------------*/
struct LightTileQuery
{
	const Sint32* tiles = nullptr;
	bool authoredLayerStack = false;
	bool missingTilesBlock = false;
};

static LightTileQuery makeLightTileQuery(
	const PlayableFloorId playableFloor)
{
	LightTileQuery query;
	query.authoredLayerStack =
		map.playableFloorUsesAuthoredLayerStack(playableFloor)
		&& map.hasAuthoredPlayableFloorStack();
	if ( query.authoredLayerStack )
	{
		query.tiles = map.tilesForPlayableFloorRendering(playableFloor);
		// Preserve the old conservative result when an authored map buffer is
		// unexpectedly unavailable.
		query.missingTilesBlock = true;
	}
	else
	{
		query.tiles = map.tilesForPlayableFloor(playableFloor);
	}
	return query;
}

static inline bool lightWallBlocksAtLayer(
	int x,
	int y,
	int blockingLayer,
	const LightTileQuery& query
)
{
	if ( x < 0
		|| y < 0
		|| x >= map.width
		|| y >= map.height )
	{
		return true;
	}

	if ( !query.tiles )
	{
		return query.missingTilesBlock;
	}

	const std::size_t index = static_cast<std::size_t>(blockingLayer)
		+ static_cast<std::size_t>(y) * MAPLAYERS
		+ static_cast<std::size_t>(x) * MAPLAYERS * map.height;
	const Sint32 tile = query.tiles[index];

	return tile != 0
		&& tile != TRANSPARENT_TILE;
}

static bool lightTileVisibleAtLayer(
	const int sourceX,
	const int sourceY,
	const int targetX,
	const int targetY,
	const int lightLayer,
	const LightTileQuery& query,
	const int dx,
	const int dy)
{
	const int dxabs = abs(dx);
	const int dyabs = abs(dy);
	const int stepX = sgn(dx);
	const int stepY = sgn(dy);
	const int layer = clampLightmapLayer(lightLayer);
	int blockingLayer = layer == 0 ? OBSTACLELAYER : layer;
	if ( query.authoredLayerStack )
	{
		/*
		 * A structural light slice N illuminates the walkable space above
		 * authored floor N. Its horizontal walls therefore live on N +
		 * OBSTACLELAYER. Treating authored floor N itself as the wall made an
		 * upstairs light stop at the first otherwise ordinary floor tile.
		 * Keep the legacy layer-N rule for ordinary one-floor maps (including
		 * main-menu maps), where nonzero light layers predate playable Z and
		 * layer N + 1 may be a ceiling rather than that light's wall mask.
		 */
		blockingLayer = layer + OBSTACLELAYER;
		if ( blockingLayer >= MAPLAYERS )
		{
			return false;
		}
	}
	real_t a0 = dyabs * .5;
	real_t b0 = dxabs * .5;
	int rayX = targetX;
	int rayY = targetY;

	if ( dxabs >= dyabs )
	{
		for ( int i = 0; i < dxabs; ++i )
		{
			rayX -= stepX;
			b0 += dyabs;
			if ( b0 >= dxabs )
			{
				b0 -= dxabs;
				rayY -= stepY;
			}
			if ( lightWallBlocksAtLayer(
					rayX, rayY, blockingLayer, query) )
			{
				return rayX == targetX && rayY == targetY;
			}
		}
	}
	else
	{
		for ( int i = 0; i < dyabs; ++i )
		{
			rayY -= stepY;
			a0 += dxabs;
			if ( a0 >= dyabs )
			{
				a0 -= dyabs;
				rayX -= stepX;
			}
			if ( lightWallBlocksAtLayer(
					rayX, rayY, blockingLayer, query) )
			{
				return rayX == targetX && rayY == targetY;
			}
		}
	}
	return true;
}

static bool lightCrossesOpenStructuralLayers(
	const int sourceX,
	const int sourceY,
	const int sourceLayer,
	const int targetLayer,
	const LightTileQuery& query,
	const int dx,
	const int dy)
{
	if ( sourceLayer == targetLayer )
	{
		return true;
	}
	if ( !query.authoredLayerStack )
	{
		return false;
	}
	if ( !query.tiles )
	{
		return false;
	}

	const int direction = targetLayer > sourceLayer ? 1 : -1;
	const int crossings = abs(targetLayer - sourceLayer);
	for ( int step = 1; step <= crossings; ++step )
	{
		/*
		 * Sample each crossed structural plane along the 3D ray, rather than
		 * copying a lower light straight upward at the target column. This lets
		 * openings form attenuated cones while solid authored floors/ceilings
		 * continue to block light transport.
		 */
		const real_t interpolation =
			(static_cast<real_t>(step) - 0.5) / crossings;
		const int sampleX = static_cast<int>(std::floor(
			sourceX + dx * interpolation + 0.5));
		const int sampleY = static_cast<int>(std::floor(
			sourceY + dy * interpolation + 0.5));
		if ( sampleX < 0 || sampleY < 0
			|| sampleX >= map.width || sampleY >= map.height )
		{
			return false;
		}
		const int boundaryLayer = direction > 0
			? sourceLayer + step
			: sourceLayer - step + 1;
		const Sint32 boundaryTile = query.tiles[
			static_cast<std::size_t>(boundaryLayer)
			+ static_cast<std::size_t>(sampleY) * MAPLAYERS
			+ static_cast<std::size_t>(sampleX) * MAPLAYERS * map.height];
		if ( boundaryTile != 0 && boundaryTile != TRANSPARENT_TILE )
		{
			return false;
		}
	}
	return true;
}

static void prepareLightContributionLayers(light_t& light, const float falloffExp)
{
	if ( light.radius <= 0
		|| !map.playableFloorUsesAuthoredLayerStack(light.playableFloor)
		|| !map.hasAuthoredPlayableFloorStack() )
	{
		return;
	}

	int count = 1;
	const bool usePowerFalloff = falloffExp != 1.f;
	for ( int candidate = 0; candidate < MAPLAYERS; ++candidate )
	{
		if ( candidate == light.layer )
		{
			continue;
		}
		const int verticalDistanceSquared =
			(candidate - light.layer) * (candidate - light.layer);
		const float verticalDistance = usePowerFalloff
			? powf(static_cast<float>(verticalDistanceSquared), falloffExp)
			: static_cast<float>(verticalDistanceSquared);
		if ( verticalDistance < light.radius )
		{
			light.contributionLayers[count++] = candidate;
		}
	}
	if ( count <= 1 )
	{
		return;
	}

	const std::size_t tilesPerLayer = static_cast<std::size_t>(
		(light.radius * 2 + 1) * (light.radius * 2 + 1));
	const std::size_t oldBytes = sizeof(vec4_t) * tilesPerLayer;
	const std::size_t newBytes = oldBytes * static_cast<std::size_t>(count);
	void* resized = std::realloc(light.tiles, newBytes);
	if ( !resized )
	{
		printlog("failed to expand structural light contribution storage!\n");
		exit(1);
	}
	light.tiles = static_cast<vec4_t*>(resized);
	memset(
		reinterpret_cast<Uint8*>(light.tiles) + oldBytes,
		0,
		newBytes - oldBytes);
	light.contributionLayerCount = count;
}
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
)
{
	return lightSphereShadowOnPlayableFloor(
		index,
		x,
		y,
		activeRuntimePlayableFloor(),
		activeRuntimeStructuralMapLayer(),
		radius,
		r,
		g,
		b,
		a,
		exp
	);
}

static light_t* lightSphereShadowOnPlayableFloorInternal(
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
	const bool applyToLightmaps
)
{
	light_t* light =
		newLightOnPlayableFloor(
			index,
			x,
			y,
			playableFloor,
			layer,
			radius
		);
	prepareLightContributionLayers(*light, exp);
	const LightTileQuery tileQuery =
		makeLightTileQuery(light->playableFloor);

	r *= 255.f;
	g *= 255.f;
	b *= 255.f;
	a *= 255.f;
	const int diameter = radius * 2 + 1;
	const int tilesPerLayer = diameter * diameter;
	const int radiusSquared = radius * radius;
	const std::size_t layerArea = lightmapLayerArea(map.width, map.height);
	const bool usePowerFalloff = exp != 1.f;
	const bool canCullOutsideRadius = !usePowerFalloff || exp >= 0.5f;
	const float inverseRadius = 1.0f / static_cast<float>(radius);
	std::vector<vec4_t>* destinationLightmaps[MAXPLAYERS + 1] = {};
	if ( index )
	{
		destinationLightmaps[0] = &lightmapForPlayableFloor(
			index, light->playableFloor, map.width, map.height);
	}
	else
	{
		for ( int player = 0; player < MAXPLAYERS + 1; ++player )
		{
			destinationLightmaps[player] = &lightmapForPlayableFloor(
				player, light->playableFloor, map.width, map.height);
		}
	}
	const int destinationCount = index ? 1 : MAXPLAYERS + 1;
	const int contributionLayerCount = light->contributionLayerCount;
	int contributionLayerDistanceSquared[MAPLAYERS] = {};
	for ( int contribution = 0;
		contribution < contributionLayerCount;
		++contribution )
	{
		const int dz = light->contributionLayers[contribution] - light->layer;
		contributionLayerDistanceSquared[contribution] = dz * dz;
	}
	const int falloffStride = radiusSquared
		+ *std::max_element(
			contributionLayerDistanceSquared,
			contributionLayerDistanceSquared + contributionLayerCount)
		+ 1;
	if ( usePowerFalloff )
	{
		lightFalloffCache.begin(
			static_cast<size_t>(contributionLayerCount)
				* static_cast<size_t>(falloffStride));
	}

	for ( int v = y - radius;
		v <= y + radius;
		++v )
	{
		for ( int u = x - radius;
			u <= x + radius;
			++u )
		{
			if ( u < 0
				|| v < 0
				|| u >= map.width
				|| v >= map.height )
			{
				continue;
			}

			const int dx = u - x;
			const int dy = v - y;
			const int horizontalDistanceSquared = dx * dx + dy * dy;
			if ( canCullOutsideRadius
				&& horizontalDistanceSquared > radiusSquared )
			{
				continue;
			}
			if ( !lightTileVisibleAtLayer(
					x, y, u, v, light->layer, tileQuery, dx, dy) )
			{
				continue;
			}

			const int localOffset =
				(dy + radius)
				+ (dx + radius) * diameter;
			const std::size_t mapTileOffset = static_cast<std::size_t>(v)
				+ static_cast<std::size_t>(u) * static_cast<std::size_t>(map.height);
			for ( int contribution = 0;
				contribution < contributionLayerCount;
				++contribution )
			{
				const int targetLayer =
					light->contributionLayers[contribution];
				if ( targetLayer != light->layer
					&& (!lightCrossesOpenStructuralLayers(
						x, y, light->layer, targetLayer,
						tileQuery, dx, dy)
					|| !lightTileVisibleAtLayer(
							x, y, u, v, targetLayer,
							tileQuery, dx, dy)) )
				{
					continue;
				}

				const int distanceSquared = horizontalDistanceSquared
					+ contributionLayerDistanceSquared[contribution];
				float falloff = 0.0f;
				if ( usePowerFalloff )
				{
					falloff = lightFalloffCache.get(
						static_cast<size_t>(contribution)
							* static_cast<size_t>(falloffStride)
							+ static_cast<size_t>(distanceSquared),
						distanceSquared,
						exp,
						inverseRadius);
				}
				else
				{
					falloff = std::min<float>(
						static_cast<float>(distanceSquared) * inverseRadius,
						1.0f);
				}
				if ( falloff >= 1.f )
				{
					continue;
				}

				auto& source = light->tiles[
					contribution * tilesPerLayer + localOffset];
				source.x += r - r * falloff;
				source.y += g - g * falloff;
				source.z += b - b * falloff;
				source.w += a - a * falloff;

				const size_t doff = mapTileOffset
					+ static_cast<size_t>(targetLayer) * layerArea;
				if ( applyToLightmaps )
				{
					for ( int player = 0; player < destinationCount; ++player )
					{
						auto& destination = (*destinationLightmaps[player])[doff];
						destination.x += source.x;
						destination.y += source.y;
						destination.z += source.z;
						destination.w += source.w;
					}
				}
			}
		}
	}

	return light;
}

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
	float exp)
{
	return lightSphereShadowOnPlayableFloorInternal(index, x, y, playableFloor,
		layer, radius, r, g, b, a, exp, true);
}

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
)
{
	return lightSphereShadowOnPlayableFloor(
		index, x, y, activeRuntimePlayableFloor(), layer, radius,
		r, g, b, a, exp);
}

/*-------------------------------------------------------------------------------

	lightSphere

	Adds a circle of light to the lightmap at x and y with the supplied
	radius and color; casts no shadows

-------------------------------------------------------------------------------*/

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
)
{
	return lightSphereOnPlayableFloor(
		index,
		x,
		y,
		activeRuntimePlayableFloor(),
		activeRuntimeStructuralMapLayer(),
		radius,
		r,
		g,
		b,
		a,
		exp
	);
}

static light_t* lightSphereOnPlayableFloorInternal(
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
	const bool applyToLightmaps
)
{
	light_t* light =
		newLightOnPlayableFloor(
			index,
			x,
			y,
			playableFloor,
			layer,
			radius
		);
	prepareLightContributionLayers(*light, exp);
	const LightTileQuery tileQuery =
		makeLightTileQuery(light->playableFloor);

	r *= 255.f;
	g *= 255.f;
	b *= 255.f;
	a *= 255.f;
	const int diameter = radius * 2 + 1;
	const int tilesPerLayer = diameter * diameter;
	const int radiusSquared = radius * radius;
	const std::size_t layerArea = lightmapLayerArea(map.width, map.height);
	const bool usePowerFalloff = exp != 1.f;
	const bool canCullOutsideRadius = !usePowerFalloff || exp >= 0.5f;
	const float inverseRadius = 1.0f / static_cast<float>(radius);
	std::vector<vec4_t>* destinationLightmaps[MAXPLAYERS + 1] = {};
	if ( index )
	{
		destinationLightmaps[0] = &lightmapForPlayableFloor(
			index, light->playableFloor, map.width, map.height);
	}
	else
	{
		for ( int player = 0; player < MAXPLAYERS + 1; ++player )
		{
			destinationLightmaps[player] = &lightmapForPlayableFloor(
				player, light->playableFloor, map.width, map.height);
		}
	}
	const int destinationCount = index ? 1 : MAXPLAYERS + 1;
	const int contributionLayerCount = light->contributionLayerCount;
	int contributionLayerDistanceSquared[MAPLAYERS] = {};
	for ( int contribution = 0;
		contribution < contributionLayerCount;
		++contribution )
	{
		const int dz = light->contributionLayers[contribution] - light->layer;
		contributionLayerDistanceSquared[contribution] = dz * dz;
	}
	const int falloffStride = radiusSquared
		+ *std::max_element(
			contributionLayerDistanceSquared,
			contributionLayerDistanceSquared + contributionLayerCount)
		+ 1;
	if ( usePowerFalloff )
	{
		lightFalloffCache.begin(
			static_cast<size_t>(contributionLayerCount)
				* static_cast<size_t>(falloffStride));
	}

	for ( int v = y - radius;
		v <= y + radius;
		++v )
	{
		for ( int u = x - radius;
			u <= x + radius;
			++u )
		{
			if ( u < 0
				|| v < 0
				|| u >= map.width
				|| v >= map.height )
			{
				continue;
			}

			const int dx = u - x;
			const int dy = v - y;
			const int horizontalDistanceSquared = dx * dx + dy * dy;
			if ( canCullOutsideRadius
				&& horizontalDistanceSquared > radiusSquared )
			{
				continue;
			}

			const int localOffset =
				(dy + radius)
					+ (dx + radius)
						* diameter;
			const std::size_t mapTileOffset = static_cast<std::size_t>(v)
				+ static_cast<std::size_t>(u) * static_cast<std::size_t>(map.height);
			for ( int contribution = 0;
				contribution < contributionLayerCount;
				++contribution )
			{
				const int targetLayer =
					light->contributionLayers[contribution];
				if ( targetLayer != light->layer
					&& !lightCrossesOpenStructuralLayers(
						x, y, light->layer, targetLayer,
						tileQuery, dx, dy) )
				{
					continue;
				}
				const int distanceSquared = horizontalDistanceSquared
					+ contributionLayerDistanceSquared[contribution];
				float falloff = 0.0f;
				if ( usePowerFalloff )
				{
					falloff = lightFalloffCache.get(
						static_cast<size_t>(contribution)
							* static_cast<size_t>(falloffStride)
							+ static_cast<size_t>(distanceSquared),
						distanceSquared,
						exp,
						inverseRadius);
				}
				else
				{
					falloff = std::min<float>(
						static_cast<float>(distanceSquared) * inverseRadius,
						1.0f);
				}
				if ( falloff >= 1.f )
				{
					continue;
				}
				auto& source = light->tiles[
					contribution * tilesPerLayer + localOffset];
				source.x += r - r * falloff;
				source.y += g - g * falloff;
				source.z += b - b * falloff;
				source.w += a - a * falloff;
				const size_t doff = mapTileOffset
					+ static_cast<size_t>(targetLayer) * layerArea;
				if ( applyToLightmaps )
				{
					for ( int player = 0; player < destinationCount; ++player )
					{
						auto& destination = (*destinationLightmaps[player])[doff];
						destination.x += source.x;
						destination.y += source.y;
						destination.z += source.z;
						destination.w += source.w;
					}
				}
			}
		}
	}

	return light;
}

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
	float exp)
{
	return lightSphereOnPlayableFloorInternal(index, x, y, playableFloor,
		layer, radius, r, g, b, a, exp, true);
}

light_t* buildRuntimeLightFieldOnPlayableFloor(
	const int index,
	const Sint32 x,
	const Sint32 y,
	const PlayableFloorId playableFloor,
	const Sint32 layer,
	const Sint32 radius,
	const float r,
	const float g,
	const float b,
	const float a,
	const float exp,
	const bool shadows)
{
	return shadows
		? lightSphereShadowOnPlayableFloorInternal(index, x, y, playableFloor,
			layer, radius, r, g, b, a, exp, false)
		: lightSphereOnPlayableFloorInternal(index, x, y, playableFloor,
			layer, radius, r, g, b, a, exp, false);
}

bool applyRuntimeLightContributionFieldsInOrder(
	const std::vector<const light_t*>& orderedLights)
{
	if (orderedLights.size() != light_l.size)
	{
		return false;
	}
	struct PendingLight
	{
		const light_t* light = nullptr;
		std::array<std::vector<vec4_t>*, MAXPLAYERS + 1> destinations{};
		int destinationCount = 0;
	};
	std::vector<PendingLight> pending;
	try
	{
		pending.reserve(orderedLights.size());
		const std::size_t expectedLightmapSize = lightmapSize3D(map.width, map.height);
		node_t* node = light_l.first;
		node_t* previous = nullptr;
		for (const light_t* const light : orderedLights)
		{
			if (!light || !node || node->prev != previous || node->list != &light_l
				|| node->element != light || node->deconstructor != &lightDeconstructor
				|| node->size != sizeof(light_t) || light->node != node
				|| light->radius <= 0 || light->radius > 128 || !light->tiles
				|| light->x < 0 || light->y < 0
				|| light->x >= static_cast<Sint32>(map.width)
				|| light->y >= static_cast<Sint32>(map.height)
				|| light->layer < 0 || light->layer >= MAPLAYERS
				|| !map.playableFloors.hasFloor(light->playableFloor)
				|| light->index < 0 || light->index > MAXPLAYERS
				|| light->contributionLayerCount <= 0
				|| light->contributionLayerCount > MAPLAYERS
				|| light->contributionLayers[0] != light->layer)
			{
				return false;
			}
			const std::size_t diameter =
				static_cast<std::size_t>(light->radius) * 2U + 1U;
			if (diameter > std::numeric_limits<std::size_t>::max() / diameter
				|| diameter * diameter > std::numeric_limits<std::size_t>::max()
					/ static_cast<std::size_t>(light->contributionLayerCount))
			{
				return false;
			}
			const std::size_t tilesPerLayer = diameter * diameter;
			std::array<bool, MAPLAYERS> seenLayers{};
			for (int contribution = 0;
				contribution < light->contributionLayerCount; ++contribution)
			{
				const Sint32 layer = light->contributionLayers[contribution];
				if (layer < 0 || layer >= MAPLAYERS || seenLayers[layer])
				{
					return false;
				}
				seenLayers[layer] = true;
			}
			for (std::size_t index = 0;
				index < tilesPerLayer
					* static_cast<std::size_t>(light->contributionLayerCount);
				++index)
			{
				const vec4_t& value = light->tiles[index];
				if (!std::isfinite(value.x) || !std::isfinite(value.y)
					|| !std::isfinite(value.z) || !std::isfinite(value.w))
				{
					return false;
				}
			}

			PendingLight item;
			item.light = light;
			item.destinationCount = light->index ? 1 : MAXPLAYERS + 1;
			if (light->index)
			{
				item.destinations[0] = &lightmapForPlayableFloor(
					light->index, light->playableFloor, map.width, map.height);
			}
			else
			{
				for (int player = 0; player < MAXPLAYERS + 1; ++player)
				{
					item.destinations[player] = &lightmapForPlayableFloor(
						player, light->playableFloor, map.width, map.height);
				}
			}
			for (int destination = 0;
				destination < item.destinationCount; ++destination)
			{
				if (!item.destinations[destination]
					|| item.destinations[destination]->size() != expectedLightmapSize)
				{
					return false;
				}
			}
			pending.push_back(item);
			previous = node;
			node = node->next;
		}
		if (node || previous != light_l.last)
		{
			return false;
		}
	}
	catch (...)
	{
		return false;
	}

	const std::size_t layerArea = lightmapLayerArea(map.width, map.height);
	for (const PendingLight& item : pending)
	{
		const light_t& light = *item.light;
		const std::size_t diameter =
			static_cast<std::size_t>(light.radius) * 2U + 1U;
		const std::size_t tilesPerLayer = diameter * diameter;
		for (std::size_t localX = 0; localX < diameter; ++localX)
		{
			const Sint32 mapX = light.x + static_cast<Sint32>(localX) - light.radius;
			if (mapX < 0 || mapX >= static_cast<Sint32>(map.width)) continue;
			for (std::size_t localY = 0; localY < diameter; ++localY)
			{
				const Sint32 mapY = light.y + static_cast<Sint32>(localY) - light.radius;
				if (mapY < 0 || mapY >= static_cast<Sint32>(map.height)) continue;
				const std::size_t localOffset = localY + localX * diameter;
				const std::size_t mapTileOffset = static_cast<std::size_t>(mapY)
					+ static_cast<std::size_t>(mapX) * map.height;
				for (int contribution = 0;
					contribution < light.contributionLayerCount; ++contribution)
				{
					const std::size_t sourceOffset =
						static_cast<std::size_t>(contribution) * tilesPerLayer
						+ localOffset;
					const std::size_t destinationOffset =
						static_cast<std::size_t>(light.contributionLayers[contribution])
							* layerArea + mapTileOffset;
					const vec4_t& source = light.tiles[sourceOffset];
					for (int destination = 0;
						destination < item.destinationCount; ++destination)
					{
						vec4_t& target = (*item.destinations[destination])
							[destinationOffset];
						target.x += source.x;
						target.y += source.y;
						target.z += source.z;
						target.w += source.w;
					}
				}
			}
		}
	}
	return true;
}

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
)
{
	return lightSphereOnPlayableFloor(
		index, x, y, activeRuntimePlayableFloor(), layer, radius,
		r, g, b, a, exp);
}

#include "rapidjson/document.h"
#include "rapidjson/filereadstream.h"
#include "files.hpp"

std::unordered_map<std::string, LightDef> lightDefs;
bool loadLights(bool forceLoadBaseDirectory) {
    if ( !PHYSFS_getRealDir("/data/lights.json") )
    {
        printlog("[JSON]: Error: Could not find file: data/lights.json");
        return false;
    }

    std::string inputPath = PHYSFS_getRealDir("/data/lights.json");
    if ( forceLoadBaseDirectory )
    {
        inputPath = BASE_DATA_DIR;
    }
    else
    {
        if ( inputPath != BASE_DATA_DIR )
        {
            loadLights(true); // force load the base directory first, then modded paths later.
        }
        else
        {
            forceLoadBaseDirectory = true;
        }
    }

    inputPath.append("/data/lights.json");

    File* fp = FileIO::open(inputPath.c_str(), "rb");
    if ( !fp )
    {
        printlog("[JSON]: Error: Could not open json file %s", inputPath.c_str());
        return false;
    }

    if ( forceLoadBaseDirectory )
    {
        lightDefs.clear();
    }
    
    char buf[65536];
    int count = (int)fp->read(buf, sizeof(buf[0]), sizeof(buf));
    buf[count] = '\0';
    rapidjson::StringStream is(buf);
    FileIO::close(fp);

    rapidjson::Document d;
    d.ParseStream(is);
    
    const auto& lights = d["lights"];
    if (lights.IsObject()) {
        for (const auto& it : lights.GetObject()) {
            LightDef def;
            const auto& name = it.name.GetString();
            const auto& radius = it.value["radius"]; def.radius = radius.GetInt();
            const auto& r = it.value["r"]; def.r = r.GetFloat();
            const auto& g = it.value["g"]; def.g = g.GetFloat();
            const auto& b = it.value["b"]; def.b = b.GetFloat();
            if ( it.value.HasMember("a") )
            {
                def.a = it.value["a"].GetFloat();
            }
            else
            {
                def.a = 0.f;
            }
            const auto& exp = it.value["falloff_exp"]; def.falloff_exp = exp.GetFloat();
            const auto& shadows = it.value["shadows"]; def.shadows = shadows.GetBool();
            lightDefs[name] = def;
        }
    }
    
    return true;
}

#ifndef EDITOR
#include "interface/consolecommand.hpp"
static ConsoleCommand ccmd_reloadLights("/reloadlights", "reload light json",
    [](int argc, const char* argv[]){
    loadLights();
    });
#endif

light_t* addLight(
	Sint32 x,
	Sint32 y,
	const char* name,
	int range_bonus,
	int index
)
{
	return addLight(
		x,
		y,
		activeRuntimeStructuralMapLayer(),
		name,
		range_bonus,
		index
	);
}

light_t* addLight(
	Sint32 x,
	Sint32 y,
	Sint32 layer,
	const char* name,
	int range_bonus,
	int index
)
{
	return addLightOnPlayableFloor(
		x, y, activeRuntimePlayableFloor(), layer, name, range_bonus, index);
}

light_t* addLightOnPlayableFloor(
	Sint32 x,
	Sint32 y,
	PlayableFloorId playableFloor,
	Sint32 layer,
	const char* name,
	int range_bonus,
	int index
)
{
	if ( !name || !name[0] )
	{
		return nullptr;
	}

	auto find = lightDefs.find(name);
	if ( find == lightDefs.end() )
	{
		return nullptr;
	}

	layer = clampLightmapLayer(layer);

	const auto& def = find->second;
	const Sint32 radius =
		std::max(def.radius + range_bonus, 1);

	light_t* light = nullptr;
	if ( def.shadows )
	{
		light = lightSphereShadowOnPlayableFloor(
			index,
			x,
			y,
			playableFloor,
			layer,
			radius,
			def.r,
			def.g,
			def.b,
			def.a,
			def.falloff_exp
		);
	}
	else
	{
		light = lightSphereOnPlayableFloor(
			index,
			x,
			y,
			playableFloor,
			layer,
			radius,
			def.r,
			def.g,
			def.b,
			def.a,
			def.falloff_exp
		);
	}

	if ( light )
	{
		light->sourceTag = lightSourceTagForName(name);
	}
	return light;
}

LightSourceTag lightSourceTagForName(const char* name)
{
	if ( !name )
	{
		return LIGHT_SOURCE_UNKNOWN;
	}
	if ( name[0] == 'a' )
	{
		if ( !strcmp(name, "assist_shrine") ) return LIGHT_SOURCE_ASSIST_SHRINE;
	}
	else if ( name[0] == 't' )
	{
		if ( !strcmp(name, "torch_wall") ) return LIGHT_SOURCE_WALL_TORCH;
		if ( !strcmp(name, "torch_wall_flicker") ) return LIGHT_SOURCE_WALL_TORCH_FLICKER;
	}
	else if ( name[0] == 'n' )
	{
		if ( !strcmp(name, "npc_torch") ) return LIGHT_SOURCE_NPC_TORCH;
		if ( !strcmp(name, "npc_lantern") ) return LIGHT_SOURCE_NPC_LANTERN;
		if ( !strcmp(name, "npc_shard") ) return LIGHT_SOURCE_NPC_SHARD;
		if ( !strcmp(name, "npc_burning") ) return LIGHT_SOURCE_NPC_BURNING;
	}
	else if ( name[0] == 'p' )
	{
		if ( !strcmp(name, "player_burning") ) return LIGHT_SOURCE_PLAYER_BURNING;
		if ( !strcmp(name, "player_torch") ) return LIGHT_SOURCE_PLAYER_TORCH;
		if ( !strcmp(name, "player_lantern") ) return LIGHT_SOURCE_PLAYER_LANTERN;
		if ( !strcmp(name, "player_shard") ) return LIGHT_SOURCE_PLAYER_SHARD;
		if ( !strcmp(name, "player_sneaking") ) return LIGHT_SOURCE_PLAYER_SNEAKING;
		if ( !strcmp(name, "player_ambient") ) return LIGHT_SOURCE_PLAYER_AMBIENT;
		if ( !strcmp(name, "player_ambient_ensemble") ) return LIGHT_SOURCE_PLAYER_AMBIENT_ENSEMBLE;
		if ( !strcmp(name, "player_ambient_rat") ) return LIGHT_SOURCE_PLAYER_AMBIENT_RAT;
		if ( !strcmp(name, "player_ambient_rat_sneaking") ) return LIGHT_SOURCE_PLAYER_AMBIENT_RAT_SNEAKING;
		if ( !strcmp(name, "player_ambient_spider") ) return LIGHT_SOURCE_PLAYER_AMBIENT_SPIDER;
		if ( !strcmp(name, "player_ambient_spider_sneaking") ) return LIGHT_SOURCE_PLAYER_AMBIENT_SPIDER_SNEAKING;
		if ( !strcmp(name, "player_ambient_troll") ) return LIGHT_SOURCE_PLAYER_AMBIENT_TROLL;
		if ( !strcmp(name, "player_ambient_troll_sneaking") ) return LIGHT_SOURCE_PLAYER_AMBIENT_TROLL_SNEAKING;
		if ( !strcmp(name, "player_ambient_imp") ) return LIGHT_SOURCE_PLAYER_AMBIENT_IMP;
		if ( !strcmp(name, "player_ambient_imp_sneaking") ) return LIGHT_SOURCE_PLAYER_AMBIENT_IMP_SNEAKING;
	}
	else if ( name[0] == 'm' )
	{
		if ( !strcmp(name, "mistform_glow") ) return LIGHT_SOURCE_MISTFORM_GLOW;
		if ( !strcmp(name, "magic_light") ) return LIGHT_SOURCE_MAGIC_LIGHT;
		if ( !strcmp(name, "magic_light_flicker") ) return LIGHT_SOURCE_MAGIC_LIGHT_FLICKER;
		if ( !strcmp(name, "magic_shade") ) return LIGHT_SOURCE_MAGIC_SHADE;
		if ( !strcmp(name, "magic_shade_flicker") ) return LIGHT_SOURCE_MAGIC_SHADE_FLICKER;
		if ( !strcmp(name, "magic_foci_idle_red") ) return LIGHT_SOURCE_PLAYER_FOCI_RED;
		if ( !strcmp(name, "magic_foci_idle_blue") ) return LIGHT_SOURCE_PLAYER_FOCI_BLUE;
		if ( !strcmp(name, "magic_foci_idle_purple") ) return LIGHT_SOURCE_PLAYER_FOCI_PURPLE;
		if ( !strcmp(name, "magic_foci_idle_yellow") ) return LIGHT_SOURCE_PLAYER_FOCI_YELLOW;
		if ( !strcmp(name, "magic_foci_idle_brown") ) return LIGHT_SOURCE_PLAYER_FOCI_BROWN;
		if ( !strcmp(name, "magic_foci_idle_dark") ) return LIGHT_SOURCE_PLAYER_FOCI_DARK;
		if ( !strcmp(name, "magic_foci_idle_light") ) return LIGHT_SOURCE_PLAYER_FOCI_LIGHT;
	}
	else if ( name[0] == 'o' )
	{
		if ( !strcmp(name, "orb_blue") ) return LIGHT_SOURCE_ORB_BLUE;
		if ( !strcmp(name, "orb_red") ) return LIGHT_SOURCE_ORB_RED;
		if ( !strcmp(name, "orb_purple") ) return LIGHT_SOURCE_ORB_PURPLE;
		if ( !strcmp(name, "orb_green") ) return LIGHT_SOURCE_ORB_GREEN;
	}
	else if ( name[0] == 'g' )
	{
		if ( !strcmp(name, "ghost_yellow") ) return LIGHT_SOURCE_GHOST_YELLOW;
		if ( !strcmp(name, "ghost_green") ) return LIGHT_SOURCE_GHOST_GREEN;
		if ( !strcmp(name, "ghost_red") ) return LIGHT_SOURCE_GHOST_RED;
		if ( !strcmp(name, "ghost_pink") ) return LIGHT_SOURCE_GHOST_PINK;
		if ( !strcmp(name, "ghost_white") ) return LIGHT_SOURCE_GHOST_WHITE;
		if ( !strcmp(name, "ghost_yellow_sneaking_ambient") ) return LIGHT_SOURCE_GHOST_YELLOW_SNEAKING_AMBIENT;
		if ( !strcmp(name, "ghost_green_sneaking_ambient") ) return LIGHT_SOURCE_GHOST_GREEN_SNEAKING_AMBIENT;
		if ( !strcmp(name, "ghost_red_sneaking_ambient") ) return LIGHT_SOURCE_GHOST_RED_SNEAKING_AMBIENT;
		if ( !strcmp(name, "ghost_pink_sneaking_ambient") ) return LIGHT_SOURCE_GHOST_PINK_SNEAKING_AMBIENT;
		if ( !strcmp(name, "ghost_white_sneaking_ambient") ) return LIGHT_SOURCE_GHOST_WHITE_SNEAKING_AMBIENT;
	}
	return LIGHT_SOURCE_UNKNOWN;
}

const char* lightSourceNameForTag(const LightSourceTag sourceTag)
{
	switch ( sourceTag )
	{
	case LIGHT_SOURCE_NPC_TORCH: return "npc_torch";
	case LIGHT_SOURCE_NPC_LANTERN: return "npc_lantern";
	case LIGHT_SOURCE_NPC_SHARD: return "npc_shard";
	case LIGHT_SOURCE_NPC_BURNING: return "npc_burning";
	case LIGHT_SOURCE_PLAYER_BURNING: return "player_burning";
	case LIGHT_SOURCE_PLAYER_TORCH: return "player_torch";
	case LIGHT_SOURCE_PLAYER_LANTERN: return "player_lantern";
	case LIGHT_SOURCE_PLAYER_SHARD: return "player_shard";
	case LIGHT_SOURCE_PLAYER_FOCI_RED: return "magic_foci_idle_red";
	case LIGHT_SOURCE_PLAYER_FOCI_BLUE: return "magic_foci_idle_blue";
	case LIGHT_SOURCE_PLAYER_FOCI_PURPLE: return "magic_foci_idle_purple";
	case LIGHT_SOURCE_PLAYER_FOCI_YELLOW: return "magic_foci_idle_yellow";
	case LIGHT_SOURCE_PLAYER_FOCI_BROWN: return "magic_foci_idle_brown";
	case LIGHT_SOURCE_PLAYER_FOCI_DARK: return "magic_foci_idle_dark";
	case LIGHT_SOURCE_PLAYER_FOCI_LIGHT: return "magic_foci_idle_light";
	case LIGHT_SOURCE_PLAYER_SNEAKING: return "player_sneaking";
	case LIGHT_SOURCE_PLAYER_AMBIENT: return "player_ambient";
	case LIGHT_SOURCE_PLAYER_AMBIENT_ENSEMBLE: return "player_ambient_ensemble";
	case LIGHT_SOURCE_PLAYER_AMBIENT_RAT: return "player_ambient_rat";
	case LIGHT_SOURCE_PLAYER_AMBIENT_RAT_SNEAKING: return "player_ambient_rat_sneaking";
	case LIGHT_SOURCE_PLAYER_AMBIENT_SPIDER: return "player_ambient_spider";
	case LIGHT_SOURCE_PLAYER_AMBIENT_SPIDER_SNEAKING: return "player_ambient_spider_sneaking";
	case LIGHT_SOURCE_PLAYER_AMBIENT_TROLL: return "player_ambient_troll";
	case LIGHT_SOURCE_PLAYER_AMBIENT_TROLL_SNEAKING: return "player_ambient_troll_sneaking";
	case LIGHT_SOURCE_PLAYER_AMBIENT_IMP: return "player_ambient_imp";
	case LIGHT_SOURCE_PLAYER_AMBIENT_IMP_SNEAKING: return "player_ambient_imp_sneaking";
	case LIGHT_SOURCE_MISTFORM_GLOW: return "mistform_glow";
	case LIGHT_SOURCE_ORB_BLUE: return "orb_blue";
	case LIGHT_SOURCE_ORB_RED: return "orb_red";
	case LIGHT_SOURCE_ORB_PURPLE: return "orb_purple";
	case LIGHT_SOURCE_ORB_GREEN: return "orb_green";
	case LIGHT_SOURCE_GHOST_YELLOW: return "ghost_yellow";
	case LIGHT_SOURCE_GHOST_GREEN: return "ghost_green";
	case LIGHT_SOURCE_GHOST_RED: return "ghost_red";
	case LIGHT_SOURCE_GHOST_PINK: return "ghost_pink";
	case LIGHT_SOURCE_GHOST_WHITE: return "ghost_white";
	case LIGHT_SOURCE_GHOST_YELLOW_SNEAKING_AMBIENT: return "ghost_yellow_sneaking_ambient";
	case LIGHT_SOURCE_GHOST_GREEN_SNEAKING_AMBIENT: return "ghost_green_sneaking_ambient";
	case LIGHT_SOURCE_GHOST_RED_SNEAKING_AMBIENT: return "ghost_red_sneaking_ambient";
	case LIGHT_SOURCE_GHOST_PINK_SNEAKING_AMBIENT: return "ghost_pink_sneaking_ambient";
	case LIGHT_SOURCE_GHOST_WHITE_SNEAKING_AMBIENT: return "ghost_white_sneaking_ambient";
	case LIGHT_SOURCE_MAGIC_LIGHT: return "magic_light";
	case LIGHT_SOURCE_MAGIC_LIGHT_FLICKER: return "magic_light_flicker";
	case LIGHT_SOURCE_MAGIC_SHADE: return "magic_shade";
	case LIGHT_SOURCE_MAGIC_SHADE_FLICKER: return "magic_shade_flicker";
	case LIGHT_SOURCE_ASSIST_SHRINE: return "assist_shrine";
	case LIGHT_SOURCE_WALL_TORCH: return "torch_wall";
	case LIGHT_SOURCE_WALL_TORCH_FLICKER: return "torch_wall_flicker";
	case LIGHT_SOURCE_UNKNOWN:
	default:
		return nullptr;
	}
}
