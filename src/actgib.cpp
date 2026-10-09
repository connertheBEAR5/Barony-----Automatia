/*-------------------------------------------------------------------------------

	BARONY
	File: actgib.cpp
	Desc: behavior function for gibs

	Copyright 2013-2016 (c) Turning Wheel LLC, all rights reserved.
	See LICENSE for details.

-------------------------------------------------------------------------------*/

#include "main.hpp"
#include "game.hpp"
#include "stat.hpp"
#include "monster.hpp"
#include "entity.hpp"
#include "net.hpp"
#include "collision.hpp"
#include "player.hpp"
#include "prng.hpp"
#include "ui/GameUI.hpp"
#include "scores.hpp"

/*-------------------------------------------------------------------------------

	act*

	The following function describes an entity behavior. The function
	takes a pointer to the entity that uses it as an argument.

-------------------------------------------------------------------------------*/

#define GIB_VELX my->vel_x
#define GIB_VELY my->vel_y
#define GIB_VELZ my->vel_z
#define GIB_GRAVITY my->fskill[3]
#define GIB_SHRINK my->fskill[4]
#define GIB_LIFESPAN my->skill[4]
#define GIB_POOF my->skill[5]
#define GIB_LIGHTING my->skill[6]
#define GIB_DMG_MISS my->skill[7]
#define GIB_SWIRL my->fskill[5]
#define GIB_OSC_H my->fskill[6]
#define GIB_VEL_DECAY my->fskill[7]
#define GIB_ORBIT_X my->fskill[8]
#define GIB_ORBIT_Y my->fskill[9]
#define GIB_FOCI_FLOAT1 my->fskill[10]
#define GIB_FOCI_FLOAT2 my->fskill[11]
#define GIB_FOCI_FLOAT3 my->fskill[12]
#define GIB_DELAY_MOVE my->skill[8]
#define GIB_HIT_GROUND my->skill[9]
#define GIB_PLAYER my->skill[11]

void poof(Entity* my) {
    if (GIB_POOF) {
        playSoundEntityLocal(my, 512, 128);
        for (int c = 0; c < 3; ++c) {
            const int x = my->x + local_rng.uniform(-4, 4);
            const int y = my->y + local_rng.uniform(-4, 4);
            const int z = my->z + local_rng.uniform(-4, -1);
            auto poof = spawnPoof(x, y, z, 0.3);
        }
    }
}

void actGib(Entity* my)
{
	my->flags[INVISIBLE] = !spawn_blood && !my->flags[SPRITE] && my->sprite == 5;

	// don't update gibs that have no velocity
	if ( my->z == 8 && fabs(GIB_VELX) < .01 && fabs(GIB_VELY) < .01 )
	{
		poof(my);
		my->removeLightField();
		list_RemoveNode(my->mynode);
		return;
	}

	// remove gibs that have exceeded their life span
	if ( my->ticks > GIB_LIFESPAN && GIB_LIFESPAN )
	{
		if ( GIB_SHRINK > 0.0001 )
		{
			my->scalex -= GIB_SHRINK;
			my->scaley -= GIB_SHRINK;
			my->scalez -= GIB_SHRINK;
			if ( my->scalex < 0.0 )
			{
				poof(my);
				my->removeLightField();
				list_RemoveNode(my->mynode);
				return;
			}
		}
		else
		{
			poof(my);
			my->removeLightField();
			list_RemoveNode(my->mynode);
			return;
		}
	}

	if ( my->flags[OVERDRAW] 
		&& players[clientnum] && players[clientnum]->entity && players[clientnum]->entity->skill[3] != 0 )
	{
		// debug cam, don't draw overdrawn.
		my->flags[INVISIBLE] = true;
	}

	// horizontal motion
	if ( GIB_DELAY_MOVE > 0 )
	{
		--GIB_DELAY_MOVE;
		if ( GIB_LIFESPAN )
		{
			++GIB_LIFESPAN;
		}
	}
	else
	{
		const real_t velocitySquared = GIB_VELX * GIB_VELX + GIB_VELY * GIB_VELY;
		if ( velocitySquared > 0.0 )
		{
			my->yaw += sqrt(velocitySquared) * .05;
		}

		my->x += GIB_VELX;
		my->y += GIB_VELY;
		if ( GIB_VEL_DECAY > 0.001 )
		{
			GIB_VELX = GIB_VELX * GIB_VEL_DECAY;
			GIB_VELY = GIB_VELY * GIB_VEL_DECAY;
		}
		else
		{
			GIB_VELX = GIB_VELX * .95;
			GIB_VELY = GIB_VELY * .95;
		}
	}

	if ( GIB_LIGHTING )
	{
		my->removeLightField();
	}

	if ( my->actGibHitGroundEvent == 1 )
	{
		if ( my->sprite == 245 && my->flags[SPRITE] )
		{
			if ( my->ticks % 5 == 0 )
			{
				spawnGreasePuddleSpawner(my->parent == 0 ? nullptr : uidToEntity(my->parent), my->x, my->y, 30 * TICKS_PER_SECOND);
			}
			if ( GIB_HIT_GROUND == 0 )
			{
				if ( Entity* fx = spawnMagicParticleCustom(my, 245, 1.0, 1.0) )
				{
					fx->ditheringDisabled = true;
					real_t dir = atan2(GIB_VELY, GIB_VELX);
					//dir += local_rng.rand() % 2 == 0 ? PI / 32 : -PI / 32;
					fx->vel_x = GIB_VELX * 0.05;
					fx->vel_y = GIB_VELY * 0.05;
					fx->flags[BRIGHT] = true;
					fx->pitch = PI / 2;
					fx->roll = 0.0;
					fx->yaw = dir;
					fx->vel_z = 0.0;
					fx->flags[SPRITE] = true;
				}
			}
		}
	}

	// gravity
	if ( my->z < 8 )
	{
		if ( GIB_DELAY_MOVE == 0 )
		{
			GIB_VELZ += GIB_GRAVITY;
			my->z += GIB_VELZ;

			my->roll += 0.1;
		}

		if ( GIB_LIGHTING && my->flags[SPRITE] && my->sprite >= 180 && my->sprite <= 184 )
		{
			const char* lightname = nullptr;
			switch ( my->sprite )
			{
			case 180:
				lightname = "magic_spray_green_flicker";
				break;
			case 181:
				lightname = "magic_spray_blue_flicker";
				break;
			case 182:
				lightname = "magic_spray_orange_flicker";
				break;
			case 183:
				lightname = "magic_spray_purple_flicker";
				break;
			case 184:
				lightname = "magic_spray_white_flicker";
				break;
			default:
				break;
			}
			my->light = addLight(my->x / 16, my->y / 16, lightname);
		}
	}
	else
	{
		if ( my->x >= 0 && my->y >= 0 && my->x < map.width << 4 && my->y < map.height << 4 )
		{
			const int mapx = static_cast<int>(my->x) >> 4;
			const int mapy = static_cast<int>(my->y) >> 4;
			if ( !map.tileAt(mapx, mapy, FLOORLAYER, my->playableFloor) )
			{
				GIB_VELZ += GIB_GRAVITY;
				my->z += GIB_VELZ;
				my->roll += 0.1;
			}
			else
			{
				if ( GIB_HIT_GROUND == 0 )
				{
					GIB_HIT_GROUND = 1;
					if ( my->sprite >= 1895 && my->sprite <= 1903 )
					{
						spawnMiscPuddle(my, my->x, my->y, my->sprite + 8);
						my->removeLightField();
						list_RemoveNode(my->mynode);
						return;
					}
				}
				GIB_VELZ = 0;
				my->z = 8;
				my->roll = PI / 2.0;
			}
		}
		else
		{
			GIB_VELZ += GIB_GRAVITY;
			my->z += GIB_VELZ;
			my->roll += 0.1;
		}
	}

	// gibs disappear after falling to a certain point
	if ( my->z > 128 )
	{
	    poof(my);
		my->removeLightField();
		list_RemoveNode(my->mynode);
		return;
	}
}

