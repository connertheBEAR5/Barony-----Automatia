/*-------------------------------------------------------------------------------

	BARONY
	File: collision.cpp
	Desc: contains all collision detection code

	Copyright 2013-2016 (c) Turning Wheel LLC, all rights reserved.
	See LICENSE for details.

-------------------------------------------------------------------------------*/

#include "main.hpp"
#include "game.hpp"
#include "stat.hpp"
#include "messages.hpp"
#include "entity.hpp"
#include "engine/audio/sound.hpp"
#include "items.hpp"
#include "interface/interface.hpp"
#include "magic/magic.hpp"
#include "net.hpp"
#include "paths.hpp"
#include "collision.hpp"
#include "prng.hpp"
#include "player.hpp"
#include "mod_tools.hpp"
#ifdef __ARM_NEON__
#include <arm_neon.h>
#endif
#include "ui/MainMenu.hpp"
#include "interface/consolecommand.hpp"
#include "ui/GameUI.hpp"
#ifdef AUTOMATIA_OPENXR
#include "vr/vr_input.hpp"
#endif
#include <limits>

/*-------------------------------------------------------------------------------

	entityDist

	returns the distance between the two given entities

-------------------------------------------------------------------------------*/

real_t entityDist(Entity* my, Entity* your)
{
	return sqrt(entityDistSquared(my, your));
}

real_t entityDistSquared(Entity* my, Entity* your)
{
	if (!my || !your)
	{
		return std::numeric_limits<real_t>::infinity();
	}
	if (my->playableFloor != your->playableFloor)
	{
		return std::numeric_limits<real_t>::infinity();
	}
	const real_t dx = my->x - your->x;
	const real_t dy = my->y - your->y;
	return dx * dx + dy * dy;
}

/*-------------------------------------------------------------------------------

	entityClicked

	returns the entity that was last clicked on with the mouse

-------------------------------------------------------------------------------*/

Entity* entityClicked(bool* clickedOnGUI, bool clickCheckOverride, int player, EntityClickType clicktype)
{
	Uint32 uidnum;
	GLubyte pixel[4];

	Input& input = Input::inputs[player];

	Entity* playerEntity = Player::getPlayerInteractEntity(player);

	if ( gamePaused || movie || !players[player] || !playerEntity
		|| playerEntity->ticks < (TICKS_PER_SECOND / 2)
		|| fadeout
		|| (players[player]->usingCommand() && input.input("Use").type == Input::binding_t::KEYBOARD) )
	{
		input.consumeBinaryToggle("Use");
		return nullptr;
	}
	if ( clicktype == ENTITY_CLICK_HELD_USE_TOOLTIPS_ONLY )
	{
		if ( !clickCheckOverride && !input.binaryToggle("Use") )
		{
			return NULL;
		}
	}
	else
	{
		if ( !clickCheckOverride && !input.binaryToggle("Use") )
		{
			return NULL;
		}
	}

	Sint32 mx = inputs.getMouse(player, Inputs::OX);
	Sint32 my = inputs.getMouse(player, Inputs::OY);
	auto& inventoryUI = players[player]->inventoryUI;

	auto& camera = cameras[player];

	if ( !players[player]->shootmode )
	{
		if ( !framesProcResult.usable && *framesEatMouse )
		{
			if ( clickedOnGUI )
			{
				*clickedOnGUI = true;
			}
			return NULL;
		}

		if ( inputs.getUIInteraction(player)->itemMenuOpen )
		{
			if ( clickedOnGUI )
			{
				*clickedOnGUI = true;
			}
			return NULL;
		}
		if ( mx < camera.winx || mx >= camera.winx + camera.winw || my < camera.winy || my >= camera.winy + camera.winh )
		{
			if ( clickedOnGUI )
			{
				*clickedOnGUI = true;
			}
			return NULL;
		}

		/*if ( mouseInsidePlayerInventory(player) || mouseInsidePlayerHotbar(player) )
		{
			if ( clickedOnGUI )
			{
				*clickedOnGUI = true;
			}
			return NULL;
		}*/

		if ( players[player]->worldUI.isEnabled() )
		{
			uidnum = 0;
		}
		else
		{
			uidnum = GO_GetPixelU32(mx, yres - my, cameras[player]);
		}
	}
	else
	{
		if ( players[player]->worldUI.isEnabled() )
		{
			uidnum = 0;
		}
		else
		{
			uidnum = GO_GetPixelU32(cameras[player].winx + (cameras[player].winw / 2), yres - (cameras[player].winy + (cameras[player].winh / 2)), cameras[player]);
		}
		//messagePlayer(0, "first: %d", uidnum);
		//uidnum = GO_GetPixelU32(cameras[player].winx + (cameras[player].winw / 2), (cameras[player].winy + (cameras[player].winh / 2)), cameras[player]);
		//messagePlayer(0, "sec: %d", uidnum);
	}

	Entity* entity = uidToEntity(uidnum);
#ifdef AUTOMATIA_OPENXR
	// Palm/grip interaction is hand-proximal in VR. The target still proceeds
	// through the normal range check and entity behavior in actPlayer(), so this
	// does not create a second pickup/lever implementation.
	if (player == clientnum && AutomatiaVR::worldHandInteractionActive())
	{
		if (Entity* handTarget = AutomatiaVR::getWorldHandInteractionTarget(player))
		{
			entity = handTarget;
		}
	}
#endif
	if ( players[player]->worldUI.isEnabled() )
	{
		bool waitingForInputHeld = false;
		if ( players[player]->worldUI.tooltipsInRange.size() > 0 )
		{
			for ( node_t* node = map.worldUI->first; node; node = node->next )
			{
				Entity* tooltip = (Entity*)node->element;
				if ( !tooltip || tooltip->behavior != &actSpriteWorldTooltip )
				{
					continue;
				}
				if ( players[player]->worldUI.bTooltipActiveForPlayer(*tooltip) )
				{
					if ( tooltip->worldTooltipRequiresButtonHeld == 1 
						&& *MainMenu::cvar_hold_to_activate
						&& clicktype != ENTITY_CLICK_CALLOUT )
					{
						if ( input.binaryHeldToggle("Use") )
						{
							entity = uidToEntity(tooltip->parent);
						}
						else
						{
							waitingForInputHeld = true;
						}
					}
					else
					{
						entity = uidToEntity(tooltip->parent);
					}
					break;
				}
			}
		}
		if ( !entity )
		{
			if ( !waitingForInputHeld )
			{
				// clear the button input if we missed a tooltip, otherwise it'll keep retrying (or pre-fire a button held)
				input.consumeBinaryToggle("Use");
				//input.consumeBindingsSharedWithBinding("Use");
			}
		}
	}
	else
	{
		if ( playerEntity->behavior == &actDeathGhost && entity )
		{
			if ( !players[player]->ghost.allowedInteractEntity(*entity) )
			{
				return nullptr;
			}
		}
	}

	if ( !entity && !mute_player_monster_sounds && !clickCheckOverride 
		&& clicktype != ENTITY_CLICK_CALLOUT )
	{
		if ( players[player] && players[player]->entity && players[player]->movement.monsterEmoteGimpTimer == 0
			&& !players[player]->ghost.isActive() )
		{
			players[player]->movement.monsterEmoteGimpTimer = TICKS_PER_SECOND * 5;
			int sfx = 0;
			int line = 0;
			int vol = 92;
			switch ( stats[player]->type )
			{
				case SKELETON:
					sfx = 95;
					players[player]->movement.monsterEmoteGimpTimer = TICKS_PER_SECOND;
					break;
				case SUCCUBUS:
					sfx = 70;
					break;
				case VAMPIRE:
					if ( local_rng.rand() % 4 == 0 )
					{
						sfx = 329;
					}
					else
					{
						sfx = 322 + local_rng.rand() % 3;
					}
					break;
				case GOATMAN:
					sfx = 332 + local_rng.rand() % 2;
					break;
				case INSECTOID:
					sfx = 291 + local_rng.rand() % 4;
					break;
				case GOBLIN:
					sfx = 60 + local_rng.rand() % 3;
					break;
				case AUTOMATON:
					sfx = 257 + local_rng.rand() % 2;
					break;
				case INCUBUS:
					sfx = 276 + local_rng.rand() % 3;
					break;
				case RAT:
					sfx = 29;
					break;
				case TROLL:
					if ( local_rng.rand() % 3 == 0 )
					{
						sfx = 79;
					}
					break;
				case SPIDER:
				    if ( arachnophobia_filter )
				    {
					    if ( local_rng.rand() % 3 == 2 )
					    {
						    sfx = 508;
					    }
					    else
					    {
						    sfx = 503 + local_rng.rand() % 2;
					    }
				    }
				    else
				    {
					    if ( local_rng.rand() % 3 == 2 )
					    {
						    sfx = 235;
					    }
					    else
					    {
						    sfx = 230 + local_rng.rand() % 2;
					    }
				    }
					break;
				case CREATURE_IMP:
					sfx = 198 + local_rng.rand() % 3;
					break;
				case GNOME:
					sfx = 835 + local_rng.rand() % 8;
					break;
				case DRYAD:
					sfx = 828 + local_rng.rand() % 4;
					break;
				case GREMLIN:
					sfx = 843 + local_rng.rand() % 3;
					break;
				case SALAMANDER:
					sfx = 846 + local_rng.rand() % 3;
					break;
				case MYCONID:
					sfx = 832 + local_rng.rand() % 3;
					break;
				default:
					sfx = 0;
					break;
			}

			//Tell the server we made a noise.
			if ( sfx != 0 )
			{
				if ( multiplayer == CLIENT )
				{
					playSound(sfx, vol);
					strcpy((char*)net_packet->data, "EMOT");
					net_packet->data[4] = player;
					SDLNet_Write16(sfx, &net_packet->data[5]);
					net_packet->data[7] = vol;
					net_packet->address.host = net_server.host;
					net_packet->address.port = net_server.port;
					net_packet->len = 8;
					sendPacketSafe(net_sock, -1, net_packet, 0);
				}
				else if ( multiplayer != CLIENT )
				{
					playSound(sfx, vol);
					for ( int c = 1; c < MAXPLAYERS; ++c )
					{
						if ( !client_disconnected[c] && !players[c]->isLocalPlayer() )
						{
							strcpy((char*)net_packet->data, "SNEL");
							SDLNet_Write16(sfx, &net_packet->data[4]);
							SDLNet_Write32((Uint32)players[player]->entity->getUID(), &net_packet->data[6]);
							SDLNet_Write16(vol, &net_packet->data[10]);
							net_packet->address.host = net_clients[c - 1].host;
							net_packet->address.port = net_clients[c - 1].port;
							net_packet->len = 12;
							sendPacketSafe(net_sock, -1, net_packet, c - 1);
						}
					}
				}
			}
		}
	}
	return entity;
}

/*-------------------------------------------------------------------------------

	entityInsideTile

	checks whether an entity is intersecting an impassible tile

-------------------------------------------------------------------------------*/

static bool entityInsideTileWithTiles(
	Entity* entity,
	int x,
	int y,
	int z,
	bool checkSafeTiles,
	const Sint32* floorTiles,
	const int floorLayerOffset,
	const bool checkSpatialBounds = true)
{
	if ( !entity )
	{
		return false;
	}
	const auto entityBehavior = entity->behavior;
	if ( checkSpatialBounds
		&& (x < 0 || x >= map.width || y < 0 || y >= map.height || z < 0 || z >= MAPLAYERS) )
	{
		return false;
	}
	if ( checkSpatialBounds
		&& ((entity->x + entity->sizex) < (x << 4)
			|| (entity->x - entity->sizex) >= ((x + 1) << 4)
			|| (entity->y + entity->sizey) < (y << 4)
			|| (entity->y - entity->sizey) >= ((y + 1) << 4)) )
	{
		return false;
	}
	if ( z != OBSTACLELAYER && z != 0 )
	{
		return false;
	}

	const int resolvedLayer = z + floorLayerOffset;
	const std::size_t tileIndex = static_cast<std::size_t>(resolvedLayer)
		+ static_cast<std::size_t>(y) * MAPLAYERS
		+ static_cast<std::size_t>(x) * MAPLAYERS * map.height;
	const Sint32 floorTile =
		floorTiles && resolvedLayer >= 0 && resolvedLayer < MAPLAYERS
		? floorTiles[tileIndex]
		: 0;
	if ( z == OBSTACLELAYER )
	{
		return floorTile != 0;
	}

	Stat* entityStats = nullptr;
	if ( !checkSafeTiles && !floorTile )
	{
		bool monsterCanIgnoreObstacle = false;
		if ( entityBehavior == &actMonster )
		{
			entityStats = entity->getStats();
			if ( entityStats )
			{
				const Monster entityType = entityStats->type;
				monsterCanIgnoreObstacle = entityType == BAT_SMALL
					|| entityType == REVENANT_SKULL
					|| entityType == MONSTER_ADORCISED_WEAPON
					|| entityType == HOLOGRAM
					|| entityType == MOTH_SMALL
					|| entityType == FLAME_ELEMENTAL
					|| entityType == EARTH_ELEMENTAL
					|| entityType == DUCK_SMALL;
			}
		}
		if ( entityBehavior != &actDeathGhost && !monsterCanIgnoreObstacle )
		{
			return true;
		}
	}
	else if ( checkSafeTiles && floorTile )
	{
		return true;
	}
	if ( entityBehavior == &actMonster && floorTile )
	{
		if ( !entityStats )
		{
			entityStats = entity->getStats();
		}
		bool waterWalking = false;
		bool lavaWalking = false;
		entity->getWaterAndLavaWalking(waterWalking, lavaWalking, entityStats);
		if ( (swimmingtiles[floorTile] && !waterWalking)
			|| (lavatiles[floorTile] && !lavaWalking) )
		{
			return true;
		}
	}
	return false;
}

