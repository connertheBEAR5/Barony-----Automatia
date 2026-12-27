/*-------------------------------------------------------------------------------

	BARONY
	File: actladder.cpp
	Desc: behavior function for ladders

	Copyright 2013-2016 (c) Turning Wheel LLC, all rights reserved.
	See LICENSE for details.

-------------------------------------------------------------------------------*/

#include "main.hpp"
#include "game.hpp"
#include "stat.hpp"
#include "engine/audio/sound.hpp"
#include "entity.hpp"
#include "scores.hpp"
#include "net.hpp"
#include "collision.hpp"
#include "player.hpp"
#include "magic/magic.hpp"
#include "menu.hpp"
#include "files.hpp"
#include "items.hpp"
#include "mod_tools.hpp"
#include "ui/MainMenu.hpp"
#include "colors.hpp"
#include "world_state.hpp"
#include "vertical_navigation.hpp"

/*-------------------------------------------------------------------------------

	act*

	The following function describes an entity behavior. The function
	takes a pointer to the entity that uses it as an argument.

-------------------------------------------------------------------------------*/

Uint32 mpPokeCooldown[MAXPLAYERS] = { 0 };

namespace
{
struct SmoothStairTraversal
{
	Uint32 stairUID = 0;
	PlayableFloorId destinationFloor = DEFAULT_PLAYABLE_FLOOR;
	real_t floorDelta = 0.0;
	real_t startX = 0.0;
	real_t startY = 0.0;
	real_t startZ = 0.0;
	real_t exitDirectionX = 0.0;
	real_t exitDirectionY = 0.0;
	real_t rampLength = 1.0;
	real_t startPitch = 0.0;
	real_t destinationX = 0.0;
	real_t destinationY = 0.0;
};

std::unordered_map<Uint32, SmoothStairTraversal> smoothStairTraversals;

real_t stairRampProgress(
	const SmoothStairTraversal& traversal,
	const Entity& traveler)
{
	const real_t forwardDistance =
		(traveler.x - traversal.startX) * traversal.exitDirectionX
		+ (traveler.y - traversal.startY) * traversal.exitDirectionY;
	return std::clamp(forwardDistance / traversal.rampLength, 0.0, 1.0);
}

bool beginSmoothStairTraversal(
	Entity& stair,
	Entity& traveler)
{
	if (stair.verticalLayerTransitionDelta == 0
		|| traveler.playableFloor != stair.playableFloor
		|| traveler.playableZStairTraversalActive)
	{
		return false;
	}
	const int destinationFloorValue = static_cast<int>(stair.playableFloor)
		+ static_cast<int>(stair.verticalLayerTransitionDelta);
	if (destinationFloorValue < 0
		|| destinationFloorValue > MAPLAYERS - CEILINGLAYER - 1)
	{
		return false;
	}
	const auto destinationFloor = static_cast<PlayableFloorId>(destinationFloorValue);
	int destinationTileX = 0;
	int destinationTileY = 0;
	if (!resolveVerticalLayerStairDestination(
			map, stair, destinationFloor,
			destinationTileX, destinationTileY))
	{
		return false;
	}
	static constexpr real_t exitDirectionX[8] = {
		1.0, 0.7071067811865475, 0.0, -0.7071067811865475,
		-1.0, -0.7071067811865475, 0.0, 0.7071067811865475
	};
	static constexpr real_t exitDirectionY[8] = {
		0.0, 0.7071067811865475, 1.0, 0.7071067811865475,
		0.0, -0.7071067811865475, -1.0, -0.7071067811865475
	};
	const int exitDirection = std::clamp(
		static_cast<int>(stair.verticalLayerTransitionRotation), 0, 7);
	const real_t moveAlongRamp = traveler.vel_x * exitDirectionX[exitDirection]
		+ traveler.vel_y * exitDirectionY[exitDirection];
	const int stairTileX = static_cast<int>(stair.x / 16.0);
	const int stairTileY = static_cast<int>(stair.y / 16.0);
	if (moveAlongRamp <= 0.05
		|| static_cast<int>(traveler.x / 16.0) != stairTileX
		|| static_cast<int>(traveler.y / 16.0) != stairTileY)
	{
		return false;
	}

	auto& traversal = smoothStairTraversals[traveler.getUID()];
	traversal.stairUID = stair.getUID();
	traversal.destinationFloor = destinationFloor;
	traversal.floorDelta = stair.verticalLayerTransitionDelta;
	traversal.startX = traveler.x;
	traversal.startY = traveler.y;
	traversal.startZ = traveler.z;
	traversal.exitDirectionX = exitDirectionX[exitDirection];
	traversal.exitDirectionY = exitDirectionY[exitDirection];
	traversal.startPitch = traveler.pitch;
	traversal.destinationX = destinationTileX * 16.0 + 8.0;
	traversal.destinationY = destinationTileY * 16.0 + 8.0;
	traversal.rampLength = std::max(4.0,
		(traversal.destinationX - traversal.startX) * traversal.exitDirectionX
		+ (traversal.destinationY - traversal.startY) * traversal.exitDirectionY);
	traveler.playableZStairTraversalActive = true;
	traveler.vel_z = 0.0;
	return true;
}

void updateSmoothStairTraversals(Entity& stair)
{
	for (auto it = smoothStairTraversals.begin();
		it != smoothStairTraversals.end(); )
	{
		auto& traversal = it->second;
		if (traversal.stairUID != stair.getUID())
		{
			++it;
			continue;
		}
		Entity* traveler = uidToEntity(it->first);
		if (!traveler || !traveler->playableZStairTraversalActive)
		{
			it = smoothStairTraversals.erase(it);
			continue;
		}
		int playerIndex = -1;
		for (int index = 0; index < MAXPLAYERS; ++index)
		{
			if (players[index] && players[index]->entity == traveler)
			{
				playerIndex = index;
				break;
			}
		}

		const real_t lateralDistance =
			-(traveler->x - traversal.startX) * traversal.exitDirectionY
			+ (traveler->y - traversal.startY) * traversal.exitDirectionX;
		const real_t forwardDistance =
			(traveler->x - traversal.startX) * traversal.exitDirectionX
			+ (traveler->y - traversal.startY) * traversal.exitDirectionY;
		if (std::abs(lateralDistance) > 12.0 || forwardDistance < -2.0)
		{
			traveler->z = traversal.startZ;
			traveler->new_z = traveler->z;
			traveler->pitch = traversal.startPitch;
			traveler->playableZStairTraversalActive = false;
			traveler->vel_z = 0.0;
			if (traveler->myTileListNode)
			{
				TileEntityList.updateEntity(*traveler);
			}
			it = smoothStairTraversals.erase(it);
			continue;
		}
		const real_t progress = stairRampProgress(traversal, *traveler);
		const real_t cameraArc = std::sin(PI * progress) * (PI / 4.0)
			* (traversal.floorDelta > 0.0 ? 1.0 : -1.0);
		traveler->pitch = std::clamp(
			traversal.startPitch + cameraArc, -PI / 2.0, PI / 2.0);
		// The player keeps normal control. Their position along the authored
		// exit direction determines ramp height, so they can pause or back down.
		traveler->z = traversal.startZ - 16.0 * traversal.floorDelta * progress;
		traveler->new_z = traveler->z;
		traveler->vel_z = 0.0;
		if (traveler->myTileListNode)
		{
			TileEntityList.updateEntity(*traveler);
		}

		if (progress < 1.0)
		{
			++it;
			continue;
		}

		// The floor commit adds the destination layer's world height. Reset local
		// Z first so the rendered height remains continuous at the landing.
		traveler->z = traversal.startZ;
		traveler->new_z = traversal.startZ;
		traveler->pitch = traversal.startPitch;
		traveler->playableZStairTraversalActive = false;
		const bool transitioned = playerIndex >= 0
			&& transitionAutomatiaPlayerThroughPlayableFloorEndpoint(
				playerIndex, &stair);
		if (!transitioned)
		{
			traveler->x = traversal.startX;
			traveler->y = traversal.startY;
			traveler->z = traversal.startZ;
			traveler->new_x = traveler->x;
			traveler->new_y = traveler->y;
			traveler->new_z = traveler->z;
			traveler->vel_x = 0.0;
			traveler->vel_y = 0.0;
			if (traveler->myTileListNode)
			{
				TileEntityList.updateEntity(*traveler);
			}
			if (traveler->myTileListNode)
			{
				TileEntityList.updateEntity(*traveler);
			}
			if (playerIndex >= 0)
			{
				messagePlayer(playerIndex, MESSAGE_INTERACTION,
					"The way to the other floor is blocked.");
			}
		}
		else if (playerIndex >= 0)
		{
			messagePlayer(playerIndex, MESSAGE_INTERACTION,
				"You walk up the stairs.");
		}
		it = smoothStairTraversals.erase(it);
	}
}
}

#define LADDER_AMBIENCE my->skill[1]
#define LADDER_SECRET_ENTRANCE my->skill[3]