void actFociGib(Entity* my)
{
	static const std::array<real_t, TICKS_PER_SECOND / 2 + 1> vortexRatios = []
	{
		std::array<real_t, TICKS_PER_SECOND / 2 + 1> values{};
		constexpr real_t vortexTime = 0.5 * TICKS_PER_SECOND;
		for ( std::size_t phase = 0; phase < values.size(); ++phase )
		{
			values[phase] = 2.0 + 2.0 * sin((-PI / 2) + PI * static_cast<real_t>(phase) / vortexTime);
		}
		return values;
	}();

	static thread_local std::vector<list_t*> nearbyTileLists;
	const Uint32 myUid = my->getUID();
	// remove gibs that have exceeded their life span
	//if ( multiplayer != CLIENT )
	{
		if ( my->ticks > GIB_LIFESPAN && GIB_LIFESPAN )
		{
			if ( GIB_SHRINK > 0.0001 )
			{
				my->scalex -= GIB_SHRINK;
				my->scaley -= GIB_SHRINK;
				my->scalez -= GIB_SHRINK;
				if ( my->scalex < 0.0 )
				{
					poof(my);
					my->removeLightField();
					list_RemoveNode(my->mynode);
					return;
				}
			}
			else
			{
				poof(my);
				my->removeLightField();
				list_RemoveNode(my->mynode);
				return;
			}
		}
	}

//#ifdef USE_FMOD
//	if ( my->entity_sound )
//	{
//		bool isPlaying = false;
//		my->entity_sound->isPlaying(&isPlaying);
//		if ( isPlaying )
//		{
//			FMOD_VECTOR position;
//			position.x = (float)(my->x / (real_t)16.0);
//			position.y = (float)(0.0);
//			position.z = (float)(my->y / (real_t)16.0);
//			fmod_result = my->entity_sound->set3DAttributes(&position, nullptr);
//		}
//	}
//#endif

	Entity* parent = uidToEntity(my->parent);
	Stat* parentStats = multiplayer != CLIENT && parent ? parent->getStats() : nullptr;

	// horizontal motion
	//if ( multiplayer != CLIENT )
	{
		if ( GIB_DELAY_MOVE > 0 )
		{
			--GIB_DELAY_MOVE;
			if ( GIB_LIFESPAN )
			{
				++GIB_LIFESPAN;
			}
		}
		else
		{
			my->focalx = 0.0;
			my->focaly = 0.0;
			bool tryHitEntity = false;

			if ( GIB_SWIRL > 0.00001 )
			{
				my->yaw += GIB_SWIRL;
				Uint32 vortexStart = TICKS_PER_SECOND / 8;
				if ( my->ticks >= vortexStart )
				{
					real_t vortexTime = 0.5 * TICKS_PER_SECOND;
					const Uint32 vortexPhase = std::min((Uint32)vortexTime, my->ticks - vortexStart);
					real_t ratio = vortexRatios[vortexPhase];
					const real_t yawCos = cos(my->yaw);
					const real_t yawSin = sin(my->yaw);
					my->focalx += ratio * yawCos;
					my->focaly += ratio * yawSin;
				}
			}
			else
			{
				if ( my->actGibMagicParticle > 0 )
				{
					const real_t horizontalVelocitySquared = GIB_VELX * GIB_VELX + GIB_VELY * GIB_VELY;
					const real_t horizontalSpeed = horizontalVelocitySquared > 1.0 ? sqrt(horizontalVelocitySquared) : 1.0;
					my->pitch = atan(my->vel_z / horizontalSpeed);

					if ( my->sprite == 2153 || my->sprite == 2155 )
					{
						if ( my->ticks % 4 == 0 )
						{
							my->roll += PI / 2;// (local_rng.rand() % 8)* PI / 2;
						}
						my->focalx = 4.0;
						my->flags[INVISIBLE] = true;
					}
					else if ( my->sprite >= 233 && my->sprite <= 244 )
					{
						if ( my->ticks % 4 == 0 )
						{
							if ( my->sprite < 244 )
							{
								++my->sprite;
							}
						}
					}
					else if ( my->sprite == 2154 )
					{
						my->x = GIB_ORBIT_X;
						my->y = GIB_ORBIT_Y;

						real_t scale = 2.0;
						GIB_FOCI_FLOAT2 += 0.2;
						real_t ratio = scale + scale * sin(GIB_FOCI_FLOAT2);
						const real_t orbitOffsetSin = sin(std::min(PI, GIB_FOCI_FLOAT2));
						const real_t orbitInsetSin = sin(std::min(PI, GIB_FOCI_FLOAT2 * 0.4));

						real_t dir = atan2(my->vel_y, my->vel_x);
						const real_t dirCos = cos(dir);
						const real_t dirSin = sin(dir);
						my->x -= 2.0 * dirCos * orbitOffsetSin;
						my->y -= 2.0 * dirSin * orbitOffsetSin;

						if ( GIB_FOCI_FLOAT1 == 0 )
						{
							GIB_FOCI_FLOAT1 = -1 + ((local_rng.rand() % 2) ? 2 : 0);
						}

						my->x -= 4.0 * GIB_FOCI_FLOAT1 * dirSin * orbitInsetSin;
						my->y += 4.0 * GIB_FOCI_FLOAT1 * dirCos * orbitInsetSin;

						if ( GIB_FOCI_FLOAT2 >= PI )
						{
							//GIB_ORBIT_X += my->vel_x;
							//GIB_ORBIT_Y += my->vel_y;

							real_t dist = clipMove(&GIB_ORBIT_X, &GIB_ORBIT_Y, my->vel_x, my->vel_y, my);
							if ( multiplayer != CLIENT )
							{
								if ( dist < 0.0 || dist * dist != my->vel_x * my->vel_x + my->vel_y * my->vel_y )
								{
									if ( hit.entity )
									{
										tryHitEntity = true;
									}
								}
							}
						}
						else
						{
							/*if ( parent )
							{
								GIB_ORBIT_X = parent->x;
								GIB_ORBIT_Y = parent->y;
							}*/
						}

						GIB_FOCI_FLOAT3 += 0.3;
						my->focalz = 0.25;
						my->roll = fmod(GIB_FOCI_FLOAT3, 2 * PI);
					}
				}
			}

			if ( abs(GIB_OSC_H) > 0.00001 )
			{
				Uint32 vortexStart = 0;// TICKS_PER_SECOND / 8;
				if ( my->ticks >= vortexStart )
				{
					//my->yaw = atan2(my->vel_y, my->vel_x);
					real_t vortexTime = 0.2 * TICKS_PER_SECOND;
					real_t magnitude = GIB_OSC_H;
					real_t ratio = magnitude * sin((PI) * ((my->ticks - vortexStart) / vortexTime));
					my->focalx += ratio;
				}
			}

			bool doMove = true;
			if ( my->sprite == 2154 /*&& GIB_FOCI_FLOAT2 < PI*/ )
			{
				doMove = false;
			}
			else
			{
				real_t dist = clipMove(&my->x, &my->y, my->vel_x, my->vel_y, my);
				if ( multiplayer != CLIENT )
				{
					if ( dist < 0.0 || dist * dist != my->vel_x * my->vel_x + my->vel_y * my->vel_y )
					{
						if ( hit.entity )
						{
							tryHitEntity = true;
						}
					}
				}
			}

			if ( multiplayer != CLIENT )
			{
				spell_t* spell = nullptr;
				if ( my->children.first && my->children.first->element )
				{
					spell = (spell_t*)(my->children.first->element);
				}
				const bool nonCreatureDamage = spell && spell->ID != SPELL_FOCI_SNOW;

				/*Entity* particle = spawnMagicParticle(my);
				particle->sprite = 942;
				particle->x = my->x + my->sizex;
				particle->y = my->y + my->sizey;
				particle->z = 0;

				particle = spawnMagicParticle(my);
				particle->sprite = 942;
				particle->x = my->x - my->sizex;
				particle->y = my->y + my->sizey;
				particle->z = 0;

				particle = spawnMagicParticle(my);
				particle->sprite = 942;
				particle->x = my->x + my->sizex;
				particle->y = my->y - my->sizey;
				particle->z = 0;

				particle = spawnMagicParticle(my);
				particle->sprite = 942;
				particle->x = my->x - my->sizex;
				particle->y = my->y - my->sizey;
				particle->z = 0;*/

				TileEntityList.getEntitiesWithinRadiusAroundEntity(my, 1, nearbyTileLists);
				for ( std::vector<list_t*>::iterator it = nearbyTileLists.begin(); it != nearbyTileLists.end() && spell; ++it )
				{
					list_t* currentList = *it;
					bool lastEntity = false;
					for ( node_t* node = currentList->first;; )
					{
						Entity* entity = nullptr;
						if ( node == nullptr ) // at the end of the list try the hit.entity from clipMove
						{
							lastEntity = true;
							if ( tryHitEntity )
							{
								entity = hit.entity;
								tryHitEntity = false;
							}
							else
							{
								break;
							}
						}
						else
						{
							entity = (Entity*)node->element;
							node = node->next;
						}
						if ( entity == parent || entity == my )
						{
							continue;
						}
						const auto entityBehavior = entity->behavior;

						if ( entityBehavior != &actMonster
							&& !entity->isInertMimic()
							&& entityBehavior != &actPlayer )
						{
							if ( nonCreatureDamage )
							{
								if ( entityBehavior != &actDoor
									&& entityBehavior != &::actIronDoor
									&& !entity->isColliderDamageableByMagic()
									&& entityBehavior != &::actChest
									&& entityBehavior != &::actFurniture )
								{
									if ( (spell->ID == SPELL_FOCI_FIRE || spell->ID == SPELL_BREATHE_FIRE) )
									{
										if ( entityBehavior == &actBell || entityBehavior == &actGreasePuddleSpawner )
										{
											if ( entityInsideEntity(entity, my) )
											{
												if ( entity->SetEntityOnFire(parent) && entity->flags[BURNING] )
												{
													if ( entityBehavior == &actBell )
													{
														if ( parent && parent->behavior == &actPlayer )
														{
															entity->skill[13] = parent->getUID(); // burning inflicted by for bell
															if ( parent->behavior == &actPlayer )
															{
																messagePlayer(parent->skill[2], MESSAGE_INTERACTION, Language::get(6297));
															}
														}
													}
												}
											}
										}
									}
									continue;
								}
							}
							else
							{
								continue;
							}
						}

						if ( !lastEntity && !entityInsideEntity(entity, my) )
						{
							continue;
						}

						auto hitprops = getParticleEmitterHitProps(myUid, entity);
						if ( hitprops )
						{
							if ( hitprops->hits > 0 )
							{
								continue;
							}
						}

						if ( Stat* entityStats = entity->getStats() )
						{
							if ( !entity->monsterIsTargetable(nonCreatureDamage ? true : false, entityStats) )
							{
								if ( hitprops )
								{
									hitprops->hits++;
								}
								continue;
							}

							//if ( !(svFlags & SV_FLAG_FRIENDLYFIRE) )
							{
								if ( parent && parent->checkFriend(entity, parentStats, entityStats)
									&& parent->friendlyFireProtection(entity, entityStats) )
								{
									if ( hitprops )
									{
										hitprops->hits++;
									}
									continue;
								}
							}
						}
						else if ( entity->flags[PASSABLE] )
						{
							if ( hitprops )
							{
								hitprops->hits++;
							}
							continue;
						}

						Uint32 targetUid = entity->getUID();
						if ( Entity* entity = newEntityWithSpatialContext(my->sprite, 1, map.entities, nullptr, my) )
						{
							entity->behavior = &actMagicMissile;
							entity->x = my->x;
							entity->y = my->y;
							entity->z = my->z;
							entity->yaw = my->yaw;
							const real_t yawCos = cos(my->yaw);
							const real_t yawSin = sin(my->yaw);
							entity->vel_x = yawCos;
							entity->vel_y = yawSin;
							entity->parent = parent ? parent->getUID() : 0;

							entity->flags[INVISIBLE] = true;
							entity->flags[PASSABLE] = true;
							entity->flags[NOUPDATE] = true;
							entity->flags[UPDATENEEDED] = false;
							entity->flags[UNCLICKABLE] = true;

							entity->skill[4] = 0; // life start
							entity->skill[5] = 2; //lifetime
							entity->actmagicSpray = 2;
							entity->actmagicOrbitHitTargetUID4 = targetUid;
							entity->actmagicReflectionCount = my->actmagicReflectionCount;
							entity->actmagicSpellbookBonus = my->actmagicSpellbookBonus;
							entity->actmagicFromSpellbook = my->actmagicFromSpellbook;

							node_t* node = list_AddNodeFirst(&entity->children);
							node->element = copySpell(spell);
							((spell_t*)node->element)->caster = parent ? parent->getUID() : 0;
							node->deconstructor = &spellDeconstructor;
							node->size = sizeof(spell_t);

							--entity_uids;
							entity->setUID(-3);
						}
						
						if ( hitprops )
						{
							hitprops->hits++;
						}
					}
				}
			}

			if ( my->sprite == 2154 )
			{
				// no decay
			}
			else if ( GIB_VEL_DECAY > 0.001 )
			{
				GIB_VELX = GIB_VELX * GIB_VEL_DECAY;
				GIB_VELY = GIB_VELY * GIB_VEL_DECAY;
			}
			else
			{
				GIB_VELX = GIB_VELX * .95;
				GIB_VELY = GIB_VELY * .95;
			}
		}
	}

	if ( GIB_LIGHTING )
	{
		my->removeLightField();
	}

	if ( my->actGibMagicParticle > 0 )
	{
		if ( my->sprite == 2154 )
		{
			if ( GIB_FOCI_FLOAT2 < PI )
			{
			}
			else
			{
				int sprite = my->actGibMagicParticle;
				if ( local_rng.rand() % 2 == 0 )
				{
					sprite = 260;
				}
				if ( Entity* fx = spawnMagicParticleCustom(my, sprite, my->scalex, sprite == 260 ? 1.0 : 5.0) )
				{
					fx->flags[SPRITE] = true;// my->flags[SPRITE];
					fx->ditheringDisabled = true;
					fx->fskill[1] = 0.1; // decay size
					fx->focalx = my->focalx;
					fx->focaly = my->focaly;
					fx->focalz = my->focalz;

					const real_t velocitySquared = my->vel_x * my->vel_x + my->vel_y * my->vel_y;
					if ( velocitySquared > 0.0 )
					{
						const real_t inverseSpeed = 1.0 / sqrt(velocitySquared);
						fx->x -= 4.0 * my->vel_x * inverseSpeed;
						fx->y -= 4.0 * my->vel_y * inverseSpeed;
					}
					else
					{
						fx->x -= 4.0;
					}
				}
			}
		}
		else if ( my->sprite == 2153 || my->sprite == 2155 )
		{
			/*if ( ticks % 4 == 0 )
			{
				if ( Entity* particle = spawnMagicParticleCustom(my, 1764, my->scalex * 1.0, 1) )
				{
					particle->z = 6.0;
					particle->x = my->x;
					particle->y = my->y;
					particle->yaw = local_rng.rand() % 360 * PI / 180;
					particle->vel_x = 0.05 * cos(particle->yaw);
					particle->vel_y = 0.05 * sin(particle->yaw);
					particle->ditheringDisabled = true;
				}
			}*/

			if ( my->ticks % 2 == 0 )
			{
				if ( Entity* fx = spawnMagicParticleCustom(my, my->actGibMagicParticle, my->scalex, 10.0) )
				{
					fx->ditheringDisabled = true;
					fx->fskill[1] = 0.05; // decay size
					fx->focalx = my->focalx;
					fx->focaly = my->focaly;
					fx->focalz = my->focalz;

					fx->roll = my->roll + PI / 2;
				}
			}
		}
		else if ( my->sprite == 2152 || my->sprite == 256 )
		{
			//if ( Entity* fx = spawnMagicParticleCustom(my, my->actGibMagicParticle, 1.0, 1.0) )
			//{
			//	fx->flags[SPRITE] = my->flags[SPRITE];
			//	fx->ditheringDisabled = true;
			//	fx->fskill[1] = 0.05; // decay size
			//	fx->focalx = my->focalx;
			//	fx->focaly = my->focaly;
			//	fx->focalz = my->focalz;

			//	real_t dir = atan2(my->vel_y, my->vel_x);
			//	fx->x -= 2.0 * cos(dir);
			//	fx->y -= 2.0 * sin(dir);
			//}
			if ( Entity* fx = spawnMagicParticleCustom(my, 256, 1.0, 1.0) )
			{
				fx->flags[SPRITE] = true;
				fx->ditheringDisabled = true;
				fx->fskill[1] = 0.05; // decay size
				fx->focalx = my->focalx;
				fx->focaly = my->focaly;
				fx->focalz = my->focalz;

				const real_t velocitySquared = my->vel_x * my->vel_x + my->vel_y * my->vel_y;
				if ( velocitySquared > 0.0 )
				{
					const real_t inverseSpeed = 1.0 / sqrt(velocitySquared);
					fx->x -= 2.0 * my->vel_x * inverseSpeed;
					fx->y -= 2.0 * my->vel_y * inverseSpeed;
				}
				else
				{
					fx->x -= 2.0;
				}
			}
		}
		else if ( my->sprite == 2156 )
		{
			my->roll = fmod(my->roll + 0.1, 2 * PI);
			if ( Entity* fx = spawnMagicParticleCustom(my, my->actGibMagicParticle, 1.0, 1.0) )
			{
				fx->flags[SPRITE] = my->flags[SPRITE];
				fx->ditheringDisabled = true;
				fx->fskill[1] = 0.05; // decay size
				fx->focalx = my->focalx;
				fx->focaly = my->focaly;
				fx->focalz = my->focalz;

				const real_t velocitySquared = my->vel_x * my->vel_x + my->vel_y * my->vel_y;
				if ( velocitySquared > 0.0 )
				{
					const real_t inverseSpeed = 1.0 / sqrt(velocitySquared);
					fx->x -= 2.0 * my->vel_x * inverseSpeed;
					fx->y -= 2.0 * my->vel_y * inverseSpeed;
				}
				else
				{
					fx->x -= 2.0;
				}
			}
		}
		else if ( my->sprite >= 233 && my->sprite <= 244 )
		{
			if ( my->ticks % 2 == 0 )
			{
				if ( Entity* fx = spawnMagicParticleCustom(my, my->actGibMagicParticle, 1.0, 1.0) )
				{
					fx->sprite = my->sprite;
					fx->flags[SPRITE] = my->flags[SPRITE];
					fx->ditheringDisabled = true;
					fx->fskill[1] = 0.025; // decay size
					fx->focalx = my->focalx;
					fx->focaly = my->focaly;
					fx->focalz = my->focalz;

					const real_t velocitySquared = my->vel_x * my->vel_x + my->vel_y * my->vel_y;
					if ( velocitySquared > 0.0 )
					{
						const real_t inverseSpeed = 1.0 / sqrt(velocitySquared);
						fx->x -= 2.0 * my->vel_x * inverseSpeed;
						fx->y -= 2.0 * my->vel_y * inverseSpeed;
					}
					else
					{
						fx->x -= 2.0;
					}
				}
			}
		}
		else 
		{
			if ( my->ticks % 2 == 0 )
			{
				if ( Entity* fx = spawnMagicParticleCustom(my, my->actGibMagicParticle, 1.0, 1.0) )
				{
					fx->flags[SPRITE] = true;// = my->flags[SPRITE];
					fx->ditheringDisabled = true;
					fx->fskill[1] = 0.05; // decay size
					fx->focalx = my->focalx;
					fx->focaly = my->focaly;
					fx->focalz = my->focalz;

					const real_t velocitySquared = my->vel_x * my->vel_x + my->vel_y * my->vel_y;
					if ( velocitySquared > 0.0 )
					{
						const real_t inverseSpeed = 1.0 / sqrt(velocitySquared);
						fx->x -= 2.0 * my->vel_x * inverseSpeed;
						fx->y -= 2.0 * my->vel_y * inverseSpeed;
					}
					else
					{
						fx->x -= 2.0;
					}
				}
			}
		}
	}

	// gravity
	if ( GIB_DELAY_MOVE == 0 )
	{
		GIB_VELZ += GIB_GRAVITY;
		my->z += GIB_VELZ;
	}

	if ( GIB_LIGHTING )
	{
		my->removeLightField();
		const char* lightname = nullptr;
		if ( my->ticks > 0 && my->ticks % 12 == 0 && flickerLights )
		{
			my->light = addLight(my->x / 16, my->y / 16, magicLightColorForSprite(my, my->sprite, true));
		}
		else
		{
			my->light = addLight(my->x / 16, my->y / 16, magicLightColorForSprite(my, my->sprite, false));
		}
	}
}