bool entityInsideTile(Entity* entity, int x, int y, int z, bool checkSafeTiles)
{
	if ( !entity )
	{
		return false;
	}
	const PlayableFloorId playableFloor = entity->playableFloor;
	const bool authoredStack = map.playableFloorUsesAuthoredLayerStack(playableFloor);
	const Sint32* floorTiles = authoredStack
		? map.tiles
		: map.tilesForPlayableFloor(playableFloor);
	const int floorLayerOffset = authoredStack ? playableFloor : 0;
	return entityInsideTileWithTiles(
		entity,
		x,
		y,
		z,
		checkSafeTiles,
		floorTiles,
		floorLayerOffset
	);
}

/*-------------------------------------------------------------------------------

	entityInsideEntity

	checks whether an entity is intersecting another entity

-------------------------------------------------------------------------------*/

bool entityInsideEntity(Entity* entity1, Entity* entity2)
{
	if ( !entity1 || !entity2 ) { return false; }
	if ( entity1->playableFloor != entity2->playableFloor ) { return false; }
	if ( entity1->x + entity1->sizex > entity2->x - entity2->sizex )
	{
		if ( entity1->x - entity1->sizex < entity2->x + entity2->sizex )
		{
			if ( entity1->y + entity1->sizey > entity2->y - entity2->sizey )
			{
				if ( entity1->y - entity1->sizey < entity2->y + entity2->sizey )
				{
					return true;
				}
			}
		}
	}
	return false;
}

/*-------------------------------------------------------------------------------

	entityInsideSomething

	checks whether an entity is intersecting any obstacle

-------------------------------------------------------------------------------*/

bool entityInsideSomething(Entity* entity)
{
	if ( !entity ) { return false; }
	static thread_local std::vector<list_t*> nearbyTileLists;
	#ifdef __ARM_NEON__
    const float f[2] = { (float)entity->x, (float)entity->y };
	int32x2_t xy = vcvt_s32_f32(vmul_n_f32(vld1_f32(f), 1.f/16.f));
	const int x = xy[0];
	const int y = xy[1];
	#else
	const int x = entity->x / 16;
	const int y = entity->y / 16;
	#endif

	const PlayableFloorId playableFloor = entity->playableFloor;
	const bool authoredStack = map.playableFloorUsesAuthoredLayerStack(playableFloor);
	const int floorLayerOffset = authoredStack ? playableFloor : 0;
	const Sint32* floorTiles = nullptr;

	// test against the map. The entity bounds are independent of the layer,
	// so evaluate them once before scanning the layer stack.
	if ( x >= 0 && x < map.width && y >= 0 && y < map.height
		&& (entity->x + entity->sizex) >= (x << 4)
		&& (entity->x - entity->sizex) < ((x + 1) << 4)
		&& (entity->y + entity->sizey) >= (y << 4)
		&& (entity->y - entity->sizey) < ((y + 1) << 4) )
	{
		floorTiles = authoredStack
			? map.tiles
			: map.tilesForPlayableFloor(playableFloor);
		if ( entityInsideTileWithTiles(
			entity,
			x,
			y,
			FLOORLAYER,
			false,
			floorTiles,
			floorLayerOffset,
			false)
			|| entityInsideTileWithTiles(
				entity,
				x,
				y,
				OBSTACLELAYER,
				false,
				floorTiles,
				floorLayerOffset,
				false) )
		{
			return true;
		}
	}

	Monster type = NOTHING;
	Stat* entityStats = nullptr;
	const auto entityBehavior = entity->behavior;
	const bool entityIsMonster = entityBehavior == &actMonster;
	const bool entityIsPlayer = entityBehavior == &actPlayer;
	const bool entityIsDeathGhost = entityBehavior == &actDeathGhost;
	if ( entityIsMonster )
	{
		type = entity->getMonsterTypeFromSprite();
		if ( type == NOTHING )
		{
			entityStats = entity->getStats();
			if ( entityStats )
			{
				type = entityStats->type;
			}
		}
	}

	const bool entityIgnoresCreatureAndColliderObstacles = entityIsDeathGhost
		|| (entityIsMonster
			&& (type == BAT_SMALL
				|| type == REVENANT_SKULL
				|| type == MONSTER_ADORCISED_WEAPON
				|| type == MOTH_SMALL
				|| type == HOLOGRAM
				|| type == FLAME_ELEMENTAL
				|| type == EARTH_ELEMENTAL));
	bool earthElementalTerrainSpawnOverride = false;
	if ( type == EARTH_ELEMENTAL )
	{
		if ( !entityStats )
		{
			entityStats = entity->getStats();
		}
		earthElementalTerrainSpawnOverride = entityStats
			&& entityStats->getAttribute("earth_elemental_spawn") == "terrain_spawn_override";
	}
	const real_t entityMaxX = entity->x + entity->sizex;
	const real_t entityMinX = entity->x - entity->sizex;
	const real_t entityMaxY = entity->y + entity->sizey;
	const real_t entityMinY = entity->y - entity->sizey;

	// test against entities
	TileEntityList.getEntitiesWithinRadiusAroundEntity(entity, 2, nearbyTileLists);
	for ( std::vector<list_t*>::iterator it = nearbyTileLists.begin(); it != nearbyTileLists.end(); ++it )
	{
		list_t* currentList = *it;
		for ( node_t* node = currentList->first; node != nullptr; node = node->next )
		{
			Entity* testEntity = (Entity*)node->element;
			if ( testEntity == entity || testEntity->flags[PASSABLE]
				|| testEntity->playableFloor != playableFloor )
			{
				continue;
			}
			const auto testEntityBehavior = testEntity->behavior;
			if ( entityIgnoresCreatureAndColliderObstacles )
			{
				const bool testEntityIsCreature = testEntityBehavior == &actMonster
					|| testEntityBehavior == &actPlayer;
				if ( testEntityIsCreature
					|| (testEntity->isDamageableCollider() && (testEntity->colliderHasCollision & EditorEntityData_t::COLLIDER_COLLISION_FLAG_NPC)) )
				{
					continue;
				}
				if ( type == EARTH_ELEMENTAL )
				{
					if ( earthElementalTerrainSpawnOverride )
					{
						if ( testEntityBehavior == &actFurniture || testEntityBehavior == &actDoor
							|| testEntityBehavior == &actChest )
						{
							continue;
						}
					}
				}
			}
			if ( type == DUCK_SMALL && (entityIsPlayer || entityIsMonster) )
			{
				continue;
			}
			if ( entityMaxX > testEntity->x - testEntity->sizex
				&& entityMinX < testEntity->x + testEntity->sizex
				&& entityMaxY > testEntity->y - testEntity->sizey
				&& entityMinY < testEntity->y + testEntity->sizey )
			{
				return true;
			}
		}
	}

	return false;
}

bool playerAllowedToEnterPit[MAXPLAYERS] = { false };

static ConsoleVariable<bool> cvar_blind_players_fall_into_pits(
	"/blind_players_fall_into_pits",
	true
);
static ConsoleVariable<float> cvar_linetrace_smallcollision("/linetrace_smallcollision", 4.0);
bool useSmallCollision(Entity& my, Stat& myStats, Entity& your, Stat& yourStats)
{
	const auto myBehavior = my.behavior;
	const auto yourBehavior = your.behavior;
	if ( (myBehavior == &actMonster || myBehavior == &actPlayer) &&
		(yourBehavior == &actMonster || yourBehavior == &actPlayer) )
	{
		const Uint32 myUid = my.getUID();
		const Uint32 yourUid = your.getUID();
		if ( myUid == yourStats.leader_uid
			|| yourUid == myStats.leader_uid
			|| (myStats.leader_uid != 0 && myStats.leader_uid == yourStats.leader_uid)
			|| (myBehavior == &actPlayer && yourBehavior == &actPlayer)
			|| (myBehavior == &actPlayer && (your.monsterAllyGetPlayerLeader() || achievementObserver.checkUidIsFromPlayer(yourStats.leader_uid) >= 0))
			|| (yourBehavior == &actPlayer && (my.monsterAllyGetPlayerLeader() || achievementObserver.checkUidIsFromPlayer(myStats.leader_uid) >= 0)) )
		{
			return true;
		}
	}
	return false;
}

