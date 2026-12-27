# 1. A frame is a picture, a tick is a decision

Hold Move Forward while looking at a door. The game samples a named action and decides whether your character can move. Drawing the door twice does not grant two moves. A fast display can repeat a state. After a slow frame there may be several steps to process. A paused or loading game is not a reliable movement test.

```text
main loop -> handleEvents -> timed work available?
                             no  -> return to loop
                             yes -> listener update if sound is built
                                    for each scheduled step:
                                      loading? count loading time instead
                                      network permits? if not, skip
                                      safety check -> gameLogic -> safety check
                                      session bookkeeping -> tick advances
main loop -> choose menu or player views -> draw scene and interface
```

This abridged flow follows [game.cpp](../../src/game.cpp), main, handleEvents and gameLogic. The nominal clock is 50 ticks per second. State snapshots depend on session lock and game state. Input, animation and camera updates can have their own conditions. Do not infer exact execution order between every monster and player from the diagram.

## The cast

An entity is a thing in the world. Its behavior is a function the engine can call again: an actor can walk, a door can open, a trigger can react. A player slot describes who is playing. Its avatar is an entity. Stat holds character details including equipment references. An Item represents a particular object, not the entire catalog definition. A dropped object in the world and the inventory entry it becomes have different ownership.

```text
player slot -> avatar in map list -> behavior such as actPlayer
           -> character stats -> inventory <- equipment references
map marker -> assigned behavior -> possible child pieces or spawned objects
```

Arrows here mean relationships, not ownership transfers. A pointer is a temporary way of reaching a live object. Deleting its list entry can invalidate that access. A runtime ID helps find a live actor again but cannot substitute for a stable save identity. A body part must follow its parent to the correct floor even when the player moves while the camera is elsewhere.

Trace [game timing](../knowledge/modules/engine.md), [controls](../knowledge/modules/input.md) and [lifetimes](../knowledge/modules/entities.md). Next: [floors](floors.md) · [contents](README.md)
