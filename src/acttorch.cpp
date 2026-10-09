/*-------------------------------------------------------------------------------

	BARONY
	File: acttorch.cpp
	Desc: behavior function for torch

	Copyright 2013-2016 (c) Turning Wheel LLC, all rights reserved.
	See LICENSE for details.

-------------------------------------------------------------------------------*/

#include "main.hpp"
#include "game.hpp"
#include "stat.hpp"
#include "items.hpp"
#include "engine/audio/sound.hpp"
#include "net.hpp"
#include "collision.hpp"
#include "player.hpp"
#include "interface/interface.hpp"
#include "prng.hpp"
#include "mod_tools.hpp"
#include "light.hpp"
/*-------------------------------------------------------------------------------

	act*

	The following function describes an entity behavior. The function
	takes a pointer to the entity that uses it as an argument.

-------------------------------------------------------------------------------*/

#define TORCH_LIGHTING my->skill[0]
#define TORCH_FLICKER my->skill[1]
#define TORCH_FIRE my->skill[3]

bool flickerLights = true;

void actTorch(Entity* my)
{
	int i;

	const int lightLayer = my->structuralLightmapLayer();

	if ( my->ticks == 1 )
	{
		my->createWorldUITooltip();
	}

	// ambient noises (yeah, torches can make these...)
#ifdef USE_FMOD
	if ( TORCH_FIRE == 0 )
	{
		TORCH_FIRE--;
		//TORCH_FIRE = 480;
		my->entity_sound = playSoundEntityLocal(my, 133, 32);
	}
	if ( my->entity_sound )
	{
		bool playing = false;
		my->entity_sound->isPlaying(&playing);
		if ( !playing )
		{
			my->entity_sound = nullptr;
		}
	}
#else
	TORCH_FIRE--;
	if ( TORCH_FIRE <= 0 )
	{
		TORCH_FIRE = 480;
		playSoundEntityLocal(my, 133, 32);
	}
#endif
	const real_t yawCos = cos(my->yaw);
	const real_t yawSin = sin(my->yaw);

	if ( flickerLights || my->ticks % TICKS_PER_SECOND == 1 )
	{
		if ( Entity* entity = spawnFlame(my, SPRITE_FLAME) )
		{
			entity->x += .25 * yawCos;
			entity->y += .25 * yawSin;
			entity->z -= 2.5;
			entity->flags[GENIUS] = false;
			entity->setUID(-3);
		}
	}

	// check wall behind me. (e.g mined or destroyed then remove torch)
	int checkx = my->x - yawCos * 8;
	checkx = checkx >> 4;
	int checky = my->y - yawSin * 8;
	checky = checky >> 4;
	if ( checkx < 0 || checky < 0
		|| checkx >= static_cast<int>(map.width)
		|| checky >= static_cast<int>(map.height)
		|| !map.tileAt(checkx, checky, OBSTACLELAYER, my->playableFloor) )
	{
		my->removeLightField();
		list_RemoveNode(my->mynode);
		return;
	}

	// lighting
	if ( !my->light )
	{
		my->light = addLight(
	my->x / 16,
	my->y / 16,
	lightLayer,
	TORCH_LIGHTING == 2 ? "torch_wall_flicker" : "torch_wall"
);
		if ( !TORCH_LIGHTING )
		{
			TORCH_LIGHTING = 1;
		}
	}
	if ( flickerLights )
	{
		//Torches will never flicker if this setting is disabled.
		TORCH_FLICKER--;
	}
	if (TORCH_FLICKER <= 0)
	{
		TORCH_LIGHTING = (TORCH_LIGHTING == 1) + 1;

		if (TORCH_LIGHTING == 1)
		{
			my->removeLightField();
			my->light = addLight(
	my->x / 16,
	my->y / 16,
	lightLayer,
	"torch_wall"
);
		}
		else
		{
			my->removeLightField();
			my->light = addLight(
	my->x / 16,
	my->y / 16,
	lightLayer,
	"torch_wall_flicker"
);
		}
		TORCH_FLICKER = 2 + local_rng.rand() % 7;
	}

	// using
	if ( multiplayer != CLIENT )
	{
		for (i = 0; i < MAXPLAYERS; i++)
		{
			if ( selectedEntity[i] == my || client_selected[i] == my )
			{
				if (inrange[i])
				{
					bool trySalvage = false;
					if ( static_cast<Uint32>(my->itemAutoSalvageByPlayer) == players[i]->entity->getUID() )
					{
						trySalvage = true;
						my->itemAutoSalvageByPlayer = 0; // clear interact flag.
					}

					Item* item = newItem(TOOL_TORCH, WORN, 0, 1, 0, true, NULL);

					if ( trySalvage )
					{
						// auto salvage this item, don't pick it up.
						messagePlayer(i, MESSAGE_INTERACTION | MESSAGE_INVENTORY, Language::get(589));
						bool salvaged = false;
						if ( GenericGUI[0].isItemSalvageable(item, i) ) // let the server [0] salvage for client i
						{
							if ( GenericGUI[0].tinkeringSalvageItem(item, true, i) ) // let the server [0] salvage for client i
							{
								salvaged = true;
							}
						}

						if ( salvaged )
						{
							if ( players[i] != nullptr && players[i]->entity != nullptr )
							{
								playSoundEntity(players[i]->entity, 35 + local_rng.rand() % 3, 64);
							}
							free(item);
							/*if ( GenericGUI.tinkeringKitRollIfShouldBreak() )
							{
								GenericGUI.tinkeringKitDegradeOnUse(i);
							}*/
							list_RemoveNode(my->light->node);
							list_RemoveNode(my->mynode);
							return;
						}
						else
						{
							// unable to salvage.
							free(item);
							return;
						}
					}
					else
					{
						messagePlayer(i, MESSAGE_INTERACTION | MESSAGE_INVENTORY, Language::get(589));
						Compendium_t::Events_t::eventUpdate(i, Compendium_t::CPDM_TORCH_WALLS, TOOL_TORCH, 1);
						list_RemoveNode(my->light->node);
						list_RemoveNode(my->mynode);
						itemPickup(i, item);
						free(item);
					}
					return;
				}
			}
		}
		if ( my->isInteractWithMonster() )
		{
			list_RemoveNode(my->light->node);
			Entity* monster = uidToEntity(my->interactedByMonster);
			my->clearMonsterInteract();
			if ( monster )
			{
				Item* item = newItem(TOOL_TORCH, WORN, 0, 1, 0, true, NULL);
				dropItemMonster(item, monster, monster->getStats());
				//monster->addItemToMonsterInventory(item);
			}
			list_RemoveNode(my->mynode);
		}
	}
}

