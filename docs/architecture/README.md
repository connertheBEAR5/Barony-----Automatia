# From dungeon to engine

Imagine an upstairs guard, a downstairs explorer and a torch between them. A creator wants to place each once. A player wants the stairs to work, a closed ceiling to matter, and an arrow not to hit someone simply because they stand above its target. Automatia extends the Barony dungeon game and its Zed editor to help those worlds agree. It also adds mod scripting, expanded multiplayer, optional headset play and tools to explain what happened. Some combinations have only been exercised in small tests.

## Read in order or choose a question

1. [How can the screen move when the world does not?](simulation.md) Frames, controls, time and actors.
2. [How does the guard get upstairs?](floors.md) Maps, light, travel and pursuit.
3. [Can I build a little experiment?](creation.md) Zed and S.A.M. tutorial.
4. [What do other people see and hear?](views.md) Presentation, VR and multiplayer.
5. [What survives quitting?](memory.md) Saves, evidence, decisions and glossary.
6. [How do I contribute?](workflow.md) Build, verify and diagnose.

## Boundaries at a glance

```text
Creator -> Zed editor -> original map ----+
Creator -> mod definitions and scripts --+--> game <--> private peers (optional)
Player  -> keyboard, pad or headset -----+     |
Licensed data + local settings ----------------+-> monitor, audio, headset
                                               |
Developer -> local runner -> isolated game ----+-> bounded evidence
Developer -> focused tests -> result (often without a game window)
```

This is a relationship picture, not the order in which functions run. The editor writes content. The game reads it and simulates consequences. A developer test may never draw a frame. Steamworks is a compiled option, not proof of a connected player.

**Attribution.** Unofficial fork of Barony by Turning Wheel LLC, with Automatia modifications credited in [LICENSE](../../LICENSE.txt). Source access does not supply the proprietary game data. Obtain authorized assets and SDKs separately. S.A.M., dependencies and any external mods have their own notices and unresolved redistribution questions. No release, distribution or commercial clearance implied.

[Start](../START_HERE.md) · [Verified status](../STATUS.md) · [Reference cards](../knowledge/README.md) · [Demonstration](../demo/DEMONSTRATION_GUIDE.md)