bool Entity::collisionProjectileMiss(Entity* parent, Entity* projectile)
{
	if ( multiplayer == CLIENT ) { return false; }
	if ( !projectile ) { return false; }
	const Uint32 entityUid = getUID();
	const auto collisionEntityBehavior = behavior;
	const auto collisionProjectileBehavior = projectile->behavior;
	const auto collisionParentBehavior = parent ? parent->behavior : nullptr;
	const Uint32 collisionParentUid = parent ? parent->getUID() : 0;
	if ( hit.entity ) 
	{ 
		if ( collisionEntityBehavior == &actBell || collisionEntityBehavior == &actGreasePuddleSpawner )
		{
			return true; // always miss this
		}
		return false; // we hit something in clipMove already
	}
	if ( (Sint32)entityUid < 0 )
	{
		return false;
	}
	if ( !(collisionProjectileBehavior == &actMonster || collisionProjectileBehavior == &actPlayer) )
	{
		if ( projectile->collisionIgnoreTargets.find(entityUid) != projectile->collisionIgnoreTargets.end() )
		{
			return true;
		}
	}

	if ( collisionEntityBehavior == &actBell || collisionEntityBehavior == &actGreasePuddleSpawner )
	{
		if ( !flags[BURNING] )
		{
			if ( collisionProjectileBehavior == &actMagicMissile )
			{
				if ( projectile->children.first && projectile->children.first->element )
				{
					if ( spell_t* spell = (spell_t*)projectile->children.first->element )
					{
						if ( spell->ID == SPELL_FIREBALL || spell->ID == SPELL_SLIME_FIRE
							|| spell->ID == SPELL_FLAMES || spell->ID == SPELL_METEOR
							|| spell->ID == SPELL_BREATHE_FIRE
							|| spell->ID == SPELL_FOCI_FIRE || spell->ID == SPELL_METEOR_SHOWER )
						{
							SetEntityOnFire(parent);
							if ( parent && flags[BURNING] )
							{
								if ( collisionEntityBehavior == &actBell )
								{
									skill[13] = collisionParentUid; // burning inflicted by for bell
									if ( collisionParentBehavior == &actPlayer )
									{
										messagePlayer(parent->skill[2], MESSAGE_INTERACTION, Language::get(6297));
									}
								}
							}
						}
					}
				}
			}
			else if ( collisionProjectileBehavior == &actArrow && projectile->arrowQuiverType == QUIVER_FIRE )
			{
				SetEntityOnFire(parent);
				if ( parent && flags[BURNING] )
				{
					if ( collisionEntityBehavior == &actBell )
					{
						skill[13] = collisionParentUid; // burning inflicted by for bell
						if ( collisionParentBehavior == &actPlayer )
						{
							messagePlayer(parent->skill[2], MESSAGE_INTERACTION, Language::get(6297));
						}
					}
				}
			}
			else if ( projectile->flags[BURNING] && (collisionProjectileBehavior == &actMonster || collisionProjectileBehavior == &actPlayer) )
			{
				bool prevBurning = this->flags[BURNING];
				SetEntityOnFire(projectile);
				if ( flags[BURNING] )
				{
					if ( collisionEntityBehavior == &actBell )
					{
						skill[13] = projectile->getUID(); // burning inflicted by for bell
						if ( collisionProjectileBehavior == &actPlayer && !prevBurning )
						{
							messagePlayer(projectile->skill[2], MESSAGE_INTERACTION, Language::get(6297));
						}
					}
				}
			}
		}
		return true;
	}

	if ( collisionEntityBehavior == &actMonster || collisionEntityBehavior == &actPlayer )
	{
		if ( collisionProjectileBehavior == &actMonster || collisionProjectileBehavior == &actPlayer )
		{
			return false;
		}
		if ( Stat* myStats = getStats() )
		{
			Stat* parentStats = nullptr;
			bool parentStatsResolved = false;
			bool parentBlind = false;
			bool parentBlindResolved = false;
			const auto parentIsBlind = [&]()
			{
				if ( !parentBlindResolved )
				{
					parentBlindResolved = true;
					if ( !parentStatsResolved )
					{
						parentStatsResolved = true;
						parentStats = parent ? parent->getStats() : nullptr;
					}
				parentBlind = parentStats && parentStats->getEffectActiveUnchecked(EFF_BLIND);
				}
				return parentBlind;
			};
			const auto friendlyFireProtected = [&]()
			{
				if ( (svFlags & SV_FLAG_FRIENDLYFIRE) || !parent )
				{
					return false;
				}
				if ( !parentStatsResolved )
				{
					parentStatsResolved = true;
					parentStats = parent->getStats();
				}
				return parent->checkFriend(this, parentStats, myStats)
					&& parent->friendlyFireProtection(this, myStats);
			};
			if ( parent && (collisionParentBehavior == &actPlayer || collisionParentBehavior == &actMonster) )
			{
				if ( !(svFlags & SV_FLAG_FRIENDLYFIRE) && (collisionProjectileBehavior == &actMagicMissile || collisionProjectileBehavior == &actArrow) )
				{
					if ( friendlyFireProtected() )
					{
						projectile->collisionIgnoreTargets.insert(entityUid);
						return true;
					}
				}
			}

			const bool projectileIsThrownOrArrow = collisionProjectileBehavior == &actThrown || collisionProjectileBehavior == &actArrow;
			const Uint8 magiciansArmor = projectileIsThrownOrArrow
				? myStats->getEffectActiveUnchecked(EFF_MAGICIANS_ARMOR)
				: 0;
			if ( magiciansArmor
				&& !friendlyFireProtected() /*dont apply to friendly fire */ )
			{
				Uint8 effectStrength = magiciansArmor;
				int duration = myStats->EFFECTS_TIMERS[EFF_MAGICIANS_ARMOR];
				if ( effectStrength == 1 )
				{
					if ( myStats->EFFECTS_TIMERS[EFF_MAGICIANS_ARMOR] > 0 )
					{
						myStats->EFFECTS_TIMERS[EFF_MAGICIANS_ARMOR] = 1;
					}
				}
				else if ( effectStrength > 1 )
				{
					--effectStrength;
					myStats->setEffectValueUnsafe(EFF_MAGICIANS_ARMOR, effectStrength);
					this->setEffect(EFF_MAGICIANS_ARMOR, effectStrength, myStats->EFFECTS_TIMERS[EFF_MAGICIANS_ARMOR], true);
				}

				magicOnSpellCastEvent(this, this, parent, SPELL_MAGICIANS_ARMOR, spell_t::SPELL_LEVEL_EVENT_DEFAULT, 1);
				if ( collisionEntityBehavior == &actPlayer )
				{
					steamStatisticUpdateClient(this->skill[2], STEAM_STAT_DOESNT_COUNT, STEAM_STAT_INT, 1);
				}

				if ( projectile->collisionIgnoreTargets.insert(entityUid).second )
				{
					if ( (parent && collisionParentBehavior == &actPlayer) || (parent && collisionParentBehavior == &actMonster && parent->monsterAllyGetPlayerLeader())
						|| collisionEntityBehavior == &actPlayer || this->monsterAllyGetPlayerLeader()
						|| achievementObserver.checkUidIsFromPlayer(myStats->leader_uid) >= 0 )
					{
						spawnDamageGib(this, 0, DamageGib::DMG_GUARD, DamageGibDisplayType::DMG_GIB_GUARD, true);
					}

					if ( collisionEntityBehavior == &actPlayer )
					{
						if ( collisionProjectileBehavior == &actArrow )
						{
							if ( projectile->sprite == 167 )
							{
								// bolt
								messagePlayerColor(skill[2], MESSAGE_COMBAT, makeColorRGB(0, 255, 0), Language::get(6472), Language::get(6292));
							}
							else if ( projectile->sprite == 78 )
							{
								// rock
								messagePlayerColor(skill[2], MESSAGE_COMBAT, makeColorRGB(0, 255, 0), Language::get(6472), Language::get(6293));
							}
							else
							{
								// arrow
								messagePlayerColor(skill[2], MESSAGE_COMBAT, makeColorRGB(0, 255, 0), Language::get(6472), Language::get(6291));
							}
						}
						else if ( collisionProjectileBehavior == &actThrown )
						{
							if ( projectile->skill[10] >= 0 && projectile->skill[10] < NUMITEMS )
							{
								messagePlayerColor(skill[2], MESSAGE_COMBAT, makeColorRGB(0, 255, 0), Language::get(6471), items[projectile->skill[10]].getUnidentifiedName());
							}
							else
							{
								// generic "projectile"
								messagePlayerColor(skill[2], MESSAGE_COMBAT, makeColorRGB(0, 255, 0), Language::get(6471), Language::get(6296));
							}
						}
						else
						{
							messagePlayerColor(skill[2], MESSAGE_COMBAT, makeColorRGB(0, 255, 0), Language::get(6465));
						}
					}
					if ( parent && collisionParentBehavior == &actPlayer )
					{
						messagePlayerMonsterEvent(parent->skill[2], makeColorRGB(255, 255, 255),
							*myStats, Language::get(6468), Language::get(6469), MSG_COMBAT); // %s guards the attack
					}
					//playSoundEntity(this, 166, 128);

					Entity* fx = createParticleAestheticOrbit(this, 1817, TICKS_PER_SECOND / 4, PARTICLE_EFFECT_NULL_PARTICLE);
					fx->x = this->x;
					fx->y = this->y;
					fx->z = this->z;
					real_t tangent = atan2(projectile->y - this->y, projectile->x - this->x);
					fx->x += 4.0 * cos(tangent);
					fx->y += 4.0 * sin(tangent);
					fx->yaw = tangent;
					fx->actmagicOrbitDist = 0;
					fx->actmagicNoLight = 0;
					serverSpawnMiscParticlesAtLocation(fx->x, fx->y, fx->z, PARTICLE_EFFECT_NULL_PARTICLE, 1817, 0, fx->yaw * 256.0);
				}
				return true;
			}

			const bool targetable = monsterIsTargetable(true, myStats);
			const Uint8 agilityEffect = myStats->getEffectActiveUnchecked(EFF_AGILITY);
			const Uint8 ensembleLuteEffect = myStats->getEffectActiveUnchecked(EFF_ENSEMBLE_LUTE);
			const bool rooted = myStats->getEffectActiveUnchecked(EFF_ROOTED);
			if ( myStats->type == BAT_SMALL || agilityEffect || ensembleLuteEffect
				|| mistFormDodge(true, parent)
				|| !targetable
				|| (myStats->type == DRYAD && myStats->sex == FEMALE && collisionEntityBehavior == &actPlayer)
				|| parentIsBlind() )
			{
				bool miss = false;
				if ( !targetable )
				{
					projectile->collisionIgnoreTargets.insert(entityUid);
					return true;
				}
				if ( myStats->type == BAT_SMALL && monsterSpecialState == BAT_REST )
				{
					return false;
				}
				bool backstab = false;
				bool flanking = false;
				real_t hitAngle = this->yawDifferenceFromEntity(projectile);
				if ( (hitAngle >= 0 && hitAngle <= 2 * PI / 3) ) // 120 degree arc
				{
					if ( collisionEntityBehavior == &actPlayer )
					{
						if ( local_rng.rand() % 2 == 0 )
						{
							flanking = true;
						}
					}
					else
					{
						if ( (monsterState == MONSTER_STATE_WAIT
							|| monsterState == MONSTER_STATE_PATH
							|| (monsterState == MONSTER_STATE_HUNT /*&& uidToEntity(monsterTarget) == nullptr*/))
							&& !rooted )
						{
							// unaware monster, get backstab damage.
							backstab = true;
						}
						else if ( local_rng.rand() % 2 == 0 )
						{
							// monster currently engaged in some form of combat maneuver
							// 1 in 2 chance to flank defenses.
							flanking = true;
						}
					}
				}

				bool accuracyBonus = collisionProjectileBehavior == &actMagicMissile && myStats->type == BAT_SMALL;
				if ( mistFormDodge(false, parent) )
				{
					miss = true;
				}
				else if ( backstab )
				{
					miss = false;

					if ( myStats->type == DRYAD && myStats->sex == FEMALE && collisionEntityBehavior == &actPlayer )
					{
						int baseChance = 5;
						miss = players[this->skill[2]]->mechanics.rollRngProc(Player::PlayerMechanics_t::RngRollTypes::RNG_ROLL_EVASION, baseChance);
					}
				}
				else
				{
					int baseChance = 0;
					if ( myStats->type == BAT_SMALL )
					{
						baseChance = std::max(baseChance, 60);
					}
					if ( agilityEffect )
					{
						baseChance = std::max(baseChance, 30);
					}
					if ( myStats->getEnsembleEffectBonus(Stat::ENSEMBLE_LUTE_TIER) > 0.001 )
					{
						baseChance = std::max(baseChance, static_cast<int>(myStats->getEnsembleEffectBonus(Stat::ENSEMBLE_LUTE_TIER)));
					}
					if ( myStats->type == DRYAD && myStats->sex == FEMALE && collisionEntityBehavior == &actPlayer )
					{
						baseChance = std::max(baseChance, 5);
					}
					if ( parentIsBlind() )
					{
						baseChance = std::max(baseChance, 75);
					}
					if ( baseChance <= 0 )
					{
						miss = false;
					}
					else
					{
						if ( accuracyBonus )
						{
							baseChance -= 20;
						}
						if ( flanking )
						{
							baseChance -= 20;
						}

						baseChance = std::max(10, baseChance);
						if ( collisionEntityBehavior == &actPlayer )
						{
							miss = players[this->skill[2]]->mechanics.rollRngProc(Player::PlayerMechanics_t::RngRollTypes::RNG_ROLL_EVASION, baseChance);
						}
						else
						{
							miss = local_rng.rand() % 100 < baseChance;
						}
					}
				}

				if ( miss )
				{
					if ( projectile->collisionIgnoreTargets.insert(entityUid).second )
					{
						if ( (parent && collisionParentBehavior == &actPlayer)
							|| (parent && collisionParentBehavior == &actMonster && parent->monsterAllyGetPlayerLeader())
							|| (collisionEntityBehavior == &actPlayer)
							|| (collisionEntityBehavior == &actMonster && monsterAllyGetPlayerLeader())
							|| achievementObserver.checkUidIsFromPlayer(myStats->leader_uid) >= 0 )
						{
							spawnDamageGib(this, 0, DamageGib::DMG_MISS, DamageGibDisplayType::DMG_GIB_MISS, true);
						}

						if ( collisionEntityBehavior == &actPlayer )
						{
							if ( myStats->type == DRYAD )
							{
								this->playerShakeGrowthHelmet();
							}
							if ( collisionProjectileBehavior == &actMagicMissile )
							{
								messagePlayerColor(skill[2], MESSAGE_COMBAT, makeColorRGB(0, 255, 0), Language::get(6287), Language::get(6295));
							}
							else if ( collisionProjectileBehavior == &actArrow )
							{
								if ( projectile->sprite == 167 )
								{
									// bolt
									messagePlayerColor(skill[2], MESSAGE_COMBAT, makeColorRGB(0, 255, 0), Language::get(6287), Language::get(6292));
								}
								else if ( projectile->sprite == 78 )
								{
									// rock
									messagePlayerColor(skill[2], MESSAGE_COMBAT, makeColorRGB(0, 255, 0), Language::get(6287), Language::get(6293));
								}
								else
								{
									// arrow
									messagePlayerColor(skill[2], MESSAGE_COMBAT, makeColorRGB(0, 255, 0), Language::get(6287), Language::get(6291));
								}
							}
							else if ( collisionProjectileBehavior == &actThrown )
							{
								if ( projectile->skill[10] >= 0 && projectile->skill[10] < NUMITEMS )
								{
									messagePlayerColor(skill[2], MESSAGE_COMBAT, makeColorRGB(0, 255, 0), Language::get(6294), items[projectile->skill[10]].getUnidentifiedName());
								}
								else
								{
									// generic "projectile"
									messagePlayerColor(skill[2], MESSAGE_COMBAT, makeColorRGB(0, 255, 0), Language::get(6294), Language::get(6296));
								}
							}
							else
							{
								messagePlayerColor(skill[2], MESSAGE_COMBAT, makeColorRGB(0, 255, 0), Language::get(6286));
							}
						}
					}
				}
				return miss;
			}
		}
	}
	return false;
}

/*-------------------------------------------------------------------------------

	barony_clear

	checks all blocks around tx/ty

-------------------------------------------------------------------------------*/

// Keep world geometry explicit so detached candidate collision checks cannot
// silently read the active map. Candidate entity broadphase and client/server
// collision policy are also explicit inputs. Collision result state is caller-
// owned. Gameplay policy, UID ancestry, and other services still use legacy
// process-global state, so this is not a full simulation scope.
static Entity* collisionMapUidToEntity(const map_t& collisionMap, Sint32 uid)
{
	const auto found = collisionMap.entities_map.find(uid);
	return found != collisionMap.entities_map.end()
		? static_cast<Entity*>(found->second->element)
		: nullptr;
}