void actLadder(Entity* my)
{
	int playercount = 0;
	int i, c;

	if ( my->ticks == 1 )
	{
		my->createWorldUITooltip();
		memset(mpPokeCooldown, 0, sizeof(mpPokeCooldown));
	}

#ifdef USE_FMOD
	if ( LADDER_AMBIENCE == 0 )
	{
		LADDER_AMBIENCE--;
		my->stopEntitySound();
		my->entity_sound = playSoundEntityLocal(my, 149, 64);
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
	LADDER_AMBIENCE--;
	if (LADDER_AMBIENCE <= 0)
	{
		LADDER_AMBIENCE = TICKS_PER_SECOND * 30;
		playSoundEntityLocal(my, 149, 64);
	}
#endif

	// use ladder (climb)
	if (multiplayer != CLIENT)
	{
		for (i = 0; i < MAXPLAYERS; i++)
		{
			if ( selectedEntity[i] == my || client_selected[i] == my )
			{
				if (inrange[i])
				{
					for (c = 0; c < MAXPLAYERS; c++)
					{
						if (client_disconnected[c] || players[c] == nullptr || players[c]->entity == nullptr)
						{
							continue;
						}
						else
						{
							playercount++;
						}
						if ( (my->x - players[c]->entity->x) * (my->x - players[c]->entity->x)
							+ (my->y - players[c]->entity->y) * (my->y - players[c]->entity->y) > TOUCHRANGE * TOUCHRANGE )
						{
							sendMinimapPing(i, my->x / 16.0, my->y / 16.0);
							messagePlayer(i, MESSAGE_INTERACTION, Language::get(505)); // "you must assemble your party"
							if (ticks - mpPokeCooldown[i] >= TICKS_PER_SECOND * 3) {
								for (int j = 0; j < MAXPLAYERS; ++j) {
									if (!client_disconnected[j] && j != i) {
										// "so-and-so wants to leave the level"
										messagePlayerColor(j, MESSAGE_INTERACTION, playerColor(i, colorblind_lobby, false),
											Language::get(509), stats[i]->name);
									}
								}
								mpPokeCooldown[i] = ticks;
							}
							return;
						}
					}
					if (playercount == 1)
					{
						messagePlayer(i, MESSAGE_INTERACTION, Language::get(506));
					}
					else
					{
						messagePlayer(i, MESSAGE_INTERACTION, Language::get(507));
					}
					recordAutomatiaPartyLevelVisit(my);
					loadnextlevel = true;
					Compendium_t::Events_t::previousCurrentLevel = currentlevel;
					Compendium_t::Events_t::previousSecretlevel = secretlevel;
					if (secretlevel)
					{
						switch (currentlevel)
						{
							case 3:
								for (c = 0; c < MAXPLAYERS; c++)
								{
									steamAchievementClient(c, "BARONY_ACH_THUNDERGNOME");
								}
								break;
						}
						if ( LADDER_SECRET_ENTRANCE )
						{
							skipLevelsOnLoad = -1; // don't skip a regular level anymore. still skip if in underworld.
						}
						if ( currentlevel == 0 )
						{
							if ( gameModeManager.currentSession.challengeRun.isActive(GameModeManager_t::CurrentSession_t::ChallengeRun_t::CHEVENT_SHOPPING_SPREE) )
							{
								skipLevelsOnLoad = 0;
							}
						}
					}
					if ( LADDER_SECRET_ENTRANCE )
					{
						secretlevel = (secretlevel == false);    // toggle level lists
					}
					return;
				}
			}
		}
	}
}

void actLadderReverse(Entity* my)
{
	int i;

	if ( my->ticks == 1 )
	{
		my->createWorldUITooltip();
		memset(mpPokeCooldown, 0, sizeof(mpPokeCooldown));
	}

#ifdef USE_FMOD
	if ( LADDER_AMBIENCE == 0 )
	{
		LADDER_AMBIENCE--;
		my->stopEntitySound();
		my->entity_sound = playSoundEntityLocal(my, 149, 64);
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
	LADDER_AMBIENCE--;
	if ( LADDER_AMBIENCE <= 0 )
	{
		LADDER_AMBIENCE = TICKS_PER_SECOND * 30;
		playSoundEntityLocal(my, 149, 64);
	}
#endif

	if ( multiplayer == CLIENT )
	{
		return;
	}

	for ( i = 0; i < MAXPLAYERS; ++i )
	{
		if ( selectedEntity[i] != my && client_selected[i] != my )
		{
			continue;
		}
		if ( !inrange[i]
			|| client_disconnected[i]
			|| !players[i]
			|| !players[i]->entity )
		{
			continue;
		}

		AutomatiaPlayerLevelVisit destination;
		std::string historyError;
		if ( !consumeAutomatiaPreviousPlayerLevel(
			i,
			destination,
			historyError
		) )
		{
			messagePlayer(i, MESSAGE_INTERACTION,
				"You have no previously visited level to return to.");
			printlog(
				"[Ladder Reverse] Player %d could not travel backward independently: %s.",
				i,
				historyError.c_str()
			);
			return;
		}

		messagePlayer(i, MESSAGE_INTERACTION,
			"You climb the ladder toward your previous level.");

		if ( multiplayer == SERVER )
		{
			if ( !queueAutomatiaReverseTransition(i, destination) )
			{
				restoreAutomatiaPreviousPlayerLevel(i, destination);
				messagePlayer(i, MESSAGE_INTERACTION,
					"The previous level could not be prepared yet.");
				printlog(
					"[Ladder Reverse] Player %d could not queue an independent return to '%s'.",
					i,
					destination.mapInstanceKey.c_str()
				);
			}
			return;
		}

		prepareAutomatiaReverseReturnSpawn(i, destination);
		const int sourceLevel = currentlevel;
		const bool sourceSecretLevel = secretlevel;
		if ( destination.mapSeed > 0 )
		{
			forceMapSeed = destination.mapSeed;
		}

		loadCustomNextMap.clear();
		const std::size_t instanceSeparator =
			destination.mapInstanceKey.find('#');
		if ( instanceSeparator != std::string::npos
			&& destination.mapInstanceKey.substr(instanceSeparator + 1) == "world" )
		{
			loadCustomNextMap =
				destination.mapInstanceKey.substr(0, instanceSeparator);
		}
		loadCustomNextTunnelID = 0;
		loadnextlevel = true;
		Compendium_t::Events_t::previousCurrentLevel = sourceLevel;
		Compendium_t::Events_t::previousSecretlevel = sourceSecretLevel;
		secretlevel = destination.secretLevel;

		/*
		 * The legacy single-player loader applies skipLevelsOnLoad, then
		 * increments once. Server multiplayer uses the independent WorldState
		 * transition path above and never changes the other players' globals.
		 */
		const int levelDelta = destination.dungeonLevel - sourceLevel;
		skipLevelsOnLoad = levelDelta > 0
			? levelDelta
			: levelDelta - 1;
		printlog(
			"[Ladder Reverse] Local player %d requested personal previous level %d (%s) -> %d (%s), seed %u, instance '%s'.",
			i,
			sourceLevel,
			sourceSecretLevel ? "secret" : "regular",
			destination.dungeonLevel,
			destination.secretLevel ? "secret" : "regular",
			destination.mapSeed,
			destination.mapInstanceKey.c_str()
		);
		return;
	}
}

void actLadderUp(Entity* my)
{
	/*LADDER_AMBIENCE--;
	if ( LADDER_AMBIENCE <= 0 )
	{
		LADDER_AMBIENCE = TICKS_PER_SECOND * 30;
		playSoundEntityLocal( my, 149, 64 );
	}*/
	/*if ( my->ticks == 1 )
	{
		my->createWorldUITooltip();
	}*/

	// use ladder
	if ( multiplayer != CLIENT )
	{
		for (int i = 0; i < MAXPLAYERS; i++)
		{
			if ( selectedEntity[i] == my || client_selected[i] == my )
			{
				if (inrange[i])
				{
					messagePlayer(i, MESSAGE_INTERACTION, Language::get(508));
					return;
				}
			}
		}
	}
    
    if (my->z > -20) {
        const int x = my->x / 16;
        const int y = my->y / 16;
        const int index = (MAPLAYERS - 1) + y * MAPLAYERS + x * MAPLAYERS * map.height;
        if (!map.tiles[index]) {
            list_RemoveNode(my->mynode);
            return;
        }
    }
}

static bool playableLayerStairHasRequiredWall(const Entity* stair)
{
	// Only authored decoration stairs own skill[6] as an attachment direction.
	// Ordinary ladders/portals reused by ZTRN have zeroed generic skills and
	// must not be deleted for lacking an east-adjacent wall.
	if ( !stair || stair->verticalLayerTransitionDelta == 0
		|| stair->floorDecorationDestroyIfNoWall < 0 )
	{
		return true;
	}
	const int x = static_cast<int>(stair->x) >> 4;
	const int y = static_cast<int>(stair->y) >> 4;
	static constexpr int dx[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };
	static constexpr int dy[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
	const int direction = std::clamp(stair->floorDecorationDestroyIfNoWall, 0, 7);
	const bool diagonal = (direction & 1) != 0;
	const int checks = diagonal ? 2 : 1;
	for ( int check = 0; check < checks; ++check )
	{
		const int dir = diagonal
			? ((direction + (check == 0 ? 7 : 1)) & 7)
			: direction;
		const int tx = x + dx[dir];
		const int ty = y + dy[dir];
		if ( tx < 0 || ty < 0 || tx >= map.width || ty >= map.height
			|| map.tileAt(tx, ty, OBSTACLELAYER, stair->playableFloor) == 0 )
		{
			return false;
		}
	}
	return true;
}

static std::string playableLayerStairInteractText(const Entity* stair)
{
	char buf[193] = "";
	int totalChars = 0;
	if ( !stair )
	{
		return {};
	}
	for ( int i = 8; i < 60 && totalChars < 192; ++i )
	{
		if ( i == 28 )
		{
			continue;
		}
		for ( int c = 0; c < 4 && totalChars < 192; ++c )
		{
			const char ch = static_cast<char>((stair->skill[i] >> (c * 8)) & 0xFF);
			if ( ch == '\0' )
			{
				buf[totalChars] = '\0';
				return std::string(buf);
			}
			buf[totalChars++] = ch;
		}
	}
	buf[totalChars] = '\0';
	return std::string(buf);
}

void actPlayableFloorTransition(Entity* my)
{
    if (!my)
    {
        return;
    }

    if (my->ticks == 1)
    {
        my->createWorldUITooltip();
    }

    // The default path remains the ordinary click-to-teleport interaction.
    // Smooth mode follows player movement over the ramp and commits the floor
    // only after the player physically reaches its authored exit side.
	const bool smoothStairTransitionsEnabled =
		(svFlags & SV_FLAG_SMOOTH_STAIR_TRANSITIONS) != 0;
	if (multiplayer == CLIENT && !smoothStairTransitionsEnabled)
    {
        return;
    }

    // Decoration-compatible wall attachment for authored stairs. This uses
    // the stair's current playable floor rather than the legacy base layer.
    if (!playableLayerStairHasRequiredWall(my))
    {
        list_RemoveNode(my->mynode);
        return;
    }

	if (smoothStairTransitionsEnabled)
	{
		updateSmoothStairTraversals(*my);
		const int stairTileX = static_cast<int>(my->x / 16.0);
		const int stairTileY = static_cast<int>(my->y / 16.0);
		for (int i = 0; i < MAXPLAYERS; ++i)
		{
			if (client_disconnected[i] || !players[i] || !players[i]->entity
				|| players[i]->entity->playableFloor != my->playableFloor
				|| players[i]->entity->playableZStairTraversalActive
				|| (multiplayer == CLIENT && !players[i]->isLocalPlayer())
				|| static_cast<int>(players[i]->entity->x / 16.0) != stairTileX
				|| static_cast<int>(players[i]->entity->y / 16.0) != stairTileY)
			{
				continue;
			}
			beginSmoothStairTraversal(*my, *players[i]->entity);
		}
		return;
	}

    for (int i = 0; i < MAXPLAYERS; ++i)
    {
        if (selectedEntity[i] != my && client_selected[i] != my)
        {
            continue;
        }
        if (!inrange[i]
            || client_disconnected[i]
            || !players[i]
            || !players[i]->entity
            || players[i]->entity->playableFloor != my->playableFloor)
        {
            continue;
        }

        if (transitionAutomatiaPlayerThroughPlayableFloorEndpoint(i, my))
        {
            const std::string customText = playableLayerStairInteractText(my);
            if ( !customText.empty() )
            {
                messagePlayer(i, MESSAGE_INTERACTION, "%s", customText.c_str());
            }
            else
            {
                messagePlayer(
                    i,
                    MESSAGE_INTERACTION,
                    "You move to another floor.");
            }
        }
        else
        {
            messagePlayer(
                i,
                MESSAGE_INTERACTION,
                "The way to the other floor is blocked.");
        }
        return;
    }
}

void actPortal(Entity* my)
{
	int playercount = 0;
	int i, c;

	if ( !my->portalInit )
	{
		my->createWorldUITooltip();
		my->portalInit = 1;
		my->light = addLight(my->x / 16, my->y / 16, "portal_purple");
		if ( !strncmp(map.name, "Cockatrice Lair", 15) )
		{
			my->flags[INVISIBLE] = true;
		}
		else if ( !strncmp(map.name, "Bram's Castle", 13) )
		{
			my->flags[INVISIBLE] = true;
		}
		memset(mpPokeCooldown, 0, sizeof(mpPokeCooldown));
	}

	my->portalAmbience--;
	if ( my->portalAmbience <= 0 )
	{
		my->portalAmbience = TICKS_PER_SECOND * 2;
		if ( !my->flags[INVISIBLE] )
		{
			playSoundEntityLocal( my, 154, 128 );
		}
	}

	my->yaw += 0.01; // rotate slowly on my axis
	my->sprite = 254 + (my->ticks / 20) % 4; // animate

	if ( multiplayer == CLIENT )
	{
		return;
	}

	if ( my->flags[INVISIBLE] && ticks % 50 == 0 && !strncmp(map.name, "Cockatrice Lair", 15) )
	{
		node_t* node = nullptr;
		Entity* entity = nullptr;
		bool bossAlive = false;
		for ( node = map.entities->first; node != nullptr; )
		{
			entity = (Entity*)node->element;
			node = node->next;
			if ( entity && entity->behavior == &actMonster 
				&& entity->getMonsterTypeFromSprite() == COCKATRICE
				&& !entity->monsterAllyGetPlayerLeader()
				&& static_cast<int>(entity->x / 16) >= 35
				&& static_cast<int>(entity->y / 16) >= 19 )
			{
				bossAlive = true;
			}
		}
		if ( !bossAlive )
		{
			for ( node = map.entities->first; node != nullptr; )
			{
				entity = (Entity*)node->element;
				node = node->next;
				if ( entity->behavior == &actMagicTrap )
				{
					list_RemoveNode(entity->mynode);
				}
			}
			my->flags[INVISIBLE] = false;
			serverUpdateEntityFlag(my, INVISIBLE);
		}
	}
	else if ( my->flags[INVISIBLE] && ticks % 50 == 0 && !strncmp(map.name, "Bram's Castle", 13) )
	{
		node_t* node = nullptr;
		Entity* entity = nullptr;
		bool bossAlive = false;
		for ( node = map.entities->first; node != nullptr; )
		{
			entity = (Entity*)node->element;
			node = node->next;
			if ( entity && entity->behavior == &actMonster
				&& entity->getMonsterTypeFromSprite() == VAMPIRE
				&& !entity->monsterAllyGetPlayerLeader() )
			{
				Stat* stats = entity->getStats();
				if ( stats && (stats->getAttribute("special_npc") == "bram kindly") )
				{
					bossAlive = true;
				}
			}
		}
		if ( !bossAlive )
		{
			for ( node = map.entities->first; node != nullptr; )
			{
				entity = (Entity*)node->element;
				node = node->next;
				if ( entity && entity->behavior == &actMagicTrap )
				{
					list_RemoveNode(entity->mynode);
				}
			}
			my->flags[INVISIBLE] = false;
			serverUpdateEntityFlag(my, INVISIBLE);
		}
	}

	// step through portal
	for (i = 0; i < MAXPLAYERS; i++)
	{
		if ( selectedEntity[i] == my || client_selected[i] == my )
		{
			if (inrange[i])
			{
				for (c = 0; c < MAXPLAYERS; c++)
				{
					if (client_disconnected[c] || players[c] == nullptr || players[c]->entity == nullptr)
					{
						continue;
					}
					else
					{
						playercount++;
					}
					if ( (my->x - players[c]->entity->x) * (my->x - players[c]->entity->x)
						+ (my->y - players[c]->entity->y) * (my->y - players[c]->entity->y) > TOUCHRANGE * TOUCHRANGE )
					{
						sendMinimapPing(i, my->x / 16.0, my->y / 16.0);
						messagePlayer(i, MESSAGE_INTERACTION, Language::get(505)); // "you must assemble your party"
						if (ticks - mpPokeCooldown[i] >= TICKS_PER_SECOND * 3) {
							for (int j = 0; j < MAXPLAYERS; ++j) {
								if (!client_disconnected[j] && j != i) {
									// "so-and-so wants to leave the level"
									messagePlayerColor(j, MESSAGE_INTERACTION, playerColor(i, colorblind_lobby, false),
										Language::get(509), stats[i]->name);
								}
							}
							mpPokeCooldown[i] = ticks;
						}
						return;
					}
				}
				if (playercount == 1)
				{
					messagePlayer(i, MESSAGE_INTERACTION, Language::get(510));
				}
				else
				{
					messagePlayer(i, MESSAGE_INTERACTION, Language::get(511));
				}
				recordAutomatiaPartyLevelVisit(my);
				loadnextlevel = true;
				Compendium_t::Events_t::previousCurrentLevel = currentlevel;
				Compendium_t::Events_t::previousSecretlevel = secretlevel;
				if ( secretlevel )
				{
					switch ( currentlevel )
					{
						case 9:
						{
							; //lol
							bool visiblegrave = false;
							node_t* node;
							for ( node = map.entities->first; node != nullptr; node = node->next )
							{
								Entity* entity = (Entity*)node->element;
								if ( entity->sprite == 224 && !entity->flags[INVISIBLE] )
								{
									visiblegrave = true;
									break;
								}
							}
							if ( visiblegrave )
							{
								for ( c = 0; c < MAXPLAYERS; ++c )
								{
									steamAchievementClient(c, "BARONY_ACH_ROBBING_THE_CRADLE");
								}
							}
							break;
						}
						case 14:
							for ( c = 0; c < MAXPLAYERS; ++c )
							{
								steamAchievementClient(c, "BARONY_ACH_THESEUS_LEGACY");
							}
							break;
						case 29:
							for ( c = 0; c < MAXPLAYERS; c++ )
							{
								steamAchievementClient(c, "BARONY_ACH_CULT_FOLLOWING");
							}
							break;
						case 34:
							for ( c = 0; c < MAXPLAYERS; c++ )
							{
								steamAchievementClient(c, "BARONY_ACH_DESPAIR_CALMS");
							}
							break;
						default:
							break;
					}
					if ( strncmp(map.name, "Underworld", 10) )
					{
						skipLevelsOnLoad = -1; // don't skip a regular level anymore. still skip if in underworld.
					}
					else
					{
						// underworld - don't skip on the early sections.
						if ( currentlevel == 6 || currentlevel == 7 )
						{
							skipLevelsOnLoad = -1;
						}
					}
				}
				if ( !my->portalNotSecret )
				{
					secretlevel = (secretlevel == false);  // toggle level lists
				}
				return;
			}
		}
	}
}

void actWinningPortal(Entity* my)
{
	int playercount = 0;
	int i, c;

	if ( my->ticks == 1 )
	{
		my->createWorldUITooltip();
		memset(mpPokeCooldown, 0, sizeof(mpPokeCooldown));
	}

	if ( multiplayer != CLIENT )
	{
		if ( my->flags[INVISIBLE] )
		{
			if ( !strncmp(map.name, "Boss", 4) || !strncmp(map.name, "Hell Boss", 9) )
			{
				if ( !(svFlags & SV_FLAG_CLASSIC) )
				{
					return; // classic mode disabled.
				}
			}
			node_t* node;
			for ( node = map.creatures->first; node != nullptr; node = node->next )
			{
				Entity* entity = (Entity*)node->element;
				if ( entity->behavior == &actMonster )
				{
					Stat* stats = entity->getStats();
					if ( stats )
					{
						if ( stats->type == LICH || stats->type == DEVIL )
						{
							return;
						}
					}
				}
			}
			if ( my->skill[28] != 0 )
			{
				if ( my->skill[28] == 2 )
				{
					// powered on.
					if ( !my->portalFireAnimation )
					{
						Entity* timer = createParticleTimer(my, 100, 174);
						timer->particleTimerCountdownAction = PARTICLE_TIMER_ACTION_SPAWN_PORTAL;
						timer->particleTimerCountdownSprite = 174;
						timer->particleTimerEndAction = PARTICLE_EFFECT_PORTAL_SPAWN;
						serverSpawnMiscParticles(my, PARTICLE_EFFECT_PORTAL_SPAWN, 174);
						my->portalFireAnimation = 1;
					}
				}
			}
		}
		else
		{
			if ( !strncmp(map.name, "Boss", 4) || !strncmp(map.name, "Hell Boss", 9) )
			{
				if ( !(svFlags & SV_FLAG_CLASSIC) )
				{
					my->flags[INVISIBLE] = true; // classic mode disabled, hide.
					serverUpdateEntityFlag(my, INVISIBLE);
					my->portalFireAnimation = 0;
				}
			}
		}
	}
	else
	{
		if ( my->flags[INVISIBLE] )
		{
			return;
		}
	}

	if ( !my->portalInit )
	{
		my->portalInit = 1;
		my->light = addLight(my->x / 16, my->y / 16, "portal_white");
	}

	my->portalAmbience--;
	if ( my->portalAmbience <= 0 )
	{
		my->portalAmbience = TICKS_PER_SECOND * 2;
		playSoundEntityLocal( my, 154, 128 );
	}

	my->yaw += 0.01; // rotate slowly on my axis
	my->sprite = 278 + (my->ticks / 20) % 4; // animate

	if ( multiplayer == CLIENT )
	{
		return;
	}

	// step through portal
	for (i = 0; i < MAXPLAYERS; i++)
	{
		if ( selectedEntity[i] == my || client_selected[i] == my )
		{
			if (inrange[i])
			{
				for (c = 0; c < MAXPLAYERS; c++)
				{
					if (client_disconnected[c] || players[c] == nullptr || players[c]->entity == nullptr)
					{
						continue;
					}
					else
					{
						playercount++;
					}
					if ( (my->x - players[c]->entity->x) * (my->x - players[c]->entity->x)
						+ (my->y - players[c]->entity->y) * (my->y - players[c]->entity->y) > TOUCHRANGE * TOUCHRANGE )
					{
						sendMinimapPing(i, my->x / 16.0, my->y / 16.0);
						messagePlayer(i, MESSAGE_INTERACTION, Language::get(505)); // "you must assemble your party"
						if (ticks - mpPokeCooldown[i] >= TICKS_PER_SECOND * 3) {
							for (int j = 0; j < MAXPLAYERS; ++j) {
								if (!client_disconnected[j] && j != i) {
									// "so-and-so wants to leave the level"
									messagePlayerColor(j, MESSAGE_INTERACTION, playerColor(i, colorblind_lobby, false),
										Language::get(509), stats[i]->name);
								}
							}
							mpPokeCooldown[i] = ticks;
						}
						return;
					}
				}

				victory = my->portalVictoryType;

				Uint8 cutscene = 0;
				if (!strncmp(map.name, "Boss", 4)) {
				    cutscene = 1;
				}
				else if (!strncmp(map.name, "Hell Boss", 9)) {
				    cutscene = 2;
				}

				if ( multiplayer == SERVER )
				{
					for ( c = 1; c < MAXPLAYERS; c++ )
					{
						if ( client_disconnected[c] == true || players[c]->isLocalPlayer() )
						{
							continue;
						}

						Compendium_t::Events_t::sendClientDataOverNet(c);

						strcpy((char*)net_packet->data, "WING");
						net_packet->data[4] = victory;
						net_packet->data[5] = cutscene;
						net_packet->address.host = net_clients[c - 1].host;
						net_packet->address.port = net_clients[c - 1].port;
						net_packet->len = 6;
						sendPacketSafe(net_sock, -1, net_packet, c - 1);
					}

					if ( victory > 0 )
					{
						int k = 0;
						for ( int c = 0; c < MAXPLAYERS; c++ )
						{
							if ( players[c] && players[c]->entity )
							{
								k++;
							}
						}
						if ( k >= 2 )
						{
							steamAchievement("BARONY_ACH_IN_GREATER_NUMBERS");
						}
					}
				}

	            if (cutscene == 1) { // classic herx ending
					int race = RACE_HUMAN;
					if ( stats[clientnum]->playerRace != RACE_HUMAN && stats[clientnum]->stat_appearance == 0 )
					{
						race = stats[clientnum]->playerRace;
					}

	                switch ( race ) {
	                default:
	                case RACE_HUMAN:
					case RACE_GNOME:
					case RACE_DRYAD:
					case RACE_MYCONID:
					case RACE_SALAMANDER:
	                    MainMenu::beginFade(MainMenu::FadeDestination::ClassicEndingHuman);
	                    break;
	                case RACE_AUTOMATON:
	                    MainMenu::beginFade(MainMenu::FadeDestination::ClassicEndingAutomaton);
	                    break;
	                case RACE_GOATMAN:
	                case RACE_GOBLIN:
	                case RACE_INSECTOID:
	                    MainMenu::beginFade(MainMenu::FadeDestination::ClassicEndingBeast);
	                    break;
	                case RACE_SKELETON:
	                case RACE_VAMPIRE:
	                case RACE_SUCCUBUS:
	                case RACE_INCUBUS:
					case RACE_GREMLIN:
	                    MainMenu::beginFade(MainMenu::FadeDestination::ClassicEndingEvil);
	                    break;
	                }
	            }
	            else if (cutscene == 2) { // classic baphomet ending
					int race = RACE_HUMAN;
					if ( stats[clientnum]->playerRace != RACE_HUMAN && stats[clientnum]->stat_appearance == 0 )
					{
						race = stats[clientnum]->playerRace;
					}

	                switch ( race ) {
	                default:
	                case RACE_HUMAN:
					case RACE_GNOME:
					case RACE_DRYAD:
					case RACE_MYCONID:
					case RACE_SALAMANDER:
	                    MainMenu::beginFade(MainMenu::FadeDestination::ClassicBaphometEndingHuman);
	                    break;
	                case RACE_AUTOMATON:
	                    MainMenu::beginFade(MainMenu::FadeDestination::ClassicBaphometEndingAutomaton);
	                    break;
	                case RACE_GOATMAN:
	                case RACE_GOBLIN:
	                case RACE_INSECTOID:
	                    MainMenu::beginFade(MainMenu::FadeDestination::ClassicBaphometEndingBeast);
	                    break;
	                case RACE_SKELETON:
	                case RACE_VAMPIRE:
	                case RACE_SUCCUBUS:
	                case RACE_INCUBUS:
					case RACE_GREMLIN:
	                    MainMenu::beginFade(MainMenu::FadeDestination::ClassicBaphometEndingEvil);
	                    break;
	                }
	            }

                movie = true;
				pauseGame(2, false);
				return;
			}
		}
	}
}

void actExpansionEndGamePortal(Entity* my)
{
	if ( !my )
	{
		return;
	}

	my->actExpansionEndGamePortal();
}

void Entity::actExpansionEndGamePortal()
{
	int playercount = 0;
	int i, c;

	if ( this->ticks == 1 )
	{
		this->createWorldUITooltip();
		memset(mpPokeCooldown, 0, sizeof(mpPokeCooldown));
	}

	if ( multiplayer != CLIENT )
	{
		if ( flags[INVISIBLE] )
		{
			node_t* node;
			for ( node = map.creatures->first; node != nullptr; node = node->next )
			{
				Entity* entity = (Entity*)node->element;
				if ( entity )
				{
					if ( entity->behavior == &actMonster )
					{
						Stat* stats = entity->getStats();
						if ( stats )
						{
							if ( stats->type == LICH_FIRE || stats->type == LICH_ICE )
							{
								return;
							}
						}
					}
				}
			}
			if ( circuit_status != 0 )
			{
				if ( circuit_status == CIRCUIT_ON )
				{
					// powered on.
					if ( !portalFireAnimation )
					{
						Entity* timer = createParticleTimer(this, 100, 174);
						timer->particleTimerCountdownAction = PARTICLE_TIMER_ACTION_SPAWN_PORTAL;
						timer->particleTimerCountdownSprite = 174;
						timer->particleTimerEndAction = PARTICLE_EFFECT_PORTAL_SPAWN;
						serverSpawnMiscParticles(this, PARTICLE_EFFECT_PORTAL_SPAWN, 174);
						portalFireAnimation = 1;
					}
				}
			}
		}
	}
	else
	{
		if ( flags[INVISIBLE] )
		{
			return;
		}
	}

	if ( !portalInit )
	{
		portalInit = 1;
		light = addLight(x / 16, y / 16, "portal_blue");
	}

	portalAmbience--;
	if ( portalAmbience <= 0 )
	{
		portalAmbience = TICKS_PER_SECOND * 2;
		playSoundEntityLocal(this, 154, 128);
	}

	yaw += 0.01; // rotate slowly on my axis
	sprite = 614 + (this->ticks / 20) % 4; // animate

	if ( multiplayer == CLIENT )
	{
		return;
	}

	// step through portal
	for ( i = 0; i < MAXPLAYERS; i++ )
	{
		if ( selectedEntity[i] == this || client_selected[i] == this )
		{
			if ( inrange[i] )
			{
				for ( c = 0; c < MAXPLAYERS; c++ )
				{
					if ( client_disconnected[c] || players[c] == nullptr || players[c]->entity == nullptr )
					{
						continue;
					}
					else
					{
						playercount++;
					}
					if ( (x - players[c]->entity->x) * (x - players[c]->entity->x)
						+ (y - players[c]->entity->y) * (y - players[c]->entity->y) > TOUCHRANGE * TOUCHRANGE )
					{
						sendMinimapPing(i, this->x / 16.0, this->y / 16.0);
						messagePlayer(i, MESSAGE_INTERACTION, Language::get(505)); // "you must assemble your party"
						if (::ticks - mpPokeCooldown[i] >= TICKS_PER_SECOND * 3) {
							for (int j = 0; j < MAXPLAYERS; ++j) {
								if (!client_disconnected[j] && j != i) {
									// "so-and-so wants to leave the level"
									messagePlayerColor(j, MESSAGE_INTERACTION, playerColor(i, colorblind_lobby, false),
										Language::get(509), stats[i]->name);
								}
							}
							mpPokeCooldown[i] = ::ticks;
						}
						return;
					}
				}
				if ( (svFlags & SV_FLAG_INFINITE_DUNGEON)
					&& automatiaBeginInfiniteDungeonCycle() )
				{
					/*
					 * Reuse the ordinary floor transition so inventories, spells,
					 * followers, hotbars and multiplayer ownership survive intact.
					 * currentlevel + skipLevelsOnLoad + 1 becomes level 1, the
					 * first generated mine floor.
					 */
					secretlevel = false;
					loadCustomNextMap.clear();
					loadCustomNextTunnelID = 0;
					loadingSameLevelAsCurrent = false;
					skipLevelsOnLoad = -currentlevel;
					Compendium_t::Events_t::previousCurrentLevel =
						currentlevel;
					Compendium_t::Events_t::previousSecretlevel =
						false;
					for ( int player = 0; player < MAXPLAYERS; ++player )
					{
						if ( !client_disconnected[player] )
						{
							messagePlayer(
								player,
								MESSAGE_PROGRESSION,
								"Infinite Dungeon cycle %u begins. The dungeon reforms around the party.",
								automatiaInfiniteDungeonGetCycle()
							);
						}
					}
					loadnextlevel = true;
					return;
				}

				victory = portalVictoryType;
				if ( multiplayer == SERVER )
				{
					for ( c = 1; c < MAXPLAYERS; c++ )
					{
						if ( client_disconnected[c] == true || players[c]->isLocalPlayer() )
						{
							continue;
						}

						Compendium_t::Events_t::sendClientDataOverNet(c);

						strcpy((char*)net_packet->data, "WING");
						net_packet->data[4] = victory;
						net_packet->data[5] = 0;
						net_packet->address.host = net_clients[c - 1].host;
						net_packet->address.port = net_clients[c - 1].port;
						net_packet->len = 6;
						sendPacketSafe(net_sock, -1, net_packet, c - 1);
					}

					if ( victory > 0 )
					{
						int k = 0;
						for ( int c = 0; c < MAXPLAYERS; c++ )
						{
							if ( players[c] && players[c]->entity )
							{
								k++;
							}
						}
						if ( k >= 2 )
						{
							steamAchievement("BARONY_ACH_IN_GREATER_NUMBERS");
						}
					}
				}

				int race = RACE_HUMAN;
				if ( stats[clientnum]->playerRace != RACE_HUMAN && stats[clientnum]->stat_appearance == 0 )
				{
					race = stats[clientnum]->playerRace;
				}

                switch ( race ) {
                default:
                case RACE_HUMAN:
				case RACE_GNOME:
				case RACE_DRYAD:
				case RACE_MYCONID:
				case RACE_SALAMANDER:
                    MainMenu::beginFade(MainMenu::FadeDestination::EndingHuman);
                    break;
                case RACE_AUTOMATON:
                    MainMenu::beginFade(MainMenu::FadeDestination::EndingAutomaton);
                    break;
                case RACE_GOATMAN:
                case RACE_GOBLIN:
                case RACE_INSECTOID:
                    MainMenu::beginFade(MainMenu::FadeDestination::EndingBeast);
                    break;
                case RACE_SKELETON:
                case RACE_VAMPIRE:
                case RACE_SUCCUBUS:
                case RACE_INCUBUS:
				case RACE_GREMLIN:
                    MainMenu::beginFade(MainMenu::FadeDestination::EndingEvil);
                    break;
                }

                movie = true;
				pauseGame(2, false);
				return;
			}
		}
	}
}

void actMidGamePortal(Entity* my)
{
	if ( !my )
	{
		return;
	}

	my->actMidGamePortal();
}

void Entity::actMidGamePortal()
{
	int playercount = 0;
	int i, c;

	if ( this->ticks == 1 )
	{
		this->createWorldUITooltip();
		memset(mpPokeCooldown, 0, sizeof(mpPokeCooldown));
	}

	if ( multiplayer != CLIENT )
	{
		if ( flags[INVISIBLE] )
		{
			if ( !strncmp(map.name, "Boss", 4) || !strncmp(map.name, "Hell Boss", 9) )
			{
				if ( (svFlags & SV_FLAG_CLASSIC) )
				{
					return; // classic mode enabled, don't process.
				}
			}
			node_t* node;
			for ( node = map.creatures->first; node != nullptr; node = node->next )
			{
				Entity* entity = (Entity*)node->element;
				if ( entity )
				{
					if ( entity->behavior == &actMonster )
					{
						Stat* stats = entity->getStats();
						if ( stats )
						{
							if ( stats->type == LICH || stats->type == DEVIL )
							{
								return;
							}
						}
					}
				}
			}
			if ( circuit_status != 0 )
			{
				if ( circuit_status == CIRCUIT_ON )
				{
					// powered on.
					if ( !portalFireAnimation )
					{
						Entity* timer = createParticleTimer(this, 100, 174);
						timer->particleTimerCountdownAction = PARTICLE_TIMER_ACTION_SPAWN_PORTAL;
						timer->particleTimerCountdownSprite = 174;
						timer->particleTimerEndAction = PARTICLE_EFFECT_PORTAL_SPAWN;
						serverSpawnMiscParticles(this, PARTICLE_EFFECT_PORTAL_SPAWN, 174);
						portalFireAnimation = 1;
					}
				}
			}
		}
		else
		{
			if ( !strncmp(map.name, "Boss", 4) || !strncmp(map.name, "Hell Boss", 9) )
			{
				if ( (svFlags & SV_FLAG_CLASSIC) )
				{
					flags[INVISIBLE] = true; // classic mode enabled, hide.
					serverUpdateEntityFlag(this, INVISIBLE);
					portalFireAnimation = 0;
				}
			}
		}
	}
	else
	{
		if ( flags[INVISIBLE] )
		{
			return;
		}
	}

	if ( !portalInit )
	{
		portalInit = 1;
		light = addLight(x / 16, y / 16, "portal_blue");
	}

	portalAmbience--;
	if ( portalAmbience <= 0 )
	{
		portalAmbience = TICKS_PER_SECOND * 2;
		playSoundEntityLocal(this, 154, 128);
	}

	yaw += 0.01; // rotate slowly on my axis
	sprite = 614 + (this->ticks / 20) % 4; // animate

	if ( multiplayer == CLIENT )
	{
		return;
	}

	// step through portal
	for ( i = 0; i < MAXPLAYERS; i++ )
	{
		if ( selectedEntity[i] == this || client_selected[i] == this )
		{
			if ( inrange[i] )
			{
				for ( c = 0; c < MAXPLAYERS; c++ )
				{
					if ( client_disconnected[c] || players[c] == nullptr || players[c]->entity == nullptr )
					{
						continue;
					}
					else
					{
						playercount++;
					}
					if ( (x - players[c]->entity->x) * (x - players[c]->entity->x)
						+ (y - players[c]->entity->y) * (y - players[c]->entity->y) > TOUCHRANGE * TOUCHRANGE )
					{
						sendMinimapPing(i, this->x / 16.0, this->y / 16.0);
						messagePlayer(i, MESSAGE_INTERACTION, Language::get(505)); // "you must assemble your party"
						if (::ticks - mpPokeCooldown[i] >= TICKS_PER_SECOND * 3) {
							for (int j = 0; j < MAXPLAYERS; ++j) {
								if (!client_disconnected[j] && j != i) {
									// "so-and-so wants to leave the level"
									messagePlayerColor(j, MESSAGE_INTERACTION, playerColor(i, colorblind_lobby, false),
										Language::get(509), stats[i]->name);
								}
							}
							mpPokeCooldown[i] = ::ticks;
						}
						return;
					}
				}

				Uint8 cutscene = 0;
				if ( !strncmp(map.name, "Boss", 4) )
				{
				    cutscene = 0;
				}
				else if ( !strncmp(map.name, "Hell Boss", 9) )
				{
				    cutscene = 1;
				}

				if ( multiplayer == SERVER )
				{
					for ( int c = 1; c < MAXPLAYERS; c++ )
					{
						if ( client_disconnected[c] == true || players[c]->isLocalPlayer() )
						{
							continue;
						}
						strcpy((char*)net_packet->data, "MIDG");
						net_packet->data[4] = cutscene;
						net_packet->address.host = net_clients[c - 1].host;
						net_packet->address.port = net_clients[c - 1].port;
						net_packet->len = 5;
						sendPacketSafe(net_sock, -1, net_packet, c - 1);
					}
				}

				int race = RACE_HUMAN;
				if ( stats[clientnum]->playerRace != RACE_HUMAN && stats[clientnum]->stat_appearance == 0 )
				{
					race = stats[clientnum]->playerRace;
				}

	            if (cutscene == 0) {
	                switch ( race ) { // herx midpoint
	                default:
	                case RACE_HUMAN:
					case RACE_GNOME:
	                    MainMenu::beginFade(MainMenu::FadeDestination::HerxMidpointHuman);
	                    break;
	                case RACE_AUTOMATON:
	                    MainMenu::beginFade(MainMenu::FadeDestination::HerxMidpointAutomaton);
	                    break;
	                case RACE_GOATMAN:
	                case RACE_GOBLIN:
	                case RACE_INSECTOID:
					case RACE_DRYAD:
					case RACE_MYCONID:
					case RACE_SALAMANDER:
	                    MainMenu::beginFade(MainMenu::FadeDestination::HerxMidpointBeast);
	                    break;
	                case RACE_SKELETON:
	                case RACE_VAMPIRE:
	                case RACE_SUCCUBUS:
	                case RACE_INCUBUS:
					case RACE_GREMLIN:
	                    MainMenu::beginFade(MainMenu::FadeDestination::HerxMidpointEvil);
	                    break;
	                }
	            }
	            else if (cutscene == 1) { // baphomet midpoint
	                switch ( race ) {
	                default:
	                case RACE_HUMAN:
					case RACE_GNOME:
	                    MainMenu::beginFade(MainMenu::FadeDestination::BaphometMidpointHuman);
	                    break;
	                case RACE_AUTOMATON:
	                    MainMenu::beginFade(MainMenu::FadeDestination::BaphometMidpointAutomaton);
	                    break;
	                case RACE_GOATMAN:
	                case RACE_GOBLIN:
	                case RACE_INSECTOID:
					case RACE_DRYAD:
					case RACE_MYCONID:
					case RACE_SALAMANDER:
	                    MainMenu::beginFade(MainMenu::FadeDestination::BaphometMidpointBeast);
	                    break;
	                case RACE_SKELETON:
	                case RACE_VAMPIRE:
	                case RACE_SUCCUBUS:
	                case RACE_INCUBUS:
					case RACE_GREMLIN:
	                    MainMenu::beginFade(MainMenu::FadeDestination::BaphometMidpointEvil);
	                    break;
	                }
	            }

                movie = true;
				pauseGame(2, false);
				return;
			}
		}
	}
}

int customPortalLookForMapWithName(char* mapToSearch, bool isSecretLevel, int levelOffset)
{
	if ( !mapToSearch )
	{
		return -1000;
	}
	std::string mapsDirectory; // store the full file path here.
	if ( !isSecretLevel )
	{
		mapsDirectory = PHYSFS_getRealDir(LEVELSFILE);
		mapsDirectory.append(PHYSFS_getDirSeparator()).append(LEVELSFILE);
	}
	else
	{
		mapsDirectory = PHYSFS_getRealDir(SECRETLEVELSFILE);
		mapsDirectory.append(PHYSFS_getDirSeparator()).append(SECRETLEVELSFILE);
	}
	printlog("Maps directory: %s", mapsDirectory.c_str());
	std::vector<std::string> levelsList = getLinesFromDataFile(mapsDirectory);
	std::string line = levelsList.front();
	int levelsCounted = 0;

	std::vector<int> eligibleLevels;

	for ( auto it = levelsList.begin(); it != levelsList.end(); ++it )
	{
		line = *it;
		if ( line[0] == '\n' )
		{
			continue;
		}

		// find the actual map name, ignoring gen: or map: in the line.
		std::size_t found = line.find(' ');
		std::string mapName;
		if ( found != std::string::npos )
		{
			std::string mapType = line.substr(0, found);
			mapName = line.substr(found + 1, line.find('\n'));
			std::size_t carriageReturn = mapName.find('\r');
			if ( carriageReturn != std::string::npos )
			{
				mapName.erase(carriageReturn);
			}
			if ( mapType.compare("map:") == 0 )
			{
				/*strncpy(tempstr, mapName.c_str(), mapName.length());
				tempstr[mapName.length()] = '\0';*/
			}
			else if ( mapType.compare("gen:") == 0 )
			{
				mapName = mapName.substr(0, mapName.find_first_of(" \0"));
				/*strncpy(tempstr, mapName.c_str(), mapName.length());
				tempstr[mapName.length()] = '\0';*/
			}
		}
		if ( !strcmp(mapToSearch, mapName.c_str()) )
		{
			// found an entry matching our map name.
			eligibleLevels.push_back(levelsCounted);
		}
		++levelsCounted;
	}
	
	if ( eligibleLevels.empty() )
	{
		std::string mapPath = "maps/";
		mapPath.append(mapToSearch);
		if ( mapPath.find(".lmp") == std::string::npos )
		{
			mapPath.append(".lmp");
		}
		if ( !PHYSFS_getRealDir(mapPath.c_str()) )
		{
			// could not find the map.
			return -998;
		}
		else
		{
			loadCustomNextMap = mapToSearch;
			return -999;
		}
	}

	int min = eligibleLevels.front();
	int max = eligibleLevels.back();

	if ( eligibleLevels.size() == 1 )
	{
		return eligibleLevels.front();
	}
	else if ( currentlevel > max )
	{
		// all the maps are behind us.
		if ( levelOffset >= 0 )
		{
			return max; // going backwards to the nearest element.
		}
		else
		{
			auto it = eligibleLevels.rbegin();
			int lastGoodMapIndex = *it;
			for ( ; it != eligibleLevels.rend() && levelOffset != 0; ++it )
			{
				++levelOffset;
				lastGoodMapIndex = *it;
			}
			return lastGoodMapIndex;
		}
	}
	else if ( currentlevel < min )
	{
		// all the maps are ahead of us.
		if ( levelOffset <= 0 )
		{
			return min; // going forwards to the nearest element.
		}
		else
		{
			auto it = eligibleLevels.begin();
			int lastGoodMapIndex = *it;
			for ( ; it != eligibleLevels.end() && levelOffset != 0; ++it )
			{
				--levelOffset;
				lastGoodMapIndex = *it;
			}
			return lastGoodMapIndex;
		}
	}
	else
	{
		// we're in the middle of the range.
		// find our position, then move the offset amount.
		if ( levelOffset >= 0 )
		{
			auto find = eligibleLevels.begin();
			for ( auto it = eligibleLevels.begin(); it != eligibleLevels.end(); ++it )
			{
				if ( *find > currentlevel )
				{
					break;
				}
				find = it;
			}

			if ( levelOffset == 0 )
			{
				return *find;
			}

			int lastGoodMapIndex = *find;
			for ( auto it = find; it != eligibleLevels.end() && levelOffset != 0; ++it )
			{
				lastGoodMapIndex = *it;
				--levelOffset;
			}
			return lastGoodMapIndex;
		}
		else if ( levelOffset < 0 )
		{
			auto find = eligibleLevels.rbegin();
			for ( auto it = eligibleLevels.rbegin(); it != eligibleLevels.rend(); ++it )
			{
				if ( *find < currentlevel )
				{
					break;
				}
				find = it;
			}

			int lastGoodMapIndex = *find;
			for ( auto it = find; it != eligibleLevels.rend() && levelOffset != 0; ++it )
			{
				lastGoodMapIndex = *it;
				++levelOffset;
			}
			return lastGoodMapIndex;
		}
	}

	return -1000;
}
#define CUSTOM_PORTAL_PREVIOUS_POWER my->skill[23]

static bool customExitPlayerMeetsRequirements(
	const Entity* portal,
	int player
)
{
	if ( !portal
		|| player < 0
		|| player >= MAXPLAYERS
		|| client_disconnected[player]
		|| players[player] == nullptr
		|| players[player]->entity == nullptr
		|| stats[player] == nullptr )
	{
		return false;
	}

	const int mode = portal->portalCustomRequirementMode;

	if ( mode == 0 )
	{
		return true;
	}

	const bool raceMatches =
		portal->portalCustomRequiredRace == -1
		|| stats[player]->playerRace
			== portal->portalCustomRequiredRace;

	const bool classMatches =
		portal->portalCustomRequiredClass == -1
		|| client_classes[player]
			== portal->portalCustomRequiredClass;

	switch ( mode )
	{
		case 1:
			return raceMatches;

		case 2:
			return classMatches;

		case 3:
			return raceMatches && classMatches;

		case 4:
			return raceMatches || classMatches;

		default:
			return true;
	}
}

void actCustomPortal(Entity* my)
{
	int playercount = 0;
	int i, c;

	if ( my->ticks == 1 )
	{
		my->createWorldUITooltip();
		memset(mpPokeCooldown, 0, sizeof(mpPokeCooldown));
	}

	if ( multiplayer != CLIENT )
	{
		if ( my->flags[INVISIBLE] )
		{
			if ( my->skill[28] != 0 )
			{
				if ( my->skill[28] == 2 )
				{
					// powered on.
					if ( !my->portalFireAnimation && my->portalCustomSpriteAnimationFrames > 0 )
					{
						Entity* timer = createParticleTimer(my, 100, 174);
						timer->particleTimerCountdownAction = PARTICLE_TIMER_ACTION_SPAWN_PORTAL;
						timer->particleTimerCountdownSprite = 174;
						timer->particleTimerEndAction = PARTICLE_EFFECT_PORTAL_SPAWN;
						serverSpawnMiscParticles(my, PARTICLE_EFFECT_PORTAL_SPAWN, 174);
						my->portalFireAnimation = 1;
					}
				}
			}
		}
	}
	else
	{
		if ( my->flags[INVISIBLE] )
		{
			return;
		}
	}

	if ( !my->portalInit )
	{
		my->portalInit = 1;
		if ( my->portalCustomSpriteAnimationFrames > 0 )
		{
			my->light = addLight(my->x / 16, my->y / 16, "portal_purple");
		}
	}

	if ( my->portalCustomSpriteAnimationFrames > 0 )
	{
		my->portalAmbience--;
		if ( my->portalAmbience <= 0 )
		{
			my->portalAmbience = TICKS_PER_SECOND * 2; // portal whirr
			playSoundEntityLocal(my, 154, 128);
		}
	}
	else
	{
#ifdef USE_FMOD
		if ( my->portalAmbience == 0 )
		{
			my->portalAmbience--;
			my->stopEntitySound();
			my->entity_sound = playSoundEntityLocal(my, 149, 64);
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
		my->portalAmbience--;
		if ( my->portalAmbience <= 0 )
		{
			my->portalAmbience = TICKS_PER_SECOND * 30; // trap hum
			playSoundEntityLocal(my, 149, 64);
		}
#endif
	}


	if ( my->portalCustomSpriteAnimationFrames > 0 )
	{
		my->yaw += 0.01; // rotate slowly on my axis
		my->sprite = my->portalCustomSprite + (my->ticks / 20) % my->portalCustomSpriteAnimationFrames; // animate
	}
	else
	{
		my->sprite = my->portalCustomSprite;
	}

if ( multiplayer == CLIENT )
{
	return;
}

bool activatedByPower = false;
int powerActivator = -1;

if ( my->portalCustomActivateOnPower )
{
	const bool currentlyPowered =
		my->skill[28] == 2; // CIRCUIT_ON

	activatedByPower =
		currentlyPowered
		&& CUSTOM_PORTAL_PREVIOUS_POWER == 0;
	CUSTOM_PORTAL_PREVIOUS_POWER =
		currentlyPowered ? 1 : 0;

	if ( activatedByPower )
	{
		double nearestDistanceSquared = (TOUCHRANGE + 1.0) * (TOUCHRANGE + 1.0);

		for ( int player = 0; player < MAXPLAYERS; ++player )
		{
			if ( client_disconnected[player]
				|| players[player] == nullptr
				|| players[player]->entity == nullptr )
			{
				continue;
			}

			const double dx = my->x - players[player]->entity->x;
			const double dy = my->y - players[player]->entity->y;
			const double playerDistanceSquared = dx * dx + dy * dy;

			if ( playerDistanceSquared <= TOUCHRANGE * TOUCHRANGE
	&& playerDistanceSquared < nearestDistanceSquared
	&& customExitPlayerMeetsRequirements(my, player) )
{
			nearestDistanceSquared = playerDistanceSquared;
	powerActivator = player;
}

		}
		// Power cannot use the exit unless a player is beside it.
		if ( powerActivator < 0 )
		{
			activatedByPower = false;
		}
	}
}
else
{
	CUSTOM_PORTAL_PREVIOUS_POWER = 0;
}

// step through portal
for ( i = 0; i < MAXPLAYERS; i++ )
	{
const bool playerTriedInteraction =
	(selectedEntity[i] == my || client_selected[i] == my)
	&& inrange[i];

const bool playerMeetsRequirements =
	customExitPlayerMeetsRequirements(my, i);

if ( multiplayer == SERVER && playerTriedInteraction )
{
	const double interactionDistance = players[i] && players[i]->entity
		? entityDist(my, players[i]->entity)
		: -1.0;
	printlog(
		"[Custom Exit] Player %d interaction reached UID %u on map '%s' (distance %.2f, eligible=%s, invisible=%s, circuit=%d, destination tunnel=%d).",
		i, my->getUID(), map.name, interactionDistance,
		playerMeetsRequirements ? "yes" : "no",
		my->flags[INVISIBLE] ? "yes" : "no",
		my->skill[28], my->portalCustomDestinationTunnelID);
}

if ( playerTriedInteraction && !playerMeetsRequirements )
{
	messagePlayer(
		i,
		MESSAGE_INTERACTION,
		"You do not meet this exit's requirements."
	);
}

const bool activatedByInteraction =
	playerTriedInteraction
	&& playerMeetsRequirements;

			const bool activatedForThisPlayer =
				activatedByPower
				&& i == powerActivator;

			if ( activatedByInteraction || activatedForThisPlayer )
			{
				if ( multiplayer == SERVER )
				{
					// Automatia transitions are player-specific. Other occupants
					// remain in this instance and must not gate this exit.
					playercount = 1;
				}
				for ( c = 0; multiplayer != SERVER && c < MAXPLAYERS; c++ )
				{
					if ( client_disconnected[c] || players[c] == nullptr || players[c]->entity == nullptr )
					{
						continue;
					}
					else
					{
						playercount++;
					}
					if ( (my->x - players[c]->entity->x) * (my->x - players[c]->entity->x)
						+ (my->y - players[c]->entity->y) * (my->y - players[c]->entity->y) > TOUCHRANGE * TOUCHRANGE )
					{
						sendMinimapPing(i, my->x / 16.0, my->y / 16.0);
						messagePlayer(i, MESSAGE_INTERACTION, Language::get(505)); // "you must assemble your party"
						if (ticks - mpPokeCooldown[i] >= TICKS_PER_SECOND * 3) {
							for (int j = 0; j < MAXPLAYERS; ++j) {
								if (!client_disconnected[j] && j != i) {
									// "so-and-so wants to leave the level"
									messagePlayerColor(j, MESSAGE_INTERACTION, playerColor(i, colorblind_lobby, false),
										Language::get(509), stats[i]->name);
								}
							}
							mpPokeCooldown[i] = ticks;
						}
						return;
					}
				}
				if ( playercount == 1 )
				{
					messagePlayer(i, MESSAGE_INTERACTION, Language::get(506));
				}
				else
				{
					messagePlayer(i, MESSAGE_INTERACTION, Language::get(507));
				}
				loadnextlevel = true;

				// Remember which tunnel end should receive the players after
				// the destination map finishes loading.
				loadCustomNextTunnelID =
					my->portalCustomDestinationTunnelID;

				printlog(
					"[Custom Tunnel] Leaving tunnel ID %d, requesting destination tunnel ID %d.",
					my->portalCustomTunnelID,
					loadCustomNextTunnelID
				);

				Compendium_t::Events_t::previousCurrentLevel = currentlevel;
				Compendium_t::Events_t::previousSecretlevel = secretlevel;
				skipLevelsOnLoad = 0;

				if ( gameModeManager.getMode() == GameModeManager_t::GAME_MODE_TUTORIAL )
				{
					std::string mapname = map.name;
					if ( mapname.find("Tutorial Hub") == std::string::npos
						&& mapname.find("Tutorial ") != std::string::npos )
					{
						achievementObserver.updatePlayerAchievement(clientnum, AchievementObserver::BARONY_ACH_DIPLOMA, AchievementObserver::DIPLOMA_LEVEL_COMPLETE);
						achievementObserver.updatePlayerAchievement(clientnum, AchievementObserver::BARONY_ACH_BACK_TO_BASICS, AchievementObserver::BACK_TO_BASICS_LEVEL_COMPLETE);
						int number = stoi(mapname.substr(mapname.find("Tutorial ") + strlen("Tutorial "), 2));
						auto& tutorialLevels = gameModeManager.Tutorial.levels;
						if ( number >= 1 && number < tutorialLevels.size() )
						{
							if ( number == 1 )
							{
								if ( !gameModeManager.Tutorial.firstTutorialCompleted )
								{
									gameModeManager.Tutorial.showFirstTutorialCompletedPrompt = true;
									gameModeManager.Tutorial.firstTutorialCompleted = true;
								}
							}
							if ( tutorialLevels.at(number).completionTime == 0 )
							{
								tutorialLevels.at(number).completionTime = completionTime; // first time score.
							}
							else
							{
								tutorialLevels.at(number).completionTime = std::min(tutorialLevels.at(number).completionTime, completionTime);
							}
							achievementObserver.updateGlobalStat(
								std::min(STEAM_GSTAT_TUTORIAL1_COMPLETED - 1 + number, static_cast<int>(STEAM_GSTAT_TUTORIAL10_COMPLETED)), -1);
							achievementObserver.updateGlobalStat(
								std::min(STEAM_GSTAT_TUTORIAL1_ATTEMPTS - 1 + number, static_cast<int>(STEAM_GSTAT_TUTORIAL10_ATTEMPTS)), -1);
						}
						completionTime = 0;
						gameModeManager.Tutorial.writeToDocument();
						achievementObserver.updatePlayerAchievement(clientnum, AchievementObserver::BARONY_ACH_FAST_LEARNER, AchievementObserver::FAST_LEARNER_TIME_UPDATE);
					}
					else if ( mapname.find("Tutorial Hub") != std::string::npos )
					{
						completionTime = 0;
					}
				}

				if ( my->portalCustomLevelText1 != 0 )
				{
					// we're looking for a specific map name.
					char mapName[64] = "";
					int totalChars = 0;
					for ( int i = 11; i <= 18; ++i ) // starting from my->portalCustomMapText1 to my->portalCustomMapText8, 32 chars
					{
						if ( my->skill[i] != 0 && i != 28 ) // skill[28] is circuit status.
						{
							for ( int c = 0; c < 4; ++c )
							{
								if ( static_cast<char>((my->skill[i] >> (c * 8)) & 0xFF) == '\0'
									&& i != 18 && my->skill[i + 1] != 0 )
								{
									// don't add '\0' termination unless the next skill slot is empty as we have more data to read.
								}
								else
								{
									mapName[totalChars] = static_cast<char>((my->skill[i] >> (c * 8)) & 0xFF);
									++totalChars;
								}
							}
						}
					}
					if ( mapName[totalChars] != '\0' )
					{
						mapName[totalChars] = '\0';
					}
					int levelToJumpTo =
						customPortalLookForMapWithName(
							mapName,
							my->portalNotSecret ? false : true,
							my->portalCustomLevelsToJump
						);

					if ( levelToJumpTo == -1000 )
					{
						// Error resolving the requested map.
						loadnextlevel = false;
						loadCustomNextMap = "";
						loadCustomNextTunnelID = 0;
						skipLevelsOnLoad = 0;

						printlog(
							"[Custom Tunnel] Error resolving destination map '%s'.",
							mapName
						);

						return;
					}
					else if ( levelToJumpTo == -998 )
					{
						// Could not find the map name anywhere.
						loadnextlevel = false;
						loadCustomNextMap = "";
						loadCustomNextTunnelID = 0;
						skipLevelsOnLoad = 0;

						messagePlayer(
							i,
							MESSAGE_MISC,
							"Error: Map %s was not found in the maps folder!",
							mapName
						);

						return;
					}

					/*
					* A custom tunnel always carries its explicit destination map name,
					* even when that map also exists in levels.txt.
					*
					* This makes the server and every client load the exact same .lmp
					* instead of relying on separate level-list resolution.
					*/
					loadCustomNextMap = mapName;

					printlog(
						"[Custom Tunnel] Resolved destination map '%s' with level result %d.",
						loadCustomNextMap.c_str(),
						levelToJumpTo
					);

					if ( multiplayer == SERVER )
					{
						const int destinationLevel =
							levelToJumpTo == -999
							? my->portalCustomLevelsToJump
							: levelToJumpTo;
						if ( queueAutomatiaCustomTransition(
							i,
							mapName,
							my->portalCustomDestinationTunnelID,
							destinationLevel,
							!my->portalNotSecret
						) )
						{
							loadnextlevel = false;
							loadCustomNextMap.clear();
							loadCustomNextTunnelID = 0;
							skipLevelsOnLoad = 0;
							return;
						}
					}

					if ( levelToJumpTo == -999 )
					{
						/*
						* Custom map exists in maps/ but is not listed in levels.txt.
						* customPortalLookForMapWithName() may already have set the same
						* name, but assigning it above makes the behavior explicit.
						*/
						if ( my->portalCustomLevelsToJump - currentlevel > 0 )
						{
							skipLevelsOnLoad =
								my->portalCustomLevelsToJump - currentlevel;
						}
						else
						{
							skipLevelsOnLoad =
								my->portalCustomLevelsToJump
								- currentlevel
								- 1;
						}

						if ( skipLevelsOnLoad == -1 )
						{
							loadingSameLevelAsCurrent = true;
						}

						if ( my->portalNotSecret )
						{
							secretlevel = false;
						}
						else
						{
							secretlevel = true;
						}

						return;
					}

					int levelDifference =
						currentlevel - levelToJumpTo;

					if ( levelDifference == 0
						&& (
							(my->portalNotSecret && !secretlevel)
							|| (!my->portalNotSecret && secretlevel)
						) )
					{
						loadingSameLevelAsCurrent = true;
					}

					if ( levelToJumpTo - currentlevel > 0 )
					{
						skipLevelsOnLoad =
							levelToJumpTo - currentlevel;
					}
					else
					{
						skipLevelsOnLoad =
							levelToJumpTo - currentlevel - 1;
					}

					if ( my->portalNotSecret )
					{
						secretlevel = false;
					}
					else
					{
						secretlevel = true;
					}
				}
				else
				{
					if ( !my->portalNotSecret )
					{
						secretlevel = (secretlevel == false);    // toggle level lists
						skipLevelsOnLoad = -1; // don't skip levels when toggling.
					}
					skipLevelsOnLoad += my->portalCustomLevelsToJump;
				}
				return;
			}
		}
	}
