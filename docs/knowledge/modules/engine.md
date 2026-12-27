# Engine | when the world advances

In the game executable start at `src/game.cpp#main`, then handleEvents and gameLogic. Input events and elapsed time can yield zero or several simulation steps. Loading counts separately. An active session can withhold a tick at `src/automatia_network_session.cpp#beforeSimulationTick`. Safety checks bracket gameLogic. On accepted steps the game advances ticks. `src/game.hpp#TICKS_PER_SECOND` is 50, not a presentation guarantee. The main loop chooses menu, game and camera drawing separately. Zed has a different loop.

For stalls compare `src/automatia_performance.cpp#Collector::recordPresentedFrame` with simulation cost and enabled collectors before editing AI. [Timing audit](../../AUTOMATIA_PERFORMANCE_TIMING_AUDIT.md) and `tests/automatia_performance_tests.cpp` describe instrumentation, not laptop timing. Skip raw histories. [Roadmap](../../MOD_DEVELOPMENT_ROADMAP.md) PERF-01. Reviewed: a801a25d80730727