static int barony_clearWithMap(
	real_t tx, real_t ty, Entity* my, const map_t& collisionMap,
	TileEntityListHandler& entityTileIndex, bool clientMode,
	bool playerCanEnterMissingFloor, bool friendlyFireEnabled,
	real_t smallCollisionScale,
	std::unordered_map<Uint32, std::map<Uint32, ParticleEmitterHit_t>>& emitterHitEntities,
	Uint32 simulationTick, hit_t& collisionHit)
{
	hit_t& hit = collisionHit;
	if (!my)
	{
		return 1;
	}
	const auto myBehavior = my->behavior;

	long x, y;
	real_t tx2, ty2;
	node_t* node;
	Entity* entity;
	static thread_local std::vector<list_t*> nearbyTileLists;
	bool levitating = false;
// Reworked that function to break the loop in two part. 
// A first fast one using integer only x/y
// And the second part that loop on entity and used a global BoundingBox collision detection
// Also, static stuff are out of the loop too

	Stat* stats = my->getStats();
	// moved static stuff outside of the loop
	if ( stats )
	{
		levitating = isLevitating(
			stats,
			(myBehavior == &actPlayer || myBehavior == &actMonster) ? my : nullptr
		);
	}

	bool isMonster = false;
	if ( my )
	{
		if ( myBehavior == &actMonster )
		{
			isMonster = true;
		}
	}
	if ( isMonster && clientMode )
	{
		if ( my->sprite == 289 || my->sprite == 274 || my->sprite == 413 )   // imp and lich and cockatrice
		{
			levitating = true;
		}
	}

	bool waterWalking = false;
	bool lavaWalking = false;
	if ( my && isMonster )
	{
		my->getWaterAndLavaWalking(waterWalking, lavaWalking, stats);
	}

	bool reduceCollisionSize = false;
	bool tryReduceCollisionSize = false;
	bool projectileAttack = false;
	bool parentDodgeChance = false;
	bool friendlyFireCheck = false;
	Entity* parent = nullptr;
	Stat* parentStats = nullptr;
	if ( my )
	{
		if ( myBehavior != &actPlayer && myBehavior != &actMonster )
		{
			levitating = true;
			if ( myBehavior == &actLeafPile || myBehavior == &actLeafParticle )
			{
				levitating = false;
			}
		}
		if ( !clientMode )
		{
			if ( myBehavior == &actArrow || myBehavior == &actMagicMissile || myBehavior == &actThrown )
			{
				projectileAttack = true;
				if ( parent = collisionMapUidToEntity(collisionMap, my->parent) )
				{
					Stat* tmpStats = parent->getStats();
					if ( tmpStats )
					{
						parentDodgeChance = tmpStats->getEffectActiveUnchecked(EFF_BLIND);

						if ( parent && parent->behavior == &actPlayer )
						{
							if ( !friendlyFireEnabled )
							{
								if ( !(myBehavior == &actMagicMissile
									&& (my->actmagicTinkerTrapFriendlyFire == 1 || my->actmagicAllowFriendlyFireHit == 1))
									&& (myBehavior == &actMagicMissile || myBehavior == &actArrow) )
								{
									friendlyFireCheck = true;
								}
							}
						}
					}

					if ( myBehavior == &actMagicMissile && my->sprite == 2407 ) // holy beam targets allies too
					{
						tryReduceCollisionSize = false;
					}
			else if ( myBehavior == &actThrown )
			{
				tryReduceCollisionSize = true;
				const int runtimeType = my->skill[10];
				if ( runtimeType >= 0 && runtimeType < NUMITEMS )
				{
					const ItemType itemType = static_cast<ItemType>(runtimeType);
					if ( items[runtimeType].category == POTION
						&& !Item::doesPotionHarmAlliesOnThrown(itemType) )
					{
						tryReduceCollisionSize = false;
					}
				}
				else if ( Item* item = newItemFromEntity(my) )
				{
					if ( itemCategory(item) == POTION && !item->doesPotionHarmAlliesOnThrown() )
					{
						tryReduceCollisionSize = false;
					}
					free(item);
						}
						if ( tryReduceCollisionSize )
						{
							parentStats = tmpStats;
						}
					}
					else
					{
						tryReduceCollisionSize = true;
						parentStats = tmpStats;
					}
				}
			}
		}
	}

	long ymin = floor((ty - my->sizey)/16), ymax = floor((ty + my->sizey)/16);
	long xmin = floor((tx - my->sizex)/16), xmax = floor((tx + my->sizex)/16);
	const real_t tymin = ty - my->sizey, tymax = ty + my->sizey;
	const real_t txmin = tx - my->sizex, txmax = tx + my->sizex;
	const PlayableFloorId collisionFloor = my->playableFloor;
	const bool authoredStack = collisionMap.playableFloorUsesAuthoredLayerStack(collisionFloor);
	const Sint32* collisionTiles = authoredStack
		? collisionMap.tiles
		: collisionMap.tilesForPlayableFloor(collisionFloor);
	const std::size_t collisionTileColumnStride = static_cast<std::size_t>(MAPLAYERS)
		* static_cast<std::size_t>(collisionMap.height);
	const int collisionLayerOffset = authoredStack ? collisionFloor : 0;
	const int collisionObstacleLayer = collisionLayerOffset + OBSTACLELAYER;
	const int collisionFloorLayer = collisionLayerOffset + FLOORLAYER;
	const bool hasCollisionObstacleLayer = collisionTiles
		&& collisionObstacleLayer >= 0
		&& collisionObstacleLayer < MAPLAYERS;
	const bool hasCollisionFloorLayer = collisionTiles
		&& collisionFloorLayer >= 0
		&& collisionFloorLayer < MAPLAYERS;
	const Monster myMonsterType = isMonster
		? my->getMonsterTypeFromSprite()
		: NOTHING;
	const Uint32 myUid = my->getUID();
	const bool myIsPlayer = myBehavior == &actPlayer;
	const bool myIsMonster = isMonster;
	const bool myIsBoulder = myBehavior == &actBoulder;
	const bool myIsDeathGhost = myBehavior == &actDeathGhost;
	const bool myIsMagicMissile = myBehavior == &actMagicMissile;
	const bool myIsThrown = myBehavior == &actThrown;
	const bool myIsArrow = myBehavior == &actArrow;
	const long clampedYMin = std::max<long>(0, ymin);
	const long clampedYMax = std::min<long>(collisionMap.height - 1, ymax);
	const long clampedXMin = std::max<long>(0, xmin);
	const long clampedXMax = std::min<long>(collisionMap.width - 1, xmax);
	if ( my && my->flags[NOCLIP_WALLS] )
	{
		for ( y = clampedYMin; y <= clampedYMax; y++ )
		{
			for ( x = clampedXMin; x <= clampedXMax; x++ )
			{
				if ( x == 0 || (x == collisionMap.width - 1) || y == 0 || (y == collisionMap.height - 1) )
				{
					// collides with map edges only
					hit.x = x * 16 + 8;
					hit.y = y * 16 + 8;
					hit.mapx = x;
					hit.mapy = y;
					hit.entity = NULL;
					return 0;
				}
			}
		}
		if ( myBehavior == &actMagiclightMoving || (myBehavior == &actMonster && myMonsterType == DUCK_SMALL) )
		{
			return 1; // no other collision
		}
	}
	else
	{
		for ( y = clampedYMin; y <= clampedYMax; y++ )
		{
			const std::size_t rowLayerOffset = static_cast<std::size_t>(y) * MAPLAYERS;
			std::size_t tileIndex = rowLayerOffset
				+ static_cast<std::size_t>(clampedXMin) * collisionTileColumnStride;
			for ( x = clampedXMin; x <= clampedXMax; x++, tileIndex += collisionTileColumnStride )
			{
				const Sint32 obstacleTile = hasCollisionObstacleLayer
					? collisionTiles[tileIndex + collisionObstacleLayer]
					: 0;
				if ( obstacleTile )
				{
					// hit a wall
					hit.x = x * 16 + 8;
					hit.y = y * 16 + 8;
					hit.mapx = x;
					hit.mapy = y;
					hit.entity = NULL;
					return 0;
				}

				const int floorTile = hasCollisionFloorLayer
					? collisionTiles[tileIndex + collisionFloorLayer]
					: 0;

					PlayableFloorId lowerLandingFloor = DEFAULT_PLAYABLE_FLOOR;
					int lowerFloorsFallen = 0;
					const bool playerHasLowerStackedLanding =
						myBehavior == &actPlayer
						&& !floorTile
						&& !playerCanEnterMissingFloor
						&& collisionMap.findLowerPlayableFloorLanding(
							static_cast<int>(x), static_cast<int>(y),
							my->playableFloor, lowerLandingFloor, lowerFloorsFallen);

					const bool blockedByMissingFloor =
						!floorTile
						&& !playerCanEnterMissingFloor
						&& !playerHasLowerStackedLanding;

					const bool blockedMonsterLiquid = isMonster
						&& (
							(
								swimmingtiles[floorTile]
								&& !waterWalking
								)
							|| (
								lavatiles[floorTile]
								&& !lavaWalking
								)
						);

					if ( !levitating
						&& (
							blockedByMissingFloor
							|| blockedMonsterLiquid
						) )
					{
						// no floor
						hit.x = x * 16 + 8;
						hit.y = y * 16 + 8;
						hit.mapx = x;
						hit.mapy = y;
						hit.entity = NULL;
						return 0;
					}
			}
		}
	}

	nearbyTileLists.clear();
	if ( clientMode )
	{
		nearbyTileLists.push_back(collisionMap.entities); // clients use old map.entities method
	}
	else
	{
		entityTileIndex.getEntitiesWithinRadius(
			static_cast<int>(tx) >> 4,
			static_cast<int>(ty) >> 4,
			2,
			my->playableFloor,
			nearbyTileLists);
	}

	const Monster type = myMonsterType;
	bool entityDodgeChance = false;
	for ( std::vector<list_t*>::iterator it = nearbyTileLists.begin(); it != nearbyTileLists.end(); ++it )
	{
		list_t* currentList = *it;
		for ( node = currentList->first; node != nullptr; node = node->next )
		{
			entity = (Entity*)node->element;
			if (!entity || entity->playableFloor != my->playableFloor)
			{
				continue;
			}
			const auto entityBehavior = entity->behavior;
			const Uint32 entityUid = entity->getUID();
			if ( entity == my || my->parent == entityUid )
			{
				continue;
			}
			const bool entityIsMonster = entityBehavior == &actMonster;
			const bool entityIsPlayer = entityBehavior == &actPlayer;
			const bool entityIsPlayerLimb = entityBehavior == &actPlayerLimb;
			// OVERDRAW objects are camera-space presentation (HUD weapon, shield,
			// spell hands, and their particles), never physical world geometry.
			// Keep this invariant explicit for every projectile type even if a
			// presentation entity temporarily loses PASSABLE during a transition.
			if ( projectileAttack && entity->flags[OVERDRAW] )
			{
				continue;
			}
			// Projectiles must never hit the avatar that emitted them. Player
			// equipment, limbs, and cosmetic particles can be nested more than one
			// entity below the player, so checking only direct actPlayerLimb parents
			// still allowed a newly thrown item to strike an attached child at the
			// launch point. Spatial VR panels/hands are render-only and never enter
			// this list; this ownership walk fixes the real collision-side source.
			if ( projectileAttack && parent && parent->behavior == &actPlayer )
			{
				const Uint32 playerUid = parent->getUID();
				Uint32 ownerUid = entity->parent;
				bool ownedByShooter = false;
				for (int depth = 0; ownerUid != 0 && depth < 8; ++depth)
				{
					if (ownerUid == playerUid)
					{
						ownedByShooter = true;
						break;
					}
					Entity* owner = collisionMapUidToEntity(
						collisionMap, static_cast<Sint32>(ownerUid));
					if (!owner || owner == entity || owner->parent == ownerUid) break;
					ownerUid = owner->parent;
				}
				if (ownedByShooter) continue;
			}
			const bool entityIsDamageableCollider = entity->isDamageableCollider();
			entityDodgeChance = false;
			if ( entity->flags[PASSABLE] )
			{
				if ( myIsBoulder && (entityIsMonster
					&& (entity->sprite == 886
						|| entity->sprite == 1797)) )
				{
					// 886/1797 is gyrobot/spirit weapon, as they are passable, force collision here.
				}
				else if ( (entity->sprite == 1478 || entity->sprite == 1786)
					&& (projectileAttack 
					|| (my && my->flags[BURNING] && (myIsMonster || myIsPlayer))) && !clientMode )
				{
					// bell rope, check for burning
					entityDodgeChance = true;
				}
				else if ( (entityBehavior == &actParticleDemesneDoor || entity->sprite == 1809) && (type == VAMPIRE || (myIsPlayer && stats && stats->type == VAMPIRE)) )
				{
					// hard collision
				}
				else
				{
					continue;
				}
			}
			if ( entityBehavior == &actParticleTimer && static_cast<Uint32>(entity->particleTimerTarget) == myUid )
			{
				continue;
			}
			if ( ((entityIsDamageableCollider && (entity->colliderHasCollision & EditorEntityData_t::COLLIDER_COLLISION_FLAG_MINO))
				|| entityBehavior == &::actDaedalusShrine)
				&& myIsMonster && type == MINOTAUR )
			{
				continue;
			}
			if ( entityIsDamageableCollider && (entity->colliderHasCollision & EditorEntityData_t::COLLIDER_COLLISION_FLAG_NPC)
				&& ((myIsMonster
					&& (type == GYROBOT 
						|| type == BAT_SMALL 
						|| type == REVENANT_SKULL 
						|| type == MONSTER_ADORCISED_WEAPON 
						|| type == MOTH_SMALL
						|| type == HOLOGRAM
						|| type == FLAME_ELEMENTAL
						|| entity->isColliderPathableMonster(type)
						)) || myIsDeathGhost) )
			{
				continue;
			}
			if ( projectileAttack && entityIsDamageableCollider && entity->colliderSpellEvent > 0 )
			{
				entityDodgeChance = true;
			}
			if ( entityBehavior == &actFurniture
				&& (type == BAT_SMALL 
					|| type == REVENANT_SKULL 
					|| type == MONSTER_ADORCISED_WEAPON 
					|| type == MOTH_SMALL
					|| type == FLAME_ELEMENTAL) )
			{
				continue;
			}
			const bool entityHasStats = entityIsMonster || entityIsPlayer || entityIsPlayerLimb;
			Monster entityType = NOTHING;
			if ( entityIsMonster )
			{
				entityType = entity->getMonsterTypeFromSprite();
				if ( entityType != REVENANT_SKULL && entityType != MONSTER_ADORCISED_WEAPON
					&& entityType != FLAME_ELEMENTAL && entityType != MOTH_SMALL )
				{
					continue;
				}
				if ( myIsBoulder )
				{
					// force collision here.
				}
				else if ( projectileAttack )
				{
				}
				else
			{
				continue;
			}
			}
			Stat* yourStats = entityHasStats ? entity->getStats() : nullptr;
			if ( entityIsMonster && !entity->monsterIsTargetable(true, yourStats, entityType) )
			{
				if ( myIsBoulder )
				{
					if ( entity->isUntargetableBat() && my->z > -2.0 )
					{
						continue;
					}
					else
					{
						// force collision here.
					}
				}
				else if ( projectileAttack )
				{
					// calculate later if hit
					entityDodgeChance = true;
				}
				else
				{
					continue;
				}
			}
			if ( (myIsMonster || myIsBoulder) && entityBehavior == &actDoorFrame )
			{
				continue;    // monsters don't have hard collision with door frames
			}
			if ( myIsDeathGhost && (entityIsMonster
				|| entityIsPlayer
				|| (entityBehavior == &actBoulder && entityInsideEntity(my, entity))) )
			{
				continue;
			}
			if ( my->flags[NOCLIP_CREATURES]
				&& (entityIsMonster || entityIsPlayer) )
			{
				continue;
			}
			if ( type == EARTH_ELEMENTAL || type == MONSTER_ADORCISED_WEAPON )
			{
				if ( stats && stats->getEffectActiveUnchecked(EFF_KNOCKBACK)
					&& (entityIsMonster || entityIsPlayer) )
				{
					continue;
				}
				else if ( type == EARTH_ELEMENTAL && entityBehavior == &actChest && entityInsideEntity(entity, my) )
				{
					continue;
				}
			}
			Stat* myStats = stats; //my->getStats();	//SEB <<<
				if ( myIsPlayer && entityIsPlayer )
			{
				continue;
			}
			if ( projectileAttack && myIsMagicMissile
				&& (my->sprite == 2191 || my->sprite == 2364 || my->sprite == 2407) ) // scepter blast/blood waves/holy beam phases entities
			{
				if ( my->collisionIgnoreTargets.find(entityUid) != my->collisionIgnoreTargets.end() )
				{
					continue;
				}
			}
			if ( projectileAttack 
				&& (yourStats && (parentDodgeChance 
				|| yourStats->getEffectActiveUnchecked(EFF_AGILITY)
				|| yourStats->getEffectActiveUnchecked(EFF_ENSEMBLE_LUTE)
				|| entity->mistFormDodge(true, parent)
				|| (yourStats->type == DRYAD && yourStats->sex == FEMALE && entityIsPlayer)
				|| (yourStats->getEffectActiveUnchecked(EFF_MAGICIANS_ARMOR) && (myIsThrown || myIsArrow)))) )
			{
				entityDodgeChance = true;
			}
			if ( myStats && yourStats )
			{
				if ( yourStats->leader_uid == myUid )
				{
					continue;
				}
				if ( myStats->leader_uid == entityUid )
				{
					continue;
				}
				if ( entityIsMonster && yourStats->type == NOTHING && clientMode )
				{
					// client doesn't know about the type of the monster.
					yourStats->type = static_cast<Monster>(entity->getMonsterTypeFromSprite());
				}
				if ( monsterally[myStats->type][yourStats->type] )
				{
					if ( myIsPlayer && myStats->type != HUMAN )
					{
						if ( my->checkFriend(entity, myStats, yourStats) )
						{
							continue;
						}
						if ( yourStats->type == TROLL && myStats->type == GNOME )
						{
							continue;
						}
						if ( yourStats->type == GOBLIN && myStats->type == GREMLIN )
						{
							continue;
						}
					}
				else if ( myIsMonster && entityIsPlayer )
					{
						if ( my->checkFriend(entity, myStats, yourStats) )
						{
							continue;
						}
					}
					else
					{
						if ( myIsPlayer && yourStats->monsterForceAllegiance == Stat::MONSTER_FORCE_PLAYER_ENEMY
							|| entityIsPlayer && myStats->monsterForceAllegiance == Stat::MONSTER_FORCE_PLAYER_ENEMY )
						{
							// forced enemies.
						}
						else
						{
							continue;
						}
					}
				}
				else if ( myIsPlayer )
				{
					if ( my->checkFriend(entity, myStats, yourStats) )
					{
						continue;
					}
					if ( yourStats->type == SHOPKEEPER && yourStats->MISC_FLAGS[STAT_FLAG_MYSTERIOUS_SHOPKEEP] > 0 )
					{
						continue;
					}
					if ( yourStats->type == EARTH_ELEMENTAL && entityInsideEntity(my, entity) )
					{
						continue;
					}
					if ( yourStats->type == TROLL && myStats->type == GNOME )
					{
						continue;
					}
					if ( yourStats->type == GOBLIN && myStats->type == GREMLIN )
					{
						continue;
					}
					if ( yourStats->type == HUMAN
						&& (myStats->type == GNOME || myStats->type == MYCONID || myStats->type == DRYAD || myStats->type == SALAMANDER) )
					{
						continue;
					}
				}
				if ( (myStats->type == HUMAN || my->flags[USERFLAG2]) && (yourStats->type == HUMAN || entity->flags[USERFLAG2]) )
				{
					continue;
				}
			}
			else if ( !clientMode )
			{
				if ( entityDodgeChance || (projectileAttack && my->collisionIgnoreTargets.size()) )
				{
				if ( my->collisionIgnoreTargets.find(entityUid) != my->collisionIgnoreTargets.end() )
					{
						continue;
					}
				}
				if ( projectileAttack && friendlyFireCheck )
				{
					if ( parent && parent->checkFriend(entity, parentStats, yourStats) && parent->friendlyFireProtection(entity, yourStats) )
					{
						continue;
					}
				}
				if ( tryReduceCollisionSize )
				{
					if ( myIsMagicMissile && my->actmagicSpray == 1 )
					{
						if ( my->actmagicEmitter > 0 )
						{
							auto& emitterHit = emitterHitEntities[my->actmagicEmitter];
							auto find = emitterHit.find(entityUid);
							if ( find != emitterHit.end() )
							{
								if ( find->second.hits >= 3 || (simulationTick - find->second.tick) < 5 )
								{
									continue;
								}
							}
						}
					}

					if ( parent && parentStats && yourStats )
					{
						reduceCollisionSize = useSmallCollision(*parent, *parentStats, *entity, *yourStats);
						if ( reduceCollisionSize )
						{
							if ( parent->monsterIsTinkeringCreation()
								&& yourStats->mask && yourStats->mask->type == MASK_TECH_GOGGLES
								&& (parentStats->leader_uid == entityUid
									|| parent->monsterAllyGetPlayerLeader() == entity) )
							{
								continue;
							}
							if ( myIsMagicMissile && my->actmagicSpray == 1 )
							{
								continue;
							}
						}


					}
					else if ( parent && parent->behavior == &actDeathGhost
						&& (entityIsPlayer
							|| (entityIsMonster && entity->monsterAllyGetPlayerLeader())) )
					{
						reduceCollisionSize = true;
					}
				}
			}

			if ( clientMode )
			{
				// fixes bug where clients can't move through humans
				if ( entity->isPlayerHeadSprite() ||
					entity->sprite == 217 )   // human heads (217 is shopkeep)
				{
					continue;
				}
				else if ( myIsPlayer && entity->flags[USERFLAG2] )
				{
					continue; // fix clients not being able to walk through friendly monsters
				}
				else if ( myIsPlayer && myStats && entityIsMonster )
				{
					Monster yourType = entity->getMonsterTypeFromSprite();
					if ( yourType == TROLL && myStats->type == GNOME )
					{
						continue;
					}
					if ( yourType == GOBLIN && myStats->type == GREMLIN )
					{
						continue;
					}
					if ( yourType == HUMAN
						&& (myStats->type == GNOME || myStats->type == MYCONID || myStats->type == DRYAD || myStats->type == SALAMANDER) )
					{
						continue;
					}
				}
			}
			real_t sizex = entity->sizex;
			real_t sizey = entity->sizey;
			if ( reduceCollisionSize )
			{
				sizex /= smallCollisionScale;
				sizey /= smallCollisionScale;
			}
			real_t eymin = entity->y - sizey, eymax = entity->y + sizey;
			real_t exmin = entity->x - sizex, exmax = entity->x + sizex;
			if ( entity->sprite == 1478 )
			{
				const real_t entityYawCos = cos(entity->yaw);
				const real_t entityYawSin = sin(entity->yaw);
				const real_t entityYawQuarterCos = -entityYawSin;
				const real_t entityYawQuarterSin = entityYawCos;
				real_t xoffset = entity->focalx * entityYawCos + entity->focaly * entityYawQuarterCos;
				real_t yoffset = entity->focalx * entityYawSin + entity->focaly * entityYawQuarterSin;
				eymin += yoffset;
				eymax += yoffset;
				exmin += xoffset;
				exmax += xoffset;
			}
			else if ( projectileAttack && (entityBehavior == &actGate || entityBehavior == &actDoor || entityBehavior == &actIronDoor) )
			{
				if ( entity->sizex == 1 )
				{
					exmin -= 0.01;
					exmax += 0.01;
				}
				if ( entity->sizey == 1 )
				{
					eymin -= 0.01;
					eymax += 0.01;
				}
			}
			if ( (entity->sizex > 0) && ((txmin >= exmin && txmin < exmax) || (txmax >= exmin && txmax < exmax) || (txmin <= exmin && txmax > exmax)) )
			{
				if ( (entity->sizey > 0) && ((tymin >= eymin && tymin < eymax) || (tymax >= eymin && tymax < eymax) || (tymin <= eymin && tymax > eymax)) )
				{
						if ( !clientMode )
					{
						if ( entityDodgeChance )
						{
							if ( entity->collisionProjectileMiss(parent, my) )
							{
								continue;
							}
						}
					}

					if ( myIsMagicMissile )
					{
						if ( my->actmagicIsVertical == MAGIC_ISVERTICAL_XYZ )
						{
							if ( my->sprite == 2209 || my->sprite == 233 )
							{
								int tilex = entity->x / 16;
								int tiley = entity->y / 16;
								if ( tilex >= 0 && tilex < collisionMap.width && tiley >= 0 && tiley < collisionMap.height )
								{
									if ( !collisionMap.tileAt(tilex, tiley, CEILINGLAYER, my->playableFloor) )
									{
									if ( entityIsMonster )
										{
											if ( my->z <= -8.0 )
											{
												return 1;
											}
										}
										else if ( my->z <= -5 && 
															!(entityBehavior == &actGate
																|| entityBehavior == &actDoor
																|| entityBehavior == &actIronDoor) )
										{
											return 1;
										}
									}
								}
							}
						}
					}

					tx2 = std::max(txmin, exmin);
					ty2 = std::max(tymin, eymin);
					hit.x = tx2;
					hit.y = ty2;
					hit.mapx = entity->x / 16;
					hit.mapy = entity->y / 16;
					hit.entity = entity;
						if ( !clientMode )
					{
					if ( my->flags[BURNING] && !hit.entity->flags[BURNING] && hit.entity->flags[BURNABLE] )
					{
						bool dyrnwyn = false;
						if ( yourStats )
						{
							if ( yourStats->weapon )
							{
								if ( yourStats->weapon->type == ARTIFACT_SWORD )
								{
									dyrnwyn = true;
									}
								}
							}

							//if ( myStats && myStats->getEffectActive(EFF_FLAME_CLOAK) )
							//{
							//	int chance = local_rng.rand() % 100;
							//	if ( ticks % 50 == 0 && chance < myStats->getEffectActive(EFF_FLAME_CLOAK) )
							//	{
							//		// try burn
							//	}
							//	else
							//	{
							//		// no fire
							//		dyrnwyn = true;
							//	}
							//}

							if ( !dyrnwyn )
							{
								bool previouslyOnFire = hit.entity->flags[BURNING];

								// Attempt to set the Entity on fire
								if ( hit.entity->SetEntityOnFire(my) )
								{
									if ( myStats && yourStats )
									{
						if ( myStats->getEffectActiveUnchecked(EFF_FLAME_CLOAK) )
										{
											hit.entity->char_fire = std::min(hit.entity->char_fire, 
												getSpellEffectDurationSecondaryFromID(SPELL_FLAME_CLOAK, my, nullptr, my));
										}
										yourStats->burningInflictedBy = my->getUID();

										if ( my->behavior == &actPlayer )
										{
											bool alertTarget = hit.entity->monsterAlertBeforeHit(my);

											// alert the monster!
											if ( hit.entity->monsterState != MONSTER_STATE_ATTACK && (yourStats->type < LICH || yourStats->type >= SHOPKEEPER) )
											{
												if ( alertTarget )
												{
													hit.entity->monsterAcquireAttackTarget(*my, MONSTER_STATE_PATH, true);
												}
											}

											// alert other monsters too
											/*if ( alertTarget )
											{
												hit.entity->alertAlliesOnBeingHit(my);
											}*/
											hit.entity->updateEntityOnHit(my, alertTarget);
										}
									}
								}
							}
						}
						else if ( hit.entity->flags[BURNING] && !my->flags[BURNING] && my->flags[BURNABLE] )
						{
							bool dyrnwyn = false;
							if ( myStats )
							{
								if ( myStats->weapon )
								{
									if ( myStats->weapon->type == ARTIFACT_SWORD )
									{
										dyrnwyn = true;
									}
								}
							}

							//if ( yourStats && yourStats->getEffectActive(EFF_FLAME_CLOAK) )
							//{
							//	int chance = local_rng.rand() % 100;
							//	if ( ticks % 50 == 0 && chance < yourStats->getEffectActive(EFF_FLAME_CLOAK) )
							//	{
							//		// try burn
							//	}
							//	else
							//	{
							//		// no fire
							//		dyrnwyn = true;
							//	}
							//}

							if ( !dyrnwyn )
							{
								bool previouslyOnFire = my->flags[BURNING];

								// Attempt to set the Entity on fire
								if ( my->SetEntityOnFire(hit.entity) )
								{
									if ( myStats && yourStats )
									{
						if ( yourStats->getEffectActiveUnchecked(EFF_FLAME_CLOAK) )
										{
											my->char_fire = std::min(my->char_fire,
												getSpellEffectDurationSecondaryFromID(SPELL_FLAME_CLOAK, hit.entity, nullptr, hit.entity));
										}
										myStats->burningInflictedBy = hit.entity->getUID();

										if ( hit.entity->behavior == &actPlayer )
										{
											bool alertTarget = my->monsterAlertBeforeHit(hit.entity);

											// alert the monster!
											if ( my->monsterState != MONSTER_STATE_ATTACK && (myStats->type < LICH || myStats->type >= SHOPKEEPER) )
											{
												if ( alertTarget )
												{
													my->monsterAcquireAttackTarget(*hit.entity, MONSTER_STATE_PATH, true);
												}
											}

											// alert other monsters too
											/*if ( alertTarget )
											{
												my->alertAlliesOnBeingHit(hit.entity);
											}*/
											my->updateEntityOnHit(hit.entity, alertTarget);
										}
									}
								}
							}
						}
					}
					return 0;
				}
			}
		}
	}

	return 1;
}

