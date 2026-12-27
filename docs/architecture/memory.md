# 5. What comes back tomorrow?

A creator saves a map to describe the level. A player saves progress to return to a world that has already changed. A developer needs something stricter to reproduce a bug: the same starting conditions, the same inputs at the same simulation steps and an independent comparison.

```text
map file  -> initial layout and markers
save data -> validated world and character records -> gameplay references
capsule   -> preflight gate -> candidate state (may stop here)
recording -> events at ticks -> replay if supported -> compare independent state
```

[Persistence](../knowledge/modules/persistence.md) includes validating a temporary document before replacing its destination. A successful write is not evidence that a live inventory, hotbar and actor links all point to the right objects after reconstruction. A Bug Capsule describes application state, not RAM, GPU resources, an operating system or Steam login. The [developer tools](../knowledge/modules/testing.md) can also record controls, screenshots, timing and state summaries. None authorizes a bypass. Native deterministic acceptance remains incomplete.

## Decision register

These are observed constraints and consequences, not reconstructed author motives.

| Observed boundary | Benefit and cost | Remaining question |
| --- | --- | --- |
| Independent versus derived grids | Preserve separate rooms or consult common structure. Every light and collision consumer must select correctly. | Older files without FDRV cannot prove original intent. |
| Editor sandbox shares parsing, not live dispatch | Safely try variables, not arbitrary game effects. | Can a creator distinguish a blocked command from a syntax error? |
| Stable content names plus runtime numbers | Catalogs can change order. Loads must resolve identities. | Which external versions are compatible? |
| Optional hardware paths | Offline tests can isolate math. They omit real tracking and network timing. | Which reports reproduce on target devices? |

**Proposal, not a product requirement:** use the same small original lookout route for later performance comparisons. Change only one factor per trial.

## Glossary

**Build target:** program or test CMake knows how to produce. **HUD:** information drawn over the world. **Callback:** a function invoked when an event or update is due. **UID:** identifier for locating an object. **Fixture:** deliberately prepared test case. **Hash:** compact fingerprint for comparing data, only as informative as what was included. **Deterministic:** the specified starting state and inputs lead to the same compared result. **Regression:** behavior that stopped working.

Next: [contribute](workflow.md) · [contents](README.md)
