#pragma once

#include "automatia_evidence.hpp"

// The network session records the same canonical snapshot that the evidence
// controller uses. Keeping this adapter in game.cpp means authoritative hashes
// include the real map, entity, RNG, timer, and Playable-Z state.
AutomatiaEvidence::Json automatiaNetworkStateSnapshot(int playerIndex = 0);

bool automatiaNetworkCaptureCheckpoint(const std::string& directory,
    AutomatiaEvidence::Json& checkpoint, std::string& error);
