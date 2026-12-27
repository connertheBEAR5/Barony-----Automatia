/*-------------------------------------------------------------------------------

	BARONY
	File: list.cpp
	Desc: contains list handling functions.

	Copyright 2013-2016 (c) Turning Wheel LLC, all rights reserved.
	See LICENSE for details.

-------------------------------------------------------------------------------*/

#include "main.hpp"
#include "entity.hpp"
#include "items.hpp"
#include "interface/interface.hpp"
#include "player.hpp"
#include "automatia_entity_deletion_diagnostics.hpp"
#include "automatia_detached_world.hpp"
/*-------------------------------------------------------------------------------

	list_FreeAll

	frees an entire list and all of its contents

-------------------------------------------------------------------------------*/

void list_FreeAll(list_t* list)
{
	if ( !list )
	{
		return;
	}
	node_t* node, *nextnode;
	if (list == map.entities)
		map.entities_map.clear();
	for ( node = list->first; node != NULL; node = nextnode )
	{
		nextnode = node->next;
		list_RemoveNode(node);
	}
	list->first = NULL;
	list->last = NULL;
	list->size = 0;
}

/*-------------------------------------------------------------------------------

	list_RemoveNode

	removes a specific node from a list

-------------------------------------------------------------------------------*/

void list_RemoveNode(node_t* node)
{
	if ( !node )
	{
		return;
	}
	const auto* registrationContext = node->list
		? AutomatiaDetachedWorld::registrationContextFor(node->list)
		: nullptr;
	map_t* const registeredOwnerMap = registrationContext
		? registrationContext->ownerMap : nullptr;
	map_t* const entityOwnerMap = node->list && node->list == map.entities
		? &map
		: (registeredOwnerMap && registeredOwnerMap->entities == node->list
			? registeredOwnerMap : nullptr);
	const bool nodeIsMapEntity = entityOwnerMap != nullptr;
	if ( nodeIsMapEntity )
	{
		// A constructor rollback may clear this staged node's element before
		// unlinking it. It still belongs to the map list, but has no Entity UID.
		Entity* entity = static_cast<Entity*>(node->element);
		if ( entity )
		{
			const auto registered = entityOwnerMap->entities_map.find(
				entity->getUID());
			if ( registered != entityOwnerMap->entities_map.end()
				&& registered->second == node )
			{
				entityOwnerMap->entities_map.erase(registered);
			}
#ifndef EDITOR
			if ( node->list == map.entities )
			{
				for ( int i = 0; i < MAXPLAYERS; ++i )
				{
					if ( FollowerMenu[i].recentEntity == entity )
					{
						FollowerMenu[i].recentEntity = nullptr;
					}
					if ( FollowerMenu[i].followerToCommand == entity )
					{
						FollowerMenu[i].followerToCommand = nullptr;
					}
					if ( FollowerMenu[i].entityToInteractWith == entity )
					{
						FollowerMenu[i].entityToInteractWith = nullptr;
					}
				}
			}
#endif // !EDITOR
		}
	}

#ifndef EDITOR
	// Map-entity nodes contain Entity pointers; inventory and chest selections
	// contain Item pointers, so they cannot reference the same object. Avoid
	// scanning every local player's UI state for this high-churn list.
	if ( !nodeIsMapEntity )
	{
		for ( int i = 0; i < MAXPLAYERS; ++i )
		{
			if ( !players[i] || !players[i]->isLocalPlayer() )
			{
				continue;
			}
			if ( openedChest[i] && inputs.getUIInteraction(i)->selectedItem )
			{
				list_t* chest_inventory = nullptr;
				if ( multiplayer == CLIENT )
				{
					chest_inventory = &chestInv[i];
				}
				else if ( openedChest[i] )
				{
					chest_inventory = openedChest[i]->getChestInventoryList();
				}

				if ( chest_inventory )
				{
					Item* tmp = ((Item*)node->element);
					if ( tmp == inputs.getUIInteraction(i)->selectedItem )
					{
						// important! crashes occur when deleting items you've selected...
						inputs.getUIInteraction(i)->selectedItem = nullptr;
						inputs.getUIInteraction(i)->selectedItemFromChest = 0;
					}
				}
			}
			if ( stats[i] && node->list && node->list == &stats[i]->inventory )
			{
				Item* tmp = ((Item*)node->element);
				if ( tmp )
				{
					if ( tmp == inputs.getUIInteraction(i)->selectedItem )
					{
						// important! crashes occur when deleting items you've selected...
						inputs.getUIInteraction(i)->selectedItem = nullptr;
						inputs.getUIInteraction(i)->selectedItemFromChest = 0;
						// printlog("Reset selectedItem");
					}
					if ( GenericGUI[i].isItemUsedForCurrentGUI(*tmp) )
					{
						GenericGUI[i].clearCurrentGUIFromItem(*tmp);
					}
					if ( players[i]->paperDoll.enabled )
					{
						auto slot = players[i]->paperDoll.getSlotForItem(*tmp);
						if ( slot != Player::PaperDoll_t::SLOT_MAX )
						{
							players[i]->paperDoll.dollSlots[slot].item = 0;
						}
					}
				}
			}
		}
	}
#endif // !EDITOR
	if ( node->list && node->list->first )
	{
		// if this is the first node...
		if ( node == node->list->first )
		{
			// is it also the last node?
			if ( node->list->last == node )
			{
				node->list->first = NULL;
				node->list->last = NULL;
			}

			// otherwise, the "first" pointer needs to point to the next node
			else
			{
				node->next->prev = NULL;
				node->list->first = node->next;
			}
		}

		// if this is the last node, but not the first...
		else if ( node == node->list->last )
		{
			node->prev->next = NULL;
			node->list->last = node->prev; // the "last" pointer needs to point to the previous node
		}

		// if the node is neither first nor last, it is in the middle
		else
		{
			// bridge the previous node and the first node together
			node->prev->next = node->next;
			node->next->prev = node->prev;
		}
	}
	if ( node->list && node->list->size > 0 )
	{
		--node->list->size;
	}

	// once the node is removed from the list, delete it
	// If a node has a deconstructor, then deconstruct it.  Otherwise it's a class and we'll delete it (which calls the destructor)
	if (node->deconstructor)
	{
		AutomatiaDeletionDiagnostics::Owner owner =
			AutomatiaDeletionDiagnostics::currentOwner();
		if (node->list == map.entities)
		{
			owner = AutomatiaDeletionDiagnostics::Owner::MapEntities;
		}
		else if (node->list == map.creatures)
		{
			owner = AutomatiaDeletionDiagnostics::Owner::MapCreatures;
		}
		else if (node->list == map.worldUI)
		{
			owner = AutomatiaDeletionDiagnostics::Owner::MapWorldUI;
		}
		AutomatiaDeletionDiagnostics::OwnerGuard ownerGuard(owner);
		(*node->deconstructor)(node->element);
	}
	else
	{
		free(node->element);
	}
	free(node);
}