void actDamageGib(Entity* my)
{
	my->flags[INVISIBLE] = !spawn_blood && !my->flags[SPRITE] && my->sprite == 5;

	// don't update gibs that have no velocity
	if ( my->z >= 8 )
	{
		list_RemoveNode(my->mynode);
		return;
	}

	// remove gibs that have exceeded their life span
	if ( my->ticks > GIB_LIFESPAN && GIB_LIFESPAN )
	{
		list_RemoveNode(my->mynode);
		return;
	}

	// horizontal motion
	const real_t velocitySquared = GIB_VELX * GIB_VELX + GIB_VELY * GIB_VELY;
	if ( velocitySquared > 0.0 )
	{
		my->yaw += sqrt(velocitySquared) * .05;
	}
	my->x += GIB_VELX;
	my->y += GIB_VELY;
	GIB_VELX = GIB_VELX * .95;
	GIB_VELY = GIB_VELY * .95;

	if ( my->skill[3] == DMG_WEAKER || my->skill[3] == DMG_WEAKEST || my->skill[3] == DMG_MISS || my->skill[3] == DMG_GUARD )
	{
		real_t scale = 0.2;
		if ( my->ticks > 10 )
		{
			scale *= 1.0 - 0.5 * (std::min((int)my->ticks - 10, 20)) / 20.0;
		}
		my->scalex = scale;
		my->scaley = scale;
		my->scalez = scale;
	}
	else if ( my->skill[3] == DMG_STRONGER
		|| my->skill[3] == DMG_STRONGEST
		|| my->skill[3] == DMG_GUARD
		|| my->skill[3] == DMG_MISS )
	{
		real_t scale = 0.2;
		auto& anim = EnemyHPDamageBarHandler::damageGibAnimCurves[DMG_DEFAULT];
		if ( my->ticks >= anim.size() )
		{
			scale *= anim[anim.size() - 1] / 100.0;
		}
		else
		{
			scale *= anim[my->ticks] / 100.0;
		}
		if ( my->skill[3] == DMG_MISS || my->skill[3] == DMG_GUARD )
		{
			scale = 0.2;
		}
		my->scalex = scale;
		my->scaley = scale;
		my->scalez = scale;

		//GIB_VELX = GIB_VELX * .95;
		//GIB_VELY = GIB_VELY * .95;

		GIB_VELZ += GIB_GRAVITY / 2;
		if ( my->ticks < anim.size() )
		{
			if ( GIB_VELZ >= -.001 )
			{
				GIB_VELZ = -0.001;
			}
		}
		my->z += GIB_VELZ;

		if ( my->ticks > anim.size() + 10 )
		{
			list_RemoveNode(my->mynode);
			return;
		}

		return;
	}

	// gravity
	if ( my->z < 8 )
	{
		GIB_VELZ += GIB_GRAVITY;
		my->z += GIB_VELZ;
		my->roll += 0.1;
	}
	else
	{
		if ( my->x >= 0 && my->y >= 0 && my->x < map.width << 4 && my->y < map.height << 4 )
		{
			const int mapx = static_cast<int>(my->x) >> 4;
			const int mapy = static_cast<int>(my->y) >> 4;
			if ( !map.tileAt(mapx, mapy, FLOORLAYER, my->playableFloor) )
			{
				GIB_VELZ += GIB_GRAVITY;
				my->z += GIB_VELZ;
				my->roll += 0.1;
			}
			else
			{
				GIB_VELZ = 0;
				my->z = 8;
				my->roll = PI / 2.0;
			}
		}
		else
		{
			GIB_VELZ += GIB_GRAVITY;
			my->z += GIB_VELZ;
			my->roll += 0.1;
		}
	}
}

/*-------------------------------------------------------------------------------

	spawnGib

	Spawns a gib with a random velocity for the entity supplied as an
	argument

-------------------------------------------------------------------------------*/

Entity* spawnGib(Entity* parentent, int customGibSprite)
{
	Entity* entity = nullptr;
	Stat* parentstats = nullptr;
	double vel;
	int gibsprite = 5;

	if ( !parentent )
	{
		return nullptr;
	}

	if ( (parentstats = parentent->getStats()) != nullptr )
	{
		if ( multiplayer == CLIENT && customGibSprite == -1 )
		{
			printlog("spawnGib() called on client, got clientstats. Probably bad?");
		}

		if ( customGibSprite != -1 )
		{
			gibsprite = customGibSprite;
		}
		else
		{
			switch ( gibtype[(int)parentstats->type] )
			{
				case 0:
					return nullptr;
				case 1:
					gibsprite = 5;
					break;
				case 2:
					gibsprite = 211;
					break;
				case 3:
				{
					std::string color = MonsterData_t::getKeyFromSprite(parentent->sprite, SLIME);
					if ( color == "slime green" )
					{
						// green blood
						gibsprite = 211;
					}
					else if ( color == "slime blue" )
					{
						// blue blood
						gibsprite = 215;
					}
					else if ( color == "slime red" )
					{
						// todo blood
						gibsprite = 1401;
					}
					else if ( color == "slime tar" )
					{
						// todo blood
						gibsprite = 1402;
					}
					else if ( color == "slime metal" )
					{
						// todo blood
						gibsprite = 1403;
					}
					break;
				}
				case 4:
					gibsprite = 683;
					break;
				case 5:
					if (parentstats->HP > 0 || parentstats->type == REVENANT_SKULL ) {
						return nullptr;
					}
					gibsprite = 688;
					break;
				//TODO: Gear gibs for automatons, and crystal gibs for golem.
				default:
					gibsprite = 5;
					break;
			}
		}
	}
	else if ( parentent->behavior == &actThrown )
	{
		if ( customGibSprite != -1 )
		{
			gibsprite = customGibSprite;
		}
	}

	entity = newEntityWithSpatialContext(gibsprite, 1, map.entities, nullptr, parentent); //Gib entity.
	if ( !entity )
	{
		return nullptr;
	}
	entity->x = parentent->x;
	entity->y = parentent->y;
	entity->z = local_rng.uniform(8, parentent->z - 4);
	entity->parent = parentent->getUID();
	entity->sizex = 2;
	entity->sizey = 2;
	entity->yaw = (local_rng.rand() % 360) * PI / 180.0;
	entity->pitch = (local_rng.rand() % 360) * PI / 180.0;
	entity->roll = (local_rng.rand() % 360) * PI / 180.0;
	vel = (local_rng.rand() % 10) / 10.f;
	const real_t yawCos = cos(entity->yaw);
	const real_t yawSin = sin(entity->yaw);
	entity->vel_x = vel * yawCos;
	entity->vel_y = vel * yawSin;
	entity->vel_z = -.5;
	entity->fskill[3] = 0.04;
	entity->behavior = &actGib;
    entity->ditheringDisabled = true;
	entity->flags[PASSABLE] = true;
	entity->flags[NOUPDATE] = true;
	entity->flags[UNCLICKABLE] = true;
	entity->flags[INVISIBLE] = !spawn_blood && !entity->flags[SPRITE] && entity->sprite == 5;
	if ( multiplayer != CLIENT )
	{
		entity_uids--;
	}
	entity->setUID(-3);

	return entity;
}