#define TORCH_LIGHTING my->skill[0]
#define TORCH_FLICKER my->skill[1]
#define TORCH_FIRE my->skill[3]

void actCrystalShard(Entity* my)
{
	int i;

	const int lightLayer = my->structuralLightmapLayer();

	if ( my->ticks == 1 )
	{
		my->createWorldUITooltip();
	}

	// ambient noises (yeah, torches can make these...)
#ifdef USE_FMOD
	if ( TORCH_FIRE == 0 )
	{
		TORCH_FIRE--;
		//TORCH_FIRE = 480;
		my->entity_sound = playSoundEntityLocal(my, 133, 32);
	}
	if ( my->entity_sound )
	{
		bool playing = false;
		my->entity_sound->isPlaying(&playing);
		if ( !playing )
		{
			my->entity_sound = nullptr;
		}
	}
#else
	TORCH_FIRE--;
	if ( TORCH_FIRE <= 0 )
	{
		TORCH_FIRE = 480;
		playSoundEntityLocal(my, 133, 32);
	}
#endif
	const real_t yawCos = cos(my->yaw);
	const real_t yawSin = sin(my->yaw);
	if ( flickerLights || my->ticks % TICKS_PER_SECOND == 1 )
	{
	    /*Entity* entity = spawnFlame(my, SPRITE_CRYSTALFLAME);
	    entity->x += .25 * cos(my->yaw);
	    entity->y += .25 * sin(my->yaw);
	    entity->z -= 2.5;
	    entity->flags[GENIUS] = false;
	    entity->setUID(-3);*/
	}

	// check wall behind me. (e.g mined or destroyed then remove torch)
	int checkx = my->x - yawCos * 8;
	checkx = checkx >> 4;
	int checky = my->y - yawSin * 8;
	checky = checky >> 4;
	if ( checkx < 0 || checky < 0
		|| checkx >= static_cast<int>(map.width)
		|| checky >= static_cast<int>(map.height)
		|| !map.tileAt(checkx, checky, OBSTACLELAYER, my->playableFloor) )
	{
		my->removeLightField();
		list_RemoveNode(my->mynode);
		return;
	}

	// lighting
	if ( !my->light )
	{
		my->light = addLight(
	my->x / 16,
	my->y / 16,
	lightLayer,
	TORCH_LIGHTING == 2 ? "crystal_shard_wall_flicker" : "crystal_shard_wall"
);
		if ( !TORCH_LIGHTING )
		{
			TORCH_LIGHTING = 1;
		}
	}

	if ( flickerLights )
	{
		//Crystal shards will never flicker if this setting is disabled.
		TORCH_FLICKER--;
	}
	if ( TORCH_FLICKER <= 0 )
	{
		TORCH_LIGHTING = (TORCH_LIGHTING == 1) + 1;

		if ( TORCH_LIGHTING == 1 )
		{
			my->removeLightField();
			my->light = addLight(
	my->x / 16,
	my->y / 16,
	lightLayer,
	"crystal_shard_wall"
);
		}
		else
		{
			my->removeLightField();
			my->light = addLight(
	my->x / 16,
	my->y / 16,
	lightLayer,
	"crystal_shard_wall_flicker"
);
		}
		TORCH_FLICKER = 2 + local_rng.rand() % 7;
	}

	// using
	if ( multiplayer != CLIENT )
	{
		for ( i = 0; i < MAXPLAYERS; i++ )
		{
			if ( selectedEntity[i] == my || client_selected[i] == my )
			{
				if ( inrange[i] )
				{
					bool trySalvage = false;
					if ( static_cast<Uint32>(my->itemAutoSalvageByPlayer) == players[i]->entity->getUID() )
					{
						trySalvage = true;
						my->itemAutoSalvageByPlayer = 0; // clear interact flag.
					}

					Item* item = newItem(TOOL_CRYSTALSHARD, WORN, 0, 1, 0, true, NULL);

					if ( trySalvage )
					{
						// auto salvage this item, don't pick it up.
						messagePlayer(i, MESSAGE_INTERACTION | MESSAGE_INVENTORY, Language::get(589));
						bool salvaged = false;
						if ( GenericGUI[0].isItemSalvageable(item, i) )  // let the server [0] salvage for client i
						{
							if ( GenericGUI[0].tinkeringSalvageItem(item, true, i) )  // let the server [0] salvage for client i
							{
								salvaged = true;
							}
						}

						if ( salvaged )
						{
							if ( players[i] != nullptr && players[i]->entity != nullptr )
							{
								playSoundEntity(players[i]->entity, 35 + local_rng.rand() % 3, 64);
							}
							free(item);
							/*if ( GenericGUI.tinkeringKitRollIfShouldBreak() )
							{
							GenericGUI.tinkeringKitDegradeOnUse(i);
							}*/
							list_RemoveNode(my->light->node);
							list_RemoveNode(my->mynode);
							return;
						}
						else
						{
							// unable to salvage.
							free(item);
							return;
						}
					}
					else
					{
						messagePlayer(i, MESSAGE_INTERACTION | MESSAGE_INVENTORY, Language::get(589));
						Compendium_t::Events_t::eventUpdate(i, Compendium_t::CPDM_TORCH_WALLS, TOOL_CRYSTALSHARD, 1);
						list_RemoveNode(my->light->node);
						list_RemoveNode(my->mynode);
						itemPickup(i, item);
						free(item);
					}
					return;
				}
			}
		}
	}
}