/*-------------------------------------------------------------------------------

	list_AddNodeFirst

	inserts a new node at the beginning of a given list

	warning: "element" and "deconstructor" elements are NULL when created!

-------------------------------------------------------------------------------*/

node_t* list_AddNodeFirst(list_t* list)
{
	if ( !list )
	{
		return nullptr;
	}
	if ( !list->first && !list->last )
	{
		// Some legacy callers reset these pointers directly instead of calling
		// list_FreeAll(). Keep the cached count synchronized for that case.
		list->size = 0;
	}

	node_t* node;

	// allocate memory for node
	if ( (node = (node_t*) malloc(sizeof(node_t))) == NULL )
	{
		printlog( "failed to allocate memory for new node!\n" );
		exit(1);
	}

	// initialize data pointers to NULL
	node->element = NULL;
	node->deconstructor = NULL;
	node->size = 0;
	node->prev = NULL;

	// integrate it into the list
	node->list = list;
	if ( list->first != NULL )
	{
		// there are prior nodes in the list
		node->next = list->first;
		list->first->prev = node;
	}
	else
	{
		// inserting into an empty list
		node->next = NULL;
		list->last = node;
	}
	list->first = node;
	++list->size;

	return node;
}

/*-------------------------------------------------------------------------------

	list_AddNodeLast

	inserts a new node at the end of a given list

	warning: "element" and "deconstructor" elements are NULL when created!

-------------------------------------------------------------------------------*/

node_t* list_AddNodeLast(list_t* list)
{
	if ( !list )
	{
		return nullptr;
	}
	if ( !list->first && !list->last )
	{
		list->size = 0;
	}

	node_t* node;

	// allocate memory for node
	if ( (node = (node_t*) malloc(sizeof(node_t))) == NULL )
	{
		printlog( "failed to allocate memory for new node!\n" );
		exit(1);
	}

	// initialize data pointers to NULL
	node->element = NULL;
	node->deconstructor = NULL;
	node->size = 0;
	node->next = NULL;

	// integrate it into the list
	node->list = list;
	if ( list->last != NULL )
	{
		// there are prior nodes in the list
		node->prev = list->last;
		list->last->next = node;
	}
	else
	{
		// inserting into an empty list
		node->prev = NULL;
		list->first = node;
	}
	list->last = node;
	++list->size;

	return node;
}

/*-------------------------------------------------------------------------------

	list_AddNode

	inserts a new node at the specified index of the given list, pushing
	any existing nodes back to make room for it.

	warning: "element" and "deconstructor" elements are NULL when created!

-------------------------------------------------------------------------------*/