Entity* spawnFociGib(real_t x, real_t y, real_t z, real_t dir, real_t velocityBonus, Uint32 parentUid, int sprite, Uint32 seed)
{
	Entity* my = newEntityWithSpatialContext(sprite, 1, map.entities, nullptr, uidToEntity(parentUid)); //Gib entity.
	if ( !my )
	{
		return nullptr;
	}

	dir = fmod(dir, 2 * PI);

	BaronyRNG rng;
	rng.seedBytes(&seed, sizeof(Uint32));

#ifndef NDEBUG
	static ConsoleVariable<float> cvar_foci_vel("/foci_vel", 1.f);
	static ConsoleVariable<float> cvar_foci_vel_decay("/foci_vel_decay", 0.95);
	static ConsoleVariable<float> cvar_foci_life("/foci_life", 1.f);
	static ConsoleVariable<float> cvar_foci_spread("/foci_spread", 1.f);
	static ConsoleVariable<int> cvar_foci_delay("/foci_delay", 0);
	static ConsoleVariable<bool> cvar_foci_model("/foci_model", false);
	static ConsoleVariable<float> cvar_foci_scale("/foci_scale", 1.f);
	static ConsoleVariable<float> cvar_foci_shrink("/foci_shrink", 0.1);
	static ConsoleVariable<float> cvar_foci_osc_h("/foci_osc_h", 0.0);
	static ConsoleVariable<float> cvar_foci_swirl("/foci_swirl", 0.2);
	static ConsoleVariable<int> cvar_foci_particle("/foci_particle", 0);
	static ConsoleVariable<bool> cvar_foci_invertz("/foci_invertz", false);
	static ConsoleVariable<float> cvar_foci_gravity("/foci_gravity", 1.0);
	static ConsoleVariable<float> cvar_foci_velz("/foci_velz", 1.0);

	real_t foci_vel = *cvar_foci_vel;
	real_t foci_vel_decay = *cvar_foci_vel_decay;
	real_t foci_life = *cvar_foci_life;
	real_t foci_spread = *cvar_foci_spread;
	int foci_delay = *cvar_foci_delay;
	bool foci_model = *cvar_foci_model;
	real_t foci_scale = *cvar_foci_scale;
	real_t foci_shrink = *cvar_foci_shrink;
	real_t foci_osc_h = *cvar_foci_osc_h;
	real_t foci_swirl = *cvar_foci_swirl;
	int foci_particle = *cvar_foci_particle;
	bool foci_invertz = *cvar_foci_invertz;
	real_t foci_gravity = *cvar_foci_gravity;
	real_t foci_velz = *cvar_foci_velz;
#else
	real_t foci_vel = 1.0;
	real_t foci_vel_decay = 0.95;
	real_t foci_life = 1.0;
	real_t foci_spread = 1.0;
	int foci_delay = 0;
	bool foci_model = false;
	real_t foci_scale = 1.0;
	real_t foci_shrink = 0.1;
	real_t foci_osc_h = 0.0;
	real_t foci_swirl = 0.2;
	int foci_particle = 0;
	bool foci_invertz = false;
	real_t foci_gravity = 1.0;
	real_t foci_velz = 1.0;
#endif

	int sfx = 164;
	int vol = 64;

	my->x = x;
	my->y = y;
	my->z = z;
	int lifetime = (0.4 * TICKS_PER_SECOND) + (rng.rand() % 5);
	my->flags[INVISIBLE] = false;

	if ( sprite == 2153 )
	{
		my->flags[INVISIBLE] = true;
		foci_vel = 1.5;
		foci_vel_decay = 0.95;
		foci_life = 1.0;
		foci_spread = 1.0;
		foci_delay = 0;

		sfx = 817 + local_rng.rand() % 2;
		vol = 128;

		foci_model = true;
		foci_scale = 1.0;
		foci_shrink = 0.1;
		foci_osc_h = 0.0;
		foci_swirl = 0.0;

		foci_particle = sprite;
		foci_invertz = false;
		foci_gravity = 1.0;
		foci_velz = 1.0;
	}
	else if ( sprite == 2154 )
	{
		foci_vel = 1.5;
		foci_vel_decay = 0.95;
		foci_life = 1.0;
		foci_spread = 0.25;
		foci_delay = 0;

		sfx = 814;
		vol = 92;

		foci_model = true;
		foci_scale = 1.0;
		foci_shrink = 0.2;
		foci_osc_h = 0.0;
		foci_swirl = 0.0;

		foci_particle = 257;
		foci_invertz = false;
		foci_gravity = 0.0;
		foci_velz = 0.0;

		const real_t dirCos = cos(dir);
		const real_t dirSin = sin(dir);
		my->x += 6.0 * dirCos;
		my->y += 6.0 * dirSin;
		lifetime += 10;
	}
	else if ( sprite == 255 || (sprite >= 233 && sprite <= 244) )
	{
		foci_vel = 1.5;
		foci_vel_decay = 0.95;
		foci_life = 1.0;
		foci_spread = 1.0;
		foci_delay = 0;

		foci_model = false;
		foci_scale = 1.0;
		foci_shrink = 0.1;
		foci_osc_h = 1.0;
		foci_swirl = 0.0;

		foci_particle = sprite;
		foci_invertz = false;
		foci_gravity = 1.0;
		foci_velz = 1.0;
	}
	else if ( sprite == 256 || sprite == 2152 )
	{
		foci_vel = 1.5;
		foci_vel_decay = 0.95;
		foci_life = 1.0;
		foci_spread = 0.5;
		foci_delay = 0;

		sfx = 813;
		vol = 128;

		if ( sprite == 2152 )
		{
			foci_model = true;
		}
		else
		{
			foci_model = false;
		}
		foci_scale = 1.0;
		foci_shrink = 0.1;
		foci_osc_h = 0.0;
		foci_swirl = 0.0;

		foci_particle = sprite;
		foci_invertz = false;
		foci_gravity = -0.2;
		foci_velz = -0.25;
	}
	else if ( sprite == 2156 )
	{
		foci_vel = 1.5;
		foci_vel_decay = 0.95;
		foci_life = 1.0;
		foci_spread = 0.5;
		foci_delay = 0;

		sfx = 815;
		vol = 128;

		foci_model = true;
		foci_scale = 1.0;
		foci_shrink = 0.1;
		foci_osc_h = 0.0;
		foci_swirl = 0.0;

		foci_particle = 2157;
		foci_invertz = false;
		foci_gravity = -0.2;
		foci_velz = -0.25;
	}

	my->parent = parentUid;
	my->behavior = &actFociGib;
	my->ditheringDisabled = true;
	my->flags[SPRITE] = !foci_model;
	my->flags[PASSABLE] = true;
	my->flags[NOUPDATE] = false;
	my->flags[UPDATENEEDED] = false;
	my->flags[UNCLICKABLE] = true;
	my->flags[NOCLIP_CREATURES] = true;
	//my->flags[BRIGHT] = true;
	my->lightBonus = vec4_t{ 0.25f, 0.25f, 0.25f, 0.f };

	my->sizex = 3;
	my->sizey = 3;
	real_t spread = 0.2 * foci_spread;
	my->yaw = dir - spread + ((rng.rand() % 21) * (spread / 10));
	my->pitch = 0.0; //(rng.rand() % 360)* PI / 180.0;
	my->roll = 0.0; //(rng.rand() % 360)* PI / 180.0;
	double vel = velocityBonus + foci_vel * (20 + (rng.rand() % 5)) / 10.f;
	const real_t yawCos = cos(my->yaw);
	const real_t yawSin = sin(my->yaw);
	my->vel_x = vel * yawCos;
	my->vel_y = vel * yawSin;

	/*real_t movementDir = atan2(parent->vel_y, parent->vel_x);
	real_t particleDir = fmod(my->yaw, 2 * PI);
	real_t yawDiff = movementDir - particleDir;
	while ( yawDiff > PI )
	{
		yawDiff -= 2 * PI;
	}
	while ( yawDiff <= -PI )
	{
		yawDiff += 2 * PI;
	}
	messagePlayer(0, MESSAGE_DEBUG, "%.2f", yawDiff);
	if ( abs(yawDiff) <= PI )
	{
		entity->vel_x += parent->vel_x;
		entity->vel_y += parent->vel_y;
	}*/
	my->vel_z = .6;
	my->scalex = foci_scale;
	my->scaley = foci_scale;
	my->scalez = foci_scale;
	real_t gravity = -0.035 - 0.002 * (rng.rand() % 6);
	gravity *= foci_gravity;
	my->vel_z *= foci_velz;
	if ( foci_invertz )
	{
		gravity *= -1;
		my->vel_z *= -0.5;
	}

	// swirl
	if ( foci_swirl > 0.0001 )
	{
		//entity->yaw += (my->ticks % 10) * (2 * PI / 5);
		lifetime += 5;
	}
	lifetime *= foci_life;

	GIB_GRAVITY = gravity;
	GIB_LIGHTING = 1;
	GIB_LIFESPAN = lifetime;
	GIB_DELAY_MOVE = foci_delay; // delay velx/y movement
	GIB_SHRINK = foci_shrink * foci_scale; // shrink at end of life
	GIB_SWIRL = foci_swirl;
	GIB_OSC_H = foci_osc_h;// *((my->ticks % 2) ? 1 : -1);
	GIB_VEL_DECAY = foci_vel_decay;
	my->actGibMagicParticle = foci_particle;
	GIB_ORBIT_X = my->x;
	GIB_ORBIT_Y = my->y;

	playSoundEntityLocal(my, sfx, vol);
//#ifdef USE_FMOD
//	my->entity_sound = playSoundEntityLocal(my, sfx, vol);
//#else
//#endif

	if ( multiplayer == SERVER )
	{
		for ( int c = 1; c < MAXPLAYERS; c++ )
		{
			if ( !serverPlayerCanReceiveEntityUpdates(c, my) )
			{
				continue;
			}
			strcpy((char*)net_packet->data, "FOCI");
			SDLNet_Write32(my->getUID(), &net_packet->data[4]);
			SDLNet_Write16((Sint16)(x * 32), &net_packet->data[8]);
			SDLNet_Write16((Sint16)(y * 32), &net_packet->data[10]);
			SDLNet_Write16((Sint16)(z * 32), &net_packet->data[12]);
			SDLNet_Write16((Sint16)(dir * 256), &net_packet->data[14]);
			SDLNet_Write16((Sint16)(sprite), &net_packet->data[16]);
			SDLNet_Write32(seed, &net_packet->data[18]);
			SDLNet_Write16((Sint16)(velocityBonus * 256), &net_packet->data[22]);
			SDLNet_Write16((Uint16)my->playableFloor, &net_packet->data[24]);
			SDLNet_Write32((Uint32)(my->spatialRevision & 0xffffffffULL), &net_packet->data[26]);
			SDLNet_Write32((Uint32)(my->spatialRevision >> 32), &net_packet->data[30]);
			net_packet->address.host = net_clients[c - 1].host;
			net_packet->address.port = net_clients[c - 1].port;
			net_packet->len = 34;
			sendPacketSafe(net_sock, -1, net_packet, c - 1);
		}
	}

	return my;
}