int barony_clear(real_t tx, real_t ty, Entity* my)
{
	Stat* const playerStats = my && my->behavior == &actPlayer
		? my->getStats() : nullptr;
	const bool playerCanEnterMissingFloor =
		my && my->behavior == &actPlayer && playerStats
		&& (
			(*cvar_blind_players_fall_into_pits
				&& playerStats->getEffectActiveUnchecked(EFF_BLIND))
			|| (my->skill[2] >= 0 && my->skill[2] < MAXPLAYERS
				&& playerAllowedToEnterPit[my->skill[2]])
		);
	return barony_clearWithMap(
		tx, ty, my, map, TileEntityList, multiplayer == CLIENT,
		playerCanEnterMissingFloor, (svFlags & SV_FLAG_FRIENDLYFIRE) != 0,
		*cvar_linetrace_smallcollision, particleTimerEmitterHitEntities,
		static_cast<Uint32>(ticks), hit);
}

#if defined(AUTOMATIA_TESTING) || defined(AUTOMATIA_GAME_TEST_SEAMS)
int automatiaBaronyClearWithMapForTesting(
	const map_t& collisionMap, TileEntityListHandler& entityTileIndex,
	bool clientMode, bool playerCanEnterMissingFloor,
	bool friendlyFireEnabled, real_t smallCollisionScale,
	std::unordered_map<Uint32, std::map<Uint32, ParticleEmitterHit_t>>& emitterHitEntities,
	Uint32 simulationTick, hit_t& collisionHit,
	real_t tx, real_t ty, Entity* my)
{
	return barony_clearWithMap(
			tx, ty, my, collisionMap, entityTileIndex, clientMode,
			playerCanEnterMissingFloor, friendlyFireEnabled,
			smallCollisionScale, emitterHitEntities, simulationTick, collisionHit);
}
#endif

