#pragma once

#include "playable_z.hpp"
#include <charconv>
#include <string_view>

// Zero is not a stair. Keep incomplete input (notably a lone minus sign)
// editable, but never commit it or silently change the author's direction.

// The editor exposes exactly the authored structural layers: 32 floors,
// numbered 0..31 internally and presented as 1..32. This is the single source
// of truth for the stair destination limit. It is not MAPLAYERS - CEILINGLAYER - 1,
// because CEILINGLAYER is a legacy tile-layer index that the playable-Z model does
// not read.
constexpr int EDITOR_STAIR_HIGHEST_FLOOR = static_cast<int>(AUTHORED_MAP_LAYER_COUNT) - 1;

inline int editorStairDelta(std::string_view text, int layer, int highestFloor)
{
    if (text.empty() || text.size() > 3 || layer < 0
        || layer >= static_cast<int>(AUTHORED_MAP_LAYER_COUNT))
    {
        return 0;
    }
    if (text.front() == '+')
    {
        text.remove_prefix(1);
        if (text.empty() || text.front() == '-')
        {
            return 0;
        }
    }
    int delta = 0;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, delta);
    const int source = authoredMapLayerStairSourceFloor(layer);
    if (parsed.ec != std::errc{} || parsed.ptr != end || source > highestFloor
        || source + delta < 0 || source + delta > highestFloor)
    {
        return 0;
    }
    return delta;
}

// Live feedback while the author is still typing. A value is reported as an
// error only when no further digit can make it valid. Empty input, a lone sign,
// and any prefix that a longer number could still complete stay neutral.
enum class EditorStairHint
{
    Neutral,   // nothing typed yet, a lone sign, or a prefix that may still become valid
    Valid,     // complete and in range; delta is meaningful
    Invalid    // no continuation of this text can be in range
};

struct EditorStairLiveState
{
    EditorStairHint hint = EditorStairHint::Neutral;
    int delta = 0;
};

inline EditorStairLiveState editorStairLiveState(std::string_view text, int layer, int highestFloor)
{
    EditorStairLiveState state;
    if (text.empty() || layer < 0 || layer >= static_cast<int>(AUTHORED_MAP_LAYER_COUNT))
    {
        return state;
    }
    const int delta = editorStairDelta(text, layer, highestFloor);
    if (delta)
    {
        state.hint = EditorStairHint::Valid;
        state.delta = delta;
        return state;
    }

    // Decide whether any longer continuation of this prefix could be valid.
    // The reachable destinations are source +/- moves within [0, highestFloor].
    const int source = authoredMapLayerStairSourceFloor(layer);
    const int maxUp = highestFloor - source;   // largest positive delta
    const int maxDown = source;                // largest magnitude of a negative delta
    std::string_view digits = text;
    bool negative = false;
    if (digits.front() == '+' || digits.front() == '-')
    {
        negative = digits.front() == '-';
        digits.remove_prefix(1);
    }
    if (digits.empty())
    {
        return state;   // a lone sign is not yet a number
    }
    int magnitude = 0;
    const auto end = digits.data() + digits.size();
    const auto parsed = std::from_chars(digits.data(), end, magnitude);
    if (parsed.ec == std::errc{} && parsed.ptr != end)
    {
        return state;   // not all digits yet; leave it to the commit check
    }
    if (parsed.ec == std::errc::result_out_of_range)
    {
        state.hint = EditorStairHint::Invalid;
        return state;
    }
    if (parsed.ec != std::errc{})
    {
        return state;   // no digits parsed
    }
    const int limit = negative ? maxDown : maxUp;
    // A further digit makes the magnitude at least ten times larger, so once the
    // current magnitude is already past the limit, no continuation can be valid.
    if (magnitude > limit)
    {
        state.hint = EditorStairHint::Invalid;
    }
    return state;
}