Entity* spawnDamageGib(Entity* parentent, Sint32 dmgAmount, int gibDmgType, int displayType, bool updateClients)
{
	if ( gibDmgType == DMG_DETECT_MONSTER ) { return nullptr; }
	if ( !parentent )
	{
		return nullptr;
	}

	Entity* entity = newEntityWithSpatialContext(displayType == DamageGibDisplayType::DMG_GIB_SPRITE ? dmgAmount : -1, 1, map.entities, nullptr, parentent);
	if ( !entity )
	{
		return nullptr;
	}
	entity->x = parentent->x;
	entity->y = parentent->y;
	entity->z = parentent->z - 4;
	entity->parent = parentent->getUID();
	entity->sizex = 1;
	entity->sizey = 1;
	real_t vel = (local_rng.rand() % 10) / 20.f;
	entity->vel_z = -.5;
	if ( gibDmgType == DMG_STRONGER || gibDmgType == DMG_STRONGEST || gibDmgType == DMG_MISS || gibDmgType == DMG_GUARD )
	{
		vel = 0.25;
		entity->vel_z = -.4;
	}
	if ( parentent->isDamageableCollider() )
	{
		entity->z -= 4;
	}
	if ( parentent->sprite == 1475 ) // bell
	{
		entity->z += 8.0;
	}
	if ( (parentent->behavior == &actMonster || parentent->behavior == &actDeathGhost) )
	{
		if ( parentent->behavior == &actDeathGhost )
		{
			if ( node_t* node = list_Node(&parentent->children, 2) )
			{
				if ( Entity* entity2 = (Entity*)node->element )
				{
					if ( Entity::getMonsterTypeFromSprite(entity2->sprite) == DUCK_SMALL )
					{
						if ( node_t* node = list_Node(&entity2->children, 2) )
						{
							if ( Entity* entity3 = (Entity*)node->element )
							{
								entity->z = entity3->z - 4;
							}
						}
					}
				}
			}
		}
		else if ( parentent->behavior == &actMonster && Entity::getMonsterTypeFromSprite(parentent->sprite) == DUCK_SMALL )
		{
			if ( node_t* node = list_Node(&parentent->children, 2) )
			{
				if ( Entity* entity2 = (Entity*)node->element )
				{
					entity->z = entity2->z - 4;
				}
			}
		}
	}
	entity->yaw = (local_rng.rand() % 360) * PI / 180.0;
	const real_t yawCos = cos(entity->yaw);
	const real_t yawSin = sin(entity->yaw);
	entity->vel_x = vel * yawCos;
	entity->vel_y = vel * yawSin;
	entity->scalex = 0.2;
	entity->scaley = 0.2;
	entity->scalez = 0.2;
	entity->skill[0] = dmgAmount;
	if ( displayType == DamageGibDisplayType::DMG_GIB_SPRITE )
	{
		entity->scalex = 0.05;
		entity->scaley = 0.05;
		entity->scalez = 0.05;
		entity->skill[0] = 0;
		entity->flags[BRIGHT] = true;
	}
	entity->skill[3] = gibDmgType;
	entity->fskill[3] = 0.04;
	entity->skill[7] = displayType;
	entity->behavior = &actDamageGib;
    entity->ditheringDisabled = true;
	entity->flags[SPRITE] = true;
	entity->flags[PASSABLE] = true;
	entity->flags[NOUPDATE] = true;
	entity->flags[UNCLICKABLE] = true;
	entity->flags[INVISIBLE] = !spawn_blood && !entity->flags[SPRITE] && entity->sprite == 5;
	if ( multiplayer != CLIENT )
	{
		entity_uids--;
	}
	entity->skill[1] = -1;
	if ( parentent->behavior == &actPlayer )
	{
		entity->skill[1] = parentent->skill[2];
	}
	entity->setUID(-3);

	Uint32 color = makeColor(255, 255, 255, 255);
	switch ( (DamageGib)entity->skill[3] )
	{
		case DMG_DEFAULT:
		case DMG_WEAKER:
		case DMG_WEAKEST:
			break;
		case DMG_STRONGER:
			color = makeColor(238, 150, 75, 255);
			break;
		case DMG_STRONGEST:
			color = makeColor(235, 94, 0, 255);
			break;
		case DMG_FIRE:
			break;
		case DMG_BLEED:
			break;
		case DMG_POISON:
			break;
		case DMG_MISS:
		case DMG_GUARD:
			break;
		case DMG_HEAL:
			color = hudColors.characterSheetGreen;
			break;
		case DMG_TODO:
			break;
		default:
			break;
	}
	entity->skill[6] = color;

	if ( updateClients )
	{
		if ( multiplayer == SERVER )
		{
			for ( int c = 1; c < MAXPLAYERS; c++ )
			{
				if ( !serverPlayerCanReceiveEntityUpdates(c, parentent) )
				{
					continue;
				}
				strcpy((char*)net_packet->data, "DMGG");
				SDLNet_Write32(parentent->getUID(), &net_packet->data[4]);
				SDLNet_Write16((Sint16)dmgAmount, &net_packet->data[8]);
				net_packet->data[10] = gibDmgType;
				net_packet->data[11] = displayType;
				net_packet->address.host = net_clients[c - 1].host;
				net_packet->address.port = net_clients[c - 1].port;
				net_packet->len = 12;
				sendPacketSafe(net_sock, -1, net_packet, c - 1);
			}
		}
	}

	return entity;
}

Entity* spawnGibClient(Sint16 x, Sint16 y, Sint16 z, Sint16 sprite)
{
	double vel;

	Entity* entity = newEntity(sprite, 1, map.entities, nullptr); //Gib entity.
	entity->x = x;
	entity->y = y;
	entity->z = z;
	entity->sizex = 2;
	entity->sizey = 2;
	entity->yaw = (local_rng.rand() % 360) * PI / 180.0;
	entity->pitch = (local_rng.rand() % 360) * PI / 180.0;
	entity->roll = (local_rng.rand() % 360) * PI / 180.0;
	vel = (local_rng.rand() % 10) / 10.f;
	if ( sprite >= 1871 && sprite <= 1876 ) // earth sprite
	{
		vel *= 0.1;
	}
	const real_t yawCos = cos(entity->yaw);
	const real_t yawSin = sin(entity->yaw);
	entity->vel_x = vel * yawCos;
	entity->vel_y = vel * yawSin;
	entity->vel_z = -.5;
	entity->fskill[3] = 0.04;
	entity->behavior = &actGib;
	entity->ditheringDisabled = true;
	entity->flags[PASSABLE] = true;
	entity->flags[NOUPDATE] = true;
	entity->flags[UNCLICKABLE] = true;
	entity->flags[INVISIBLE] = !spawn_blood && !entity->flags[SPRITE] && entity->sprite == 5;

	return entity;
}

void serverSpawnGibForClient(Entity* gib)
{
	int c;
	if ( !gib )
	{
		return;
	}
	if ( multiplayer == SERVER )
	{
		for ( c = 1; c < MAXPLAYERS; c++ )
		{
			if ( !serverPlayerCanReceiveEntityUpdates(c, gib) )
			{
				continue;
			}
			strcpy((char*)net_packet->data, "SPGB");
			SDLNet_Write16((Sint16)gib->x, &net_packet->data[4]);
			SDLNet_Write16((Sint16)gib->y, &net_packet->data[6]);
			SDLNet_Write16((Sint16)gib->z, &net_packet->data[8]);
			SDLNet_Write16((Sint16)gib->sprite, &net_packet->data[10]);
			net_packet->data[12] = gib->flags[SPRITE] ? 1 << 0 : 0;
			net_packet->data[12] |= (gib->skill[5] == 1) ? 1 << 1 : 0; // poof
			SDLNet_Write16(gib->playableFloor, &net_packet->data[13]);
			SDLNet_Write32(static_cast<Uint32>(gib->spatialRevision), &net_packet->data[15]);
			SDLNet_Write32(static_cast<Uint32>(gib->spatialRevision >> 32U), &net_packet->data[19]);
			net_packet->address.host = net_clients[c - 1].host;
			net_packet->address.port = net_clients[c - 1].port;
			net_packet->len = 23;
			sendPacketSafe(net_sock, -1, net_packet, c - 1);
		}
	}
}

void spawnGreasePuddleSpawner(Entity* caster, real_t x, real_t y, int duration)
{
	static thread_local std::vector<list_t*> nearbyTileLists;
	if ( multiplayer == CLIENT ) { return; }
	int ox = x / 16;
	int oy = y / 16;
	const PlayableFloorId playableFloor = caster
		? caster->playableFloor
		: activeRuntimePlayableFloor();

	if ( ox >= 0 && ox < map.width && oy >= 0 && oy < map.height )
	{
		if ( !map.tileAt(ox, oy, FLOORLAYER, playableFloor) )
		{
			return;
		}
		TileEntityList.getEntitiesWithinRadius(ox, oy, 0, playableFloor, nearbyTileLists);
		for ( std::vector<list_t*>::iterator it = nearbyTileLists.begin(); it != nearbyTileLists.end(); ++it )
		{
			list_t* currentList = *it;
			for ( node_t* node = currentList->first; node != nullptr; node = node->next )
			{
				Entity* entity = (Entity*)node->element;
				if ( entity->behavior == &actGreasePuddleSpawner && entity->skill[0] > 0 )
				{
					entity->skill[0] = std::max(entity->skill[0], duration);
					return;
				}
			}
		}
		Entity* entity = newEntityWithSpatialContext(1786, 1, map.entities, nullptr, caster); //Blood/gib entity.
		real_t x = ox * 16.0 + 8.0;
		real_t y = oy * 16.0 + 8.0;
		entity->x = x;
		entity->y = y;
		entity->z = 7.5;
		entity->parent = caster ? caster->getUID() : 0;
		entity->behavior = &actGreasePuddleSpawner;
		entity->sizex = 4;
		entity->sizey = 4;
		entity->skill[0] = duration;
		entity->yaw = (local_rng.rand() % 360) * PI / 180.0;
		entity->flags[UPDATENEEDED] = true;
		entity->flags[PASSABLE] = true;
		entity->flags[SPRITE] = true;
		entity->flags[UNCLICKABLE] = true;
		entity->flags[INVISIBLE] = true;
		entity->flags[BURNABLE] = true;
		TileEntityList.addEntity(*entity);
	}
}

void spawnGreasePuddle(Entity* parent, real_t x, real_t y, int duration, int location)
{
	if ( !parent ) { return; }
	int ox = x / 16;
	int oy = y / 16;
	if ( ox >= 0 && ox < map.width && oy >= 0 && oy < map.height )
	{
		Entity* entity = newEntityWithSpatialContext(1784, 1, map.entities, nullptr, parent); //Blood/gib entity.
		real_t x = ox * 16.0 + 8.0;
		real_t y = oy * 16.0 + 8.0;

		static const std::array<std::pair<real_t, real_t>, 8> locationOffsets = []
		{
			const std::array<float, 8> locations = {
				0 * PI / 4,
				5 * PI / 4,
				2 * PI / 4,
				3 * PI / 4,
				4 * PI / 4,
				7 * PI / 4,
				1 * PI / 4,
				6 * PI / 4,
			};
			std::array<std::pair<real_t, real_t>, 8> offsets{};
			for ( std::size_t i = 0; i < offsets.size(); ++i )
			{
				offsets[i] = { 4.0 * cos(locations[i]), 4.0 * sin(locations[i]) };
			}
			return offsets;
		}();

		const auto& locationOffset = locationOffsets[location];
		x += locationOffset.first + 2.0 * (local_rng.rand() % 10) / 10.0;
		y += locationOffset.second + 2.0 * (local_rng.rand() % 10) / 10.0;

		entity->x = x;
		entity->y = y;
		entity->z = 8 + (local_rng.rand() % 20) / 100.0;
		entity->parent = 0;
		entity->sizex = 2;
		entity->sizey = 2;
		entity->behavior = &actGreasePuddle;
		entity->parent = parent->getUID();
		entity->yaw = (local_rng.rand() % 360) * PI / 180.0;
		entity->flags[UPDATENEEDED] = false;
		entity->flags[NOUPDATE] = true;
		entity->flags[PASSABLE] = true;
		entity->flags[UNCLICKABLE] = true;
		if ( multiplayer != CLIENT )
		{
			--entity_uids;
		}
		entity->setUID(-3);
	}
}