/*-------------------------------------------------------------------------------

	clipMove

	clips velocity by checking which direction is clear. returns distance
	covered.

-------------------------------------------------------------------------------*/

real_t clipMove(real_t* x, real_t* y, real_t vx, real_t vy, Entity* my)
{
	real_t tx, ty;
	hit.entity = NULL;

	// move x and y
	tx = *x + vx;
	ty = *y + vy;

	if (barony_clear(tx, ty, my))
	{
		*x = tx;
		*y = ty;
		hit.side = 0;
		if ( vx == 0.0 )
		{
			return fabs(vy);
		}
		if ( vy == 0.0 )
		{
			return fabs(vx);
		}
		return sqrt(vx * vx + vy * vy);
	}

	hit_t prevHit;
	// only move x
	tx = *x + vx;
	ty = *y;
	if (barony_clear(tx, ty, my))
	{
		*x = tx;
		*y = ty;
		hit.side = VERTICAL;
		return fabs(vx);
	}

	prevHit = hit;
	// only move y
	tx = *x;
	ty = *y + vy;
	if (barony_clear(tx, ty, my))
	{
		*x = tx;
		*y = ty;
		hit.side = HORIZONTAL;
		return fabs(vy);
	}

	if ( my && my->behavior == &actPlayer && prevHit.entity && prevHit.entity->behavior == &actDoorFrame && !hit.entity )
	{
		// allow players to hit doorways when next to map tile instead (otherwise gets overwritten here)
		hit = prevHit;
	}

	hit.side = 0;
	return 0;
}

/*-------------------------------------------------------------------------------

	findEntityInLine

	returns the closest entity to intersect a ray starting from x1, y1 and
	extending along the given angle. May return an improper result when
	some entities overlap one another.

-------------------------------------------------------------------------------*/

Entity* findEntityInLine( Entity* my, real_t x1, real_t y1, real_t angle, int entities, Entity* target, list_t* entityListToUse, Stat* suppliedMyStats, real_t maxRange)
{
	Entity* result = NULL;
	node_t* node;
	real_t lowestDistSquared = 9999.0 * 9999.0;
	int quadrant = 0;

	while ( angle >= PI * 2 )
	{
		angle -= PI * 2;
	}
	while ( angle < 0 )
	{
		angle += PI * 2;
	}

	if ( !my )
	{
		return nullptr;
	}
	const auto myBehavior = my->behavior;
	const PlayableFloorId myPlayableFloor = my->playableFloor;
	int originx = static_cast<int>(my->x) >> 4;
	int originy = static_cast<int>(my->y) >> 4;
	const bool rangeLimited = maxRange >= 0.0;
	const real_t searchMargin = 32.0;
	const real_t searchExtent = maxRange + searchMargin;
	const int searchMinX = rangeLimited
		? std::max(0, static_cast<int>(std::floor((x1 - searchExtent) / 16.0)))
		: 0;
	const int searchMaxX = rangeLimited
		? std::min(static_cast<int>(map.width) - 1, static_cast<int>(std::floor((x1 + searchExtent) / 16.0)))
		: static_cast<int>(map.width) - 1;
	const int searchMinY = rangeLimited
		? std::max(0, static_cast<int>(std::floor((y1 - searchExtent) / 16.0)))
		: 0;
	const int searchMaxY = rangeLimited
		? std::min(static_cast<int>(map.height) - 1, static_cast<int>(std::floor((y1 + searchExtent) / 16.0)))
		: static_cast<int>(map.height) - 1;
	static thread_local std::vector<list_t*> entLists; // stores the possible entities to look through depending on the quadrant.
	entLists.clear();
	if ( !entityListToUse && multiplayer != CLIENT )
	{
		const std::size_t searchWidth = searchMaxX >= searchMinX
			? static_cast<std::size_t>(searchMaxX - searchMinX + 1)
			: 0;
		const std::size_t searchHeight = searchMaxY >= searchMinY
			? static_cast<std::size_t>(searchMaxY - searchMinY + 1)
			: 0;
		const std::size_t maxTileLists = searchWidth * searchHeight;
		if ( entLists.capacity() < maxTileLists )
		{
			entLists.reserve(maxTileLists);
		}
	}
	const bool defaultPlayableFloor = myPlayableFloor == DEFAULT_PLAYABLE_FLOOR;
	const auto appendTileList = [&](const int x, const int y)
	{
		if ( defaultPlayableFloor )
		{
			list_t* tileList = &TileEntityList.gridEntities[x][y];
			if ( tileList->first )
			{
				entLists.push_back(tileList);
			}
		}
		else if ( list_t* tileList = TileEntityList.getTileList(x, y, myPlayableFloor) )
		{
			if ( tileList->first )
			{
				entLists.push_back(tileList);
			}
		}
	};
	// start search from 1 tile behind facing direction in x/y position, extending to the edge of the map in the facing direction.

	if ( multiplayer == CLIENT && !entityListToUse )
	{
		entLists.push_back(map.entities); // default to old map.entities if client (if they ever call this function...)
	}

	Stat* myStats = suppliedMyStats;
	if ( !myStats && (myBehavior == &actMonster || myBehavior == &actPlayer) )
	{
		myStats = my->getStats();
	}

	if ( angle >= PI / 2 && angle < PI ) // -x, +y
	{
		quadrant = 1;
		/*messagePlayer(0, "drawing from x: %d - %d, y: %d- %d", 
			0,	std::min(static_cast<int>(map.width) - 1, originx + 1),
			std::max(0, originy - 1), map.height - 1);*/

		if ( multiplayer != CLIENT && !entityListToUse )
		{
			for ( int ix = std::min(searchMaxX, originx + 1); ix >= searchMinX; --ix )
			{
				for ( int iy = std::max(searchMinY, originy - 1); iy <= searchMaxY; ++iy )
				{
					appendTileList(ix, iy);
				}
			}
		}
	}
	else if ( angle >= 0 && angle < PI / 2 ) // +x, +y
	{
		quadrant = 2;
		/*messagePlayer(0, "drawing from x: %d - %d, y: %d- %d",
			std::max(0, originx - 1), map.width - 1,
			std::max(0, originy - 1), map.height - 1);*/

		if ( multiplayer != CLIENT && !entityListToUse )
		{
			for ( int ix = std::max(searchMinX, originx - 1); ix <= searchMaxX; ++ix )
			{
				for ( int iy = std::max(searchMinY, originy - 1); iy <= searchMaxY; ++iy )
				{
					appendTileList(ix, iy);
				}
			}
		}
	}
	else if ( angle >= 3 * (PI / 2) && angle < PI * 2 ) // +x, -y
	{
		quadrant = 3;
		/*messagePlayer(0, "drawing from x: %d - %d, y: %d- %d",
			std::max(0, originx - 1), map.width - 1,
			0, std::min(static_cast<int>(map.height) - 1, originy + 1));*/

		if ( multiplayer != CLIENT && !entityListToUse )
		{
			for ( int ix = std::max(searchMinX, originx - 1); ix <= searchMaxX; ++ix )
			{
				for ( int iy = std::min(searchMaxY, originy + 1); iy >= searchMinY; --iy )
				{
					appendTileList(ix, iy);
				}
			}
		}
	}
	else // -x, -y
	{
		quadrant = 4;
		/*messagePlayer(0, "drawing from x: %d - %d, y: %d- %d",
			0, std::min(static_cast<int>(map.width) - 1, originx + 1),
			0, std::min(static_cast<int>(map.height) - 1, originy + 1));*/

		if ( multiplayer != CLIENT && !entityListToUse )
		{
			for ( int ix = std::min(searchMaxX, originx + 1); ix >= searchMinX; --ix )
			{
				for ( int iy = std::min(searchMaxY, originy + 1); iy >= searchMinY; --iy )
				{
					appendTileList(ix, iy);
				}
			}
		}
	}

	if ( entityListToUse )
	{
		entLists.clear();
		entLists.push_back(entityListToUse);
	}

	bool adjust = false;
	if ( angle >= PI / 2 && angle < 3 * (PI / 2) )
	{
		adjust = true;
	}
	else
	{
		while ( angle >= PI )
		{
			angle -= PI * 2;
		}
		while ( angle < -PI )
		{
			angle += PI * 2;
		}
	}

	//std::chrono::high_resolution_clock::time_point t1 = std::chrono::high_resolution_clock::now();
	bool ignoreFurniture = myBehavior == &actMonster && myStats
		&& (myStats->type == SHOPKEEPER
			|| myStats->type == MINOTAUR
			|| myStats->type == BAT_SMALL
			|| myStats->type == REVENANT_SKULL
			|| myStats->type == MONSTER_ADORCISED_WEAPON
			|| myStats->type == MOTH_SMALL
			|| myStats->type == FLAME_ELEMENTAL
			);
	const auto targetBehavior = target ? target->behavior : nullptr;

	for ( std::vector<list_t*>::iterator it = entLists.begin(); it != entLists.end(); ++it )
	{
		list_t* currentList = *it;
		for ( node = currentList->first; node != nullptr; node = node->next )
		{
			Entity* entity = (Entity*)node->element;
			if (!entity || entity->playableFloor != myPlayableFloor)
			{
				continue;
			}
			const real_t entityX = entity->x;
			const real_t entityY = entity->y;
			if ( rangeLimited && (entityListToUse || multiplayer == CLIENT) )
			{
				if ( entityX < x1 - searchExtent
					|| entityX > x1 + searchExtent
					|| entityY < y1 - searchExtent
					|| entityY > y1 + searchExtent )
				{
					continue;
				}
			}
			const auto entityBehavior = entity->behavior;
			if ( (entity != target && target != nullptr) || entity->flags[PASSABLE] || entity == my
				|| ((entities & LINETRACE_IGNORE_ENTITIES) && 
						( (!entity->flags[BLOCKSIGHT] && entityBehavior != &actMonster)
							|| (entityBehavior == &actMonster && (entity->flags[INVISIBLE]
								&& entity->sprite != 889 
									&& entity->sprite != 1247 
									&& entity->sprite != 1792
									&& entity->sprite != 1794
									&& entity->sprite != 1408
									&& entity->sprite != 1796
									&& entity->sprite != 1797
									&& entity->sprite != 1803
									&& entity->sprite != 1804
									&& entity->sprite != 1819
									&& entity->sprite != 1822
									&& entity->sprite != 1871
									&& entity->sprite != 1876
									&& entity->sprite != 2225
									&& entity->sprite != 2226
									&& entity->sprite != 2231
									&& entity->sprite != 2232
									&& entity->sprite != 2237
									&& entity->sprite != 2238) )
						)
					) 
				)
			{
				// if entities & LINETRACE_IGNORE_ENTITIES, then ignore entities that block sight.
				// 16/11/19 - added exception to monsters. if monster, use the INVISIBLE flag to skip checking.
				// 889/1247/1408 is dummybot/mimic/bat/revenant_skull/adorcised weapon/elemental/moth/duck "invisible" AI entity. so it's invisible, need to make it shown here.
				if ( entityBehavior == &actMonster && entity->sprite == 1408 )
				{
					if ( (entity != target && target != nullptr) || entity == my || entity->flags[PASSABLE] )
					{
						continue;
					}
					else if ( entity->isUntargetableBat() )
					{
						continue;
					}
				}
				else
				{
					if ( entities & LINETRACE_TELEKINESIS )
					{
						if ( ((entityBehavior == &actIronDoor || entityBehavior == &actGate) && !entity->flags[PASSABLE]) )
						{

						}
						else
						{
							continue;
						}
					}
					else if ( (entities & LINETRACE_TOOLTIP_INTERACT) && myBehavior == &actSpriteWorldTooltip
						&& ((entityBehavior == &actIronDoor || entityBehavior == &actDoor)
							&& my->parent != entity->getUID() && target && targetBehavior == &actPlayer && !entityInsideEntity(target, entity)
							&& !entity->flags[PASSABLE]) )
					{
						// let doors block tooltips
					}
					else
					{
						continue;
					}
				}
			}
			if ( entityBehavior == &actParticleTimer )
			{
				continue;
			}
			if ( ignoreFurniture && 
				(entityBehavior == &actFurniture
				|| entity->isDamageableCollider()
				|| (entityBehavior == &::actDaedalusShrine && myStats->type == MINOTAUR)) )
			{
				continue; // see through furniture cause we'll bust it down
			}
			Stat* yourStats = (entityBehavior == &actMonster || entityBehavior == &actPlayer)
				? entity->getStats() : nullptr;
			const Monster entityMonsterType = entityBehavior == &actMonster
				? entity->getMonsterTypeFromSprite()
				: NOTHING;
			if ( !entity->monsterIsTargetable(true, yourStats, entityMonsterType) )
			{
				continue;
			}

			int entitymapx = static_cast<int>(entityX) >> 4;
			int entitymapy = static_cast<int>(entityY) >> 4;
			real_t sizex = entity->sizex;
			real_t sizey = entity->sizey;
			if ( (entities & LINETRACE_ATK_CHECK_FRIENDLYFIRE) && multiplayer != CLIENT )
			{
				if ( (myBehavior == &actMonster || myBehavior == &actPlayer)
					&& (entityBehavior == &actMonster || entityBehavior == &actPlayer) )
				{
					if ( myStats && yourStats )
					{
						if ( useSmallCollision(*my, *myStats, *entity, *yourStats) )
						{
							sizex /= *cvar_linetrace_smallcollision;
							sizey /= *cvar_linetrace_smallcollision;
						}
					}
				}
			}

			if ( quadrant == 2 || quadrant == 4 )
			{
				// upper right and lower left
				real_t upperX = entityX + sizex;
				real_t upperY = entityY - sizey;
				real_t lowerX = entityX - sizex;
				real_t lowerY = entityY + sizey;

				// determine whether line intersects entity
				if ( quadrant == 2 )
				{
					if ( entitymapx == originx && entitymapy == originy )
					{
						if ( x1 > upperX || y1 > lowerY )
						{
							/*if ( my && my->behavior == &actPlayer && entity->behavior == &actDoor )
							{
								messagePlayer(0, MESSAGE_DEBUG, "quad 2 skip door");
							}*/
							continue;
						}
					}
					else if ( entitymapx < originx || entitymapy < originy )
					{
						// if behind, check if we intersect
						if ( !(x1 >= lowerX && x1 <= upperX && y1 >= upperY && y1 <= lowerY) )
						{
							continue; // no intersection
						}
					}
					real_t upperTan = atan2(upperY - y1, upperX - x1);
					real_t lowerTan = atan2(lowerY - y1, lowerX - x1);
					if ( adjust )
					{
						if ( upperTan < 0 )
						{
							upperTan += PI * 2;
						}
						if ( lowerTan < 0 )
						{
							lowerTan += PI * 2;
						}
					}
					if ( angle >= upperTan && angle <= lowerTan )
					{
						const real_t dx = x1 - entityX;
						const real_t dy = y1 - entityY;
						const real_t distanceSquared = dx * dx + dy * dy;
						if ( distanceSquared < lowestDistSquared )
						{
							lowestDistSquared = distanceSquared;
							result = entity;
						}
					}
				}
				else
				{
					if ( entitymapx == originx && entitymapy == originy )
					{
						if ( x1 < lowerX || y1 < upperY )
						{
							/*if ( my && my->behavior == &actPlayer && entity->behavior == &actDoor )
							{
								messagePlayer(0, MESSAGE_DEBUG, "quad 4 skip door");
							}*/
							continue;
						}
					}
					else if ( entitymapx > originx || entitymapy > originy )
					{
						// if behind, check if we intersect
						if ( !(x1 >= lowerX && x1 <= upperX && y1 >= upperY && y1 <= lowerY) )
						{
							continue; // no intersection
						}
					}
					real_t upperTan = atan2(upperY - y1, upperX - x1);
					real_t lowerTan = atan2(lowerY - y1, lowerX - x1);
					if ( adjust )
					{
						if ( upperTan < 0 )
						{
							upperTan += PI * 2;
						}
						if ( lowerTan < 0 )
						{
							lowerTan += PI * 2;
						}
					}
					if ( angle <= upperTan && angle >= lowerTan )
					{
						const real_t dx = x1 - entityX;
						const real_t dy = y1 - entityY;
						const real_t distanceSquared = dx * dx + dy * dy;
						if ( distanceSquared < lowestDistSquared )
						{
							lowestDistSquared = distanceSquared;
							result = entity;
						}
					}
				}
			}
			else
			{
				// upper left and lower right
				real_t upperX = entityX - sizex;
				real_t upperY = entityY - sizey;
				real_t lowerX = entityX + sizex;
				real_t lowerY = entityY + sizey;

				// determine whether line intersects entity
				if ( quadrant == 3 )
				{
					if ( entitymapx == originx && entitymapy == originy )
					{
						if ( x1 > lowerX || y1 < upperY )
						{
							/*if ( my && my->behavior == &actPlayer && entity->behavior == &actDoor )
							{
								messagePlayer(0, MESSAGE_DEBUG, "quad 3 skip door");
							}*/
							continue;
						}
					}
					else if ( entitymapx < originx || entitymapy > originy )
					{
						// if behind, check if we intersect
						if ( !(x1 >= upperX && x1 <= lowerX && y1 >= upperY && y1 <= lowerY) )
						{
							continue; // no intersection
						}
					}
					real_t upperTan = atan2(upperY - y1, upperX - x1);
					real_t lowerTan = atan2(lowerY - y1, lowerX - x1);
					if ( adjust )
					{
						if ( upperTan < 0 )
						{
							upperTan += PI * 2;
						}
						if ( lowerTan < 0 )
						{
							lowerTan += PI * 2;
						}
					}
					if ( angle >= upperTan && angle <= lowerTan )
					{
						const real_t dx = x1 - entityX;
						const real_t dy = y1 - entityY;
						const real_t distanceSquared = dx * dx + dy * dy;
						if ( distanceSquared < lowestDistSquared )
						{
							lowestDistSquared = distanceSquared;
							result = entity;
						}
					}
				}
				else
				{
					if ( entitymapx == originx && entitymapy == originy )
					{
						if ( x1 < upperX || y1 > lowerY )
						{
							/*if ( my && my->behavior == &actPlayer && entity->behavior == &actDoor )
							{
								messagePlayer(0, MESSAGE_DEBUG, "quad 1 skip door");
							}*/
							continue;
						}
					}
					else if ( entitymapx > originx || entitymapy < originy )
					{
						// if behind, check if we intersect
						if ( !(x1 >= upperX && x1 <= lowerX && y1 >= upperY && y1 <= lowerY) )
						{
							continue; // no intersection
						}
					}
					real_t upperTan = atan2(upperY - y1, upperX - x1);
					real_t lowerTan = atan2(lowerY - y1, lowerX - x1);
					if ( adjust )
					{
						if ( upperTan < 0 )
						{
							upperTan += PI * 2;
						}
						if ( lowerTan < 0 )
						{
							lowerTan += PI * 2;
						}
					}
					if ( angle <= upperTan && angle >= lowerTan )
					{
						const real_t dx = x1 - entityX;
						const real_t dy = y1 - entityY;
						const real_t distanceSquared = dx * dx + dy * dy;
						if ( distanceSquared < lowestDistSquared )
						{
							lowestDistSquared = distanceSquared;
							result = entity;
						}
					}
				}
			}
		}
	}
	//std::chrono::high_resolution_clock::time_point t2 = std::chrono::high_resolution_clock::now();
	//messagePlayer(0, "%lld", std::chrono::duration_cast<std::chrono::microseconds>(t2 - t1));
	return result;
}

