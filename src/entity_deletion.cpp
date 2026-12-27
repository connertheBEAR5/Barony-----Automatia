#include "main.hpp"
#include "entity.hpp"
#include "player.hpp"
#include "stat.hpp"
#include "net.hpp"
#include "automatia_entity_deletion_diagnostics.hpp"

#ifdef USE_FMOD
#include "engine/audio/sound.hpp"
#endif

Entity::~Entity()
{
    node_t* node;
    int i;
    AutomatiaDeletionDiagnostics::EntitySnapshot deletionSnapshot;
    deletionSnapshot.uid = uid;
    deletionSnapshot.sprite = static_cast<std::uint32_t>(sprite);
    deletionSnapshot.persistentId = persistentID;
    deletionSnapshot.x = static_cast<double>(x);
    deletionSnapshot.y = static_cast<double>(y);
    deletionSnapshot.z = static_cast<double>(z);
    deletionSnapshot.queuedBefore = static_cast<std::size_t>(list_Size(&entitiesdeleted));
    deletionSnapshot.phase = AutomatiaDeletionDiagnostics::currentPhase();
    deletionSnapshot.operation = AutomatiaDeletionDiagnostics::currentOperation();
    deletionSnapshot.loading = loading;
    deletionSnapshot.owner = AutomatiaDeletionDiagnostics::currentOwner();
    deletionSnapshot.mapIdentity = AutomatiaDeletionDiagnostics::currentMapIdentity();
    const bool hasEntityListNode = mynode != nullptr;
    if (hasEntityListNode)
    {
        AutomatiaDeletionDiagnostics::captureStartupCallsite(deletionSnapshot);
    }

    if (myCreatureListNode)
    {
        list_RemoveNode(myCreatureListNode);
        myCreatureListNode = nullptr;
    }
    if (myWorldUIListNode)
    {
        list_RemoveNode(myWorldUIListNode);
        myWorldUIListNode = nullptr;
    }
    if (myTileListNode)
    {
        list_RemoveNode(myTileListNode);
        myTileListNode = nullptr;
    }
    if (string)
    {
        free(string);
        string = nullptr;
    }

#ifdef USE_FMOD
    if (entity_sound)
    {
        entity_sound->stop();
        entity_sound = nullptr;
    }
#endif

    if (multiplayer == SERVER && !loading)
    {
        if (mynode && mynode->list == map.entities && uid != 0 && flags[NOUPDATE] == false)
        {
            for (i = 1; i < MAXPLAYERS; ++i)
            {
                if (!players[i] || client_disconnected[i] == true || players[i]->isLocalPlayer())
                {
                    continue;
                }
                strcpy((char*)net_packet->data, "ENTD");
                SDLNet_Write32((Uint32)uid, &net_packet->data[4]);
                net_packet->address.host = net_clients[i - 1].host;
                net_packet->address.port = net_clients[i - 1].port;
                net_packet->len = 8;
                sendPacketSafe(net_sock, -1, net_packet, i - 1);
            }
        }
    }

    for (i = 0; i < MAXPLAYERS; ++i)
    {
        if (players[i])
        {
            if (this == players[i]->entity)
            {
                deletionSnapshot.referencedByPlayer = true;
                players[i]->entity = nullptr;
                players[i]->cleanUpOnEntityRemoval();
            }
            if (this == players[i]->ghost.my)
            {
                deletionSnapshot.referencedByPlayer = true;
                players[i]->ghost.my = nullptr;
                players[i]->ghost.reset();
            }
        }
    }
    list_FreeAll(&children);

    // Detached value-owned Entities have no list node to invalidate. Preserve
    // deferred retirement for Entities that were attached to an entity list.
    if (hasEntityListNode)
    {
        node = list_AddNodeLast(&entitiesdeleted);
        node->element = this;
        node->deconstructor = &emptyDeconstructor;
        deletionSnapshot.queuedAfter = static_cast<std::size_t>(list_Size(&entitiesdeleted));
        deletionSnapshot.becameNonempty = deletionSnapshot.queuedBefore == 0
            && entitiesdeleted.first != nullptr;
        AutomatiaDeletionDiagnostics::recordQueued(deletionSnapshot);
    }

    if (clientStats)
    {
        delete clientStats;
    }
    if (entity_rng)
    {
        delete entity_rng;
    }
}