void actGreasePuddle(Entity* my)
{
	if ( my->ticks % 10 == 0 )
	{
		if ( my->parent == 0 || !uidToEntity(my->parent) )
		{
			list_RemoveNode(my->mynode);
			return;
		}
	}
}

void actGreasePuddleSpawner(Entity* my)
{
	static thread_local std::vector<list_t*> nearbyTileLists;
	my->flags[INVISIBLE] = true;
	int x = my->x / 16;
	int y = my->y / 16;
	const PlayableFloorId playableFloor = my->playableFloor;
	if ( multiplayer != CLIENT )
	{
		if ( my->flags[BURNING] )
		{
			int player = achievementObserver.checkUidIsFromPlayer(my->parent);
			if ( player >= 0 )
			{
				if ( achievementObserver.playerAchievements[player].hellsKitchen >= 0 )
				{
					achievementObserver.playerAchievements[player].hellsKitchen++;
					if ( achievementObserver.playerAchievements[player].hellsKitchen >= 25 )
					{
						achievementObserver.playerAchievements[player].hellsKitchen = -1;
						steamAchievementClient(player, "BARONY_ACH_HELLS_KITCHEN");
					}
				}
			}
		}

		--my->skill[0];
		if ( my->skill[0] <= 0 )
		{
			if ( x >= 0 && x < map.width && y >= 0 && y < map.height )
			{
				bool foundGrease = false;
				TileEntityList.getEntitiesWithinRadiusAroundEntity(my, 0, nearbyTileLists);
				for ( std::vector<list_t*>::iterator it = nearbyTileLists.begin(); it != nearbyTileLists.end() && !foundGrease; ++it )
				{
					list_t* currentList = *it;
					for ( node_t* node = currentList->first; node != nullptr; node = node->next )
					{
						Entity* entity = (Entity*)node->element;
						if ( entity && entity->behavior == &actGreasePuddleSpawner && entity != my )
						{
							int x2 = entity->x / 16;
							int y2 = entity->y / 16;
							if ( x2 == x && y2 == y )
							{
								foundGrease = true;
								break;
							}
						}
					}
				}

				if ( !foundGrease )
				{
					if ( map.tileHasAttribute(x, y, 0, map_t::TILE_ATTRIBUTE_GREASE, playableFloor) )
					{
						map.setTileAttribute(x, y, 0, map_t::TILE_ATTRIBUTE_GREASE, false, playableFloor);
						serverUpdateMapTileFlag(x, y, 0, 0, map_t::TILE_ATTRIBUTE_GREASE);
					}
				}
			}
			my->removeLightField();
			list_RemoveNode(my->mynode);
			return;
		}
		if ( x >= 0 && x < map.width && y >= 0 && y < map.height )
		{
			if ( !map.tileHasAttribute(x, y, 0, map_t::TILE_ATTRIBUTE_GREASE, playableFloor) )
			{
				map.setTileAttribute(x, y, 0, map_t::TILE_ATTRIBUTE_GREASE, true, playableFloor);
				serverUpdateMapTileFlag(x, y, 0, map_t::TILE_ATTRIBUTE_GREASE, 0);
			}

			const Sint32 floorTile = map.tileAt(x, y, FLOORLAYER, playableFloor);
			const Sint32 baseTile = map.tileAt(x, y, 0, playableFloor);
			if ( lavatiles[baseTile] )
			{
				if ( !my->flags[BURNING] )
				{
					my->SetEntityOnFire(nullptr);
				}
			}

			TileEntityList.getEntitiesWithinRadiusAroundEntity(my, 0, nearbyTileLists);
			Entity* parent = my->parent == 0 ? nullptr : uidToEntity(my->parent);
			Stat* parentStats = parent ? parent->getStats() : nullptr;
			const Uint32 parentUid = parent ? parent->getUID() : 0;
			for ( std::vector<list_t*>::iterator it = nearbyTileLists.begin(); it != nearbyTileLists.end(); ++it )
			{
				list_t* currentList = *it;
				for ( node_t* node = currentList->first; node != nullptr; node = node->next )
				{
					if ( Entity* entity = (Entity*)node->element )
					{
						const auto entityBehavior = entity->behavior;
						const bool entityCanHaveStats = entityBehavior == &actMonster
							|| entityBehavior == &actPlayer
							|| entityBehavior == &actPlayerLimb;
						Stat* entityStats = entityCanHaveStats ? entity->getStats() : nullptr;
						const bool entityTargetable = entityStats
							&& entity->monsterIsTargetable(false, entityStats);
						if ( entityTargetable )
						{
							if ( !entityStats->getEffectActiveUnchecked(EFF_MAGIC_GREASE) || entityStats->EFFECTS_TIMERS[EFF_MAGIC_GREASE] < 1 * TICKS_PER_SECOND )
							{
								entity->setEffect(EFF_MAGIC_GREASE, true, std::max(5 * TICKS_PER_SECOND, entityStats->EFFECTS_TIMERS[EFF_MAGIC_GREASE]),
									true);
							}
						}
						if ( (entityBehavior == &actCampfire && entity->skill[3] > 0 )
							|| entityBehavior == &actTorch )
						{
							my->SetEntityOnFire(nullptr);
						}
						if ( my->flags[BURNING] )
						{
							if ( entity->flags[BURNABLE] && !entity->flags[BURNING] )
							{
								if ( entityStats )
								{
									if ( swimmingtiles[floorTile] && entityBehavior == &actPlayer && players[entity->skill[2]]->movement.isPlayerSwimming() )
									{
										continue;
									}
									if ( !entityTargetable )
									{
										continue;
									}
									entity->SetEntityOnFire(parent);
									if ( parent && parentStats )
									{
										if ( entity->flags[BURNING] )
										{
											entityStats->burningInflictedBy = parentUid;

											bool alertTarget = entity->monsterAlertBeforeHit(parent);

											// alert the monster!
											if ( entity->monsterState != MONSTER_STATE_ATTACK && (entityStats->type < LICH || entityStats->type >= SHOPKEEPER) )
											{
												if ( alertTarget )
												{
													entity->monsterAcquireAttackTarget(*parent, MONSTER_STATE_PATH, true);
												}
											}

											// alert other monsters too
											/*if ( alertTarget )
											{
												entity->alertAlliesOnBeingHit(parent);
											}*/
											entity->updateEntityOnHit(parent, alertTarget);
										}
									}
								}
								else
								{
									if ( entityBehavior == &actDoor
										|| entityBehavior == &::actIronDoor
										|| entityBehavior == &actBell
										|| entityBehavior == &::actFurniture || entityBehavior == &::actChest
										|| entity->isColliderDamageableByMagic() )
									{
										entity->SetEntityOnFire(parent);
									}
								}
							}
						}
					}
				}
			}

			if ( my->flags[BURNING] )
			{
				++my->skill[6]; // burning spread counter
				if ( my->skill[6] >= TICKS_PER_SECOND )
				{
					my->skill[6] = 0;

					TileEntityList.getEntitiesWithinRadiusAroundEntity(my, 1, nearbyTileLists);
					for ( std::vector<list_t*>::iterator it = nearbyTileLists.begin(); it != nearbyTileLists.end(); ++it )
					{
						list_t* currentList = *it;
						for ( node_t* node = currentList->first; node != nullptr; node = node->next )
						{
							Entity* entity = (Entity*)node->element;
							if ( entity && entity->behavior == &actGreasePuddleSpawner && entity != my )
							{
								int x2 = entity->x / 16;
								int y2 = entity->y / 16;
								//if ( x2 == x || y2 == y ) // axis aligned only
								{
									if ( !entity->flags[BURNING] )
									{
										entity->flags[BURNING] = true;
										entity->skill[5] = TICKS_PER_SECOND * 5;
										serverUpdateEntityFlag(entity, BURNING);
									}
								}
							}
						}
					}
				}
			}
		}
	}

	if ( x >= 0 && x < map.width && y >= 0 && y < map.height )
	{
		if ( my->flags[BURNING] )
		{
			if ( !my->light )
			{
				my->light = addLight(my->x / 16, my->y / 16, "campfire");
			}
		}
		else
		{
			my->removeLightField();
		}
		if ( my->skill[1] < 4 )
		{
		if ( map.tileHasAttribute(x, y, 0, map_t::TILE_ATTRIBUTE_GREASE, playableFloor) )
			{
				++my->skill[1];
				unsigned int chances[8] = { 1, 1, 1, 1, 1, 1, 1, 1 };
				for ( int i = 0; i < 8; ++i )
				{
					if ( (my->skill[3] >> i) & 1 )
					{
						chances[i] = 0;
					}
				}
				int pick = local_rng.discrete(chances, 8);
				my->skill[3] |= (1 << pick);
				spawnGreasePuddle(my, my->x, my->y, 10 * TICKS_PER_SECOND, pick);
			}
		}
	}
}

void actMiscPuddle(Entity* my)
{
	if ( !my ) { return; }

	if ( my->skill[0] <= 0 )
	{
		if ( my->scalex <= 0.0 )
		{
			list_RemoveNode(my->mynode);
			return;
		}

		my->scalex -= 0.05;
		my->scalez = my->scalex;
	}
	else
	{
		--my->skill[0];

		if ( my->scalex < my->fskill[0] )
		{
			real_t diff = std::max(0.01, (my->fskill[0] - my->scalex) / 10.0);
			my->scalex = std::min(my->scalex + diff, my->fskill[0]);
		}
		my->scalez = my->scalex;
	}
}