/*-------------------------------------------------------------------------------

	lineTrace

	Trace a line from x1, y1 along the provided heading, place information of
	the first hit obstacle into the "hit" struct, and report distance to
	next obstacle. Uses entity coordinates

-------------------------------------------------------------------------------*/

real_t lineTrace( Entity* my, real_t x1, real_t y1, real_t angle, real_t range, int entities, bool ground )
{
	int posx, posy;
	real_t fracx, fracy;
	real_t rx, ry;
	real_t ix, iy;
	int inx, iny;
	real_t arx, ary;
	real_t dincx, dval0, dincy, dval1;
	real_t d;

	posx = floor(x1);
	posy = floor(y1); // integer coordinates
	fracx = x1 - posx;
	fracy = y1 - posy; // fraction coordinates
	rx = cos(angle);
	ry = sin(angle);
	ix = 0;
	iy = 0;

	inx = posx;
	iny = posy;
	arx = 0;
	if (rx)
	{
		arx = 1.0 / fabs(rx);
	}
	ary = 0;
	if (ry)
	{
		ary = 1.0 / fabs(ry);
	}
	dincx = 0;
	dval0 = 1e32;
	dincy = 0;
	dval1 = 1e32;
	if (rx < 0)
	{
		dincx = -1;
		dval0 = fracx * arx;
	}
	else if (rx > 0)
	{
		dincx = 1;
		dval0 = (1.0 - fracx) * arx;
	}
	if (ry < 0)
	{
		dincy = -1;
		dval1 = fracy * ary;
	}
	else if (ry > 0)
	{
		dincy = 1;
		dval1 = (1.0 - fracy) * ary;
	}
	d = 0;

	Stat* stats = nullptr;
	bool isMonster = false;
	const auto myBehavior = my ? my->behavior : nullptr;
	if ( my )
	{
		if ( myBehavior == &actMonster )
		{
			isMonster = true;
			stats = my->getStats();
			if ( stats )
			{
				if ( stats->type == DEVIL )
				{
					ground = false;
				}
				else if ( stats->type == SENTRYBOT || stats->type == SPELLBOT || stats->type == BAT_SMALL 
					|| stats->type == REVENANT_SKULL
					|| stats->type == MONSTER_ADORCISED_WEAPON
					|| stats->type == MOTH_SMALL
					|| stats->type == FLAME_ELEMENTAL
					|| stats->type == EARTH_ELEMENTAL )
				{
					ground = false;
				}
			}
		}
	}
	bool waterWalking = false;
	bool lavaWalking = false;
	if ( my && ground && isMonster )
	{
		my->getWaterAndLavaWalking(waterWalking, lavaWalking, stats);
	}

	const PlayableFloorId traceFloor = my ? my->playableFloor : DEFAULT_PLAYABLE_FLOOR;
	const Sint32* traceTiles = map.tilesForPlayableFloor(traceFloor);
	const std::size_t traceTileColumnStride = static_cast<std::size_t>(MAPLAYERS)
		* static_cast<std::size_t>(map.height);
	Entity* entity = findEntityInLine(my, x1, y1, angle, entities, NULL, nullptr, stats, range);

	Stat* yourStats = nullptr;
	bool reduceCollisionSize = false;
	real_t sizex = 0.0;
	real_t sizey = 0.0;
	if ( entity )
	{
		sizex = entity->sizex;
		sizey = entity->sizey;
		const auto entityBehavior = entity->behavior;

		yourStats = entity->getStats();
		if ( entities & LINETRACE_ATK_CHECK_FRIENDLYFIRE )
		{
			if ( my && stats && (myBehavior == &actMonster || myBehavior == &actPlayer) &&
				(entityBehavior == &actMonster || entityBehavior == &actPlayer) && yourStats )
			{
				reduceCollisionSize = useSmallCollision(*my, *stats, *entity, *yourStats);
				if ( reduceCollisionSize )
				{
					sizex /= *cvar_linetrace_smallcollision;
					sizey /= *cvar_linetrace_smallcollision;
				}
			}
		}
	}
	const real_t entityX = entity ? entity->x : 0.0;
	const real_t entityY = entity ? entity->y : 0.0;
	const real_t entityMinX = entityX - sizex;
	const real_t entityMaxX = entityX + sizex;
	const real_t entityMinY = entityY - sizey;
	const real_t entityMaxY = entityY + sizey;

	// trace the line
	while ( d < range )
	{
		if ( dval1 > dval0 )
		{
			inx += dincx;
			d = dval0;
			dval0 += arx;
			hit.side = HORIZONTAL;
		}
		else
		{
			iny += dincy;
			d = dval1;
			dval1 += ary;
			hit.side = VERTICAL;
		}
		const int tileX = inx >> 4;
		const int tileY = iny >> 4;
		if ( inx < 0 || iny < 0 || tileX >= map.width || tileY >= map.height )
		{
			break;
		}

		ix = x1 + rx * d;
		iy = y1 + ry * d;

		// check against the map
		const std::size_t tileIndex = static_cast<std::size_t>(tileY) * MAPLAYERS
			+ static_cast<std::size_t>(tileX) * traceTileColumnStride;
		const Sint32 obstacleTile = traceTiles ? traceTiles[tileIndex + OBSTACLELAYER] : 0;
		const Sint32 floorTile = ground && traceTiles
			? traceTiles[tileIndex + FLOORLAYER]
			: 0;
		if ( obstacleTile )
		{
			hit.x = ix;
			hit.y = iy;
			hit.mapx = tileX;
			hit.mapy = tileY;
			hit.entity = NULL;
			return d;
		}
		if ( ground )
		{
			if ( !floorTile
				|| (((swimmingtiles[floorTile] && !waterWalking)
					|| (lavatiles[floorTile] && !lavaWalking)) && isMonster) )
			{
				hit.x = ix;
				hit.y = iy;
				hit.mapx = tileX;
				hit.mapy = tileY;
				hit.entity = NULL;
				return d;
			}
		}

		// check against entity
		if ( entity )
		{
			// debug particles.
			if ( my && myBehavior == &actPlayer && (entities & LINETRACE_ATK_CHECK_FRIENDLYFIRE) )
			{
				static ConsoleVariable<bool> cvar_linetracedebug("/linetracedebug", false);
				if ( *cvar_linetracedebug )
				{
					Entity* particle = spawnMagicParticle(my);
					particle->sprite = 576;
					particle->x = ix;
					particle->y = iy;
					particle->z = 0;

					particle = spawnMagicParticle(my);
					particle->sprite = 942;
					particle->x = entity->x + entity->sizex;
					particle->y = entity->y + entity->sizey;
					particle->z = 0;

					particle = spawnMagicParticle(my);
					particle->sprite = 942;
					particle->x = entity->x - entity->sizex;
					particle->y = entity->y + entity->sizey;
					particle->z = 0;

					particle = spawnMagicParticle(my);
					particle->sprite = 942;
					particle->x = entity->x + entity->sizex;
					particle->y = entity->y - entity->sizey;
					particle->z = 0;

					particle = spawnMagicParticle(my);
					particle->sprite = 942;
					particle->x = entity->x - entity->sizex;
					particle->y = entity->y - entity->sizey;
					particle->z = 0;
				}
			}

			if ( ix >= entityMinX && ix <= entityMaxX )
			{
				if ( iy >= entityMinY && iy <= entityMaxY )
				{
					hit.x = ix;
					hit.y = iy;
					hit.mapx = entityX / 16;
					hit.mapy = entityY / 16;
					hit.entity = entity;
					return d;
				}
			}
		}
	}
	hit.x = ix;
	hit.y = iy;
	hit.mapx = inx >> 4;
	hit.mapy = iny >> 4;
	hit.entity = NULL;
	hit.side = 0;
	return range;
}