void actLightSource(Entity* my)
{
	if ( !my )
	{
		return;
	}

	my->actLightSource();
}

#define LIGHTSOURCE_LIGHT skill[8]
#define LIGHTSOURCE_FLICKER skill[9]
#define LIGHTSOURCE_ENABLED skill[10]

void Entity::actLightSource()
{
	const int lightLayer = structuralLightmapLayer();
	// Light fields are client-local additive records. If a late map/lightmap
	// rebuild retained this pointer without retaining its contribution, repair
	// it before another overlapping light is removed from the same tiles.
	if ( multiplayer == CLIENT && lightSourceAlwaysOn == 1 && light
		&& light->tiles && light->radius > 0
		&& x / 16 >= 0 && y / 16 >= 0
		&& x / 16 < map.width && y / 16 < map.height )
	{
		const int diameter = light->radius * 2 + 1;
		const int centerOffset = light->radius
			+ light->radius * diameter;
		const size_t mapOffset = lightmapIndex3D(
			static_cast<int>(x / 16), static_cast<int>(y / 16),
			light->layer, map.width, map.height);
		const int lightmapPlayer = light->index
			? light->index
			: std::max(0, std::min(clientnum, MAXPLAYERS));
		auto& floorLightmap = lightmapForPlayableFloor(
			lightmapPlayer, light->playableFloor, map.width, map.height);
		if (mapOffset < floorLightmap.size())
		{
			const vec4_t& expected = light->tiles[centerOffset];
			const vec4_t& actual = floorLightmap[mapOffset];
			constexpr float tolerance = 0.5f;
			const bool missingContribution =
				(expected.x > tolerance && actual.x + tolerance < expected.x)
				|| (expected.y > tolerance && actual.y + tolerance < expected.y)
				|| (expected.z > tolerance && actual.z + tolerance < expected.z)
				|| (expected.w > tolerance && actual.w + tolerance < expected.w);
			if (missingContribution)
			{
				printlog(
					"[Lighting] Repairing stale Always On light field UID %u at (%d,%d), layer %d.",
					getUID(), static_cast<int>(x / 16),
					static_cast<int>(y / 16), light->layer);
				removeLightField();
				LIGHTSOURCE_LIGHT = 0;
			}
		}
	}
	// Always On is an authored invariant, not a transient network state. A
	// late client can receive an old disabled ENTS record after rebuilding its
	// local lightmap; immediately heal that state so the source stays lit.
	if ( multiplayer == CLIENT
		&& lightSourceAlwaysOn == 1
		&& !LIGHTSOURCE_ENABLED )
	{
		LIGHTSOURCE_ENABLED = 1;
		LIGHTSOURCE_LIGHT = 0;
	}
	if ( multiplayer != CLIENT )
	{
		if ( lightSourceDelay > 0 && lightSourceDelayCounter == 0 )
		{
			lightSourceDelayCounter = lightSourceDelay;
		}
	}

	if ( LIGHTSOURCE_ENABLED )
	{
		// lighting
		if ( !LIGHTSOURCE_LIGHT )
		{
            const auto color = lightSourceBrightness / 255.f;
			float r = (color / 255.f) * (float)((lightSourceRGB & 0xFF));
			float g = (color / 255.f) * (float)((lightSourceRGB >> 8) & 0xFF);
			float b = (color / 255.f) * (float)((lightSourceRGB >> 16) & 0xFF);
light = lightSphereShadow(
	0,
	x / 16,
	y / 16,
	lightLayer,
	lightSourceRadius,
	r,
	g,
	b,
	0.f,
	0.5f
);
			LIGHTSOURCE_LIGHT = 1;
		}
		if ( lightSourceFlicker && flickerLights )
		{
			--LIGHTSOURCE_FLICKER;
		}
		else
		{
			LIGHTSOURCE_LIGHT = 1;
			if ( !light )
			{
                const auto color = lightSourceBrightness / 255.f;
				float r = (color / 255.f) * (float)((lightSourceRGB & 0xFF));
				float g = (color / 255.f) * (float)((lightSourceRGB >> 8) & 0xFF);
				float b = (color / 255.f) * (float)((lightSourceRGB >> 16) & 0xFF);
                light = lightSphereShadow(
	0,
	x / 16,
	y / 16,
	lightLayer,
	lightSourceRadius,
	r,
	g,
	b,
	0.f,
	0.5f
);
			}
		}

		if ( LIGHTSOURCE_FLICKER <= 0 )
		{
			LIGHTSOURCE_LIGHT = (LIGHTSOURCE_LIGHT == 1) + 1;

			if ( LIGHTSOURCE_LIGHT == 1 )
			{
				removeLightField();
                const auto color = lightSourceBrightness / 255.f;
				float r = (color / 255.f) * (float)((lightSourceRGB & 0xFF));
				float g = (color / 255.f) * (float)((lightSourceRGB >> 8) & 0xFF);
				float b = (color / 255.f) * (float)((lightSourceRGB >> 16) & 0xFF);
                light = lightSphereShadow(
	0,
	x / 16,
	y / 16,
	lightLayer,
	lightSourceRadius,
	r,
	g,
	b,
	0.f,
	0.5f
);
			}
			else
			{
				removeLightField();
                const auto brightness = std::max(lightSourceBrightness - 16, 0);
                const auto color = brightness / 255.f;
				float r = (color / 255.f) * (float)((lightSourceRGB & 0xFF));
				float g = (color / 255.f) * (float)((lightSourceRGB >> 8) & 0xFF);
				float b = (color / 255.f) * (float)((lightSourceRGB >> 16) & 0xFF);
light = lightSphereShadow(
	0,
	x / 16,
	y / 16,
	lightLayer,
	lightSourceRadius,
	r,
	g,
	b,
	0.f,
	0.5f
);
			}
			LIGHTSOURCE_FLICKER = 2 + local_rng.rand() % 7;
		}

		if ( multiplayer != CLIENT )
		{
			if ( (!lightSourceAlwaysOn && (circuit_status == CIRCUIT_OFF && !lightSourceInvertPower))
				|| (circuit_status == CIRCUIT_ON && lightSourceInvertPower == 1) )
			{
				if ( LIGHTSOURCE_ENABLED == 1 && lightSourceLatchOn < 2 + lightSourceInvertPower )
				{
					if ( lightSourceInvertPower == 1 && lightSourceDelayCounter > 0 )
					{
						--lightSourceDelayCounter;
						if ( lightSourceDelayCounter != 0 )
						{
							return;
						}
					}
					else if ( lightSourceInvertPower == 0 && lightSourceDelay > 0 )
					{
						lightSourceDelayCounter = lightSourceDelay;
					}
					LIGHTSOURCE_ENABLED = 0;
					serverUpdateEntitySkill(this, 10);
					if ( lightSourceLatchOn > 0 )
					{
						++lightSourceLatchOn;
					}
				}
			}
		}
	}
	else
	{
		removeLightField();
		if ( multiplayer == CLIENT )
		{
			return;
		}

		if ( lightSourceAlwaysOn == 1 || (circuit_status == CIRCUIT_ON && !lightSourceInvertPower)
			|| (circuit_status == CIRCUIT_OFF && lightSourceInvertPower == 1) )
		{
			if ( LIGHTSOURCE_ENABLED == 0 && lightSourceLatchOn < 2 + lightSourceInvertPower )
			{
				if ( lightSourceInvertPower == 0 && lightSourceDelayCounter > 0 )
				{
					--lightSourceDelayCounter;
					if ( lightSourceDelayCounter != 0 )
					{
						return;
					}
				}
				else if ( lightSourceInvertPower == 1 && lightSourceDelay > 0 )
				{
					lightSourceDelayCounter = lightSourceDelay;
				}
				LIGHTSOURCE_ENABLED = 1;
				serverUpdateEntitySkill(this, 10);
				if ( lightSourceLatchOn > 0 )
				{
					++lightSourceLatchOn;
				}
			}
		}
	}
}