#define LEAF_IDLE_BOUNCE_TIME 50
void actLeafParticle(Entity* my)
{
	Entity* parent = nullptr;

	auto& particle_life = my->skill[0];
	auto& anim_bounce = my->skill[1];
	auto& anim_bounce_timer = my->skill[3];
	auto& float_oscillate_dir = my->skill[4];
	auto& anim_spin = my->skill[5];

	auto& float_oscillate_amt = my->fskill[0];
	auto& anim_bounce_fall = my->fskill[1];
	auto& pos_x_center = my->fskill[4];
	auto& pos_y_center = my->fskill[5];
	auto& pos_z_start = my->fskill[6];
	auto& pos_z_end = my->fskill[7];
	auto& anim_bounce_rise_amt = my->fskill[8];
	auto& rotation_offset = my->fskill[9];

	if ( my->parent != 0 )
	{
		parent = uidToEntity(my->parent);
		if ( !parent )
		{
			spawnPoof(my->x, my->y, my->z, 0.25);
			list_RemoveNode(my->mynode);
			return;
		}
	}
	else
	{
		if ( particle_life <= 0 )
		{
			spawnPoof(my->x, my->y, my->z, 0.25);
			list_RemoveNode(my->mynode);
			return;
		}
		--particle_life;
	}

	my->focalz = 2.0;

	bool grounded = false;
	bool noFloor = false;
	int mapx = my->x / 16;
	int mapy = my->y / 16;
	if ( my->parent == 0 ) // check no floor
	{
		if ( mapx >= 0 && mapx < map.width && mapy >= 0 && mapy < map.height )
		{
			if ( !map.tileAt(mapx, mapy, FLOORLAYER, my->playableFloor) )
			{
				noFloor = true;
			}
		}
	}

	if ( my->z >= 5.5 && !noFloor )
	{
		grounded = true;

		// reset to 0
		if ( float_oscillate_amt < 0.0 )
		{
			float_oscillate_amt += 0.025;
			float_oscillate_amt = std::min(float_oscillate_amt, 0.0);
		}
		else if ( float_oscillate_amt > 0.0 )
		{
			float_oscillate_amt -= 0.025;
			float_oscillate_amt = std::max(float_oscillate_amt, 0.0);
		}
	}
	else if ( float_oscillate_dir == 1 )
	{
		float_oscillate_amt += 0.025;
		if ( float_oscillate_amt >= 1.0 )
		{
			float_oscillate_amt = 1.0;
			if ( parent && parent->fskill[10] > 0.05 && (parent->skill[7] == 100 || parent->skill[8] >= 20) )
			{
				// spinning with at least 20 ticks left / strong spin, lock to 1 angle
			}
			else
			{
				float_oscillate_dir = 2;
			}
		}
	}
	else
	{
		float_oscillate_amt -= 0.025;
		if ( float_oscillate_amt <= -1.0 )
		{
			float_oscillate_amt = -1.0;
			if ( parent && parent->fskill[10] > 0.05 && (parent->skill[7] == 100 || parent->skill[8] >= 20) )
			{
				// spinning with at least 20 ticks left / strong spin, lock to 1 angle
			}
			else
			{
				float_oscillate_dir = 1;
			}
		}
	}

	if ( anim_bounce == 0 )
	{
		// rise up
		anim_bounce_fall += std::max(0.01, (1.0 - anim_bounce_fall) / std::max(12.0, anim_bounce_rise_amt));
		if ( anim_bounce_fall >= 1.0 )
		{
			anim_bounce_fall = 1.0;
			if ( anim_spin != 0 )
			{
				// don't fall down
			}
			else
			{
				anim_bounce = 1;
			}
		}
	}
	else
	{
		anim_bounce_fall -= std::max(0.01, (anim_bounce_fall) / 10.0);
		anim_bounce_fall = std::max(0.0, anim_bounce_fall);
	}

	real_t rate = (sin(float_oscillate_amt * PI / 2));
	my->roll = (PI / 4) * rate;
	/*if ( keystatus[SDLK_g] )
	{
		my->yaw += 0.05;
	}*/
	if ( parent )
	{
		pos_x_center = parent->x;
		pos_y_center = parent->y;
		my->yaw = parent->yaw + rotation_offset;

		if ( parent->fskill[10] > 0.25 )
		{
			if ( anim_spin == 0 )
			{
				anim_spin = 1;

				anim_bounce = 0;
				anim_bounce_fall = 0.0;
				pos_z_start = my->z;
				
				real_t boost = 4.0 + 0.25 * (local_rng.rand() % 9); // 4-6
				if ( parent->skill[7] != 100 )
				{
					anim_bounce_rise_amt = 12.0 + 0.25 * (local_rng.rand() % 13); // 12-15.0 random rise
					boost /= 3;
					pos_z_end = std::max(my->z - boost, -7.5) - pos_z_start;
				}
				else
				{
					anim_bounce_rise_amt = 12.0 + 0.25 * (local_rng.rand() % 13); // 12-15.0 random rise
					anim_bounce_rise_amt *= 10.0;
					real_t maxHeight = 0.0 + 5.0 * rotation_offset / (2 * PI);
					if ( my->z - boost > maxHeight )
					{
						pos_z_end = std::min(my->z - boost, maxHeight) - pos_z_start;
					}
					else
					{
						pos_z_end = std::max(my->z - boost, maxHeight) - pos_z_start;
					}
				}
			}
		}
		else
		{
			if ( anim_spin == 1 )
			{
				anim_spin = 0;
			}
		}
	}
	real_t faceDir = my->yaw;
	const real_t faceDirCos = cos(faceDir);
	const real_t faceDirSin = sin(faceDir);
	my->x = pos_x_center + 4.0 * faceDirCos + 2.0 * rate * faceDirSin;
	my->y = pos_y_center + 4.0 * faceDirSin - 2.0 * rate * faceDirCos;
	if ( anim_bounce == 0 )
	{
		// rise up
		my->z = pos_z_start + pos_z_end * sin(anim_bounce_fall * PI / 2);
	}
	else
	{
		// fall down faster as anim_bounce_fall 1 - 0
		my->vel_z = 0.1 * (1.0 - anim_bounce_fall) * abs(cos(float_oscillate_amt));
		my->z += my->vel_z;
	}

	if ( noFloor )
	{
		// fall down
	}
	else
	{
		my->z = std::min(my->z, 5.5);
	}

	if ( !parent )
	{
		//if ( multiplayer != CLIENT )
		{
			//my->vel_x *= 0.8;
			//my->vel_y *= 0.8;
			//if ( abs(my->vel_x) > 0.01 || abs(my->vel_y) > 0.01 )
			//{
			//	clipMove(&pos_x_center, &pos_y_center, my->vel_x, my->vel_y, my);
			//}
			if ( anim_bounce_timer == 0 )
			{
				for ( int i = 0; i < MAXPLAYERS; ++i )
				{
					if ( players[i]->entity && entityInsideEntity(players[i]->entity, my) )
					{
						if ( abs(players[i]->entity->vel_x > 0.1) || abs(players[i]->entity->vel_y) > 0.1 )
						{
							anim_bounce_timer = LEAF_IDLE_BOUNCE_TIME;
							real_t tangent = atan2(my->y - players[i]->entity->y, my->x - players[i]->entity->x);
							const real_t tangentCos = cos(tangent);
							const real_t tangentSin = sin(tangent);
							my->vel_x = 1.5 * tangentCos;
							my->vel_y = 1.5 * tangentSin;
							float_oscillate_dir = 1 + local_rng.rand() % 2;
							anim_bounce = 0;
							anim_bounce_fall = 0.0;
							pos_z_start = my->z;
							anim_bounce_rise_amt = 12.0 + 0.25 * (local_rng.rand() % 13); // 12-15.0 random rise
							real_t boost = 4.0 + 0.25 * (local_rng.rand() % 9); // 4-6
							pos_z_end = std::max(my->z - boost, -7.5) - pos_z_start;
							break;
						}
					}
				}
			}
			else
			{
				--anim_bounce_timer;
			}
		}
	}
	else
	{
		if ( parent->skill[3] == LEAF_IDLE_BOUNCE_TIME - 1 )
		{
			anim_bounce = 0;
			float_oscillate_dir = 1 + local_rng.rand() % 2;
			anim_bounce_fall = 0.0;
			pos_z_start = my->z;
			real_t boost = 4.0 + 0.25 * (local_rng.rand() % 9); // 4-6
			anim_bounce_rise_amt = 12.0 + 0.25 * (local_rng.rand() % 13); // 12-15.0
			pos_z_end = std::max(my->z - boost, -7.5) - pos_z_start;
		}
	}
}

Entity* spawnLeafPile(real_t x, real_t y, bool trap)
{
	if ( multiplayer == CLIENT ) { return nullptr; }
	if ( Entity* leaf = newEntity(1913, 1, map.entities, nullptr) )
	{
		leaf->x = x;
		leaf->y = y;
		leaf->z = 0.0;
		leaf->yaw = map_rng.rand() % 360 * (PI / 180.0);
		leaf->sizex = 4;
		leaf->sizey = 4;
		leaf->behavior = &actLeafPile;
		leaf->skill[0] = 0;
		leaf->skill[10] = 0; // not map gen
		leaf->skill[11] = trap ? 0 : 1;
		leaf->flags[NOCLIP_CREATURES] = true;
		leaf->flags[UPDATENEEDED] = true;
		leaf->flags[NOUPDATE] = false;
		leaf->flags[PASSABLE] = true;
		leaf->flags[UNCLICKABLE] = true;

		int mapx = static_cast<int>(x) / 16;
		int mapy = static_cast<int>(y) / 16;
		const PlayableFloorId playableFloor = leaf->playableFloor;
		if ( mapx > 0 && mapx < map.width && mapy > 0 && mapy < map.height )
		{
			const Sint32 floorTile = map.tileAt(mapx, mapy, FLOORLAYER, playableFloor);
			if ( !floorTile || swimmingtiles[floorTile] || lavatiles[floorTile]
				|| map.tileAt(mapx, mapy, OBSTACLELAYER, playableFloor) )
			{
				leaf->skill[0] = 4.0 * TICKS_PER_SECOND; // lifetime on wrong terrain
			}
		}
		else
		{
			leaf->skill[0] = 4.0 * TICKS_PER_SECOND; // lifetime on wrong terrain
		}
		return leaf;
	}
	return nullptr;
}

