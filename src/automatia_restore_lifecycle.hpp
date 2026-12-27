/*-------------------------------------------------------------------------------

    BARONY AUTOMATIA
    File: automatia_restore_lifecycle.hpp
    Desc: Small, testable policy for retiring capsule bootstrap deletion markers.

-------------------------------------------------------------------------------*/

#pragma once

#include <cstddef>
#include <cmath>
#include <cstdint>
#include <string>

namespace AutomatiaRestore
{
enum class SerializedVelocityStatus
{
    Valid,
    Missing,
    InvalidShape,
    InvalidComponent
};

template <typename JsonValue>
inline SerializedVelocityStatus validateSerializedVelocity(
    const bool present,
    const JsonValue& value
)
{
    if (!present)
    {
        return SerializedVelocityStatus::Missing;
    }
    if (!value.is_array() || value.size() != 3)
    {
        return SerializedVelocityStatus::InvalidShape;
    }
    for (const auto& component : value)
    {
        if (!component.is_number()
            || !std::isfinite(component.get<double>()))
        {
            return SerializedVelocityStatus::InvalidComponent;
        }
    }
    return SerializedVelocityStatus::Valid;
}

template <typename ExpectedHashes, typename ActualHashes>
inline bool validateCanonicalCategoryHashes(
    const ExpectedHashes& expected,
    const ActualHashes& actual,
    const std::uint32_t hashVersion,
    std::string& error
)
{
    if (hashVersion == 0)
    {
        error = "restored full-state canonical hash version is missing";
        return false;
    }
    const char* const requiredCategories[] = {
        "PLAYER", "WORLD", "ENTITIES", "INVENTORY",
        "PLAYABLE_Z", "RNG", "MAP", "GAMEPLAY_TIMERS"
    };
    const auto categoryMatches = [&expected, &actual](const char* category) {
        return expected.contains(category) && expected[category].is_string()
            && actual.contains(category) && actual[category].is_string()
            && expected[category].template get<std::string>()
                == actual[category].template get<std::string>();
    };
    for (const char* category : requiredCategories)
    {
        if (!categoryMatches(category))
        {
            error = std::string("restored canonical ") + category
                + " hash does not match the captured full runtime state";
            return false;
        }
    }
    // Hash version 1 predates PLAYER_RUNTIME. Versions 2 through 5 require it.
    if (hashVersion >= 2 && !categoryMatches("PLAYER_RUNTIME"))
    {
        error = "restored canonical PLAYER_RUNTIME hash does not match the captured full runtime state";
        return false;
    }
    error.clear();
    return true;
}

/*
 * The global deletion list may already contain markers from before capsule
 * bootstrap. Only nodes appended by the completed bootstrap map setup may be
 * retired at its quiescent boundary. If the queue shrank below its baseline,
 * the batch cannot be identified safely and restore must fail closed.
 */
inline bool bootstrapDeletionBatchSize(
    const std::size_t baselineCount,
    const std::size_t currentCount,
    std::size_t& batchCount
)
{
    if (currentCount < baselineCount)
    {
        batchCount = 0;
        return false;
    }
    batchCount = currentCount - baselineCount;
    return true;
}
}