real_t lineTraceTarget(Entity* my, real_t x1, real_t y1, real_t angle, real_t range, int entities, bool ground, Entity* target, list_t* entityListToUse)
{
	int posx, posy;
	real_t fracx, fracy;
	real_t rx, ry;
	real_t ix, iy;
	int inx, iny;
	real_t arx, ary;
	real_t dincx, dval0, dincy, dval1;
	real_t d;

	posx = floor(x1);
	posy = floor(y1); // integer coordinates
	fracx = x1 - posx;
	fracy = y1 - posy; // fraction coordinates
	rx = cos(angle);
	ry = sin(angle);
	ix = 0;
	iy = 0;

	inx = posx;
	iny = posy;
	arx = 0;
	if ( rx )
	{
		arx = 1.0 / fabs(rx);
	}
	ary = 0;
	if ( ry )
	{
		ary = 1.0 / fabs(ry);
	}
	dincx = 0;
	dval0 = 1e32;
	dincy = 0;
	dval1 = 1e32;
	if ( rx < 0 )
	{
		dincx = -1;
		dval0 = fracx * arx;
	}
	else if ( rx > 0 )
	{
		dincx = 1;
		dval0 = (1.0 - fracx) * arx;
	}
	if ( ry < 0 )
	{
		dincy = -1;
		dval1 = fracy * ary;
	}
	else if ( ry > 0 )
	{
		dincy = 1;
		dval1 = (1.0 - fracy) * ary;
	}
	d = 0;

	Stat* myStats = nullptr;
	const auto myBehavior = my ? my->behavior : nullptr;
	if ( myBehavior == &actMonster )
	{
		myStats = my->getStats();
	}
	Entity* entity = findEntityInLine(my, x1, y1, angle, entities, target, entityListToUse, myStats, range);
	const real_t entityX = entity ? entity->x : 0.0;
	const real_t entityY = entity ? entity->y : 0.0;
	const real_t entityMinX = entityX - (entity ? entity->sizex : 0.0);
	const real_t entityMaxX = entityX + (entity ? entity->sizex : 0.0);
	const real_t entityMinY = entityY - (entity ? entity->sizey : 0.0);
	const real_t entityMaxY = entityY + (entity ? entity->sizey : 0.0);

	bool isMonster = false;
	bool waterWalking = false;
	bool lavaWalking = false;
	if ( my && ground && myBehavior == &actMonster )
	{
		my->getWaterAndLavaWalking(waterWalking, lavaWalking, myStats);
	}
	if ( my )
	{
		if ( myBehavior == &actMonster )
		{
			isMonster = true;
		}
	}
	const PlayableFloorId traceFloor = my ? my->playableFloor : DEFAULT_PLAYABLE_FLOOR;
	const Sint32* traceTiles = map.tilesForPlayableFloor(traceFloor);
	const std::size_t traceTileColumnStride = static_cast<std::size_t>(MAPLAYERS)
		* static_cast<std::size_t>(map.height);
	// trace the line
	while ( d < range )
	{
		if ( dval1 > dval0 )
		{
			inx += dincx;
			d = dval0;
			dval0 += arx;
			hit.side = HORIZONTAL;
		}
		else
		{
			iny += dincy;
			d = dval1;
			dval1 += ary;
			hit.side = VERTICAL;
		}
		const int tileX = inx >> 4;
		const int tileY = iny >> 4;
		if ( inx < 0 || iny < 0 || tileX >= map.width || tileY >= map.height )
		{
			break;
		}

		ix = x1 + rx * d;
		iy = y1 + ry * d;

		// check against the map
		const std::size_t tileIndex = static_cast<std::size_t>(tileY) * MAPLAYERS
			+ static_cast<std::size_t>(tileX) * traceTileColumnStride;
		const Sint32 obstacleTile = traceTiles ? traceTiles[tileIndex + OBSTACLELAYER] : 0;
		const Sint32 floorTile = ground && traceTiles
			? traceTiles[tileIndex + FLOORLAYER]
			: 0;
		if ( obstacleTile )
		{
			hit.x = ix;
			hit.y = iy;
			hit.mapx = tileX;
			hit.mapy = tileY;
			hit.entity = NULL;
			return d;
		}
		if ( ground )
		{
			if ( !floorTile
				|| (((swimmingtiles[floorTile] && waterWalking) || (lavatiles[floorTile] && lavaWalking)) && isMonster) )
			{
				hit.x = ix;
				hit.y = iy;
				hit.mapx = tileX;
				hit.mapy = tileY;
				hit.entity = NULL;
				return d;
			}
		}

		// check against entity
		if ( entity )
		{
			// debug particles.
			if ( my && myBehavior == &actMonster && (entities == 0 || (entities & LINETRACE_ATK_CHECK_FRIENDLYFIRE)) )
			{
				static ConsoleVariable<bool> cvar_linetracetargetdebug("/linetracetargetdebug", false);
				if ( *cvar_linetracetargetdebug )
				{
					Entity* particle = spawnMagicParticle(my);
					particle->sprite = 942;
					particle->x = ix;
					particle->y = iy;
					particle->z = 0;

					particle = spawnMagicParticle(my);
					particle->sprite = 942;
					particle->x = entity->x + entity->sizex;
					particle->y = entity->y + entity->sizey;
					particle->z = 0;

					particle = spawnMagicParticle(my);
					particle->sprite = 942;
					particle->x = entity->x - entity->sizex;
					particle->y = entity->y + entity->sizey;
					particle->z = 0;

					particle = spawnMagicParticle(my);
					particle->sprite = 942;
					particle->x = entity->x + entity->sizex;
					particle->y = entity->y - entity->sizey;
					particle->z = 0;

					particle = spawnMagicParticle(my);
					particle->sprite = 942;
					particle->x = entity->x - entity->sizex;
					particle->y = entity->y - entity->sizey;
					particle->z = 0;
				}
			}

			if ( ix >= entityMinX && ix <= entityMaxX )
			{
				if ( iy >= entityMinY && iy <= entityMaxY )
				{
					hit.x = ix;
					hit.y = iy;
					hit.mapx = entityX / 16;
					hit.mapy = entityY / 16;
					hit.entity = entity;
					return d;
				}
			}
		}
	}
	hit.x = ix;
	hit.y = iy;
	hit.mapx = inx >> 4;
	hit.mapy = iny >> 4;
	hit.entity = NULL;
	hit.side = 0;
	return range;
}

/*-------------------------------------------------------------------------------

	checkObstacle

	Checks the environment at the given ENTITY coordinates for obstacles,
	performing boundary check

-------------------------------------------------------------------------------*/

int checkObstacle(long x, long y, Entity* my, Entity* target, bool useTileEntityList, bool checkWalls, bool checkFloor, bool checkEnemies)
{
	node_t* node = nullptr;
	Entity* entity = nullptr;
	Stat* stats = nullptr;
	static thread_local std::vector<list_t*> nearbyTileLists;
	const auto myBehavior = my ? my->behavior : nullptr;
	bool levitating = false;
	const PlayableFloorId queryFloor = my
		? my->playableFloor
		: (target ? target->playableFloor : DEFAULT_PLAYABLE_FLOOR);
	const Uint32 myUID = my ? my->getUID() : 0;

	//auto t = std::chrono::high_resolution_clock::now();
	//auto t2 = std::chrono::high_resolution_clock::now();
	//int entCheck = 0;
	//
	// collision detection
	if ( x >= 0 && x < map.width << 4 )
	{
		if ( y >= 0 && y < map.height << 4 )
		{
			const int tileX = static_cast<int>(x) >> 4;
			const int tileY = static_cast<int>(y) >> 4;
			const Sint32* queryTiles = map.tilesForPlayableFloor(queryFloor);
			const std::size_t tileIndex = static_cast<std::size_t>(tileY) * MAPLAYERS
				+ static_cast<std::size_t>(tileX) * MAPLAYERS * map.height;
		const Sint32 obstacleTile = checkWalls && queryTiles
			? queryTiles[tileIndex + OBSTACLELAYER]
			: 0;
			if (checkWalls && obstacleTile)   // wall
			{
				return 1;
			}

			// Resolve levitation only after the cheap wall rejection above.
			if ( my != NULL && (stats = my->getStats()) != NULL )
			{
				levitating = isLevitating(
					stats,
					(myBehavior == &actPlayer || myBehavior == &actMonster) ? my : nullptr
				);
			}
			if ( my
				&& myBehavior != &actPlayer && myBehavior != &actMonster
				&& myBehavior != &actLadder && myBehavior != &actLadderReverse
				&& myBehavior != &actPortal )
			{
				levitating = true;
			}

			bool isMonster = false;
			if ( my )
			{
				if ( myBehavior == &actMonster )
				{
					isMonster = true;
				}
			}
			const Monster myMonsterType = isMonster
				? my->getMonsterTypeFromSprite()
				: NOTHING;
			const bool myIsMinotaur = isMonster && myMonsterType == MINOTAUR;
			const bool myIsGyrobot = isMonster && myMonsterType == GYROBOT;
			const bool skipCreatureEntityCollisions = my
				&& (myBehavior == &actDeathGhost || !checkEnemies);
			const bool myIsMagiclightBall = myBehavior == &actMagiclightBall;
			bool waterWalking = false;
			bool lavaWalking = false;
			if ( my && isMonster )
			{
				my->getWaterAndLavaWalking(waterWalking, lavaWalking, stats);
			}
			const Sint32 floorTile = (checkFloor || isMonster) && queryTiles
				? queryTiles[tileIndex + FLOORLAYER]
				: 0;
			if ( !levitating
					&& ((!floorTile && checkFloor)
								   || ( ((swimmingtiles[floorTile] && !waterWalking) || (lavatiles[floorTile] && !lavaWalking))
										 && isMonster) ) )   // no floor
			{
				return 1; // if there's no floor, or either water/lava then a non-levitating monster sees obstacle.
			}

			if ( !useTileEntityList )
			{
				// for map generation to detect if decorations have obstacles without entities being assigned actions
				list_t* currentList = map.entities;
				bool ceilingTilesAllowed = !strncmp(map.filename, "fortress", 8);
				for ( node = currentList->first; node != nullptr; node = node->next )
				{
					entity = (Entity*)node->element;
					if ( !entity || entity->playableFloor != queryFloor ) { continue; }
					const auto entityBehavior = entity->behavior;
					const real_t entityX = entity->x;
					const real_t entityY = entity->y;
					const real_t entitySizeX = entity->sizex;
					const real_t entitySizeY = entity->sizey;
					if ( entity->flags[PASSABLE]
						|| entity == my
						|| entity == target
						|| entity->sprite == 8 // items
						|| entity->sprite == 9 // gold
						|| (entity->sprite == 119 && ceilingTilesAllowed) // ceiling tiles
						|| entityBehavior == &actDoor )
					{
						continue;
					}
					if ( x >= (int)(entityX - entitySizeX) && x <= (int)(entityX + entitySizeX) )
					{
						if ( y >= (int)(entityY - entitySizeY) && y <= (int)(entityY + entitySizeY) )
						{
							return 1;
						}
					}
				}
			}
			else
			{
				TileEntityList.getEntitiesWithinRadius(
					tileX,
					tileY,
					2,
					queryFloor,
					nearbyTileLists);
				for ( std::vector<list_t*>::iterator it = nearbyTileLists.begin(); it != nearbyTileLists.end(); ++it )
				{
					list_t* currentList = *it;
					for ( node = currentList->first; node != nullptr; node = node->next )
					{
						entity = (Entity*)node->element;
						//++entCheck;
						if ( !entity || entity->playableFloor != queryFloor ) { continue; }
						const auto entityBehavior = entity->behavior;
						const real_t entityX = entity->x;
						const real_t entityY = entity->y;
						const real_t entitySizeX = entity->sizex;
						const real_t entitySizeY = entity->sizey;
						if ( entity->flags[PASSABLE] || entity == my || entity == target 
							|| entityBehavior == &actDoor
							|| (entityBehavior == &actIronDoor && entity->doorLocked == 0) )
						{
							continue;
						}
						if ( my && entityBehavior == &actParticleTimer && static_cast<Uint32>(entity->particleTimerTarget) == myUID )
						{
							continue;
						}
						const bool entityIsMonster = entityBehavior == &actMonster;
						const Monster entityMonsterType = entityIsMonster
							? entity->getMonsterTypeFromSprite()
							: NOTHING;
						if ( myIsMinotaur
							&& ((entity->isDamageableCollider()
									&& (entity->colliderHasCollision & EditorEntityData_t::COLLIDER_COLLISION_FLAG_MINO))
								|| entityBehavior == &::actDaedalusShrine
								|| entityBehavior == &actIronDoor) )
						{
							continue;
						}
						else if ( myIsGyrobot && entity->isDamageableCollider()
							&& (entity->colliderHasCollision & EditorEntityData_t::COLLIDER_COLLISION_FLAG_NPC) )
						{
							continue;
						}
						else if ( myIsMagiclightBall && !entity->flags[BLOCKSIGHT] )
						{
							continue;
						}
						if ( skipCreatureEntityCollisions && (entityBehavior == &actPlayer || entityBehavior == &actMonster) )
						{
							continue;
						}
						if ( entityIsMonster
							&& (entityMonsterType == BAT_SMALL
								|| entityMonsterType == REVENANT_SKULL
								|| entityMonsterType == MONSTER_ADORCISED_WEAPON
								|| entityMonsterType == HOLOGRAM
								|| entityMonsterType == MOTH_SMALL
								|| entityMonsterType == FLAME_ELEMENTAL
								|| entityMonsterType == EARTH_ELEMENTAL) )
						{
							continue;
						}
						if ( x >= (int)(entityX - entitySizeX) && x <= (int)(entityX + entitySizeX) )
						{
							if ( y >= (int)(entityY - entitySizeY) && y <= (int)(entityY + entitySizeY) )
							{
								return 1;
							}
						}
					}
				}
			}
		}
	}
	//t2 = std::chrono::high_resolution_clock::now();
	//real_t time = 1000 * std::chrono::duration_cast<std::chrono::duration<double>>(t2 - t).count();
	//if ( my )
	//{
	//	printlog("checkObstacle: %d: %d %f, entities: %d", my->sprite, my->monsterState, time, entCheck);
	//}

	if ( logCheckObstacle )
	{
		++logCheckObstacleCount;
	}

	return 0;
}