void actLeafPile(Entity* my)
{
	static thread_local std::vector<list_t*> nearbyTileLists;
	if ( multiplayer != CLIENT )
	{
		if ( my->skill[0] > 0 )
		{
			--my->skill[0];
			if ( my->skill[0] <= 0 )
			{
				list_RemoveNode(my->mynode);
				return;
			}
		}
	}

	my->flags[INVISIBLE] = true;

	if ( my->skill[1] == 0 )
	{
		my->skill[1] = 1;

		real_t leafEndZ = -7.5;
		if ( my->skill[10] == 1 )
		{
			// map gen
			leafEndZ = 0.0 + local_rng.rand() % 3;
		}
		for ( int i = 0; i < 3; ++i )
		{
			Entity* leaf = newEntityWithSpatialContext(1912, 1, map.entities, nullptr, my); //Gib entity.
			if ( leaf != NULL )
			{
				leaf->x = my->x;
				leaf->y = my->y;
				leaf->z = 5.0 - i * 0.5;
				leaf->fskill[6] = leaf->z;
				leaf->fskill[7] = leafEndZ - leaf->fskill[6];
				leaf->vel_z = 0.0;
				leaf->yaw = my->yaw + i * 2 * PI / 3;
				leaf->sizex = 2;
				leaf->sizey = 2;
				leaf->scalex = 0.5;
				leaf->scaley = 0.5;
				leaf->scalez = 0.5;
				leaf->fskill[4] = my->x;
				leaf->fskill[5] = my->y;
				leaf->fskill[9] = i * 2 * PI / 3;
				leaf->parent = my->getUID();
				leaf->behavior = &actLeafParticle;
				leaf->flags[NOCLIP_CREATURES] = true;
				leaf->flags[UPDATENEEDED] = false;
				leaf->flags[NOUPDATE] = true;
				leaf->flags[PASSABLE] = true;
				leaf->flags[UNCLICKABLE] = true;
				if ( multiplayer != CLIENT )
				{
					--entity_uids;
				}
				leaf->setUID(-3);
			}
		}
	}

	auto& spinStrength = my->skill[7];
	auto& spinTimer = my->skill[8];

	if ( multiplayer != CLIENT )
	{
		if ( my->skill[3] == 0 )
		{
			TileEntityList.getEntitiesWithinRadiusAroundEntity(my, 1, nearbyTileLists);
			for ( auto it : nearbyTileLists )
			{
				if ( my->skill[3] != 0 )
				{
					break;
				}
				for ( node_t* node = it->first; node != nullptr; node = node->next )
				{
					Entity* entity = (Entity*)node->element;
					const auto entityBehavior = entity->behavior;
					if ( entityBehavior == &actMonster || entityBehavior == &actPlayer )
					{
						Stat* entityStats = entity->getStats();
						if ( !entity->monsterIsTargetable(false, entityStats) ) { continue; }
						if ( abs(entity->vel_x > 0.1) || abs(entity->vel_y) > 0.1 )
						{
							if ( entityInsideEntity(entity, my) )
							{
								my->skill[3] = LEAF_IDLE_BOUNCE_TIME;
								my->skill[4] = 100;
								playSoundEntityLocal(my, 754 + local_rng.rand() % 2, 64);
								entity->setEffect(EFF_NOISE_VISIBILITY, (Uint8)2, 2 * TICKS_PER_SECOND, false);
								if ( multiplayer == SERVER )
								{
									const Uint32 leafUid = my->getUID();
									for ( int c = 1; c < MAXPLAYERS; ++c ) // send to other players
									{
										if ( !serverPlayerCanReceiveEntityUpdates(c, my) )
										{
											continue;
										}
										strcpy((char*)net_packet->data, "LEAF");
										SDLNet_Write32(leafUid, &net_packet->data[4]);
										net_packet->data[8] = 1;
										net_packet->data[9] = (Uint8)my->skill[3];
										net_packet->data[10] = (Uint8)my->skill[4];
										net_packet->address.host = net_clients[c - 1].host;
										net_packet->address.port = net_clients[c - 1].port;
										net_packet->len = 11;
										sendPacketSafe(net_sock, -1, net_packet, c - 1);
									}
								}
								break;
							}
						}
					}
				}
			}
		}

		if ( my->fskill[10] < 0.05 )
		{
			my->vel_x *= 0.95;
			my->vel_y *= 0.95;
		}
		else
		{
			my->vel_x *= 0.995;
			my->vel_y *= 0.995;
		}
		if ( abs(my->vel_x) > 0.01 || abs(my->vel_y) > 0.01 )
		{
			real_t result = clipMove(&my->x, &my->y, my->vel_x, my->vel_y, my);
			if ( result < 0.0 || result * result != my->vel_x * my->vel_x + my->vel_y * my->vel_y )
			{
				if ( spinStrength == 100 )
				{
					real_t bouncePenalty = 1.0;
					if ( hit.side == HORIZONTAL )
					{
						my->vel_x = -my->vel_x * bouncePenalty;
					}
					else if ( hit.side == VERTICAL )
					{
						my->vel_y = -my->vel_y * bouncePenalty;
					}
					else if ( hit.side == 0 )
					{
						my->vel_x = -my->vel_y * bouncePenalty;
						my->vel_y = -my->vel_x * bouncePenalty;
					}
				}
				else
				{
					my->vel_x = 0.f;
					my->vel_y = 0.f;
				}
			}
		}
	}

	if ( my->skill[3] > 0 )
	{
		--my->skill[3];
	}

	if ( spinStrength > 0 )
	{
		real_t amt = spinStrength / 100.0;

		my->fskill[10] += std::max(0.01, (amt - my->fskill[10]) / 10.0);
		my->fskill[10] = std::min(amt, my->fskill[10]);
		my->yaw = normaliseAngle2PI(my->yaw);

		if ( spinStrength == 100 )
		{
			my->skill[5]++;
			if ( my->skill[5] == 2 * TICKS_PER_SECOND && multiplayer != CLIENT )
			{
				CastSpellProps_t spellProps;
				spellProps.caster_x = my->x;
				spellProps.caster_y = my->y;
				spellProps.target_x = my->x;
				spellProps.target_y = my->y;
				castSpell(my->getUID(), getSpellFromID(SPELL_SLAM), false, true, false, &spellProps);

				TileEntityList.getEntitiesWithinRadiusAroundEntity(my, 2, nearbyTileLists);
					real_t distSquared = 10000.0 * 10000.0;
					Entity* closestEntity = nullptr;
				for ( auto it : nearbyTileLists )
				{
					for ( node_t* node = it->first; node != nullptr; node = node->next )
					{
						Entity* entity = (Entity*)node->element;
						if ( entity->behavior == &actMonster || entity->behavior == &actPlayer )
						{
							Stat* entityStats = entity->getStats();
							if ( !entity->monsterIsTargetable(false, entityStats) ) { continue; }
							if ( entityStats )
							{
								if ( entityStats->type == MYCONID || entityStats->type == DRYAD )
								{
									continue;
								}
							}
							const real_t newDistSquared = entityDistSquared(my, entity);
							if ( newDistSquared < distSquared && newDistSquared < 64.0 * 64.0 )
							{
								real_t tangent = atan2(entity->y - my->y, entity->x - my->x);
								real_t d = lineTraceTarget(my, my->x, my->y, tangent, 64.0, 0, false, entity);
								if ( hit.entity == entity )
								{
									closestEntity = entity;
									distSquared = newDistSquared;
								}
							}
						}
					}
				}

				if ( closestEntity )
				{
					real_t tangent = atan2(closestEntity->y - my->y, closestEntity->x - my->x);
					const real_t tangentCos = cos(tangent);
					const real_t tangentSin = sin(tangent);
					my->vel_x = 0.75 * tangentCos;
					my->vel_y = 0.75 * tangentSin;
				}
			}
		}
	}
	else
	{
		my->skill[5] = 0;
		my->fskill[10] -= std::max(0.01, my->fskill[10] / 100.0);
		my->fskill[10] = std::max(0.0, my->fskill[10]);
	}

	my->yaw += 0.2 * (1 + sin(-PI / 2 + my->fskill[10] * PI / 2));
	my->yaw = normaliseAngle2PI(my->yaw);

	if ( my->skill[4] > 0 )
	{
		my->yaw += 0.025 * (my->skill[4]) / 100.0;
		my->yaw = normaliseAngle2PI(my->yaw);
		--my->skill[4];
	}

	if ( spinTimer > 0 )
	{
		--spinTimer;
		if ( spinTimer == 0 )
		{
			spinStrength = 0;
		}
	}

#ifdef USE_FMOD
	bool isPlaying = false;
	if ( my->entity_sound )
	{
		my->entity_sound->isPlaying(&isPlaying);
		if ( isPlaying )
		{
			FMOD_VECTOR position;
			position.x = (float)(my->x / (real_t)16.0);
			position.y = (float)(0.0);
			position.z = (float)(my->y / (real_t)16.0);
			my->entity_sound->set3DAttributes(&position, nullptr);
		}
	}
#endif

	if ( multiplayer != CLIENT )
	{
		int spinEvent = 0;
		if ( my->skill[6] == 0 )
		{
			my->skill[6] = TICKS_PER_SECOND * 5 + local_rng.rand() % (TICKS_PER_SECOND * 10);
		}
		else
		{
			if ( spinTimer == 0 )
			{
				--my->skill[6];
				if ( my->skill[6] == 0 )
				{
					if ( my->skill[11] == 0 ) // trapped
					{
						spinEvent = local_rng.rand() % 8 == 0 ? 2 : 1;
					}
					else
					{
						spinEvent = 1;
					}
#ifdef USE_FMOD
					bool isPlaying = false;
					if ( my->entity_sound )
					{
						my->entity_sound->isPlaying(&isPlaying);
					}
					if ( !isPlaying )
					{
						my->entity_sound = playSoundEntityLocal(my, 752 + local_rng.rand() % 2, 128);
					}
#endif
				}
			}
		}

		const real_t cardinalDirectionX[4] = { 1.0, 0.0, -1.0, 0.0 };
		const real_t cardinalDirectionY[4] = { 0.0, 1.0, 0.0, -1.0 };
		auto chooseLeafVelocity = [&]()
		{
			int availableDirections[4];
			int availableDirectionCount = 0;
			for ( int i = 0; i < 4; ++i )
			{
				if ( !checkObstacle(my->x + 16.0 * cardinalDirectionX[i],
					my->y + 16.0 * cardinalDirectionY[i], my, nullptr) )
				{
					availableDirections[availableDirectionCount++] = i;
				}
			}
			const int direction = availableDirectionCount > 0
				? availableDirections[local_rng.rand() % availableDirectionCount]
				: local_rng.rand() % 4;
			my->vel_x = 0.5 * cardinalDirectionX[direction];
			my->vel_y = 0.5 * cardinalDirectionY[direction];
		};

		if ( /*keystatus[SDLK_g] ||*/ spinEvent == 2 )
		{
			spinStrength = 100;
			spinTimer = 225;

			if ( local_rng.rand() % 2 == 0 )
			{
				chooseLeafVelocity();
			}

			if ( multiplayer == SERVER )
			{
				for ( int c = 1; c < MAXPLAYERS; ++c ) // send to other players
				{
					if ( !serverPlayerCanReceiveEntityUpdates(c, my) )
					{
						continue;
					}
					strcpy((char*)net_packet->data, "LEAF");
					SDLNet_Write32(my->getUID(), &net_packet->data[4]);
					net_packet->data[8] = 2;
					net_packet->data[9] = (Uint8)spinStrength;
					net_packet->data[10] = (Uint8)spinTimer;
					net_packet->address.host = net_clients[c - 1].host;
					net_packet->address.port = net_clients[c - 1].port;
					net_packet->len = 11;
					sendPacketSafe(net_sock, -1, net_packet, c - 1);
				}
			}
		}
		if ( /*keystatus[SDLK_h] ||*/ spinEvent == 1 )
		{
			//keystatus[SDLK_h] = 0;
			spinStrength = 75;
			spinTimer = 50;

			chooseLeafVelocity();

			if ( multiplayer == SERVER )
			{
				for ( int c = 1; c < MAXPLAYERS; ++c ) // send to other players
				{
					if ( !serverPlayerCanReceiveEntityUpdates(c, my) )
					{
						continue;
					}
					strcpy((char*)net_packet->data, "LEAF");
					SDLNet_Write32(my->getUID(), &net_packet->data[4]);
					net_packet->data[8] = 2;
					net_packet->data[9] = (Uint8)spinStrength;
					net_packet->data[10] = (Uint8)spinTimer;
					net_packet->address.host = net_clients[c - 1].host;
					net_packet->address.port = net_clients[c - 1].port;
					net_packet->len = 11;
					sendPacketSafe(net_sock, -1, net_packet, c - 1);
				}
			}
		}
	}
}

Entity* spawnMiscPuddle(Entity* parentent, real_t x, real_t y, int sprite, bool updateClients)
{
	if ( sprite == 0 )
	{
		return nullptr;
	}
	if ( parentent )
	{
		x = parentent->x;
		y = parentent->y;
	}

	int mapx = static_cast<int>(x) / 16;
	int mapy = static_cast<int>(y) / 16;
	const PlayableFloorId playableFloor = parentent
		? parentent->playableFloor
		: activeRuntimePlayableFloor();
	if ( mapx > 0 && mapx < map.width && mapy > 0 && mapy < map.height )
	{
		if ( !map.tileAt(mapx, mapy, FLOORLAYER, playableFloor)
			|| map.tileAt(mapx, mapy, OBSTACLELAYER, playableFloor) )
		{
			return nullptr;
		}

		Entity* puddle = newEntityWithSpatialContext(sprite, 1, map.entities, nullptr, parentent); //Gib entity.
		if ( puddle != NULL )
		{
			puddle->x = x;
			puddle->y = y;
			puddle->z = 8.0 + (local_rng.rand() % 20) / 100.0;
			puddle->sizex = 2;
			puddle->sizey = 2;
			puddle->behavior = &actMiscPuddle;
			int randomScale = local_rng.rand() % 10;
			puddle->fskill[0] = (100 - randomScale) / 100.f; // end scale

			puddle->scalex = 0.0;
			puddle->scalez = puddle->scalex;
			puddle->skill[0] = TICKS_PER_SECOND * 3 + local_rng.rand() % (2 * TICKS_PER_SECOND);
			puddle->yaw = (local_rng.rand() % 360) * PI / 180.0;
			puddle->flags[UPDATENEEDED] = false;
			puddle->flags[NOUPDATE] = true;
			puddle->flags[PASSABLE] = true;
			puddle->flags[UNCLICKABLE] = true;
			if ( multiplayer != CLIENT )
			{
				--entity_uids;
			}
			puddle->setUID(-3);

			if ( updateClients && multiplayer == SERVER )
			{
				serverSpawnMiscParticlesAtLocation(x, y, 0, PARTICLE_EFFECT_MISC_PUDDLE, sprite);
			}
		}
		return puddle;
	}

	return nullptr;
}