node_t* list_AddNode(list_t* list, int index)
{
	if ( !list )
	{
		return NULL;
	}
	if ( !list->first && !list->last )
	{
		list->size = 0;
	}
	const Uint32 listSize = list_Size(list);
	node_t* node;
	if ( index < 0 || static_cast<Uint32>(index) > listSize )
	{
		return NULL;
	}

	// allocate memory for node
	if ( (node = (node_t*) malloc(sizeof(node_t))) == NULL )
	{
		printlog( "failed to allocate memory for new node!\n" );
		exit(1);
	}

	// initialize data pointers to NULL
	node->element = NULL;
	node->deconstructor = NULL;
	node->size = 0;
	node->prev = NULL;
	node->next = NULL;

	// integrate it into the list
	node->list = list;
	node_t* oldnode = list_Node(list, index);
	if ( oldnode )
	{
		// inserting at the beginning or middle of a list
		node->prev = oldnode->prev;
		node->next = oldnode;
		if ( list->first == oldnode )
		{
			// inserting at the beginning
			list->first = node;
		}
		else
		{
			// inserting in the middle
			oldnode->prev->next = node;
		}
		oldnode->prev = node;
	}
	else
	{
		if ( listSize )
		{
			// inserting at the end of a list
			node->prev = list->last;
			node->next = NULL;
			list->last->next = node;
			list->last = node;
		}
		else
		{
			// inserting into an empty list
			node->prev = NULL;
			node->next = NULL;
			list->first = node;
			list->last = node;
		}
	}
	++list->size;

	return node;
}

/*-------------------------------------------------------------------------------

	list_Copy

	copies the contents of one list into another (appending any new nodes at
	the end of destlist)

-------------------------------------------------------------------------------*/

list_t* list_Copy(list_t* destlist, list_t* srclist)
{
	node_t* node;
	for ( node = srclist->first; node != NULL; node = node->next )
	{
		if ( node->size == 0 )
		{
			printlog("error: attempted copy of node with size 0! Node not copied\n");
			continue;
		}
		node_t* newnode = list_AddNodeLast(destlist);
		newnode->deconstructor = node->deconstructor;
		newnode->element = malloc(node->size);
		newnode->size = node->size;
		memcpy(newnode->element, node->element, node->size);
	}

	return destlist;
}

/*-------------------------------------------------------------------------------

	list_CopyNew

	copies the contents of one list into a new one which is subsequently
	returned

-------------------------------------------------------------------------------*/

list_t* list_CopyNew(list_t* srclist)
{
	if ( !srclist )
	{
		return NULL;
	}
	list_t* destlist = (list_t*) malloc(sizeof(list_t));
	if ( !destlist )
	{
		printlog("critical error: list_CopyNew() failed to allocate memory for new list!\n");
		return NULL;
	}
	destlist->first = NULL;
	destlist->last = NULL;
	destlist->size = 0;

	node_t* node;
	for ( node = srclist->first; node != NULL; node = node->next )
	{
		if ( node->size == 0 )
		{
			printlog("error: attempted copy of node with size 0! Node not copied\n");
			continue;
		}
		node_t* newnode = list_AddNodeLast(destlist);
		newnode->deconstructor = node->deconstructor;
		newnode->element = malloc(node->size);
		newnode->size = node->size;
		memcpy(newnode->element, node->element, node->size);
	}

	return destlist;
}

/*-------------------------------------------------------------------------------

	list_Index

	returns the index number of a given node in its list.

-------------------------------------------------------------------------------*/

Uint32 list_Index(node_t* node)
{
	if ( node == nullptr || node->list == nullptr )
	{
		return UINT32_MAX;
	}

	const Uint32 listSize = list_Size(node->list);
	node_t* firstNode = node->list->first;
	node_t* lastNode = node->list->last;
	for ( Uint32 firstIndex = 0, lastIndex = listSize; firstNode && firstIndex < lastIndex; ++firstIndex )
	{
		if ( firstNode == node )
		{
			return firstIndex;
		}
		if ( lastNode == node )
		{
			return lastIndex - 1;
		}
		firstNode = firstNode->next;
		lastNode = lastNode->prev;
		--lastIndex;
	}

	return listSize;
}

/*-------------------------------------------------------------------------------

	list_Node

	returns the node with the given index number in the given list

-------------------------------------------------------------------------------*/

node_t* list_Node(list_t* list, int index)
{
	if ( !list || index < 0 )
	{
		return NULL;
	}

	const Uint32 listSize = list_Size(list);
	if ( static_cast<Uint32>(index) >= listSize )
	{
		return NULL;
	}

	if ( static_cast<Uint32>(index) <= listSize / 2 )
	{
		node_t* node = list->first;
		for ( int i = 0; node && i < index; ++i )
		{
			node = node->next;
		}
		return node;
	}

	node_t* node = list->last;
	for ( Uint32 i = listSize - 1; node && i > static_cast<Uint32>(index); --i )
	{
		node = node->prev;
	}
	return node;
}
