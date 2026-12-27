#include "automatia_bug_capsule.hpp"
#include "monster.hpp"
#include "magic/magic.hpp"
#include "player.hpp"
#include "stat.hpp"

#include <filesystem>
#include <fstream>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <algorithm>
#include <array>
#include <string_view>
#include <stdexcept>

namespace AutomatiaBugCapsule
{

namespace
{

constexpr std::size_t MAX_JSON_BYTES = 128U * 1024U * 1024U;

bool supportedCheckpointVersion(const Json& checkpoint)
{
	if (!checkpoint.is_object() || !checkpoint.contains("checkpoint_version"))
	{
		return false;
	}
	const Json& field = checkpoint["checkpoint_version"];
	std::uint64_t version = 0;
	if (field.is_number_unsigned())
	{
		version = field.get<std::uint64_t>();
	}
	else if (field.is_number_integer())
	{
		const std::int64_t signedVersion = field.get<std::int64_t>();
		if (signedVersion <= 0) return false;
		version = static_cast<std::uint64_t>(signedVersion);
	}
	else
	{
		return false;
	}
	return version == 1 || version == FULL_STATE_CHECKPOINT_VERSION;
}

constexpr std::size_t MAX_ACTIVE_SPELLS_PER_STAT = 128;
constexpr std::size_t MAX_SPELL_ELEMENT_DEPTH = 32;
constexpr std::size_t MAX_SPELL_ELEMENTS_PER_STAT = 4096;

bool finiteNativeReal(const double value)
{
	return std::isfinite(value)
		&& std::isfinite(static_cast<double>(static_cast<real_t>(value)));
}

Json spellElementStateToJson(const AutomatiaEvidence::SpellElementState& element,
	const std::size_t depth, std::size_t& totalElements)
{
	if (depth >= MAX_SPELL_ELEMENT_DEPTH
		|| ++totalElements > MAX_SPELL_ELEMENTS_PER_STAT)
	{
		throw std::runtime_error("active Spell element graph exceeds native bounds");
	}
	Json children = Json::array();
	for (const auto& child : element.elements)
	{
		children.push_back(spellElementStateToJson(child, depth + 1, totalElements));
	}
	return {
		{"damage", element.damage},
		{"damage_secondary", element.damageSecondary},
		{"duration_secondary", element.durationSecondary},
		{"damage_multiplier", element.damageMultiplier},
		{"damage_secondary_multiplier", element.damageSecondaryMultiplier},
		{"channeled_mana_multiplier", element.channeledManaMultiplier},
		{"duration_multiplier", element.durationMultiplier},
		{"duration_secondary_multiplier", element.durationSecondaryMultiplier},
		{"channeled_mana_duration", element.channeledManaDuration},
		{"duration", element.duration},
		{"internal_name", element.internalName},
		{"element_id", element.elementId},
		{"can_be_learned", element.canBeLearned},
		{"channeled_mana", element.channeledMana},
		{"foci_spell", element.fociSpell},
		{"elements", std::move(children)}
	};
}

Json activeSpellStateToJson(const AutomatiaEvidence::ActiveSpellState& spell,
	std::size_t& totalElements)
{
	if (spell.elements.empty())
	{
		throw std::runtime_error("active Spell has no root elements");
	}
	Json elements = Json::array();
	for (const auto& element : spell.elements)
	{
		elements.push_back(spellElementStateToJson(element, 0, totalElements));
	}
	return {
		{"id", spell.id}, {"internal_name", spell.internalName},
		{"difficulty", spell.difficulty}, {"sustain", spell.sustain},
		{"magicstaff", spell.magicstaff}, {"spellbook", spell.spellbook},
		{"magic_grimoire", spell.magicGrimoire},
		{"magic_grimoire_potency", spell.magicGrimoirePotency},
		{"magic_grimoire_mana_reduction", spell.magicGrimoireManaReduction},
		{"hide_from_ui", spell.hideFromUi}, {"rangefinder", spell.rangefinder},
		{"caster_uid", spell.casterUid}, {"distance", spell.distance},
		{"distance_multiplier", spell.distanceMultiplier},
		{"skill_id", spell.skillId}, {"cast_time", spell.castTime},
		{"cast_time_multiplier", spell.castTimeMultiplier},
		{"mana", spell.mana}, {"radius", spell.radius},
		{"radius_multiplier", spell.radiusMultiplier},
		{"drop_table", spell.dropTable}, {"life_time", spell.lifeTime},
		{"life_time_multiplier", spell.lifeTimeMultiplier},
		{"sustain_effect_dissipate", spell.sustainEffectDissipate},
		{"channel_duration", spell.channelDuration},
		{"channel_effect_strength", spell.channelEffectStrength},
		{"elements", std::move(elements)}
	};
}

bool parseSpellElementState(const Json& encoded,
	AutomatiaEvidence::SpellElementState& result, const std::size_t depth,
	std::size_t& totalElements, std::string& error)
{
	if (depth >= MAX_SPELL_ELEMENT_DEPTH || ++totalElements > MAX_SPELL_ELEMENTS_PER_STAT
		|| !encoded.is_object() || !encoded.contains("elements")
		|| !encoded["elements"].is_array()
		|| encoded["elements"].size() > MAX_SPELL_ELEMENTS_PER_STAT
		|| !encoded.contains("internal_name") || !encoded["internal_name"].is_string())
	{
		error = "active Spell element graph exceeds bounds or has malformed ownership data";
		return false;
	}
	const std::array<const char*, 7> integerFields{{
		"damage", "damage_secondary", "duration_secondary",
		"channeled_mana_duration", "duration", "element_id", "channeled_mana"
	}};
	for (const char* field : integerFields)
	{
		if (!encoded.contains(field) || !encoded[field].is_number_integer())
		{
			error = std::string("active Spell element has invalid integer field ") + field;
			return false;
		}
	}
	const std::array<const char*, 5> realFields{{
		"damage_multiplier", "damage_secondary_multiplier",
		"channeled_mana_multiplier", "duration_multiplier",
		"duration_secondary_multiplier"
	}};
	for (const char* field : realFields)
	{
		if (!encoded.contains(field) || !encoded[field].is_number()
			|| !finiteNativeReal(encoded[field].get<double>()))
		{
			error = std::string("active Spell element has invalid real field ") + field;
			return false;
		}
	}
	for (const char* field : {"can_be_learned", "foci_spell"})
	{
		if (!encoded.contains(field) || !encoded[field].is_boolean())
		{
			error = std::string("active Spell element has invalid boolean field ") + field;
			return false;
		}
	}
	const std::string name = encoded["internal_name"].get<std::string>();
	if (name.empty() || name.size() >= 64 || name.find('\0') != std::string::npos)
	{
		error = "active Spell element internal name is invalid";
		return false;
	}
	result.damage = encoded.at("damage").get<std::int32_t>();
	result.damageSecondary = encoded.at("damage_secondary").get<std::int32_t>();
	result.durationSecondary = encoded.at("duration_secondary").get<std::int32_t>();
	result.damageMultiplier = encoded.at("damage_multiplier").get<double>();
	result.damageSecondaryMultiplier = encoded.at("damage_secondary_multiplier").get<double>();
	result.channeledManaMultiplier = encoded.at("channeled_mana_multiplier").get<double>();
	result.durationMultiplier = encoded.at("duration_multiplier").get<double>();
	result.durationSecondaryMultiplier = encoded.at("duration_secondary_multiplier").get<double>();
	result.channeledManaDuration = encoded.at("channeled_mana_duration").get<std::int32_t>();
	result.duration = encoded.at("duration").get<std::int32_t>();
	result.internalName = name;
	result.elementId = encoded.at("element_id").get<std::int32_t>();
	result.canBeLearned = encoded.at("can_be_learned").get<bool>();
	result.channeledMana = encoded.at("channeled_mana").get<std::int32_t>();
	result.fociSpell = encoded.at("foci_spell").get<bool>();
	const std::array<real_t, 5> nativeReals{{
		static_cast<real_t>(result.damageMultiplier),
		static_cast<real_t>(result.damageSecondaryMultiplier),
		static_cast<real_t>(result.channeledManaMultiplier),
		static_cast<real_t>(result.durationMultiplier),
		static_cast<real_t>(result.durationSecondaryMultiplier)}};
	if (std::any_of(nativeReals.begin(), nativeReals.end(),
		[](const real_t value) { return !std::isfinite(static_cast<double>(value)); }))
	{
		error = "active Spell element real field is not representable by the native runtime";
		return false;
	}
	result.elements.clear();
	result.elements.reserve(encoded["elements"].size());
	for (const Json& child : encoded["elements"])
	{
		AutomatiaEvidence::SpellElementState parsed;
		if (!parseSpellElementState(child, parsed, depth + 1, totalElements, error))
		{
			return false;
		}
		result.elements.push_back(std::move(parsed));
	}
	return true;
}

bool spellElementStateContainsUnsupportedChannel(
	const AutomatiaEvidence::SpellElementState& element)
{
	if (element.channeledMana > 0 && !element.fociSpell)
	{
		return true;
	}
	return std::any_of(element.elements.begin(), element.elements.end(),
		spellElementStateContainsUnsupportedChannel);
}

bool parseActiveSpellState(const Json& encoded,
	AutomatiaEvidence::ActiveSpellState& result,
	std::size_t& totalElements, std::string& error,
	const bool allowChannelled = false)
{
	if (!encoded.is_object() || !encoded.contains("elements")
		|| !encoded["elements"].is_array()
		|| encoded["elements"].size() > MAX_SPELL_ELEMENTS_PER_STAT
		|| !encoded.contains("internal_name") || !encoded["internal_name"].is_string())
	{
		error = "active Spell record or element list is malformed";
		return false;
	}
	for (const char* field : {"id", "difficulty", "rangefinder", "skill_id", "mana",
		"radius", "drop_table", "life_time", "sustain_effect_dissipate",
		"channel_duration", "channel_effect_strength"})
	{
		if (!encoded.contains(field) || !encoded[field].is_number_integer())
		{
			error = std::string("active Spell has invalid integer field ") + field;
			return false;
		}
	}
	for (const char* field : {"sustain", "magicstaff", "spellbook", "magic_grimoire",
		"hide_from_ui"})
	{
		if (!encoded.contains(field) || !encoded[field].is_boolean())
		{
			error = std::string("active Spell has invalid boolean field ") + field;
			return false;
		}
	}
	for (const char* field : {"magic_grimoire_potency", "magic_grimoire_mana_reduction",
		"distance", "distance_multiplier", "cast_time", "cast_time_multiplier",
		"radius_multiplier", "life_time_multiplier"})
	{
		if (!encoded.contains(field) || !encoded[field].is_number()
			|| !finiteNativeReal(encoded[field].get<double>()))
		{
			error = std::string("active Spell has invalid real field ") + field;
			return false;
		}
	}
	if (!encoded.contains("caster_uid")
		|| (!encoded["caster_uid"].is_number_unsigned()
			&& !encoded["caster_uid"].is_number_integer()))
	{
		error = "active Spell caster UID is not an unsigned runtime identity";
		return false;
	}
	std::uint64_t casterUid = 0;
	if (encoded["caster_uid"].is_number_unsigned())
	{
		casterUid = encoded["caster_uid"].get<std::uint64_t>();
	}
	else
	{
		const std::int64_t signedCasterUid = encoded["caster_uid"].get<std::int64_t>();
		if (signedCasterUid < 0)
		{
			error = "active Spell caster UID is negative";
			return false;
		}
		casterUid = static_cast<std::uint64_t>(signedCasterUid);
	}
	if (casterUid > std::numeric_limits<std::uint32_t>::max())
	{
		error = "active Spell caster UID exceeds the native runtime identity range";
		return false;
	}
	const std::string name = encoded["internal_name"].get<std::string>();
	if (name.empty() || name.size() >= 64 || name.find('\0') != std::string::npos
		|| encoded.at("rangefinder").get<std::int32_t>() < RANGEFINDER_NONE
		|| encoded.at("rangefinder").get<std::int32_t>() > RANGEFINDER_TOUCH_INTERACT_TEST)
	{
		error = "active Spell internal name or rangefinder is invalid";
		return false;
	}
	result.id = encoded.at("id").get<std::int32_t>();
	result.internalName = name;
	result.difficulty = encoded.at("difficulty").get<std::int32_t>();
	result.sustain = encoded.at("sustain").get<bool>();
	result.magicstaff = encoded.at("magicstaff").get<bool>();
	result.spellbook = encoded.at("spellbook").get<bool>();
	result.magicGrimoire = encoded.at("magic_grimoire").get<bool>();
	result.magicGrimoirePotency = encoded.at("magic_grimoire_potency").get<double>();
	result.magicGrimoireManaReduction = encoded.at("magic_grimoire_mana_reduction").get<double>();
	result.hideFromUi = encoded.at("hide_from_ui").get<bool>();
	result.rangefinder = encoded.at("rangefinder").get<std::int32_t>();
	result.casterUid = static_cast<std::uint32_t>(casterUid);
	result.distance = encoded.at("distance").get<double>();
	result.distanceMultiplier = encoded.at("distance_multiplier").get<double>();
	result.skillId = encoded.at("skill_id").get<std::int32_t>();
	result.castTime = encoded.at("cast_time").get<double>();
	result.castTimeMultiplier = encoded.at("cast_time_multiplier").get<double>();
	result.mana = encoded.at("mana").get<std::int32_t>();
	result.radius = encoded.at("radius").get<std::int32_t>();
	result.radiusMultiplier = encoded.at("radius_multiplier").get<double>();
	result.dropTable = encoded.at("drop_table").get<std::int32_t>();
	result.lifeTime = encoded.at("life_time").get<std::int32_t>();
	result.lifeTimeMultiplier = encoded.at("life_time_multiplier").get<double>();
	result.sustainEffectDissipate = encoded.at("sustain_effect_dissipate").get<std::int32_t>();
	result.channelDuration = encoded.at("channel_duration").get<std::int32_t>();
	result.channelEffectStrength = encoded.at("channel_effect_strength").get<std::int32_t>();
	const std::array<real_t, 8> nativeReals{{
		static_cast<real_t>(result.magicGrimoirePotency),
		static_cast<real_t>(result.magicGrimoireManaReduction),
		static_cast<real_t>(result.distance),
		static_cast<real_t>(result.distanceMultiplier),
		static_cast<real_t>(result.castTime),
		static_cast<real_t>(result.castTimeMultiplier),
		static_cast<real_t>(result.radiusMultiplier),
		static_cast<real_t>(result.lifeTimeMultiplier)}};
	if (std::any_of(nativeReals.begin(), nativeReals.end(),
		[](const real_t value) { return !std::isfinite(static_cast<double>(value)); }))
	{
		error = "active Spell real field is not representable by the native runtime";
		return false;
	}
	result.elements.clear();
	result.elements.reserve(encoded["elements"].size());
	for (const Json& element : encoded["elements"])
	{
		AutomatiaEvidence::SpellElementState parsed;
		if (!parseSpellElementState(element, parsed, 0, totalElements, error))
		{
			return false;
		}
		result.elements.push_back(std::move(parsed));
	}
	const bool hasChannelledElement = std::any_of(result.elements.begin(),
		result.elements.end(), spellElementStateContainsUnsupportedChannel);
	if (hasChannelledElement != allowChannelled)
	{
		error = allowChannelled
			? "channelled Spell DTO has no channelled Element"
			: "active channelled Spell requires process-global ownership";
		return false;
	}
	return true;
}

bool writeJsonAtomic(
	const std::filesystem::path& path,
	const Json& document,
	std::string& error
)
{
	std::error_code ec;
	std::filesystem::create_directories(path.parent_path(), ec);
	if (ec)
	{
		error = "unable to create capsule directory: " + ec.message();
		return false;
	}
	const std::filesystem::path temporary = path.string() + ".tmp";
	std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
	if (!output)
	{
		error = "unable to open capsule temporary file: " + temporary.string();
		return false;
	}
	try
	{
		output << document.dump(2) << '\n';
	}
	catch (const std::exception& exception)
	{
		error = "unable to serialize capsule JSON: " + std::string(exception.what());
		return false;
	}
	output.close();
	if (!output)
	{
		error = "unable to flush capsule file: " + path.string();
		return false;
	}
	std::filesystem::remove(path, ec);
	ec.clear();
	std::filesystem::rename(temporary, path, ec);
	if (ec)
	{
		error = "unable to publish capsule file: " + ec.message();
		return false;
	}
	return true;
}

bool readJson(
	const std::filesystem::path& path,
	Json& document,
	std::string& error
)
{
	std::error_code ec;
	const std::uintmax_t size = std::filesystem::file_size(path, ec);
	if (ec)
	{
		error = "missing capsule file: " + path.string();
		return false;
	}
	if (size > MAX_JSON_BYTES)
	{
		error = "capsule file exceeds the 128 MiB safety limit: " + path.string();
		return false;
	}
	std::ifstream input(path, std::ios::binary);
	if (!input)
	{
		error = "unable to open capsule file: " + path.string();
		return false;
	}
	try
	{
		document = Json::parse(input);
	}
	catch (const std::exception& exception)
	{
		error = "malformed capsule JSON in " + path.string() + ": "
		+ exception.what();
		return false;
	}
	return true;
}

bool requiredString(
	const Json& document,
	const char* name,
	std::string& value,
	std::string& error
)
{
	if (!document.contains(name) || !document[name].is_string()
		|| document[name].get<std::string>().empty())
	{
		error = std::string("capsule manifest field '") + name
			+ "' is required";
		return false;
	}
	value = document[name].get<std::string>();
	return true;
}

bool requiredUnsigned(
	const Json& document,
	const char* name,
	std::uint64_t& value,
	std::string& error
)
{
	if (!document.contains(name) || !document[name].is_number_unsigned())
	{
		error = std::string("capsule manifest field '") + name
			+ "' is required and must be unsigned";
		return false;
	}
	value = document[name].get<std::uint64_t>();
	return true;
}

} // namespace

bool manifestToJson(const Manifest& manifest, Json& document, std::string& error)
{
	if (manifest.version != CURRENT_VERSION
		|| manifest.replayVersion < AutomatiaReplay::MIN_SUPPORTED_VERSION
		|| manifest.replayVersion > AutomatiaReplay::CURRENT_VERSION)
	{
		error = "cannot write an unsupported capsule or replay version";
		return false;
	}
	if (manifest.createdByBuild.empty() || manifest.createdAt.empty()
		|| manifest.map.empty() || manifest.mapInstance.empty())
	{
		error = "capsule manifest is missing provenance or map identity";
		return false;
	}
	if (manifest.failureTick < manifest.checkpointTick)
	{
		error = "capsule failure tick precedes checkpoint tick";
		return false;
	}
	document = {
		{"automatia_bug_capsule_version", manifest.version},
		{"replay_version", manifest.replayVersion},
		{"created_by_build", manifest.createdByBuild},
		{"created_at", manifest.createdAt},
		{"map", manifest.map},
		{"map_instance", manifest.mapInstance},
		{"level", manifest.level},
		{"checkpoint_tick", manifest.checkpointTick},
		{"failure_tick", manifest.failureTick},
		{"feature_flags", manifest.featureFlags},
		{"automation_config", manifest.automationConfig},
		{"platform", manifest.platform}
	};
	error.clear();
	return true;
}

bool manifestFromJson(const Json& document, Manifest& manifest, std::string& error)
{
	try
	{
	if (!document.is_object())
	{
		error = "capsule manifest must be an object";
		return false;
	}
	if (!document.contains("automatia_bug_capsule_version")
		|| !document["automatia_bug_capsule_version"].is_number_unsigned())
	{
		error = "capsule version is required";
		return false;
	}
	const std::uint32_t version =
		document["automatia_bug_capsule_version"].get<std::uint32_t>();
	if (version > CURRENT_VERSION)
	{
		error = "capsule was created by a newer unsupported version";
		return false;
	}
	if (version == 0)
	{
		error = "capsule version 0 is unsupported";
		return false;
	}
	std::int64_t level = 0;
	if (!document.contains("replay_version")
		|| !document["replay_version"].is_number_unsigned()
		|| document["replay_version"].get<std::uint64_t>() == 0
		|| document["replay_version"].get<std::uint64_t>()
			> AutomatiaReplay::CURRENT_VERSION)
	{
		error = "capsule replay version is missing or unsupported";
		return false;
	}
	if (!requiredString(document, "created_by_build", manifest.createdByBuild, error)
		|| !requiredString(document, "created_at", manifest.createdAt, error)
		|| !requiredString(document, "map", manifest.map, error)
		|| !requiredString(document, "map_instance", manifest.mapInstance, error)
		|| !requiredUnsigned(document, "checkpoint_tick", manifest.checkpointTick, error)
		|| !requiredUnsigned(document, "failure_tick", manifest.failureTick, error))
	{
		return false;
	}
	if (manifest.failureTick < manifest.checkpointTick)
	{
		error = "capsule failure tick precedes checkpoint tick";
		return false;
	}
	if (!document.contains("level") || !document["level"].is_number_integer())
	{
		error = "capsule level is required";
		return false;
	}
	level = document["level"].get<std::int64_t>();
	if (level < std::numeric_limits<std::int32_t>::min()
		|| level > std::numeric_limits<std::int32_t>::max())
	{
		error = "capsule level is outside the supported range";
		return false;
	}
	manifest.version = version;
	manifest.replayVersion = document["replay_version"].get<std::uint32_t>();
	manifest.level = document["level"].get<std::int32_t>();
	manifest.featureFlags = document.value("feature_flags", Json::object());
	manifest.automationConfig = document.value("automation_config", Json::object());
	manifest.platform = document.value("platform", std::string{});
	error.clear();
	return true;
	}
	catch (const std::exception& exception)
	{
		error = "malformed capsule manifest: " + std::string(exception.what());
		return false;
	}
}

bool validateSamFingerprintFormat(const std::string& fingerprint, std::string& error)
{
	// Match SAMSync::generateFingerprint(): sorted, unique ns@version[+16-hex-digest]
	// entries separated by semicolons. Empty is the canonical no-mods fingerprint.
	if (fingerprint.empty())
	{
		error.clear();
		return true;
	}
	std::set<std::string> namespaces;
	std::string previous;
	std::size_t start = 0;
	while (start < fingerprint.size())
	{
		const std::size_t end = fingerprint.find(';', start);
		const std::string entry = fingerprint.substr(start,
			end == std::string::npos ? std::string::npos : end - start);
		const std::size_t at = entry.find('@');
		const std::size_t plus = entry.find('+');
		if (entry.empty() || at == std::string::npos || at == 0
			|| at == entry.size() - 1 || entry.find('@', at + 1) != std::string::npos
			|| (plus != std::string::npos && (plus <= at + 1
				|| entry.find('+', plus + 1) != std::string::npos
				|| entry.size() - plus - 1 != 16)))
		{
			error = "S.A.M. fingerprint entry is malformed";
			return false;
		}
		const std::string ns = entry.substr(0, at);
		const std::string version = entry.substr(at + 1,
			(plus == std::string::npos ? entry.size() : plus) - at - 1);
		if (version.empty() || (!previous.empty() && entry <= previous)
			|| !namespaces.insert(ns).second)
		{
			error = "S.A.M. fingerprint entries are not canonical or unique";
			return false;
		}
		if (plus != std::string::npos)
		{
			for (std::size_t i = plus + 1; i < entry.size(); ++i)
			{
				const char c = entry[i];
				if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
				{
					error = "S.A.M. fingerprint digest is not canonical lowercase hexadecimal";
					return false;
				}
			}
		}
		for (const unsigned char c : entry)
		{
			if (c <= 0x20 || c == 0x7f)
			{
				error = "S.A.M. fingerprint contains whitespace or control characters";
				return false;
			}
		}
		previous = entry;
		if (end == std::string::npos) break;
		start = end + 1;
		if (start == fingerprint.size())
		{
			error = "S.A.M. fingerprint has a trailing separator";
			return false;
		}
	}
	error.clear();
	return true;
}

void stampSamFingerprint(Json& snapshot, const std::string& fingerprint)
{
	snapshot["sam_fingerprint"] = fingerprint;
}

bool validateSamFingerprint(
	const Json& snapshot,
	const std::string& fingerprint,
	std::string& error
)
{
	if (!snapshot.is_object()
		|| !snapshot.contains("sam_fingerprint")
		|| !snapshot["sam_fingerprint"].is_string()
		|| snapshot["sam_fingerprint"].get<std::string>() != fingerprint
		|| !validateSamFingerprintFormat(fingerprint, error))
	{
		if (error.empty()) error = "persistent-world snapshot S.A.M. fingerprint does not match";
		return false;
	}
	error.clear();
	return true;
}

bool parseTimingState(const Json& timing, TimingState& state, std::string& error)
{
	const auto readUint32 = [](const Json& object, const char* key,
		std::uint32_t& value) {
		if (!object.is_object() || !object.contains(key)) return false;
		const Json& field = object[key];
		if (field.is_number_unsigned())
		{
			const std::uint64_t number = field.get<std::uint64_t>();
			if (number > std::numeric_limits<std::uint32_t>::max()) return false;
			value = static_cast<std::uint32_t>(number);
			return true;
		}
		if (field.is_number_integer())
		{
			const std::int64_t number = field.get<std::int64_t>();
			if (number < 0
				|| static_cast<std::uint64_t>(number)
					> std::numeric_limits<std::uint32_t>::max()) return false;
			value = static_cast<std::uint32_t>(number);
			return true;
		}
		return false;
	};
	const auto readInt32 = [](const Json& object, const char* key,
		std::int32_t& value) {
		if (!object.is_object() || !object.contains(key)) return false;
		const Json& field = object[key];
		if (field.is_number_unsigned())
		{
			const std::uint64_t number = field.get<std::uint64_t>();
			if (number > static_cast<std::uint64_t>(
				std::numeric_limits<std::int32_t>::max())) return false;
			value = static_cast<std::int32_t>(number);
			return true;
		}
		if (field.is_number_integer())
		{
			const std::int64_t number = field.get<std::int64_t>();
			if (number < std::numeric_limits<std::int32_t>::min()
				|| number > std::numeric_limits<std::int32_t>::max()) return false;
			value = static_cast<std::int32_t>(number);
			return true;
		}
		return false;
	};

	TimingState parsed;
	if (!readUint32(timing, "ticks", parsed.ticks)
		|| !readUint32(timing, "completion_time", parsed.completionTime)
		|| !readInt32(timing, "current_level", parsed.currentLevel)
		|| !timing.is_object() || !timing.contains("secret_level")
		|| !timing["secret_level"].is_boolean()
		|| !readUint32(timing, "map_seed", parsed.mapSeed))
	{
		error = "capsule timing state is invalid";
		return false;
	}
	parsed.secretLevel = timing["secret_level"].get<bool>();
	state = parsed;
	error.clear();
	return true;
}

bool validateRestorePreflight(
	const Json& checkpoint,
	const Json& character,
	const Manifest& manifest,
	std::string& error
)
{
	try
	{
		if (!checkpoint.is_object()
			|| checkpoint.value("format", std::string{}) != "barony-automatia-checkpoint"
			|| !supportedCheckpointVersion(checkpoint)
			|| checkpoint.value("map", std::string{}) != manifest.map
			|| checkpoint.value("map_instance", std::string{}) != manifest.mapInstance
			|| checkpoint.value("character_file", std::string{}) != "character.json")
		{
			error = "checkpoint metadata is unsupported or inconsistent with the capsule manifest";
			return false;
		}
		if (!checkpoint.contains("world") || !checkpoint["world"].is_object()
			|| checkpoint["world"].value("format", std::string{}) != "barony-automatia-world"
			|| !checkpoint.contains("session_id") || !checkpoint["session_id"].is_string()
			|| checkpoint["session_id"].get<std::string>().empty()
			|| checkpoint.value("session_id", std::string{})
				!= checkpoint["world"].value("session_id", std::string{})
			|| !checkpoint.contains("rng") || !checkpoint["rng"].is_object()
			|| !checkpoint.contains("timing") || !checkpoint["timing"].is_object()
			|| !checkpoint.contains("player") || !checkpoint["player"].is_object())
		{
			error = "checkpoint is missing required versioned world/player/timing state";
			return false;
		}
		TimingState timing;
		if (!parseTimingState(checkpoint["timing"], timing, error))
		{
			return false;
		}
		if (manifest.failureTick < manifest.checkpointTick
			|| timing.ticks != manifest.checkpointTick
			|| timing.currentLevel != manifest.level)
		{
			error = "checkpoint timing disagrees with capsule manifest";
			return false;
		}
		if (checkpoint["checkpoint_version"] == FULL_STATE_CHECKPOINT_VERSION
			&& (!checkpoint.contains("runtime_state")
				|| !validateFullRuntimeState(checkpoint["runtime_state"],
					manifest.mapInstance, manifest.checkpointTick, error)))
		{
			if (error.empty()) error = "version-2 checkpoint is missing complete full runtime state";
			return false;
		}
		if (checkpoint["checkpoint_version"] == FULL_STATE_CHECKPOINT_VERSION
			&& (checkpoint["runtime_state"].value("map", std::string{}) != manifest.map
				|| checkpoint["runtime_state"].value("level", std::int32_t{}) != manifest.level
				|| checkpoint["runtime_state"].value("map_seed", std::uint32_t{}) != timing.mapSeed
				|| !checkpoint["player"].contains("entity_uid")
				|| !checkpoint["player"]["entity_uid"].is_number_unsigned()
				|| checkpoint["player"]["entity_uid"]
					!= checkpoint["runtime_state"]["player"]["entity_uid"]))
		{
			error = "version-2 runtime state map, level, or player identity disagrees with the checkpoint manifest";
			return false;
		}
		if (checkpoint["checkpoint_version"] == FULL_STATE_CHECKPOINT_VERSION)
		{
			const Json& legacy = checkpoint["player"];
			const Json& native = checkpoint["runtime_state"]["player"];
			for (const char* field : {"slot", "position", "rotation", "velocity",
				"playable_floor", "authored_map_layer"})
			{
				if (!legacy.contains(field) || legacy[field] != native[field])
				{
					error = std::string("version-2 native Player disagrees with checkpoint field: ") + field;
					return false;
				}
			}
		}
		const std::string fingerprint = checkpoint["world"].value("sam_fingerprint", std::string{});
		if (!checkpoint["world"].contains("sam_fingerprint")
			|| !checkpoint["world"]["sam_fingerprint"].is_string()
			|| !validateSamFingerprintFormat(fingerprint, error))
		{
			if (error.empty()) error = "checkpoint world is missing a valid S.A.M. fingerprint";
			return false;
		}
		for (const char* stream : {"local", "net", "map", "map_server", "map_sequence"})
		{
			if (!checkpoint["rng"].contains(stream) || !checkpoint["rng"][stream].is_object())
			{
				error = std::string("capsule RNG stream is missing: ") + stream;
				return false;
			}
		}
		const Json& player = checkpoint["player"];
		for (const char* vectorName : {"position", "rotation", "velocity"})
		{
			if (!player.contains(vectorName) || !player[vectorName].is_array()
				|| player[vectorName].size() != 3)
			{
				error = "capsule player vector is missing or malformed";
				return false;
			}
			for (const Json& component : player[vectorName])
			{
				if (!component.is_number() || !std::isfinite(component.get<double>()))
				{
					error = "capsule player vector contains a non-finite component";
					return false;
				}
			}
		}
		if (!player.contains("playable_floor") || !player["playable_floor"].is_number_integer()
			|| !player.contains("authored_map_layer") || !player["authored_map_layer"].is_number_integer()
			|| !player.contains("entity_uid") || !player["entity_uid"].is_number_unsigned())
		{
			error = "capsule player or Playable-Z metadata is invalid";
			return false;
		}
		if (!character.is_object() || character.value("magic_cookie", std::string{}) != "BARONYJSONSAVE"
			|| !character.contains("players") || !character["players"].is_array()
			|| character["players"].empty()
			|| !character.contains("players_connected") || !character["players_connected"].is_array()
			|| character["players_connected"].empty()
			|| !character["players_connected"][0].is_number_integer()
			|| character["players_connected"][0].get<std::int64_t>() == 0
			|| (!character.contains("gamekey")
				|| (!character["gamekey"].is_number_unsigned()
					&& !character["gamekey"].is_number_integer())))
		{
			error = "capsule character save is missing required compatible player state";
			return false;
		}
		std::string gameKey;
		if (character["gamekey"].is_number_unsigned())
			gameKey = std::to_string(character["gamekey"].get<std::uint64_t>());
		else
			gameKey = std::to_string(character["gamekey"].get<std::int64_t>());
		if (gameKey != checkpoint["session_id"].get<std::string>())
		{
			error = "capsule character state is incompatible with its checkpoint session";
			return false;
		}
		error.clear();
		return true;
	}
	catch (const std::exception& exception)
	{
		error = "malformed capsule restore metadata: " + std::string(exception.what());
		return false;
	}
}

bool makeFullRuntimeState(
	const AutomatiaEvidence::Snapshot& snapshot,
	const std::uint32_t nextEntityUid,
	const std::uint32_t nextItemUid,
	Json& state,
	std::string& error
)
{
	try
	{
		const bool hasNonPlayerStatEvidence = std::any_of(
			snapshot.entities.begin(), snapshot.entities.end(),
			[](const AutomatiaEvidence::EntityState& entity)
			{
				return entity.nonPlayerStat.present
					|| !entity.nonPlayerStat.source.empty();
			});
		if (hasNonPlayerStatEvidence)
		{
			error = "full runtime capsule cannot discard partial non-player Stat evidence";
			return false;
		}
		if (snapshot.mapInstance.empty() || snapshot.map.empty()
			|| nextEntityUid == 0
			|| nextEntityUid > static_cast<std::uint32_t>(
				std::numeric_limits<std::int32_t>::max())
			|| nextItemUid == 0
			|| nextItemUid == std::numeric_limits<std::uint32_t>::max())
		{
			error = "full runtime state is missing map identity or UID allocator state";
			return false;
		}
		const auto itemJson = [](const AutomatiaEvidence::InventoryState& item,
			const char* container, const std::size_t ordinal)
		{
			return Json{
				{"container", container}, {"container_ordinal", ordinal},
				{"stable_id", item.stableId}, {"uid", item.uid},
				{"type", item.type}, {"status", item.status},
				{"beatitude", item.beatitude}, {"count", item.count},
				{"appearance", item.appearance}, {"x", item.x},
				{"y", item.y}, {"identified", item.identified},
					{"owner_uid", item.ownerUid},
					{"interact_npc_uid", item.interactNpcUid},
					{"forced_pickup", item.forcedPickup},
					{"droppable", item.droppable},
					{"sold_to_shop", item.soldToShop},
					{"hidden_from_shop", item.hiddenFromShop},
					{"notify_icon", item.notifyIcon},
					{"spell_notify_icon", item.spellNotifyIcon},
					{"trading_skill_requirement", item.tradingSkillRequirement},
					{"special_shop_consumable", item.specialShopConsumable}
			};
		};
		const auto spellMechanicsJson = [](const AutomatiaEvidence::PlayerSpellMechanicsState& mechanics)
		{
			const auto encodePairs = [](const auto& pairs)
			{
				Json encoded = Json::array();
				for (const auto& pair : pairs)
				{
					encoded.push_back({pair.first, pair.second});
				}
				return encoded;
			};
			return Json{
				{"complete", mechanics.complete},
				{"sustained_spell_mp_used", mechanics.sustainedSpellMpUsed},
				{"base_spell_mp_used", mechanics.baseSpellMpUsed},
				{"sustained_spell_id_counters", encodePairs(mechanics.sustainedSpellIdCounters)},
				{"base_spell_level_up_procs", encodePairs(mechanics.baseSpellLevelUpProcs)},
				{"escalating_spell_rng_rolls", encodePairs(mechanics.escalatingSpellRngRolls)}
			};
		};
		const auto compendiumProgressJson = [](const AutomatiaEvidence::PlayerCompendiumProgressState& progress)
		{
			Json itemEvents = Json::array();
			for (const auto& category : progress.itemEvents)
			{
				Json events = Json::array();
				for (const auto& event : category.second)
				{
					events.push_back({event.first, event.second});
				}
				itemEvents.push_back({category.first, std::move(events)});
			}
			Json floorEvents = Json::array();
			for (const auto& floor : progress.floorEvents)
			{
				Json categories = Json::array();
				for (const auto& category : floor.second)
				{
					Json events = Json::array();
					for (const auto& event : category.second)
					{
						events.push_back({event.first, event.second});
					}
					categories.push_back({category.first, std::move(events)});
				}
				floorEvents.push_back({floor.first, std::move(categories)});
			}
			const auto encodeTimes = [](const auto& times)
			{
				Json encoded = Json::array();
				for (const auto& entry : times)
				{
					encoded.push_back({entry.first, entry.second});
				}
				return encoded;
			};
			return Json{
				{"complete", progress.complete},
				{"item_events", std::move(itemEvents)},
				{"floor_events", std::move(floorEvents)},
				{"player_dist_accum", progress.playerDistAccum},
				{"player_sneak_time", progress.playerSneakTime},
				{"player_alive_time_moving", progress.playerAliveTimeMoving},
				{"player_alive_time_stopped", progress.playerAliveTimeStopped},
				{"player_alive_time_total", progress.playerAliveTimeTotal},
				{"player_game_time_total", progress.playerGameTimeTotal},
				{"player_equip_slot_time", encodeTimes(progress.playerEquipSlotTime)},
				{"ally_time_spent", encodeTimes(progress.allyTimeSpent)}
			};
		};
		const auto validCompendiumProgress = [](const AutomatiaEvidence::PlayerCompendiumProgressState& progress)
		{
			constexpr std::size_t maxEntries = 65536;
			constexpr std::size_t maxKeyBytes = 4096;
			std::size_t entries = 0;
			const auto addEntries = [&entries, maxEntries](const std::size_t count) {
				if (count > maxEntries - entries) return false;
				entries += count;
				return true;
			};
			const auto validName = [maxKeyBytes](const std::string& name) {
				return name.size() <= maxKeyBytes
					&& name.find('\0') == std::string::npos;
			};
			if (!progress.complete || !std::isfinite(progress.playerDistAccum)
				|| std::abs(progress.playerDistAccum) > static_cast<double>(
					std::numeric_limits<real_t>::max())
				|| !addEntries(progress.itemEvents.size())
				|| !addEntries(progress.floorEvents.size())
				|| !addEntries(progress.playerEquipSlotTime.size())
				|| !addEntries(progress.allyTimeSpent.size())) return false;
			for (const auto& category : progress.itemEvents)
			{
				if (!validName(category.first) || !addEntries(category.second.size())) return false;
			}
			for (const auto& floor : progress.floorEvents)
			{
				if (!addEntries(floor.second.size())) return false;
				for (const auto& category : floor.second)
				{
					if (!validName(category.first)
						|| !addEntries(category.second.size())) return false;
				}
			}
			return true;
		};
		const auto validSpellMechanics = [](const AutomatiaEvidence::PlayerSpellMechanicsState& mechanics)
		{
			const auto validPairs = [](const auto& pairs, const bool floatingValues)
			{
				if (pairs.size() > static_cast<std::size_t>(NUM_SPELLS)) return false;
				std::int32_t previousSpellId = -1;
				for (const auto& pair : pairs)
				{
					if (pair.first <= previousSpellId || pair.first < 0
						|| pair.first >= NUM_SPELLS)
					{
						return false;
					}
					previousSpellId = pair.first;
					if (floatingValues)
					{
						if (!std::isfinite(pair.second) || pair.second < 0.0
							|| pair.second > static_cast<double>(
								std::numeric_limits<real_t>::max()))
						{
							return false;
						}
					}
					else if (pair.second < 0)
					{
						return false;
					}
				}
				return true;
			};
			return mechanics.complete
				&& std::all_of(mechanics.sustainedSpellMpUsed.begin(),
					mechanics.sustainedSpellMpUsed.end(), [](const std::int32_t value) { return value >= 0; })
				&& std::all_of(mechanics.baseSpellMpUsed.begin(), mechanics.baseSpellMpUsed.end(),
					[](const std::int32_t value) { return value >= 0; })
				&& validPairs(mechanics.sustainedSpellIdCounters, true)
				&& validPairs(mechanics.baseSpellLevelUpProcs, false)
				&& validPairs(mechanics.escalatingSpellRngRolls, false);
		};
		const auto& runtimeStat = snapshot.player.runtimeStat;
		if (!validSpellMechanics(snapshot.player.spellMechanics)
			|| !validCompendiumProgress(snapshot.player.compendiumProgress)
			|| !runtimeStat.complete || runtimeStat.miscFlags.size() != 32
			|| runtimeStat.levelStatBonuses.size() != 6
			|| runtimeStat.levelStatTimers.size() != 12
			|| runtimeStat.proficiencies.size() != 16
			|| runtimeStat.effectAccretionTimes.size() != 160
			|| runtimeStat.itemLastDegradeTicks.size() > NUMITEMS
			|| runtimeStat.voidChestInventory.size() > 65536
			|| runtimeStat.playerLootbags.size() > 65536
			|| !std::isfinite(runtimeStat.rangedAccuracy)
			|| runtimeStat.rangedAccuracy < 0.0 || runtimeStat.rangedAccuracy > 100.0
			|| runtimeStat.attributes.size() > 256
			|| !std::isfinite(snapshot.player.playerLastX)
			|| !std::isfinite(snapshot.player.playerLastY))
		{
			error = "full runtime Player mutable Stat state is incomplete or incompatible";
			return false;
		}
		for (const auto& attribute : runtimeStat.attributes)
		{
			if (attribute.first.empty() || attribute.first.size() > 128
				|| attribute.second.size() > 1024)
			{
				error = "full runtime Player mutable Stat attribute exceeds bounds";
				return false;
			}
		}

		Json entities = Json::array();
			std::vector<const AutomatiaEvidence::EntityState*> orderedEntities;
			orderedEntities.reserve(snapshot.entities.size());
			for (const auto& entity : snapshot.entities) orderedEntities.push_back(&entity);
			std::sort(orderedEntities.begin(), orderedEntities.end(),
				[](const auto* lhs, const auto* rhs) {
					return lhs->uid != rhs->uid ? lhs->uid < rhs->uid
						: lhs->registrationOrder < rhs->registrationOrder;
				});
			std::set<std::uint32_t> entityUids;
			std::set<std::uint64_t> sentinelRegistrationOrders;
			std::uint32_t maximumPositiveEntityUid = 0;
			constexpr std::uint32_t sharedSentinelUid = static_cast<std::uint32_t>(-3);
			for (const auto* entity : orderedEntities)
			{
			auto rejectEntity = [&](const char* reason) {
				error = "full runtime entity state invalid for uid "
					+ std::to_string(entity->uid) + " (sprite "
					+ std::to_string(entity->sprite) + "): " + reason;
				if (std::string_view(reason) == "duplicate runtime identity")
				{
					std::size_t reported = 0;
					error += "; instances=";
					for (const auto* duplicate : orderedEntities)
					{
						if (duplicate->uid != entity->uid) continue;
						if (reported == 8)
						{
							error += ",...";
							break;
						}
						if (reported != 0) error += ",";
						++reported;
						const std::int32_t skill0 = duplicate->skills.empty()
							? 0 : duplicate->skills.front();
						error += "{sprite=" + std::to_string(duplicate->sprite)
							+ ",pid=" + std::to_string(duplicate->persistentId)
							+ ",parent=" + std::to_string(duplicate->parentUid)
							+ ",ticks=" + std::to_string(duplicate->ticks)
							+ ",x=" + std::to_string(duplicate->x)
							+ ",y=" + std::to_string(duplicate->y)
							+ ",skill0=" + std::to_string(skill0) + "}";
					}
				}
				return false;
			};
				if (entity->uid == 0) return rejectEntity("zero runtime identity");
				const bool sharedFlame = entity->uid == sharedSentinelUid
					&& entity->callbackIdentity == "flame"
					&& entity->sprite == SPRITE_FLAME && entity->parentUid != 0;
				const bool sharedPathPreview = entity->uid == sharedSentinelUid
					&& entity->callbackIdentity == "path_preview"
					&& entity->sprite == -1 && entity->parentUid != 0
					&& entity->skills.size() == NUMENTITYSKILLS
					&& entity->skills[2] >= 0 && entity->skills[2] < MAXPLAYERS
					&& entity->skills[12] >= 1 && entity->skills[12] <= 4
					&& entity->flags.size() == 24
					&& entity->flags[NOUPDATE] && entity->flags[INVISIBLE]
					&& entity->flags[PASSABLE];
				if (entity->uid == sharedSentinelUid)
				{
					if (!sharedFlame && !sharedPathPreview)
						return rejectEntity("unsupported shared negative runtime identity");
					if (entity->registrationOrder >= snapshot.entities.size()
						|| !sentinelRegistrationOrders.insert(
							entity->registrationOrder).second)
						return rejectEntity("shared sentinel registration order is invalid or duplicated");
				}
				else
				{
					if (entity->uid > static_cast<std::uint32_t>(
						std::numeric_limits<std::int32_t>::max()))
						return rejectEntity("unsupported negative runtime identity");
					if (!entityUids.insert(entity->uid).second)
						return rejectEntity("duplicate runtime identity");
					maximumPositiveEntityUid = std::max(maximumPositiveEntityUid,
						entity->uid);
				}
			if (entity->skills.empty()) return rejectEntity("missing integer skill projection");
			if (entity->floatingSkills.empty()) return rejectEntity("missing floating-skill projection");
			if (entity->flags.empty()) return rejectEntity("missing flag projection");
			if (entity->textCaptureTruncated) return rejectEntity("text projection exceeded capture bound");
			if (!std::isfinite(entity->x)) return rejectEntity("non-finite x position");
			if (!std::isfinite(entity->y)) return rejectEntity("non-finite y position");
			if (!std::isfinite(entity->z)) return rejectEntity("non-finite z position");
			if (!std::isfinite(entity->yaw)) return rejectEntity("non-finite yaw");
			if (!std::isfinite(entity->pitch)) return rejectEntity("non-finite pitch");
			if (!std::isfinite(entity->roll)) return rejectEntity("non-finite roll");
			if (!std::isfinite(entity->velocityX)) return rejectEntity("non-finite x velocity");
			if (!std::isfinite(entity->velocityY)) return rejectEntity("non-finite y velocity");
			if (!std::isfinite(entity->velocityZ)) return rejectEntity("non-finite z velocity");
		}
		for (const auto* entity : orderedEntities)
		{
				if (entity->parentUid == sharedSentinelUid
					|| (entity->parentUid != 0 && entityUids.count(entity->parentUid) == 0))
				{
					error = "full runtime entity parent UID is not present in the checkpoint map";
					return false;
				}
			Json childUids = Json::array();
			for (const auto* child : orderedEntities)
			{
				if (child->parentUid == entity->uid) childUids.push_back(child->uid);
			}
				const bool sharedSentinel = entity->uid == sharedSentinelUid;
				entities.push_back({
					{"runtime_uid", entity->uid}, {"persistent_id", entity->persistentId},
					// Runtime UID is the exact restoration identity. Persistent IDs are
					// preserved as canonical-hash metadata, but are not assumed unique.
					{"identity", sharedSentinel
						? "runtime:" + std::to_string(entity->uid) + ":instance:"
							+ std::to_string(entity->registrationOrder)
						: "runtime:" + std::to_string(entity->uid)},
					{"registration_order", entity->registrationOrder},
					{"callback_identity", entity->callbackIdentity},
				{"canonical_hash_identity", entity->persistentId != 0
					? "persistent:" + std::to_string(entity->persistentId)
					: "runtime:" + std::to_string(entity->uid)},
				{"kind", entity->kind}, {"sprite", entity->sprite},
				{"map_instance", snapshot.mapInstance},
				{"playable_floor", entity->playableFloor},
				{"authored_map_layer", entity->authoredMapLayer},
				{"age_ticks", entity->ticks},
				{"position", {entity->x, entity->y, entity->z}},
				{"rotation", {entity->yaw, entity->pitch, entity->roll}},
				{"velocity", {entity->velocityX, entity->velocityY, entity->velocityZ}},
				{"parent_uid", entity->parentUid},
				{"parent_persistent_id", entity->parentPersistentId},
				{"child_uids", std::move(childUids)},
				{"skills", entity->skills},
				{"floating_skills", entity->floatingSkills},
				{"flags", entity->flags}, {"text", entity->text}
			});
		}
			if (maximumPositiveEntityUid != 0
				&& nextEntityUid <= maximumPositiveEntityUid)
		{
			error = "entity UID allocator would collide with a preserved runtime identity";
			return false;
		}

		Json inventories = Json::array();
		std::set<std::uint32_t> itemUids;
		std::map<std::uint32_t, Json> itemRecordsByUid;
		std::size_t lootbagItemCount = 0;
		for (std::size_t index = 0; index < snapshot.player.inventory.size(); ++index)
		{
			const auto& item = snapshot.player.inventory[index];
			if (item.uid == 0 || !itemUids.insert(item.uid).second)
			{
				error = "full runtime inventory contains a duplicate or invalid item UID";
				return false;
			}
			Json record = itemJson(item, "inventory", index);
			itemRecordsByUid.emplace(item.uid, record);
			inventories.push_back(std::move(record));
		}
		// Canonical evidence stores equipment as a vector. Its production capture
		// order is the fixed slot order emitted by automatiaBuildEvidenceSnapshot.
		if (snapshot.player.equipment.size() != snapshot.player.equipmentSlots.size())
		{
			error = "full runtime equipment slot references are incomplete";
			return false;
		}
		std::set<std::string> equipmentSlots;
		std::set<std::uint32_t> equipmentItemUids;
		Json equipmentBindings = Json::array();
		for (std::size_t index = 0; index < snapshot.player.equipment.size(); ++index)
		{
			const auto& item = snapshot.player.equipment[index];
			const std::string& slotName = snapshot.player.equipmentSlots[index];
			if (item.uid == 0 || !equipmentItemUids.insert(item.uid).second)
			{
				error = "full runtime equipment contains a duplicate or invalid item UID";
				return false;
			}
			if (slotName.empty() || !equipmentSlots.insert(slotName).second)
			{
				error = "full runtime equipment contains a duplicate or missing slot reference";
				return false;
			}
			equipmentBindings.push_back({{"slot", slotName}, {"item_uid", item.uid}});
			const auto existing = itemRecordsByUid.find(item.uid);
			if (existing != itemRecordsByUid.end())
			{
				Json inventoryItem = existing->second;
				Json equipmentItem = itemJson(item, "inventory", 0);
				inventoryItem.erase("container");
				inventoryItem.erase("container_ordinal");
				equipmentItem.erase("container");
				equipmentItem.erase("container_ordinal");
				if (inventoryItem != equipmentItem)
				{
					error = "full runtime equipment alias disagrees with its inventory Item state";
					return false;
				}
				continue;
			}
			if (!itemUids.insert(item.uid).second)
			{
				error = "full runtime equipment Item UID collides with another owned Item";
				return false;
			}
			Json record = itemJson(item, "equipment", index);
			record["equipment_slot"] = slotName;
			itemRecordsByUid.emplace(item.uid, record);
			inventories.push_back(std::move(record));
		}
		for (std::size_t index = 0; index < runtimeStat.voidChestInventory.size(); ++index)
		{
			const auto& item = runtimeStat.voidChestInventory[index];
			if (item.uid == 0 || !itemUids.insert(item.uid).second)
			{
				error = "full runtime void-chest inventory contains a duplicate or invalid item UID";
				return false;
			}
			inventories.push_back(itemJson(item, "void_chest", index));
		}
		Json lootbags = Json::array();
		std::uint32_t previousLootbagKey = 0;
		bool hasPreviousLootbag = false;
		for (const auto& lootbag : runtimeStat.playerLootbags)
		{
			if ((hasPreviousLootbag && lootbag.key <= previousLootbagKey)
				|| lootbag.items.size() > 65536 - lootbagItemCount)
			{
				error = "full runtime Player lootbags are noncanonical or exceed bounded item count";
				return false;
			}
			previousLootbagKey = lootbag.key;
			hasPreviousLootbag = true;
			lootbagItemCount += lootbag.items.size();
			Json itemUidsForBag = Json::array();
			for (std::size_t index = 0; index < lootbag.items.size(); ++index)
			{
				const auto& item = lootbag.items[index];
				if (item.uid == 0 || !itemUids.insert(item.uid).second)
				{
					error = "full runtime lootbag inventory contains a duplicate or invalid item UID";
					return false;
				}
				Json record = itemJson(item, "lootbag", index);
				record["container_key"] = lootbag.key;
				inventories.push_back(std::move(record));
				itemUidsForBag.push_back(item.uid);
			}
			lootbags.push_back({
				{"key", lootbag.key}, {"spawn_x", lootbag.spawnX},
				{"spawn_y", lootbag.spawnY},
				{"spawned_on_ground", lootbag.spawnedOnGround},
				{"looted", lootbag.looted}, {"item_uids", std::move(itemUidsForBag)}
			});
		}
		if (!itemUids.empty() && nextItemUid <= *itemUids.rbegin())
		{
			error = "item UID allocator would collide with a preserved runtime identity";
			return false;
		}

		Json rngStreams = Json::array();
		std::set<std::string> rngNames;
		for (const auto& rng : snapshot.rng)
		{
			if (rng.name.empty() || !rngNames.insert(rng.name).second
				|| rng.seedSize > 255 || rng.index1 > 255 || rng.index2 > 255)
			{
				error = "full runtime RNG state contains a duplicate or invalid stream";
				return false;
			}
			Json seed = Json::array(), buffer = Json::array();
			for (const auto value : rng.seed) seed.push_back(value);
			for (const auto value : rng.buffer) buffer.push_back(value);
			rngStreams.push_back({{"name", rng.name}, {"seeded", rng.seeded},
				{"seed_size", rng.seedSize}, {"index1", rng.index1},
				{"index2", rng.index2}, {"bytes_read", rng.bytesRead},
				{"seed", std::move(seed)}, {"buffer", std::move(buffer)}});
		}
		for (const char* required : {"local", "net", "map", "map_server", "map_sequence"})
		{
			if (rngNames.count(required) == 0)
			{
				error = std::string("full runtime RNG state is missing stream '") + required + "'";
				return false;
			}
		}
		const auto hashes = AutomatiaEvidence::hashSnapshot(snapshot);
		Json categoryHashes = Json::object();
		for (const auto& entry : hashes.categories)
			categoryHashes[entry.first] = AutomatiaEvidence::hashToHex(entry.second);
		if (runtimeStat.activeSpells.size() > MAX_ACTIVE_SPELLS_PER_STAT)
		{
			error = "full runtime Player Stat exceeds the active Spell count bound";
			return false;
		}
		Json activeSpells = Json::array();
		Json channeledSpells = Json::array();
		std::size_t totalSpellElements = 0;
		for (const auto& spell : runtimeStat.activeSpells)
		{
			activeSpells.push_back(activeSpellStateToJson(spell, totalSpellElements));
		}
		if (runtimeStat.channeledSpells.size() > MAX_ACTIVE_SPELLS_PER_STAT)
		{
			error = "full runtime Player Stat exceeds the channelled Spell count bound";
			return false;
		}
		for (const auto& spell : runtimeStat.channeledSpells)
		{
			if (std::none_of(spell.elements.begin(), spell.elements.end(),
				spellElementStateContainsUnsupportedChannel))
			{
				error = "full runtime channelled Spell DTO has no channelled Element";
				return false;
			}
			channeledSpells.push_back(activeSpellStateToJson(spell, totalSpellElements));
		}
		Json mutableStat = {
			{"complete", runtimeStat.complete}, {"max_hp", runtimeStat.maxHp},
			{"type", runtimeStat.type}, {"sex", runtimeStat.sex},
			{"appearance", runtimeStat.appearance},
			{"name", runtimeStat.name},
			{"custom_dialogue_id", runtimeStat.customDialogueId},
			{"old_hp", runtimeStat.oldHp}, {"max_mp", runtimeStat.maxMp},
			{"experience", runtimeStat.experience}, {"level", runtimeStat.level},
			{"gold", runtimeStat.gold}, {"hunger", runtimeStat.hunger},
			{"random_attributes", runtimeStat.randomAttributes},
			{"random_vitals", runtimeStat.randomVitals},
			{"random_level", runtimeStat.randomLevel},
			{"random_gold", runtimeStat.randomGold},
			{"misc_flags", runtimeStat.miscFlags},
			{"level_stat_bonuses", runtimeStat.levelStatBonuses},
			{"level_stat_timers", runtimeStat.levelStatTimers},
			{"proficiencies", runtimeStat.proficiencies},
			{"effect_accretion_times", runtimeStat.effectAccretionTimes},
			{"attributes", runtimeStat.attributes},
			{"defending", runtimeStat.defending}, {"parrying", runtimeStat.parrying},
			{"ranged_accuracy_last_target", runtimeStat.rangedAccuracyLastTarget},
			{"ranged_accuracy", runtimeStat.rangedAccuracy},
			{"ranged_accuracy_last_tick", runtimeStat.rangedAccuracyLastTick},
			{"leader_uid", runtimeStat.leaderUid},
			{"poison_killer_uid", runtimeStat.poisonKillerUid},
			{"killer_uid", runtimeStat.killerUid},
			{"killer_kind", runtimeStat.killerKind},
			{"killer_monster", runtimeStat.killerMonster},
			{"killer_item", runtimeStat.killerItem},
			{"killer_name", runtimeStat.killerName},
				{"obituary", runtimeStat.obituary},
				{"follower_uids", runtimeStat.followerUids},
					{"active_spells", std::move(activeSpells)},
					{"channeled_spells", std::move(channeledSpells)},
				{"monster_idlevar", runtimeStat.monsterIdleVar},
			{"item_last_degrade_ticks", [&runtimeStat]() {
				Json entries = Json::array();
				for (const auto& entry : runtimeStat.itemLastDegradeTicks)
					entries.push_back({entry.first, entry.second});
				return entries;
			}()},
				{"void_chest_inventory", [&runtimeStat]() {
					Json uids = Json::array();
					for (const auto& item : runtimeStat.voidChestInventory)
						uids.push_back(item.uid);
					return uids;
				}()},
				{"player_lootbags", std::move(lootbags)}
			};

		state = {
			{"format", "barony-automatia-full-runtime-state"},
			{"schema_version", FULL_STATE_SCHEMA_VERSION},
			{"complete", true},
			{"capture_scope", "canonical_hash_contract_v14"},
			{"runtime_restore_supported", false},
			{"identity_strategy", "exact_runtime_uid_preservation"},
			{"map_instance", snapshot.mapInstance},
			{"tick", snapshot.tick},
			{"hash_version", AutomatiaEvidence::HASH_VERSION},
			{"map", snapshot.map}, {"level", snapshot.level},
			{"map_seed", snapshot.mapSeed},
			{"player", {
				{"slot", snapshot.player.slot}, {"entity_uid", snapshot.player.entityUid},
				{"equipment_bindings", std::move(equipmentBindings)},
				{"position", {snapshot.player.x, snapshot.player.y, snapshot.player.z}},
				{"rotation", {snapshot.player.yaw, snapshot.player.pitch, snapshot.player.roll}},
				{"velocity", {snapshot.player.velocityX, snapshot.player.velocityY, snapshot.player.velocityZ}},
				{"hp", snapshot.player.hp}, {"mp", snapshot.player.mp},
				{"player_last_position", {snapshot.player.playerLastX, snapshot.player.playerLastY}},
				{"spell_mechanics", spellMechanicsJson(snapshot.player.spellMechanics)},
				{"compendium_progress", compendiumProgressJson(snapshot.player.compendiumProgress)},
				{"mutable_stat", std::move(mutableStat)},
				{"strength", snapshot.player.strength}, {"dexterity", snapshot.player.dexterity},
				{"constitution", snapshot.player.constitution},
				{"intelligence", snapshot.player.intelligence},
				{"perception", snapshot.player.perception}, {"charisma", snapshot.player.charisma},
				{"selected_hotbar", snapshot.player.selectedHotbar},
				{"normal_hotbar_selected_slot", snapshot.player.normalHotbarSelectedSlot},
				{"magic_hotbar_selected_slot", snapshot.player.magicHotbarSelectedSlot},
				{"magic_hotbar_active", snapshot.player.magicHotbarActive},
				{"magic_hotbar_toggle_latched", snapshot.player.magicHotbarToggleLatched},
				{"shoot_mode", snapshot.player.shootMode},
				{"movement_quick_turn_rotation", snapshot.player.movementQuickTurnRotation},
				{"movement_quick_turn_start_ticks", snapshot.player.movementQuickTurnStartTicks},
				{"movement_doing_quick_turn", snapshot.player.movementDoingQuickTurn},
				{"quick_turn_direction", snapshot.player.quickTurnDirection},
				{"quick_turn_speed", snapshot.player.quickTurnSpeed},
				{"control_enabled", snapshot.player.controlEnabled},
				{"playable_floor", snapshot.player.playableFloor},
				{"authored_map_layer", snapshot.player.authoredMapLayer},
				{"effects", snapshot.player.effects}, {"effect_timers", snapshot.player.effectTimers},
				{"normal_hotbar_item_uids", snapshot.player.normalHotbarItemUids},
				{"magic_hotbar_item_uids", snapshot.player.magicHotbarItemUids},
				{"alternate_hotbar_item_uids", snapshot.player.alternateHotbarItemUids}
			}},
			{"entities", std::move(entities)}, {"inventories", std::move(inventories)},
			{"allocators", {{"entity_uids_next", nextEntityUid}, {"item_uids_next", nextItemUid}}},
			{"rng_streams", std::move(rngStreams)},
			{"map_features", snapshot.mapFeatures},
			{"playable_z_features", snapshot.playableZFeatures},
			{"gameplay_timers", snapshot.gameplayTimers},
			{"canonical_hashes", std::move(categoryHashes)}
		};
		state["player_slots"] = Json::array();
		if (!snapshot.playerSlots.empty())
		{
			if (snapshot.playerSlots.size() > MAXPLAYERS)
			{
				error = "full runtime active Player roster exceeds engine slot capacity";
				state = Json::object();
				return false;
			}
			std::vector<const AutomatiaEvidence::PlayerState*> orderedPlayers;
			orderedPlayers.reserve(snapshot.playerSlots.size());
			for (const auto& player : snapshot.playerSlots)
			{
				orderedPlayers.push_back(&player);
			}
			std::sort(orderedPlayers.begin(), orderedPlayers.end(),
				[](const auto* lhs, const auto* rhs) {
					return lhs->slot < rhs->slot;
				});
			std::set<std::int32_t> slots;
			bool primarySlotCaptured = false;
			std::int32_t previousSlot = -1;
			for (const auto* player : orderedPlayers)
			{
				if (player->slot < 0 || player->slot >= MAXPLAYERS
					|| player->slot <= previousSlot || !slots.insert(player->slot).second
					|| player->entityUid == 0 || !player->runtimeStat.complete)
				{
					error = "full runtime active Player roster has a duplicate, incomplete, or invalid slot";
					state = Json::object();
					return false;
				}
				previousSlot = player->slot;
				AutomatiaEvidence::Snapshot slotSnapshot = snapshot;
				slotSnapshot.player = *player;
				slotSnapshot.playerSlots.clear();
				Json slotState;
				if (!makeFullRuntimeState(slotSnapshot, nextEntityUid, nextItemUid,
					slotState, error))
				{
					state = Json::object();
					return false;
				}
				state["player_slots"].push_back({
					{"slot", player->slot},
					{"player", std::move(slotState["player"])},
					{"inventories", std::move(slotState["inventories"])},
					{"canonical_hashes", std::move(slotState["canonical_hashes"])}
				});
				if (player->slot == snapshot.player.slot)
				{
					primarySlotCaptured = true;
				}
			}
			if (!primarySlotCaptured)
			{
				error = "full runtime active Player roster omits the selected primary slot";
				state = Json::object();
				return false;
			}
		}
		if (!validateFullRuntimeState(state, snapshot.mapInstance, snapshot.tick, error))
		{
			state = Json::object();
			return false;
		}
		error.clear();
		return true;
	}
	catch (const std::exception& exception)
	{
		state = Json::object();
		error = "full runtime state capture failed: " + std::string(exception.what());
		return false;
	}
}

static bool parsePlayerCompendiumProgressState(
	const Json& encoded,
	AutomatiaEvidence::PlayerCompendiumProgressState& result,
	std::string& error)
{
	constexpr std::size_t maxEntries = 65536;
	constexpr std::size_t maxKeyBytes = 4096;
	std::size_t entries = 0;
	const auto addEntries = [&entries, maxEntries](const std::size_t count) {
		if (count > maxEntries - entries) return false;
		entries += count;
		return true;
	};
	const auto validName = [maxKeyBytes](const Json& value, std::string& name) {
		if (!value.is_string()) return false;
		name = value.get<std::string>();
		return name.size() <= maxKeyBytes
			&& name.find('\0') == std::string::npos;
	};
	const auto signedInt32 = [](const Json& value, std::int32_t& parsed) {
		if (!value.is_number_integer()) return false;
		if (value.is_number_unsigned())
		{
			const std::uint64_t unsignedValue = value.get<std::uint64_t>();
			if (unsignedValue > static_cast<std::uint64_t>(INT32_MAX)) return false;
			parsed = static_cast<std::int32_t>(unsignedValue);
			return true;
		}
		const std::int64_t signedValue = value.get<std::int64_t>();
		if (signedValue < INT32_MIN || signedValue > INT32_MAX) return false;
		parsed = static_cast<std::int32_t>(signedValue);
		return true;
	};
	const auto unsignedInt32 = [](const Json& value, std::uint32_t& parsed) {
		if (!value.is_number_unsigned()) return false;
		const std::uint64_t unsignedValue = value.get<std::uint64_t>();
		if (unsignedValue > UINT32_MAX) return false;
		parsed = static_cast<std::uint32_t>(unsignedValue);
		return true;
	};
	if (!encoded.is_object() || !encoded.contains("complete")
		|| !encoded["complete"].is_boolean() || !encoded["complete"].get<bool>()
		|| !encoded.contains("item_events") || !encoded["item_events"].is_array()
		|| !encoded.contains("floor_events") || !encoded["floor_events"].is_array()
		|| !encoded.contains("player_dist_accum")
		|| !encoded["player_dist_accum"].is_number()
		|| !std::isfinite(encoded["player_dist_accum"].get<double>())
		|| std::abs(encoded["player_dist_accum"].get<double>())
			> static_cast<double>(std::numeric_limits<real_t>::max())
		|| !addEntries(encoded["item_events"].size())
		|| !addEntries(encoded["floor_events"].size()))
	{
		error = "full runtime Player CompendiumProgress state is incomplete or outside bounds";
		return false;
	}
	for (const char* field : {"player_sneak_time", "player_alive_time_moving",
		"player_alive_time_stopped", "player_alive_time_total", "player_game_time_total"})
	{
		std::uint32_t value = 0;
		if (!encoded.contains(field) || !unsignedInt32(encoded[field], value))
		{
			error = std::string("full runtime Player CompendiumProgress scalar is invalid: ") + field;
			return false;
		}
	}
	result = AutomatiaEvidence::PlayerCompendiumProgressState{};
	result.complete = true;
	result.playerDistAccum = encoded["player_dist_accum"].get<double>();
	result.playerSneakTime = encoded["player_sneak_time"].get<std::uint32_t>();
	result.playerAliveTimeMoving = encoded["player_alive_time_moving"].get<std::uint32_t>();
	result.playerAliveTimeStopped = encoded["player_alive_time_stopped"].get<std::uint32_t>();
	result.playerAliveTimeTotal = encoded["player_alive_time_total"].get<std::uint32_t>();
	result.playerGameTimeTotal = encoded["player_game_time_total"].get<std::uint32_t>();
	std::string previousName;
	bool firstName = true;
	for (const Json& category : encoded["item_events"])
	{
		std::string name;
		if (!category.is_array() || category.size() != 2
			|| !validName(category[0], name)
			|| (!firstName && name <= previousName)
			|| !category[1].is_array() || !addEntries(category[1].size()))
		{
			error = "full runtime Player CompendiumProgress item-event category is invalid";
			return false;
		}
		firstName = false;
		previousName = name;
		std::map<std::int32_t, std::int32_t> events;
		std::int32_t previousId = INT32_MIN;
		bool first = true;
		for (const Json& event : category[1])
		{
			std::int32_t id = 0;
			std::int32_t value = 0;
			if (!event.is_array() || event.size() != 2
				|| !signedInt32(event[0], id) || (!first && id <= previousId)
				|| !signedInt32(event[1], value))
			{
				error = "full runtime Player CompendiumProgress item-event entry is invalid";
				return false;
			}
			first = false;
			previousId = id;
			events.emplace(id, value);
		}
		result.itemEvents.emplace(std::move(name), std::move(events));
	}
	std::int32_t previousFloor = INT32_MIN;
	bool firstFloor = true;
	for (const Json& floor : encoded["floor_events"])
	{
		std::int32_t floorId = 0;
		if (!floor.is_array() || floor.size() != 2
			|| !signedInt32(floor[0], floorId)
			|| (!firstFloor && floorId <= previousFloor)
			|| !floor[1].is_array() || !addEntries(floor[1].size()))
		{
			error = "full runtime Player CompendiumProgress floor-event key is invalid";
			return false;
		}
		firstFloor = false;
		previousFloor = floorId;
		std::map<std::string, std::map<std::int32_t, std::int32_t>> categories;
		std::string previousCategory;
		bool firstCategory = true;
		for (const Json& category : floor[1])
		{
			std::string name;
			if (!category.is_array() || category.size() != 2
				|| !validName(category[0], name)
				|| (!firstCategory && name <= previousCategory)
				|| !category[1].is_array() || !addEntries(category[1].size()))
			{
				error = "full runtime Player CompendiumProgress floor-event category is invalid";
				return false;
			}
			firstCategory = false;
			previousCategory = name;
			std::map<std::int32_t, std::int32_t> events;
			std::int32_t previousId = INT32_MIN;
			bool first = true;
			for (const Json& event : category[1])
			{
				std::int32_t id = 0;
				std::int32_t value = 0;
				if (!event.is_array() || event.size() != 2
					|| !signedInt32(event[0], id) || (!first && id <= previousId)
					|| !signedInt32(event[1], value))
				{
					error = "full runtime Player CompendiumProgress floor-event entry is invalid";
					return false;
				}
				first = false;
				previousId = id;
				events.emplace(id, value);
			}
			categories.emplace(std::move(name), std::move(events));
		}
		result.floorEvents.emplace(floorId, std::move(categories));
	}
	const auto parseTimes = [&](const char* field,
		std::map<std::int32_t, std::uint32_t>& times)
	{
		if (!encoded.contains(field) || !encoded[field].is_array()
			|| !addEntries(encoded[field].size())) return false;
		std::int32_t previousId = INT32_MIN;
		bool first = true;
		for (const Json& entry : encoded[field])
		{
			std::int32_t id = 0;
			std::uint32_t value = 0;
			if (!entry.is_array() || entry.size() != 2
				|| !signedInt32(entry[0], id) || (!first && id <= previousId)
				|| !unsignedInt32(entry[1], value)) return false;
			first = false;
			previousId = id;
			times.emplace(id, value);
		}
		return true;
	};
	if (!parseTimes("player_equip_slot_time", result.playerEquipSlotTime)
		|| !parseTimes("ally_time_spent", result.allyTimeSpent))
	{
		error = "full runtime Player CompendiumProgress time maps are malformed or exceed bounds";
		return false;
	}
	error.clear();
	return true;
}

bool validateFullRuntimeState(
	const Json& state,
	const std::string& expectedMapInstance,
	const std::uint64_t expectedTick,
	std::string& error
)
{
	try
	{
		const std::uint32_t hashVersion = state.is_object()
			? state.value("hash_version", 0U) : 0U;
		const std::string captureScope = state.is_object()
			? state.value("capture_scope", std::string{}) : std::string{};
		const bool supportedHashContract =
			(hashVersion == 1 && captureScope == "canonical_hash_contract_v1")
			|| (hashVersion == 2 && captureScope == "canonical_hash_contract_v2")
			|| (hashVersion == 3 && captureScope == "canonical_hash_contract_v3")
			|| (hashVersion == 4 && captureScope == "canonical_hash_contract_v4")
			|| (hashVersion == 5 && captureScope == "canonical_hash_contract_v5")
			|| (hashVersion == 6 && captureScope == "canonical_hash_contract_v6")
			|| (hashVersion == 7 && captureScope == "canonical_hash_contract_v7")
			|| (hashVersion == 8 && captureScope == "canonical_hash_contract_v8")
			|| (hashVersion == 9 && captureScope == "canonical_hash_contract_v9")
			|| (hashVersion == 10 && captureScope == "canonical_hash_contract_v10")
			|| (hashVersion == 11 && captureScope == "canonical_hash_contract_v11")
			|| (hashVersion == 12 && captureScope == "canonical_hash_contract_v12")
			|| (hashVersion == 13 && captureScope == "canonical_hash_contract_v13")
			|| (hashVersion == 14 && captureScope == "canonical_hash_contract_v14");
		if (!state.is_object()
			|| state.value("format", std::string{}) != "barony-automatia-full-runtime-state"
			|| state.value("schema_version", 0U) != FULL_STATE_SCHEMA_VERSION
			|| state.value("complete", false) != true
			|| !supportedHashContract
			|| state.value("runtime_restore_supported", true) != false
			|| state.value("identity_strategy", std::string{}) != "exact_runtime_uid_preservation"
			|| state.value("map_instance", std::string{}) != expectedMapInstance
			|| state.value("tick", std::uint64_t{}) != expectedTick
			|| !state.contains("hash_version")
			|| !state.contains("map") || !state["map"].is_string()
			|| state["map"].get<std::string>().empty()
			|| !state.contains("level") || !state["level"].is_number_integer()
			|| !state.contains("map_seed") || !state["map_seed"].is_number_unsigned()
			|| !state.contains("map_features") || !state["map_features"].is_array()
			|| !state.contains("playable_z_features")
			|| !state["playable_z_features"].is_array()
			|| !state.contains("gameplay_timers") || !state["gameplay_timers"].is_array()
				|| !state.contains("entities") || !state["entities"].is_array()
				|| !state.contains("inventories") || !state["inventories"].is_array()
				|| !state.contains("player_slots") || !state["player_slots"].is_array()
				|| state["player_slots"].size() > MAXPLAYERS
				|| !state.contains("allocators") || !state["allocators"].is_object()
			|| !state.contains("rng_streams") || !state["rng_streams"].is_array()
			|| !state.contains("player") || !state["player"].is_object()
			|| !state["player"].contains("equipment_bindings")
			|| !state["player"]["equipment_bindings"].is_array()
			|| !state["player"].contains("normal_hotbar_item_uids")
			|| !state["player"]["normal_hotbar_item_uids"].is_array()
			|| !state["player"].contains("magic_hotbar_item_uids")
			|| !state["player"]["magic_hotbar_item_uids"].is_array()
			|| !state["player"].contains("alternate_hotbar_item_uids")
			|| !state["player"]["alternate_hotbar_item_uids"].is_array()
				|| !state["player"].contains("entity_uid")
				|| !state["player"]["entity_uid"].is_number_unsigned()
				|| !state["player"].contains("player_last_position")
				|| !state["player"]["player_last_position"].is_array()
				|| state["player"]["player_last_position"].size() != 2
				|| !state["player"].contains("mutable_stat")
				|| !state["player"]["mutable_stat"].is_object()
			|| !state["player"].contains("position")
			|| !state["player"]["position"].is_array()
			|| state["player"]["position"].size() != 3
			|| !state["player"].contains("rotation")
			|| !state["player"]["rotation"].is_array()
			|| state["player"]["rotation"].size() != 3
			|| !state["player"].contains("velocity")
			|| !state["player"]["velocity"].is_array()
			|| state["player"]["velocity"].size() != 3
			|| !state["player"].contains("slot")
			|| !state["player"]["slot"].is_number_integer()
			|| !state["player"].contains("selected_hotbar")
			|| !state["player"]["selected_hotbar"].is_number_integer()
				|| !state["player"].contains("shoot_mode")
				|| !state["player"]["shoot_mode"].is_boolean()
				|| !state["player"].contains("movement_quick_turn_rotation")
				|| !state["player"]["movement_quick_turn_rotation"].is_number()
				|| !std::isfinite(state["player"]["movement_quick_turn_rotation"].get<double>())
				|| std::abs(state["player"]["movement_quick_turn_rotation"].get<double>()) > PI
				|| !state["player"].contains("movement_quick_turn_start_ticks")
				|| !state["player"]["movement_quick_turn_start_ticks"].is_number_unsigned()
				|| state["player"]["movement_quick_turn_start_ticks"].get<std::uint64_t>()
					> std::numeric_limits<std::uint32_t>::max()
				|| !state["player"].contains("movement_doing_quick_turn")
				|| !state["player"]["movement_doing_quick_turn"].is_boolean()
				|| !state["player"].contains("quick_turn_direction")
				|| !state["player"]["quick_turn_direction"].is_number_integer()
				|| (state["player"]["quick_turn_direction"] != -1
					&& state["player"]["quick_turn_direction"] != 1)
				|| !state["player"].contains("quick_turn_speed")
				|| !state["player"]["quick_turn_speed"].is_number()
				|| !std::isfinite(state["player"]["quick_turn_speed"].get<double>())
				|| state["player"]["quick_turn_speed"].get<double>() <= 0.0
				|| state["player"]["quick_turn_speed"].get<double>() > 2.0 * PI
				|| !state["player"].contains("control_enabled")
				|| !state["player"]["control_enabled"].is_boolean()
				|| !state["player"].contains("magic_hotbar_active")
				|| !state["player"]["magic_hotbar_active"].is_boolean()
				|| !state["player"].contains("magic_hotbar_toggle_latched")
				|| !state["player"]["magic_hotbar_toggle_latched"].is_boolean()
				|| !state["player"].contains("normal_hotbar_selected_slot")
				|| !state["player"]["normal_hotbar_selected_slot"].is_number_integer()
				|| !state["player"].contains("magic_hotbar_selected_slot")
				|| !state["player"]["magic_hotbar_selected_slot"].is_number_integer()
			|| !state["player"].contains("effects") || !state["player"]["effects"].is_array()
			|| !state["player"].contains("effect_timers")
			|| !state["player"]["effect_timers"].is_array()
			|| state["player"]["effects"].size() != state["player"]["effect_timers"].size()
			|| !state.contains("canonical_hashes") || !state["canonical_hashes"].is_object())
		{
			error = "full runtime state schema, completeness, identity, or checkpoint binding is invalid";
			return false;
		}
		static constexpr std::array<const char*, 8> canonicalCategoriesV1 = {{
			"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
			"RNG", "MAP", "GAMEPLAY_TIMERS"
		}};
		static constexpr std::array<const char*, 9> canonicalCategoriesV2 = {{
			"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
			"RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"
		}};
		static constexpr std::array<const char*, 9> canonicalCategoriesV3 = {{
			"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
			"RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"
		}};
		static constexpr std::array<const char*, 9> canonicalCategoriesV4 = {{
			"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
			"RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"
		}};
		static constexpr std::array<const char*, 9> canonicalCategoriesV5 = {{
			"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
			"RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"
		}};
		static constexpr std::array<const char*, 9> canonicalCategoriesV6 = {{
			"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
			"RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"
		}};
		static constexpr std::array<const char*, 9> canonicalCategoriesV7 = {{
			"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
			"RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"
		}};
		static constexpr std::array<const char*, 9> canonicalCategoriesV8 = {{
			"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
			"RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"
		}};
		static constexpr std::array<const char*, 9> canonicalCategoriesV9 = {{
			"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
			"RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"
		}};
		static constexpr std::array<const char*, 9> canonicalCategoriesV10 = {{
			"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
			"RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"
		}};
		static constexpr std::array<const char*, 9> canonicalCategoriesV11 = {{
			"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
			"RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"
		}};
		static constexpr std::array<const char*, 9> canonicalCategoriesV12 = {{
			"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
			"RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"
		}};
		static constexpr std::array<const char*, 9> canonicalCategoriesV13 = {{
			"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
			"RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"
		}};
		static constexpr std::array<const char*, 9> canonicalCategoriesV14 = {{
			"PLAYER", "WORLD", "ENTITIES", "INVENTORY", "PLAYABLE_Z",
			"RNG", "MAP", "GAMEPLAY_TIMERS", "PLAYER_RUNTIME"
		}};
		const auto validateCanonicalCategories = [&state](const auto& required)
		{
			const Json& categories = state["canonical_hashes"];
			if (categories.size() != required.size())
			{
				return false;
			}
			for (const char* name : required)
			{
				if (!categories.contains(name) || !categories[name].is_string()
					|| categories[name].get<std::string>().size() != 18
					|| categories[name].get<std::string>().compare(0, 2, "0x") != 0)
				{
					return false;
				}
			}
			return true;
		};
		if (!((hashVersion == 1 && validateCanonicalCategories(canonicalCategoriesV1))
			|| (hashVersion == 2 && validateCanonicalCategories(canonicalCategoriesV2))
			|| (hashVersion == 3 && validateCanonicalCategories(canonicalCategoriesV3))
			|| (hashVersion == 4 && validateCanonicalCategories(canonicalCategoriesV4))
			|| (hashVersion == 5 && validateCanonicalCategories(canonicalCategoriesV5))
			|| (hashVersion == 6 && validateCanonicalCategories(canonicalCategoriesV6))
			|| (hashVersion == 7 && validateCanonicalCategories(canonicalCategoriesV7))
			|| (hashVersion == 8 && validateCanonicalCategories(canonicalCategoriesV8))
			|| (hashVersion == 9 && validateCanonicalCategories(canonicalCategoriesV9))
			|| (hashVersion == 10 && validateCanonicalCategories(canonicalCategoriesV10))
			|| (hashVersion == 11 && validateCanonicalCategories(canonicalCategoriesV11))
			|| (hashVersion == 12 && validateCanonicalCategories(canonicalCategoriesV12))
			|| (hashVersion == 13 && validateCanonicalCategories(canonicalCategoriesV13))
			|| (hashVersion == 14 && validateCanonicalCategories(canonicalCategoriesV14))))
		{
			error = "full runtime canonical hash categories do not match the declared hash version";
			return false;
		}
		const Json& playerState = state["player"];
		// Hash contracts predate the Player projections added in v4 and v5.
		// Candidate application intentionally restores those projections only
		// when their canonical hash contract covers them. If a newer DTO is
		// carried under an older contract, allow only neutral values so that
		// active state cannot be silently discarded during staging.
		if (hashVersion < 4 && playerState.contains("spell_mechanics"))
		{
			const Json& mechanics = playerState["spell_mechanics"];
			const auto zeroIntegerArray = [](const Json& values,
				const std::size_t expectedSize)
			{
				if (!values.is_array() || values.size() != expectedSize) return false;
				for (const Json& value : values)
				{
					if ((!value.is_number_integer() && !value.is_number_unsigned())
						|| value != 0)
					{
						return false;
					}
				}
				return true;
			};
			if (!mechanics.is_object()
				|| !mechanics.contains("complete")
				|| !mechanics["complete"].is_boolean()
				|| !mechanics["complete"].get<bool>()
				|| !mechanics.contains("sustained_spell_mp_used")
				|| !zeroIntegerArray(mechanics["sustained_spell_mp_used"], 3)
				|| !mechanics.contains("base_spell_mp_used")
				|| !zeroIntegerArray(mechanics["base_spell_mp_used"], 3)
				|| !mechanics.contains("sustained_spell_id_counters")
				|| !mechanics["sustained_spell_id_counters"].is_array()
				|| !mechanics["sustained_spell_id_counters"].empty()
				|| !mechanics.contains("base_spell_level_up_procs")
				|| !mechanics["base_spell_level_up_procs"].is_array()
				|| !mechanics["base_spell_level_up_procs"].empty()
				|| !mechanics.contains("escalating_spell_rng_rolls")
				|| !mechanics["escalating_spell_rng_rolls"].is_array()
				|| !mechanics["escalating_spell_rng_rolls"].empty())
			{
				error = "legacy Player hash cannot authenticate active or malformed v4 spell mechanics";
				return false;
			}
		}
		if (hashVersion >= 5)
		{
			if (!playerState.contains("compendium_progress"))
			{
				error = "full runtime Player is missing its v5 CompendiumProgress projection";
				return false;
			}
			AutomatiaEvidence::PlayerCompendiumProgressState progress;
			if (!parsePlayerCompendiumProgressState(
				playerState["compendium_progress"], progress, error))
			{
				return false;
			}
		}
		else if (playerState.contains("compendium_progress"))
		{
			AutomatiaEvidence::PlayerCompendiumProgressState progress;
			if (!parsePlayerCompendiumProgressState(
				playerState["compendium_progress"], progress, error))
			{
				return false;
			}
			bool activeProgress = progress.playerDistAccum != 0.0
				|| progress.playerSneakTime != 0
				|| progress.playerAliveTimeMoving != 0
				|| progress.playerAliveTimeStopped != 0
				|| progress.playerAliveTimeTotal != 0
				|| progress.playerGameTimeTotal != 0;
			for (const auto& category : progress.itemEvents)
			{
				for (const auto& event : category.second)
				{
					activeProgress = activeProgress || event.second != 0;
				}
			}
			for (const auto& floor : progress.floorEvents)
			{
				for (const auto& category : floor.second)
				{
					for (const auto& event : category.second)
					{
						activeProgress = activeProgress || event.second != 0;
					}
				}
			}
			for (const auto& entry : progress.playerEquipSlotTime)
			{
				activeProgress = activeProgress || entry.second != 0;
			}
			for (const auto& entry : progress.allyTimeSpent)
			{
				activeProgress = activeProgress || entry.second != 0;
			}
			if (activeProgress)
			{
				error = "legacy Player hash cannot authenticate active v5 CompendiumProgress";
				return false;
			}
		}
		if (hashVersion >= 4)
		{
			if (!playerState.contains("spell_mechanics")
				|| !playerState["spell_mechanics"].is_object())
			{
				error = "full runtime Player is missing its v4 spell-mechanics projection";
				return false;
			}
			const Json& mechanics = playerState["spell_mechanics"];
			if (!mechanics.contains("complete") || !mechanics["complete"].is_boolean()
				|| !mechanics["complete"].get<bool>()
				|| !mechanics.contains("sustained_spell_mp_used")
				|| !mechanics["sustained_spell_mp_used"].is_array()
				|| mechanics["sustained_spell_mp_used"].size() != 3
				|| !mechanics.contains("base_spell_mp_used")
				|| !mechanics["base_spell_mp_used"].is_array()
				|| mechanics["base_spell_mp_used"].size() != 3)
			{
				error = "full runtime Player spell-mechanics counters are incomplete";
				return false;
			}
			for (const char* field : {"sustained_spell_mp_used", "base_spell_mp_used"})
			{
				for (const Json& value : mechanics[field])
				{
					if (!value.is_number_integer() || value.get<std::int64_t>() < 0
						|| value.get<std::int64_t>() > INT32_MAX)
					{
						error = std::string("full runtime Player spell-mechanics scalar is invalid: ") + field;
						return false;
					}
				}
			}
			const auto validateSpellPairs = [&error](const Json& pairs,
				const char* field, const bool floatingValues)
			{
				if (!pairs.is_array() || pairs.size() > static_cast<std::size_t>(NUM_SPELLS))
				{
					error = std::string("full runtime Player spell-mechanics entries exceed bounds: ") + field;
					return false;
				}
				std::int64_t previousSpellId = -1;
				for (const Json& pair : pairs)
				{
					if (!pair.is_array() || pair.size() != 2
						|| !pair[0].is_number_integer()
						|| pair[0].get<std::int64_t>() <= previousSpellId
						|| pair[0].get<std::int64_t>() < 0
						|| pair[0].get<std::int64_t>() >= NUM_SPELLS)
					{
						error = std::string("full runtime Player spell-mechanics key is invalid: ") + field;
						return false;
					}
					previousSpellId = pair[0].get<std::int64_t>();
					if (floatingValues)
					{
						if (!pair[1].is_number() || !std::isfinite(pair[1].get<double>())
							|| pair[1].get<double>() < 0.0
							|| pair[1].get<double>() > static_cast<double>(
								std::numeric_limits<real_t>::max()))
						{
							error = std::string("full runtime Player spell-mechanics value is invalid: ") + field;
							return false;
						}
					}
					else if (!pair[1].is_number_integer()
						|| pair[1].get<std::int64_t>() < 0
						|| pair[1].get<std::int64_t>() > INT32_MAX)
					{
						error = std::string("full runtime Player spell-mechanics value is invalid: ") + field;
						return false;
					}
				}
				return true;
			};
			for (const char* field : {"sustained_spell_id_counters",
				"base_spell_level_up_procs", "escalating_spell_rng_rolls"})
			{
				if (!mechanics.contains(field))
				{
					error = std::string("full runtime Player spell-mechanics field is missing: ") + field;
					return false;
				}
				const bool floatingValues = std::strcmp(field,
					"sustained_spell_id_counters") == 0;
				if (!validateSpellPairs(mechanics[field], field, floatingValues)) return false;
			}
		}
		const std::int32_t activeHotbarSlot = playerState["magic_hotbar_active"].get<bool>()
			? playerState["magic_hotbar_selected_slot"].get<std::int32_t>()
			: playerState["normal_hotbar_selected_slot"].get<std::int32_t>();
		for (const char* field : {"selected_hotbar", "normal_hotbar_selected_slot",
			"magic_hotbar_selected_slot"})
		{
			const std::int32_t selected = playerState[field].get<std::int32_t>();
			if (selected < 0 || selected >= static_cast<std::int32_t>(NUM_HOTBAR_SLOTS))
			{
				error = std::string("full runtime Player hotbar selection is outside engine bounds: ") + field;
				return false;
			}
		}
		if (playerState["selected_hotbar"].get<std::int32_t>() != activeHotbarSlot)
		{
			error = "full runtime Player active hotbar selection is inconsistent";
			return false;
		}
		if (!state["allocators"].contains("entity_uids_next")
			|| !state["allocators"]["entity_uids_next"].is_number_unsigned()
			|| !state["allocators"].contains("item_uids_next")
			|| !state["allocators"]["item_uids_next"].is_number_unsigned()
			|| state["allocators"]["entity_uids_next"].get<std::uint64_t>() == 0
			|| state["allocators"]["entity_uids_next"].get<std::uint64_t>()
				> static_cast<std::uint64_t>(
					std::numeric_limits<std::int32_t>::max())
			|| state["allocators"]["item_uids_next"].get<std::uint64_t>() == 0
			|| state["allocators"]["item_uids_next"].get<std::uint64_t>()
				>= std::numeric_limits<std::uint32_t>::max())
		{
			error = "full runtime UID allocator state is missing";
			return false;
		}
		const auto finiteVector = [](const Json& vector)
		{
			if (!vector.is_array() || vector.size() != 3) return false;
			for (const Json& component : vector)
			{
				if (!component.is_number() || !std::isfinite(component.get<double>()))
					return false;
			}
			return true;
		};
		for (const char* field : {"position", "rotation", "velocity"})
		{
			if (!finiteVector(state["player"][field]))
			{
				error = "full runtime player contains an invalid vector";
				return false;
			}
		}
		const Json& mutableStat = state["player"]["mutable_stat"];
		for (const Json& value : state["player"]["player_last_position"])
		{
			if (!value.is_number() || !std::isfinite(value.get<double>()))
			{
				error = "full runtime Player last position is non-finite";
				return false;
			}
		}
		if (!mutableStat.value("complete", false)
			|| !mutableStat.contains("random_attributes") || !mutableStat["random_attributes"].is_array()
			|| mutableStat["random_attributes"].size() != 6
			|| !mutableStat.contains("random_vitals") || !mutableStat["random_vitals"].is_array()
			|| mutableStat["random_vitals"].size() != 4)
		{
			error = "full runtime mutable Stat state is missing required fixed fields";
			return false;
		}
		if (!mutableStat.contains("attributes") || !mutableStat["attributes"].is_object()
				|| mutableStat["attributes"].size() > 256
				|| !mutableStat.contains("active_spells")
				|| !mutableStat["active_spells"].is_array()
				|| mutableStat["active_spells"].size() > MAX_ACTIVE_SPELLS_PER_STAT
				|| !mutableStat.contains("channeled_spells")
				|| !mutableStat["channeled_spells"].is_array()
				|| mutableStat["channeled_spells"].size() > MAX_ACTIVE_SPELLS_PER_STAT
			|| !mutableStat.contains("item_last_degrade_ticks")
			|| !mutableStat["item_last_degrade_ticks"].is_array()
			|| mutableStat["item_last_degrade_ticks"].size() > NUMITEMS
			|| !mutableStat.contains("void_chest_inventory")
			|| !mutableStat["void_chest_inventory"].is_array()
			|| mutableStat["void_chest_inventory"].size() > 65536
			|| !mutableStat.contains("player_lootbags")
			|| !mutableStat["player_lootbags"].is_array()
			|| mutableStat["player_lootbags"].size() > 65536
			|| !mutableStat.contains("follower_uids")
			|| !mutableStat["follower_uids"].is_array()
			|| mutableStat["follower_uids"].size() > 65536
				|| !mutableStat.contains("ranged_accuracy_last_target")
				|| !mutableStat["ranged_accuracy_last_target"].is_number_unsigned()
				|| mutableStat["ranged_accuracy_last_target"].get<std::uint64_t>() > UINT32_MAX
			|| !mutableStat.contains("ranged_accuracy")
			|| !mutableStat["ranged_accuracy"].is_number()
			|| !mutableStat.contains("ranged_accuracy_last_tick")
				|| !mutableStat["ranged_accuracy_last_tick"].is_number_unsigned()
				|| mutableStat["ranged_accuracy_last_tick"].get<std::uint64_t>() > UINT32_MAX
				|| !mutableStat.contains("leader_uid")
				|| !mutableStat["leader_uid"].is_number_unsigned()
				|| mutableStat["leader_uid"].get<std::uint64_t>() > UINT32_MAX
				|| !mutableStat.contains("poison_killer_uid")
				|| !mutableStat["poison_killer_uid"].is_number_unsigned()
				|| mutableStat["poison_killer_uid"].get<std::uint64_t>() > UINT32_MAX
				|| !mutableStat.contains("killer_uid")
				|| !mutableStat["killer_uid"].is_number_unsigned()
				|| mutableStat["killer_uid"].get<std::uint64_t>() > UINT32_MAX)
		{
			error = "full runtime mutable Stat attributes are missing or exceed bounds";
			return false;
		}
		std::size_t totalSpellElements = 0;
		for (const Json& encodedSpell : mutableStat["active_spells"])
		{
			AutomatiaEvidence::ActiveSpellState spell;
			if (!parseActiveSpellState(encodedSpell, spell, totalSpellElements, error))
			{
				return false;
			}
			if (spell.elements.empty())
			{
				error = "active Spell has no root elements";
				return false;
			}
		}
		for (const Json& encodedSpell : mutableStat["channeled_spells"])
		{
			AutomatiaEvidence::ActiveSpellState spell;
			if (!parseActiveSpellState(encodedSpell, spell,
				totalSpellElements, error, true))
			{
				return false;
			}
		}
		if (!mutableStat.contains("killer_kind")
			|| !mutableStat["killer_kind"].is_number_integer()
			|| mutableStat["killer_kind"].get<std::int64_t>() < KilledBy::UNKNOWN
			|| mutableStat["killer_kind"].get<std::int64_t>() > KilledBy::DEATH_KNOCKBACK
			|| !mutableStat.contains("killer_monster")
			|| !mutableStat["killer_monster"].is_number_integer()
			|| mutableStat["killer_monster"].get<std::int64_t>() < NOTHING
			|| mutableStat["killer_monster"].get<std::int64_t>() >= MAX_MONSTER
			|| !mutableStat.contains("killer_item")
			|| !mutableStat["killer_item"].is_number_integer()
			|| mutableStat["killer_item"].get<std::int64_t>() < 0
			|| mutableStat["killer_item"].get<std::int64_t>() >= NUMITEMS
			|| !mutableStat.contains("killer_name") || !mutableStat["killer_name"].is_string()
			|| mutableStat["killer_name"].get_ref<const std::string&>().size() >= 128
			|| mutableStat["killer_name"].get_ref<const std::string&>().find('\0')
				!= std::string::npos
			|| !mutableStat.contains("custom_dialogue_id")
			|| !mutableStat["custom_dialogue_id"].is_string()
			|| mutableStat["custom_dialogue_id"].get_ref<const std::string&>().size() >= 64
			|| mutableStat["custom_dialogue_id"].get_ref<const std::string&>().find('\0')
				!= std::string::npos
			|| !mutableStat.contains("obituary") || !mutableStat["obituary"].is_string()
			|| mutableStat["obituary"].get_ref<const std::string&>().size() >= 128
			|| mutableStat["obituary"].get_ref<const std::string&>().find('\0')
				!= std::string::npos)
		{
			error = "full runtime mutable Stat death context is malformed or outside native bounds";
			return false;
		}
		if (!std::isfinite(mutableStat["ranged_accuracy"].get<double>())
			|| mutableStat["ranged_accuracy"].get<double>() < 0.0
			|| mutableStat["ranged_accuracy"].get<double>() > 100.0)
		{
			error = "full runtime mutable Stat ranged accuracy is outside native bounds";
			return false;
		}
		if (!mutableStat.contains("type") || !mutableStat["type"].is_number_integer()
			|| mutableStat["type"].get<std::int64_t>() < 0
			|| mutableStat["type"].get<std::int64_t>() >= MAX_MONSTER
			|| !mutableStat.contains("sex") || !mutableStat["sex"].is_number_integer()
			|| mutableStat["sex"].get<std::int64_t>() < MALE
			|| mutableStat["sex"].get<std::int64_t>() > FEMALE
			|| !mutableStat.contains("appearance")
			|| !mutableStat["appearance"].is_number_unsigned()
			|| mutableStat["appearance"].get<std::uint64_t>()
				> std::numeric_limits<std::uint32_t>::max()
			|| !mutableStat.contains("name") || !mutableStat["name"].is_string()
			|| mutableStat["name"].get_ref<const std::string&>().size() >= 128
			|| mutableStat["name"].get_ref<const std::string&>().find('\0')
				!= std::string::npos)
		{
			error = "full runtime mutable Stat identity is missing or outside engine bounds";
			return false;
		}
		for (auto it = mutableStat["attributes"].begin();
			it != mutableStat["attributes"].end(); ++it)
		{
			if (it.key().empty() || it.key().size() > 128 || !it.value().is_string()
				|| it.value().get_ref<const std::string&>().size() > 1024)
			{
				error = "full runtime mutable Stat attribute is malformed or exceeds bounds";
				return false;
			}
		}
		std::int64_t previousDegradeItemType = -1;
		for (const Json& entry : mutableStat["item_last_degrade_ticks"])
		{
			if (!entry.is_array() || entry.size() != 2
				|| !entry[0].is_number_integer()
				|| !entry[1].is_number_unsigned()
				|| entry[0].get<std::int64_t>() < 0
				|| entry[0].get<std::int64_t>() >= NUMITEMS
				|| entry[0].get<std::int64_t>() <= previousDegradeItemType
				|| entry[1].get<std::uint64_t>() > UINT32_MAX)
			{
				error = "full runtime mutable Stat item degradation timer is malformed or noncanonical";
				return false;
			}
			previousDegradeItemType = entry[0].get<std::int64_t>();
		}
		std::uint64_t previousLootbagKey = 0;
		std::size_t totalLootbagItems = 0;
		bool hasPreviousLootbagKey = false;
		std::set<std::uint32_t> lootbagKeys;
		for (const Json& lootbag : mutableStat["player_lootbags"])
		{
			if (!lootbag.is_object()
				|| !lootbag.contains("key") || !lootbag["key"].is_number_unsigned()
				|| lootbag["key"].get<std::uint64_t>() > UINT32_MAX
				|| (hasPreviousLootbagKey
					&& lootbag["key"].get<std::uint64_t>() <= previousLootbagKey)
				|| !lootbag.contains("spawn_x") || !lootbag["spawn_x"].is_number_integer()
				|| lootbag["spawn_x"].get<std::int64_t>() < INT32_MIN
				|| lootbag["spawn_x"].get<std::int64_t>() > INT32_MAX
				|| !lootbag.contains("spawn_y") || !lootbag["spawn_y"].is_number_integer()
				|| lootbag["spawn_y"].get<std::int64_t>() < INT32_MIN
				|| lootbag["spawn_y"].get<std::int64_t>() > INT32_MAX
				|| !lootbag.contains("spawned_on_ground")
				|| !lootbag["spawned_on_ground"].is_boolean()
				|| !lootbag.contains("looted") || !lootbag["looted"].is_boolean()
				|| !lootbag.contains("item_uids") || !lootbag["item_uids"].is_array()
				|| lootbag["item_uids"].size() > 65536 - totalLootbagItems)
			{
				error = "full runtime Player lootbag map record is malformed or outside native bounds";
				return false;
			}
			previousLootbagKey = lootbag["key"].get<std::uint64_t>();
			hasPreviousLootbagKey = true;
			lootbagKeys.insert(static_cast<std::uint32_t>(previousLootbagKey));
			totalLootbagItems += lootbag["item_uids"].size();
			for (const Json& uid : lootbag["item_uids"])
			{
				if (!uid.is_number_unsigned() || uid.get<std::uint64_t>() == 0
					|| uid.get<std::uint64_t>() > UINT32_MAX)
				{
					error = "full runtime Player lootbag contains an invalid Item UID reference";
					return false;
				}
			}
		}
		for (const char* field : {"random_attributes", "random_vitals"})
		{
			for (const Json& value : mutableStat[field])
			{
				if (!value.is_number_integer())
				{
					error = std::string("full runtime mutable Stat random array is malformed: ") + field;
					return false;
				}
			}
		}
		for (const auto& expected : {std::pair<const char*, std::size_t>{"misc_flags", 32},
			std::pair<const char*, std::size_t>{"level_stat_bonuses", 6},
			{"level_stat_timers", 12}, {"proficiencies", 16},
			{"effect_accretion_times", 160}})
		{
			if (!mutableStat.contains(expected.first) || !mutableStat[expected.first].is_array()
				|| mutableStat[expected.first].size() != expected.second)
			{
				error = std::string("full runtime mutable Stat array is incomplete: ") + expected.first;
				return false;
			}
			for (const Json& value : mutableStat[expected.first])
			{
				if (!value.is_number_integer() && !value.is_number_unsigned())
				{
					error = std::string("full runtime mutable Stat array is malformed: ") + expected.first;
					return false;
				}
			}
		}
		for (const char* field : {"max_hp", "old_hp", "max_mp", "experience", "level",
			"gold", "hunger", "random_level", "random_gold", "parrying",
			"monster_idlevar"})
		{
			if (!mutableStat.contains(field) || !mutableStat[field].is_number_integer())
			{
				error = std::string("full runtime mutable Stat scalar is missing: ") + field;
				return false;
			}
		}
		if (!mutableStat.contains("defending") || !mutableStat["defending"].is_boolean())
		{
			error = "full runtime mutable Stat defending state is malformed";
			return false;
		}
		for (const char* field : {"hp", "mp", "strength", "dexterity",
			"constitution", "intelligence", "perception", "charisma",
			"playable_floor", "authored_map_layer"})
		{
			if (!state["player"].contains(field)
				|| !state["player"][field].is_number_integer())
			{
				error = std::string("full runtime player field is missing or invalid: ") + field;
				return false;
			}
		}
		for (const char* field : {"effects", "effect_timers"})
		{
			for (const Json& value : state["player"][field])
			{
				if (!value.is_number_integer())
				{
					error = "full runtime player effect state is malformed";
					return false;
				}
			}
		}
		for (const char* field : {"map_features", "playable_z_features"})
		{
			for (const Json& feature : state[field])
			{
				if (!feature.is_string())
				{
					error = "full runtime map feature record is malformed";
					return false;
				}
			}
		}
		for (const Json& timer : state["gameplay_timers"])
		{
			if (!timer.is_array() || timer.size() != 2 || !timer[0].is_string()
				|| !timer[1].is_number_unsigned())
			{
				error = "full runtime gameplay timer record is malformed";
				return false;
			}
		}
		if (!state["canonical_hashes"].contains("PLAYER")
			|| !state["canonical_hashes"].contains("WORLD")
			|| !state["canonical_hashes"].contains("ENTITIES")
			|| !state["canonical_hashes"].contains("INVENTORY")
			|| !state["canonical_hashes"].contains("PLAYABLE_Z")
			|| !state["canonical_hashes"].contains("RNG")
			|| !state["canonical_hashes"].contains("MAP")
			|| !state["canonical_hashes"].contains("GAMEPLAY_TIMERS")
			|| (hashVersion == 1 && state["canonical_hashes"].size() != 8)
			|| (hashVersion >= 2
				&& (!state["canonical_hashes"].contains("PLAYER_RUNTIME")
					|| state["canonical_hashes"].size() != 9)))
		{
			error = "full runtime canonical hash set is incomplete or unsupported";
			return false;
		}
		for (auto it = state["canonical_hashes"].begin();
			it != state["canonical_hashes"].end(); ++it)
		{
			const Json& value = it.value();
			if (!value.is_string())
			{
				error = "full runtime canonical category hash is malformed";
				return false;
			}
			const std::string text = value.get<std::string>();
			if (text.size() != 18 || text.compare(0, 2, "0x") != 0
				|| !std::all_of(text.begin() + 2, text.end(), [](const char c)
				{
					return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
				}))
			{
				error = "full runtime canonical category hash is not canonical hexadecimal";
				return false;
			}
		}
		std::set<std::uint32_t> entityUids;
		std::set<std::string> entityIdentities;
		std::set<std::uint64_t> sentinelRegistrationOrders;
		std::uint32_t maximumPositiveEntityUid = 0;
		constexpr std::uint32_t sharedSentinelUid = static_cast<std::uint32_t>(-3);
		for (const Json& entity : state["entities"])
		{
			if (!entity.is_object() || !entity.contains("runtime_uid")
				|| !entity["runtime_uid"].is_number_unsigned())
			{
				error = "full runtime entity identity record is missing or malformed";
				return false;
			}
			const auto uid64 = entity["runtime_uid"].get<std::uint64_t>();
			const std::uint32_t uid = static_cast<std::uint32_t>(uid64);
			const bool sharedSentinel = uid == sharedSentinelUid;
			if (uid64 == 0 || uid64 > std::numeric_limits<std::uint32_t>::max()
				|| (uid != sharedSentinelUid
					&& uid > static_cast<std::uint32_t>(
						std::numeric_limits<std::int32_t>::max()))
				|| (uid != sharedSentinelUid && !entityUids.insert(uid).second)
				|| (uid == sharedSentinelUid && !entityUids.insert(uid).second
					&& !entity.contains("callback_identity"))
				|| entity.value("map_instance", std::string{}) != expectedMapInstance
				|| !entity.contains("kind") || !entity["kind"].is_string()
				|| entity["kind"].get<std::string>().empty()
				|| !entity.contains("sprite") || !entity["sprite"].is_number_integer()
				|| !entity.contains("persistent_id") || !entity["persistent_id"].is_number_integer()
				|| !entity.contains("age_ticks") || !entity["age_ticks"].is_number_unsigned()
				|| !entity.contains("skills") || !entity["skills"].is_array()
				|| !entity.contains("floating_skills") || !entity["floating_skills"].is_array()
				|| !entity.contains("flags") || !entity["flags"].is_array()
				|| !entity.contains("position") || !entity["position"].is_array()
				|| entity["position"].size() != 3
				|| !entity.contains("rotation") || !entity["rotation"].is_array()
				|| entity["rotation"].size() != 3
			|| !entity.contains("velocity") || !entity["velocity"].is_array()
				|| entity["velocity"].size() != 3
				|| !entity.contains("text") || !entity["text"].is_string()
				|| !entity.contains("playable_floor") || !entity["playable_floor"].is_number_integer()
				|| !entity.contains("authored_map_layer") || !entity["authored_map_layer"].is_number_integer()
				|| !entity.contains("child_uids") || !entity["child_uids"].is_array())
			{
				error = "full runtime entity record is incomplete, duplicated, or belongs to another map";
				return false;
			}
			if (!entity.contains("identity") || !entity["identity"].is_string()
				|| !entityIdentities.insert(entity["identity"].get<std::string>()).second)
			{
				error = "full runtime entity instance identity is missing or duplicated";
				return false;
			}
			if (sharedSentinel)
			{
				if (!entity.contains("registration_order")
					|| !entity["registration_order"].is_number_unsigned()
					|| !entity.contains("callback_identity")
					|| !entity["callback_identity"].is_string())
				{
					error = "shared sentinel Entity is missing callback or list-order identity";
					return false;
				}
				const std::uint64_t registrationOrder =
					entity["registration_order"].get<std::uint64_t>();
				const std::string callback =
					entity["callback_identity"].get<std::string>();
				const bool flame = callback == "flame"
					&& entity["sprite"].get<std::int64_t>() == SPRITE_FLAME
					&& entity["parent_uid"].is_number_unsigned()
					&& entity["parent_uid"].get<std::uint64_t>() != 0;
				const bool pathPreview = callback == "path_preview"
					&& entity["sprite"].get<std::int64_t>() == -1
					&& entity["parent_uid"].is_number_unsigned()
					&& entity["parent_uid"].get<std::uint64_t>() != 0
					&& entity["skills"].size() == NUMENTITYSKILLS
					&& entity["skills"][2].get<std::int64_t>() >= 0
					&& entity["skills"][2].get<std::int64_t>() < MAXPLAYERS
					&& entity["skills"][12].get<std::int64_t>() >= 1
					&& entity["skills"][12].get<std::int64_t>() <= 4
					&& entity["flags"].size() == 24
					&& entity["flags"][NOUPDATE].get<std::uint64_t>() == 1
					&& entity["flags"][INVISIBLE].get<std::uint64_t>() == 1
					&& entity["flags"][PASSABLE].get<std::uint64_t>() == 1;
				if ((!flame && !pathPreview)
					|| registrationOrder >= state["entities"].size()
					|| !sentinelRegistrationOrders.insert(registrationOrder).second
					|| entity["identity"].get<std::string>()
						!= "runtime:" + std::to_string(uid) + ":instance:"
							+ std::to_string(registrationOrder))
				{
					error = "shared sentinel Entity does not match a unique supported Flame or Path preview instance";
					return false;
				}
			}
			else
			{
				maximumPositiveEntityUid = std::max(maximumPositiveEntityUid, uid);
			}
			if (!entity.contains("parent_uid") || !entity["parent_uid"].is_number_unsigned()
				|| !entity.contains("parent_persistent_id")
				|| !entity["parent_persistent_id"].is_number_integer())
			{
				error = "full runtime entity parent identity fields are malformed";
				return false;
			}
			for (const Json& skill : entity["skills"])
			{
				if (!skill.is_number_integer())
				{
					error = "full runtime entity integer skill state is malformed";
					return false;
				}
			}
			for (const Json& skill : entity["floating_skills"])
			{
				if (!skill.is_number() || !std::isfinite(skill.get<double>()))
				{
					error = "full runtime entity floating skill state is malformed";
					return false;
				}
			}
			for (const Json& flag : entity["flags"])
			{
				if (!flag.is_number_unsigned() || flag.get<std::uint64_t>() > 255)
				{
					error = "full runtime entity flag byte is malformed";
					return false;
				}
			}
			for (const char* field : {"position", "rotation", "velocity"})
			{
				if (!finiteVector(entity[field]))
				{
					error = "full runtime entity contains a non-finite vector field";
					return false;
				}
			}
			if (!sharedSentinel && entity["identity"].get<std::string>()
				!= "runtime:" + std::to_string(uid))
			{
				error = "full runtime entity identity label conflicts with its exact runtime UID";
				return false;
			}
		}
		for (const Json& entity : state["entities"])
		{
			const std::uint64_t parent = entity.value("parent_uid", 0ULL);
			if (parent == sharedSentinelUid
				|| (parent != 0 && (parent > std::numeric_limits<std::uint32_t>::max()
				|| entityUids.count(static_cast<std::uint32_t>(parent)) == 0))
				)
			{
				error = "full runtime entity graph has a missing parent identity";
				return false;
			}
			std::vector<std::uint32_t> expectedChildren;
			for (const Json& candidate : state["entities"])
			{
				if (candidate.value("parent_uid", 0ULL)
					== entity["runtime_uid"].get<std::uint64_t>())
				{
					expectedChildren.push_back(candidate["runtime_uid"].get<std::uint32_t>());
				}
			}
			std::sort(expectedChildren.begin(), expectedChildren.end());
			std::vector<std::uint32_t> actualChildren;
			for (const Json& child : entity["child_uids"])
			{
				if (!child.is_number_unsigned()
					|| child.get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max()
					|| child.get<std::uint32_t>() == 0
					|| entityUids.count(child.get<std::uint32_t>()) == 0
					|| (child.get<std::uint32_t>() == sharedSentinelUid
						&& !std::any_of(state["entities"].begin(), state["entities"].end(),
							[&child](const Json& candidate) {
								return candidate["runtime_uid"] == child
									&& (candidate.value("callback_identity", std::string{}) == "flame"
										|| candidate.value("callback_identity", std::string{}) == "path_preview");
							}))
					|| (!actualChildren.empty()
						&& child.get<std::uint32_t>() < actualChildren.back()))
				{
					error = "full runtime entity graph has a missing child identity";
					return false;
				}
				actualChildren.push_back(child.get<std::uint32_t>());
			}
			if (actualChildren != expectedChildren)
			{
				error = "full runtime parent/child graph is not reciprocal";
				return false;
			}
		}
		const std::uint64_t playerUid = state["player"]["entity_uid"].get<std::uint64_t>();
		if (playerUid == 0 || playerUid > std::numeric_limits<std::uint32_t>::max()
			|| entityUids.count(static_cast<std::uint32_t>(playerUid)) == 0)
		{
			error = "full runtime player identity does not resolve to a captured entity";
			return false;
		}
		const std::uint32_t leaderUid = mutableStat["leader_uid"].get<std::uint32_t>();
		if (leaderUid != 0 && entityUids.count(leaderUid) == 0)
		{
			error = "full runtime Player Stat leader reference does not resolve to a captured entity";
			return false;
		}
		for (const Json& follower : mutableStat["follower_uids"])
		{
			if (!follower.is_number_unsigned()
				|| follower.get<std::uint64_t>() == 0
				|| follower.get<std::uint64_t>() > UINT32_MAX)
			{
				error = "full runtime Player Stat follower UID is malformed or outside native bounds";
				return false;
			}
		}
		if (maximumPositiveEntityUid != 0
			&& state["allocators"]["entity_uids_next"].get<std::uint64_t>()
				<= maximumPositiveEntityUid)
		{
			error = "full runtime entity UID allocator collides with a captured identity";
			return false;
		}
		std::set<std::uint32_t> itemUids;
		std::set<std::uint32_t> hotbarItemUids;
		std::map<std::uint32_t, std::vector<std::uint32_t>> lootbagItemRecords;
		std::uint32_t previousLootbagRecordKey = 0;
		bool hasPreviousLootbagRecordKey = false;
		for (const Json& item : state["inventories"])
		{
			if (!item.is_object() || !item.contains("uid") || !item["uid"].is_number_unsigned())
			{
				error = "full runtime inventory identity is missing or malformed";
				return false;
			}
			const auto uid64 = item["uid"].get<std::uint64_t>();
			if (uid64 == 0 || uid64 > std::numeric_limits<std::uint32_t>::max()
				|| !itemUids.insert(static_cast<std::uint32_t>(uid64)).second
				|| !item.contains("container") || !item["container"].is_string()
				|| (item["container"] != "inventory" && item["container"] != "equipment"
					&& item["container"] != "void_chest" && item["container"] != "lootbag")
				|| !item.contains("container_ordinal") || !item["container_ordinal"].is_number_unsigned()
				|| item["container_ordinal"].get<std::uint64_t>() > UINT32_MAX
				|| !item.contains("stable_id") || !item["stable_id"].is_string()
				|| !item.contains("type") || !item["type"].is_number_integer()
				|| item["type"].get<std::int64_t>() < 0
				|| item["type"].get<std::int64_t>() >= NUMITEMS
				|| !item.contains("status") || !item["status"].is_number_integer()
				|| item["status"].get<std::int64_t>() < BROKEN
				|| item["status"].get<std::int64_t>() > EXCELLENT
				|| !item.contains("beatitude") || !item["beatitude"].is_number_integer()
				|| item["beatitude"].get<std::int64_t>() < std::numeric_limits<Sint16>::min()
				|| item["beatitude"].get<std::int64_t>() > std::numeric_limits<Sint16>::max()
				|| !item.contains("count") || !item["count"].is_number_integer()
				|| item["count"].get<std::int64_t>() < std::numeric_limits<Sint16>::min()
				|| item["count"].get<std::int64_t>() > std::numeric_limits<Sint16>::max()
				|| !item.contains("appearance") || !item["appearance"].is_number_unsigned()
				|| item["appearance"].get<std::uint64_t>() > UINT32_MAX
				|| !item.contains("x") || !item["x"].is_number_integer()
				|| item["x"].get<std::int64_t>() < INT32_MIN
				|| item["x"].get<std::int64_t>() > INT32_MAX
				|| !item.contains("y") || !item["y"].is_number_integer()
				|| item["y"].get<std::int64_t>() < INT32_MIN
				|| item["y"].get<std::int64_t>() > INT32_MAX
				|| !item.contains("identified") || !item["identified"].is_boolean()
				|| !item.contains("owner_uid") || !item["owner_uid"].is_number_unsigned()
				|| item["owner_uid"].get<std::uint64_t>()
					> std::numeric_limits<std::uint32_t>::max()
				|| !item.contains("interact_npc_uid") || !item["interact_npc_uid"].is_number_unsigned()
				|| item["interact_npc_uid"].get<std::uint64_t>()
					> std::numeric_limits<std::uint32_t>::max()
				|| !item.contains("forced_pickup") || !item["forced_pickup"].is_boolean()
				|| !item.contains("droppable") || !item["droppable"].is_boolean()
				|| !item.contains("sold_to_shop") || !item["sold_to_shop"].is_boolean()
				|| !item.contains("hidden_from_shop") || !item["hidden_from_shop"].is_boolean()
				|| !item.contains("notify_icon") || !item["notify_icon"].is_boolean()
				|| !item.contains("spell_notify_icon") || !item["spell_notify_icon"].is_boolean()
				|| !item.contains("trading_skill_requirement")
				|| !item["trading_skill_requirement"].is_number_unsigned()
				|| item["trading_skill_requirement"].get<std::uint64_t>() > 255
				|| !item.contains("special_shop_consumable")
				|| !item["special_shop_consumable"].is_boolean()
				|| (item["container"] == "equipment"
					&& (!item.contains("equipment_slot") || !item["equipment_slot"].is_string()
						|| item["equipment_slot"].get<std::string>().empty()))
				|| (item["container"] == "lootbag"
					&& (!item.contains("container_key")
						|| !item["container_key"].is_number_unsigned()
						|| item["container_key"].get<std::uint64_t>() > UINT32_MAX)))
			{
				error = "full runtime inventory contains duplicate or invalid identity/ownership";
				return false;
			}
			if (item["container"] == "lootbag")
			{
				const std::uint32_t key = item["container_key"].get<std::uint32_t>();
				auto& records = lootbagItemRecords[key];
				if (hasPreviousLootbagRecordKey && key < previousLootbagRecordKey)
				{
					error = "full runtime lootbag Item records are not in canonical key order";
					return false;
				}
				previousLootbagRecordKey = key;
				hasPreviousLootbagRecordKey = true;
				if (item["container_ordinal"].get<std::uint64_t>() != records.size())
				{
					error = "full runtime lootbag Item ordinals are not contiguous";
					return false;
				}
				records.push_back(static_cast<std::uint32_t>(uid64));
			}
			else
			{
				hotbarItemUids.insert(static_cast<std::uint32_t>(uid64));
			}
		}
		std::set<std::string> boundEquipmentSlots;
		std::set<std::uint32_t> boundEquipmentUids;
		const std::array<const char*, 10> equipmentSlotOrder{{
			"helmet", "breastplate", "gloves", "shoes", "shield",
			"weapon", "cloak", "amulet", "ring", "mask"}};
		std::size_t previousSlotIndex = 0;
		bool hasPreviousSlot = false;
		for (const Json& binding : playerState["equipment_bindings"])
		{
			if (!binding.is_object() || !binding.contains("slot")
				|| !binding["slot"].is_string() || !binding.contains("item_uid")
				|| !binding["item_uid"].is_number_unsigned()
				|| binding["item_uid"].get<std::uint64_t>() == 0
				|| binding["item_uid"].get<std::uint64_t>() > UINT32_MAX)
			{
				error = "full runtime equipment binding is malformed";
				return false;
			}
			const std::string slot = binding["slot"].get<std::string>();
			const auto slotIterator = std::find_if(equipmentSlotOrder.begin(),
				equipmentSlotOrder.end(), [&slot](const char* candidate) {
					return slot == candidate;
				});
			const auto uid = binding["item_uid"].get<std::uint32_t>();
			if (slotIterator == equipmentSlotOrder.end()
				|| !boundEquipmentSlots.insert(slot).second
				|| !boundEquipmentUids.insert(uid).second)
			{
				error = "full runtime equipment binding duplicates or names an unsupported slot or Item";
				return false;
			}
			const std::size_t slotIndex = static_cast<std::size_t>(
				std::distance(equipmentSlotOrder.begin(), slotIterator));
			if (hasPreviousSlot && slotIndex <= previousSlotIndex)
			{
				error = "full runtime equipment bindings are not in canonical slot order";
				return false;
			}
			previousSlotIndex = slotIndex;
			hasPreviousSlot = true;
			const Json* itemRecord = nullptr;
			for (const Json& item : state["inventories"])
			{
				if (item.at("uid").get<std::uint32_t>() == uid)
				{
					itemRecord = &item;
					break;
				}
			}
			if (!itemRecord || (itemRecord->at("container") != "inventory"
				&& itemRecord->at("container") != "equipment")
				|| (itemRecord->at("container") == "equipment"
					&& itemRecord->at("equipment_slot") != slot))
			{
				error = "full runtime equipment binding does not resolve to its owned Item";
				return false;
			}
		}
		for (const Json& item : state["inventories"])
		{
			if (item.at("container") == "equipment")
			{
				const std::uint32_t uid = item.at("uid").get<std::uint32_t>();
				if (boundEquipmentUids.count(uid) == 0
					|| !boundEquipmentSlots.count(
						item.at("equipment_slot").get<std::string>()))
				{
					error = "full runtime equipment Item has no matching slot binding";
					return false;
				}
			}
		}
		std::size_t voidChestOrdinal = 0;
		for (const Json& item : state["inventories"])
		{
			if (item.at("container") != "void_chest") continue;
			if (voidChestOrdinal >= mutableStat["void_chest_inventory"].size()
				|| !mutableStat["void_chest_inventory"][voidChestOrdinal].is_number_unsigned()
				|| mutableStat["void_chest_inventory"][voidChestOrdinal].get<std::uint64_t>()
					!= item.at("uid").get<std::uint64_t>()
				|| item.at("container_ordinal").get<std::uint64_t>() != voidChestOrdinal)
			{
				error = "full runtime void-chest item records disagree with their ordered Stat references";
				return false;
			}
			++voidChestOrdinal;
		}
		if (voidChestOrdinal != mutableStat["void_chest_inventory"].size())
		{
			error = "full runtime void-chest item records are incomplete";
			return false;
		}
		for (const Json& lootbag : mutableStat["player_lootbags"])
		{
			const std::uint32_t key = lootbag.at("key").get<std::uint32_t>();
			const auto found = lootbagItemRecords.find(key);
			const std::vector<std::uint32_t> emptyItems;
			const auto& records = found == lootbagItemRecords.end()
				? emptyItems : found->second;
				if (records.size() != lootbag["item_uids"].size())
			{
				error = "full runtime lootbag Item records are incomplete";
				return false;
			}
			for (std::size_t index = 0; index < records.size(); ++index)
			{
				if (records[index] != lootbag["item_uids"][index].get<std::uint32_t>())
				{
					error = "full runtime lootbag Item records disagree with ordered Stat references";
					return false;
				}
			}
		}
		for (const auto& recordGroup : lootbagItemRecords)
		{
			if (lootbagKeys.count(recordGroup.first) == 0)
			{
				error = "full runtime lootbag Item record has no owning Stat map entry";
				return false;
			}
		}
		for (const Json& stream : state["rng_streams"])
		{
			if (!stream.contains("seeded") || !stream["seeded"].is_boolean()
				|| !stream.contains("seed_size") || !stream["seed_size"].is_number_unsigned()
				|| stream["seed_size"].get<std::uint64_t>() > 256
				|| !stream.contains("index1") || !stream["index1"].is_number_unsigned()
				|| stream["index1"].get<std::uint64_t>() > 255
				|| !stream.contains("index2") || !stream["index2"].is_number_unsigned()
				|| stream["index2"].get<std::uint64_t>() > 255)
			{
				error = "full runtime RNG stream cursor or seed metadata is invalid";
				return false;
			}
			for (const char* bytesName : {"seed", "buffer"})
			{
				for (const Json& byte : stream[bytesName])
				{
					if (!byte.is_number_unsigned() || byte.get<std::uint64_t>() > 255)
					{
						error = "full runtime RNG state contains a byte outside the supported range";
						return false;
					}
				}
			}
		}
		const auto validateHotbarRefs = [&hotbarItemUids](const Json& slots)
		{
			for (const Json& uid : slots)
			{
				if (!uid.is_number_unsigned()) return false;
				const std::uint64_t value = uid.get<std::uint64_t>();
				if (value > std::numeric_limits<std::uint32_t>::max()
					|| (value != 0 && hotbarItemUids.count(static_cast<std::uint32_t>(value)) == 0))
					return false;
			}
			return true;
		};
		if (!validateHotbarRefs(state["player"]["normal_hotbar_item_uids"])
			|| !validateHotbarRefs(state["player"]["magic_hotbar_item_uids"]))
		{
			error = "full runtime hotbar points to an unavailable item identity";
			return false;
		}
		for (const Json& alternate : state["player"]["alternate_hotbar_item_uids"])
		{
			if (!alternate.is_array() || !validateHotbarRefs(alternate))
			{
				error = "full runtime alternate hotbar contains an invalid item reference";
				return false;
			}
		}
		if (!itemUids.empty()
			&& state["allocators"]["item_uids_next"].get<std::uint64_t>()
				<= *itemUids.rbegin())
		{
			error = "full runtime item UID allocator collides with a captured identity";
			return false;
		}
		if (!state["player_slots"].empty() && hashVersion == 1)
		{
			error = "full runtime hash v1 cannot authenticate a per-slot Player roster";
			return false;
		}
		if (!state["player_slots"].empty())
		{
			std::set<std::int32_t> playerSlots;
			std::set<std::uint32_t> playerEntityUids;
			std::set<std::uint32_t> rosterItemUids;
			std::int32_t previousPlayerSlot = -1;
			bool primarySlotMatched = false;
			for (const Json& slotRecord : state["player_slots"])
			{
				if (!slotRecord.is_object()
					|| !slotRecord.contains("slot")
					|| !slotRecord["slot"].is_number_integer()
					|| !slotRecord.contains("player")
					|| !slotRecord["player"].is_object()
					|| !slotRecord.contains("inventories")
					|| !slotRecord["inventories"].is_array()
					|| !slotRecord.contains("canonical_hashes")
					|| !slotRecord["canonical_hashes"].is_object())
				{
					error = "full runtime Player slot record is incomplete";
					return false;
				}
				const std::int64_t slotValue = slotRecord["slot"].get<std::int64_t>();
				if (slotValue < 0 || slotValue >= MAXPLAYERS
					|| slotValue <= previousPlayerSlot
					|| !playerSlots.insert(static_cast<std::int32_t>(slotValue)).second
					|| !slotRecord["player"].contains("slot")
					|| !slotRecord["player"]["slot"].is_number_integer()
					|| slotRecord["player"]["slot"] != slotRecord["slot"]
					|| !slotRecord["player"].contains("entity_uid")
					|| !slotRecord["player"]["entity_uid"].is_number_unsigned()
					|| slotRecord["player"]["entity_uid"].get<std::uint64_t>() == 0
					|| slotRecord["player"]["entity_uid"].get<std::uint64_t>() > UINT32_MAX
					|| !playerEntityUids.insert(slotRecord["player"]["entity_uid"]
						.get<std::uint32_t>()).second)
				{
					error = "full runtime Player slot identity is invalid, duplicated, or noncanonical";
					return false;
				}
				previousPlayerSlot = static_cast<std::int32_t>(slotValue);

				Json slotState = state;
				slotState["player"] = slotRecord["player"];
				slotState["inventories"] = slotRecord["inventories"];
				slotState["canonical_hashes"] = slotRecord["canonical_hashes"];
				slotState["player_slots"] = Json::array();
				std::string slotError;
				if (!validateFullRuntimeState(slotState, expectedMapInstance,
					expectedTick, slotError))
				{
					error = "full runtime Player slot " + std::to_string(slotValue)
						+ " is invalid: " + slotError;
					return false;
				}
				for (const Json& item : slotRecord["inventories"])
				{
					const std::uint64_t uid = item.value("uid", std::uint64_t{});
					if (uid == 0 || uid > UINT32_MAX
						|| !rosterItemUids.insert(static_cast<std::uint32_t>(uid)).second)
					{
						error = "full runtime Player roster contains a duplicate or invalid Item UID";
						return false;
					}
				}
				if (slotValue == state["player"]["slot"].get<std::int32_t>())
				{
					Json primaryCanonicalHashes = state["canonical_hashes"];
					Json slotCanonicalHashes = slotRecord["canonical_hashes"];
						// PLAYER_RUNTIME v2+ at the root covers the entire roster,
					// while the primary slot record deliberately hashes only itself.
						if (hashVersion >= 2)
					{
						primaryCanonicalHashes.erase("PLAYER_RUNTIME");
						slotCanonicalHashes.erase("PLAYER_RUNTIME");
					}
					if (slotRecord["player"] != state["player"]
						|| slotRecord["inventories"] != state["inventories"]
						|| slotCanonicalHashes != primaryCanonicalHashes)
					{
						error = "full runtime primary Player disagrees with its roster projection";
						return false;
					}
					primarySlotMatched = true;
				}
			}
			if (!primarySlotMatched)
			{
				error = "full runtime Player roster omits the primary Player slot";
				return false;
			}
		}
		std::set<std::string> rngNames;
		for (const Json& rng : state["rng_streams"])
		{
			if (!rng.is_object() || !rng.contains("name") || !rng["name"].is_string()
				|| !rngNames.insert(rng["name"].get<std::string>()).second
				|| !rng.contains("seed") || !rng["seed"].is_array() || rng["seed"].size() != 256
				|| !rng.contains("buffer") || !rng["buffer"].is_array() || rng["buffer"].size() != 256
				|| !rng.contains("bytes_read") || !rng["bytes_read"].is_number_unsigned())
			{
				error = "full runtime RNG state has duplicate or incomplete stream data";
				return false;
			}
		}
		for (const char* required : {"local", "net", "map", "map_server", "map_sequence"})
		{
			if (rngNames.count(required) == 0)
			{
				error = std::string("full runtime RNG stream is missing: ") + required;
				return false;
			}
		}
		error.clear();
		return true;
	}
	catch (const std::exception& exception)
	{
		error = "full runtime state validation failed: " + std::string(exception.what());
		return false;
	}
}

bool parseFullRuntimePlayerState(
	const Json& state,
	const std::string& expectedMapInstance,
	const std::uint64_t expectedTick,
	AutomatiaEvidence::PlayerState& player,
	std::string& error)
{
	if (!validateFullRuntimeState(state, expectedMapInstance, expectedTick, error))
	{
		return false;
	}
	try
	{
		AutomatiaEvidence::PlayerState parsed;
		const Json& source = state.at("player");
		parsed.slot = source.at("slot").get<std::int32_t>();
		parsed.x = source.at("position").at(0).get<double>();
		parsed.y = source.at("position").at(1).get<double>();
		parsed.z = source.at("position").at(2).get<double>();
		parsed.yaw = source.at("rotation").at(0).get<double>();
		parsed.pitch = source.at("rotation").at(1).get<double>();
		parsed.roll = source.at("rotation").at(2).get<double>();
		parsed.velocityX = source.at("velocity").at(0).get<double>();
		parsed.velocityY = source.at("velocity").at(1).get<double>();
		parsed.velocityZ = source.at("velocity").at(2).get<double>();
		parsed.hp = source.at("hp").get<std::int32_t>();
		parsed.mp = source.at("mp").get<std::int32_t>();
		parsed.strength = source.at("strength").get<std::int32_t>();
		parsed.dexterity = source.at("dexterity").get<std::int32_t>();
		parsed.constitution = source.at("constitution").get<std::int32_t>();
		parsed.intelligence = source.at("intelligence").get<std::int32_t>();
		parsed.perception = source.at("perception").get<std::int32_t>();
		parsed.charisma = source.at("charisma").get<std::int32_t>();
		parsed.selectedHotbar = source.at("selected_hotbar").get<std::int32_t>();
		parsed.normalHotbarSelectedSlot = source.at("normal_hotbar_selected_slot").get<std::int32_t>();
		parsed.magicHotbarSelectedSlot = source.at("magic_hotbar_selected_slot").get<std::int32_t>();
		parsed.magicHotbarActive = source.at("magic_hotbar_active").get<bool>();
		parsed.magicHotbarToggleLatched = source.at("magic_hotbar_toggle_latched").get<bool>();
		parsed.shootMode = source.at("shoot_mode").get<bool>();
		parsed.movementQuickTurnRotation = source.at("movement_quick_turn_rotation").get<double>();
		parsed.movementQuickTurnStartTicks = source.at("movement_quick_turn_start_ticks").get<std::uint32_t>();
		parsed.movementDoingQuickTurn = source.at("movement_doing_quick_turn").get<bool>();
		parsed.quickTurnDirection = source.at("quick_turn_direction").get<std::int32_t>();
		parsed.quickTurnSpeed = source.at("quick_turn_speed").get<double>();
		parsed.controlEnabled = source.at("control_enabled").get<bool>();
		parsed.playableFloor = source.at("playable_floor").get<std::int32_t>();
		parsed.authoredMapLayer = source.at("authored_map_layer").get<std::int32_t>();
			parsed.entityUid = source.at("entity_uid").get<std::uint32_t>();
			parsed.playerLastX = source.at("player_last_position").at(0).get<double>();
			parsed.playerLastY = source.at("player_last_position").at(1).get<double>();
			const std::uint32_t hashVersion = state.value("hash_version", 0U);
			if (hashVersion >= 4)
			{
				const Json& mechanics = source.at("spell_mechanics");
				auto& projection = parsed.spellMechanics;
				projection.complete = mechanics.at("complete").get<bool>();
				for (std::size_t index = 0; index < projection.sustainedSpellMpUsed.size(); ++index)
				{
					projection.sustainedSpellMpUsed[index] =
						mechanics.at("sustained_spell_mp_used").at(index).get<std::int32_t>();
					projection.baseSpellMpUsed[index] =
						mechanics.at("base_spell_mp_used").at(index).get<std::int32_t>();
				}
				for (const Json& pair : mechanics.at("sustained_spell_id_counters"))
				{
					projection.sustainedSpellIdCounters.emplace_back(
						pair.at(0).get<std::int32_t>(), pair.at(1).get<double>());
				}
				for (const Json& pair : mechanics.at("base_spell_level_up_procs"))
				{
					projection.baseSpellLevelUpProcs.emplace_back(
						pair.at(0).get<std::int32_t>(), pair.at(1).get<std::int32_t>());
				}
				for (const Json& pair : mechanics.at("escalating_spell_rng_rolls"))
				{
					projection.escalatingSpellRngRolls.emplace_back(
						pair.at(0).get<std::int32_t>(), pair.at(1).get<std::int32_t>());
				}
			}
			if (hashVersion >= 5)
			{
				if (!parsePlayerCompendiumProgressState(source.at("compendium_progress"),
					parsed.compendiumProgress, error))
				{
					return false;
				}
			}
			const Json& mutableStat = source.at("mutable_stat");
			auto& runtimeStat = parsed.runtimeStat;
			runtimeStat.complete = mutableStat.at("complete").get<bool>();
			runtimeStat.type = mutableStat.at("type").get<std::int32_t>();
			runtimeStat.sex = mutableStat.at("sex").get<std::int32_t>();
			runtimeStat.appearance = mutableStat.at("appearance").get<std::uint32_t>();
			runtimeStat.name = mutableStat.at("name").get<std::string>();
			runtimeStat.customDialogueId =
				mutableStat.at("custom_dialogue_id").get<std::string>();
			runtimeStat.maxHp = mutableStat.at("max_hp").get<std::int32_t>();
			runtimeStat.oldHp = mutableStat.at("old_hp").get<std::int32_t>();
			runtimeStat.maxMp = mutableStat.at("max_mp").get<std::int32_t>();
			runtimeStat.experience = mutableStat.at("experience").get<std::int32_t>();
			runtimeStat.level = mutableStat.at("level").get<std::int32_t>();
			runtimeStat.gold = mutableStat.at("gold").get<std::int32_t>();
			runtimeStat.hunger = mutableStat.at("hunger").get<std::int32_t>();
			for (std::size_t i = 0; i < runtimeStat.randomAttributes.size(); ++i)
				runtimeStat.randomAttributes[i] = mutableStat.at("random_attributes").at(i).get<std::int32_t>();
			for (std::size_t i = 0; i < runtimeStat.randomVitals.size(); ++i)
				runtimeStat.randomVitals[i] = mutableStat.at("random_vitals").at(i).get<std::int32_t>();
			runtimeStat.randomLevel = mutableStat.at("random_level").get<std::int32_t>();
			runtimeStat.randomGold = mutableStat.at("random_gold").get<std::int32_t>();
			runtimeStat.miscFlags = mutableStat.at("misc_flags").get<std::vector<std::int32_t>>();
			runtimeStat.levelStatBonuses = mutableStat.at("level_stat_bonuses").get<std::vector<std::int32_t>>();
			runtimeStat.levelStatTimers = mutableStat.at("level_stat_timers").get<std::vector<std::int32_t>>();
			runtimeStat.proficiencies = mutableStat.at("proficiencies").get<std::vector<std::int32_t>>();
			runtimeStat.effectAccretionTimes = mutableStat.at("effect_accretion_times").get<std::vector<std::uint32_t>>();
			runtimeStat.attributes = mutableStat.at("attributes").get<std::map<std::string, std::string, std::less<>>>();
			runtimeStat.defending = mutableStat.at("defending").get<bool>();
			runtimeStat.parrying = mutableStat.at("parrying").get<std::uint32_t>();
			runtimeStat.rangedAccuracyLastTarget =
				mutableStat.at("ranged_accuracy_last_target").get<std::uint32_t>();
			runtimeStat.rangedAccuracy = mutableStat.at("ranged_accuracy").get<double>();
			runtimeStat.rangedAccuracyLastTick =
				mutableStat.at("ranged_accuracy_last_tick").get<std::uint32_t>();
			runtimeStat.leaderUid = mutableStat.at("leader_uid").get<std::uint32_t>();
			runtimeStat.poisonKillerUid = mutableStat.at("poison_killer_uid").get<std::uint32_t>();
			runtimeStat.killerUid = mutableStat.at("killer_uid").get<std::uint32_t>();
			runtimeStat.killerKind = mutableStat.at("killer_kind").get<std::int32_t>();
			runtimeStat.killerMonster = mutableStat.at("killer_monster").get<std::int32_t>();
			runtimeStat.killerItem = mutableStat.at("killer_item").get<std::int32_t>();
			runtimeStat.killerName = mutableStat.at("killer_name").get<std::string>();
			runtimeStat.obituary = mutableStat.at("obituary").get<std::string>();
			runtimeStat.followerUids = mutableStat.at("follower_uids")
				.get<std::vector<std::uint32_t>>();
			std::size_t totalSpellElements = 0;
			for (const Json& encodedSpell : mutableStat.at("active_spells"))
			{
				AutomatiaEvidence::ActiveSpellState spell;
				if (!parseActiveSpellState(encodedSpell, spell,
					totalSpellElements, error))
				{
					return false;
				}
				runtimeStat.activeSpells.push_back(std::move(spell));
			}
			for (const Json& encodedSpell : mutableStat.at("channeled_spells"))
			{
				AutomatiaEvidence::ActiveSpellState spell;
				if (!parseActiveSpellState(encodedSpell, spell,
					totalSpellElements, error, true))
				{
					return false;
				}
				runtimeStat.channeledSpells.push_back(std::move(spell));
			}
			runtimeStat.monsterIdleVar = mutableStat.at("monster_idlevar").get<std::int32_t>();
			for (const Json& entry : mutableStat.at("item_last_degrade_ticks"))
				runtimeStat.itemLastDegradeTicks.emplace_back(
					entry.at(0).get<std::int32_t>(), entry.at(1).get<std::uint32_t>());
				for (const Json& lootbag : mutableStat.at("player_lootbags"))
				{
					AutomatiaEvidence::LootbagState parsedLootbag;
					parsedLootbag.key = lootbag.at("key").get<std::uint32_t>();
					parsedLootbag.spawnX = lootbag.at("spawn_x").get<std::int32_t>();
					parsedLootbag.spawnY = lootbag.at("spawn_y").get<std::int32_t>();
					parsedLootbag.spawnedOnGround =
						lootbag.at("spawned_on_ground").get<bool>();
					parsedLootbag.looted = lootbag.at("looted").get<bool>();
					runtimeStat.playerLootbags.push_back(std::move(parsedLootbag));
				}
				for (const Json& uid : mutableStat.at("void_chest_inventory"))
			{
				if (!uid.is_number_unsigned() || uid.get<std::uint64_t>() == 0
					|| uid.get<std::uint64_t>() > UINT32_MAX)
				{
					error = "full runtime void-chest UID reference is invalid";
					return false;
				}
			}
		parsed.effects = source.at("effects").get<std::vector<std::int32_t>>();
		parsed.effectTimers = source.at("effect_timers").get<std::vector<std::int32_t>>();

		const auto parseItemRecord = [](const Json& record)
		{
			AutomatiaEvidence::InventoryState item;
			item.stableId = record.at("stable_id").get<std::string>();
			item.uid = record.at("uid").get<std::uint32_t>();
			item.type = record.at("type").get<std::int32_t>();
			item.status = record.at("status").get<std::int32_t>();
			item.beatitude = record.at("beatitude").get<std::int32_t>();
			item.count = record.at("count").get<std::int32_t>();
			item.appearance = record.at("appearance").get<std::uint32_t>();
			item.x = record.at("x").get<std::int32_t>();
			item.y = record.at("y").get<std::int32_t>();
			item.identified = record.at("identified").get<bool>();
			item.ownerUid = record.at("owner_uid").get<std::uint32_t>();
			item.interactNpcUid = record.at("interact_npc_uid").get<std::uint32_t>();
			item.forcedPickup = record.at("forced_pickup").get<bool>();
			item.droppable = record.at("droppable").get<bool>();
			item.soldToShop = record.at("sold_to_shop").get<bool>();
			item.hiddenFromShop = record.at("hidden_from_shop").get<bool>();
			item.notifyIcon = record.at("notify_icon").get<bool>();
			item.spellNotifyIcon = record.at("spell_notify_icon").get<bool>();
			item.tradingSkillRequirement =
				record.at("trading_skill_requirement").get<std::uint8_t>();
			item.specialShopConsumable = record.at("special_shop_consumable").get<bool>();
			return item;
		};
		const auto parseItems = [&state, &parseItemRecord](const char* container,
			std::vector<AutomatiaEvidence::InventoryState>& destination,
			std::vector<std::string>* equipmentSlots)
		{
			for (const Json& record : state.at("inventories"))
			{
				if (record.at("container").get<std::string>() != container) continue;
				destination.push_back(parseItemRecord(record));
				if (equipmentSlots)
				{
					equipmentSlots->push_back(
						record.at("equipment_slot").get<std::string>());
				}
			}
		};
		parseItems("inventory", parsed.inventory, nullptr);
		for (const Json& binding : source.at("equipment_bindings"))
		{
			const std::uint32_t uid = binding.at("item_uid").get<std::uint32_t>();
			const std::string slot = binding.at("slot").get<std::string>();
			const auto record = std::find_if(state.at("inventories").begin(),
				state.at("inventories").end(), [uid](const Json& candidate) {
					return candidate.at("uid").get<std::uint32_t>() == uid;
				});
			if (record == state.at("inventories").end())
			{
				error = "full runtime equipment binding lost its Item during parsing";
				return false;
			}
			parsed.equipment.push_back(parseItemRecord(*record));
			parsed.equipmentSlots.push_back(slot);
		}
		parseItems("void_chest", parsed.runtimeStat.voidChestInventory, nullptr);
		for (const Json& record : state.at("inventories"))
		{
			if (record.at("container").get<std::string>() != "lootbag") continue;
			const std::uint32_t key = record.at("container_key").get<std::uint32_t>();
			const auto bag = std::lower_bound(parsed.runtimeStat.playerLootbags.begin(),
				parsed.runtimeStat.playerLootbags.end(), key,
				[](const AutomatiaEvidence::LootbagState& candidate,
					const std::uint32_t candidateKey) {
					return candidate.key < candidateKey;
				});
			if (bag == parsed.runtimeStat.playerLootbags.end() || bag->key != key)
			{
				error = "full runtime lootbag Item record has no parsed Stat owner";
				return false;
			}
			bag->items.push_back(parseItemRecord(record));
		}
		parsed.normalHotbarItemUids = source.at("normal_hotbar_item_uids")
			.get<std::vector<std::uint32_t>>();
			parsed.magicHotbarItemUids = source.at("magic_hotbar_item_uids")
			.get<std::vector<std::uint32_t>>();
		for (const Json& row : source.at("alternate_hotbar_item_uids"))
		{
			parsed.alternateHotbarItemUids.push_back(
				row.get<std::vector<std::uint32_t>>());
		}
		player = std::move(parsed);
		error.clear();
		return true;
	}
	catch (const std::exception& exception)
	{
		error = "full runtime Player state parsing failed: "
			+ std::string(exception.what());
		return false;
	}
}

bool parseFullRuntimePlayerSlotStates(
	const Json& state,
	const std::string& expectedMapInstance,
	const std::uint64_t expectedTick,
	std::vector<AutomatiaEvidence::PlayerState>& players,
	std::string& error)
{
	players.clear();
	if (!validateFullRuntimeState(state, expectedMapInstance, expectedTick, error))
	{
		return false;
	}
	try
	{
		if (state.at("player_slots").empty())
		{
			AutomatiaEvidence::PlayerState primary;
			if (!parseFullRuntimePlayerState(state, expectedMapInstance,
				expectedTick, primary, error))
			{
				return false;
			}
			players.push_back(std::move(primary));
		}
		else
		{
			players.reserve(state.at("player_slots").size());
			for (const Json& slotRecord : state.at("player_slots"))
			{
				Json slotState = state;
				slotState["player"] = slotRecord.at("player");
				slotState["inventories"] = slotRecord.at("inventories");
				slotState["canonical_hashes"] = slotRecord.at("canonical_hashes");
				slotState["player_slots"] = Json::array();
				AutomatiaEvidence::PlayerState parsed;
				if (!parseFullRuntimePlayerState(slotState, expectedMapInstance,
					expectedTick, parsed, error))
				{
					players.clear();
					return false;
				}
				if (parsed.slot != slotRecord.at("slot").get<std::int32_t>())
				{
					players.clear();
					error = "full runtime Player slot parser found a mismatched roster index";
					return false;
				}
				players.push_back(std::move(parsed));
			}
		}
		// Hash contracts v2 and v3 both bind the aggregate PLAYER_RUNTIME roster.
		// Keep validating that integrity boundary as the canonical contract evolves.
		if (state.value("hash_version", 0U) >= 2)
		{
			AutomatiaEvidence::PlayerState primaryProjection;
			if (!parseFullRuntimePlayerState(state, expectedMapInstance,
				expectedTick, primaryProjection, error))
			{
				players.clear();
				return false;
			}
			const auto primaryRosterSlot = std::find_if(players.begin(), players.end(),
				[&primaryProjection](const AutomatiaEvidence::PlayerState& player) {
					return player.slot == primaryProjection.slot;
				});
			if (primaryRosterSlot == players.end())
			{
				players.clear();
				error = "full runtime Player roster omits the primary slot during hash verification";
				return false;
			}
			// The root hash contract includes the separately serialized selected
			// primary projection followed by every active roster slot. Do not
			// substitute the roster copy for the root primary, because capture
			// deliberately records both representations and they must each be
			// covered by the canonical aggregate.
			AutomatiaEvidence::Snapshot runtimeProjection;
			runtimeProjection.player = std::move(primaryProjection);
			// An omitted roster array is the canonical legacy/single-primary
			// representation. `players` still returns that primary slot to the
			// activation caller, but it was not a separate vector in the captured
			// Snapshot and therefore must not be hashed a second time.
			if (!state.at("player_slots").empty())
			{
				runtimeProjection.playerSlots = players;
			}
			const auto hashes = AutomatiaEvidence::hashSnapshot(runtimeProjection,
				state.value("hash_version", 0U));
			const std::string encoded = state.at("canonical_hashes")
				.at("PLAYER_RUNTIME").get<std::string>();
			const std::uint64_t expected = std::stoull(encoded.substr(2), nullptr, 16);
			const auto actual = hashes.categories.find("PLAYER_RUNTIME");
			if (actual == hashes.categories.end() || actual->second != expected)
			{
				players.clear();
				error = "full runtime roster does not match the aggregate PLAYER_RUNTIME hash";
				return false;
			}
		}
		error.clear();
		return true;
	}
	catch (const std::exception& exception)
	{
		players.clear();
		error = "full runtime Player roster parsing failed: "
			+ std::string(exception.what());
		return false;
	}
}

bool save(
	const std::string& directory,
	const Manifest& manifest,
	const Json& checkpoint,
	const AutomatiaReplay::Log& replay,
	const Json& diagnostics,
	std::string& error,
	const Json* vrReplay,
	const AutomatiaNetworkReplay::Log* networkReplay,
	const AutomatiaReplay::ActionStream* mcpActionStream
)
{
	if (manifest.replayVersion != replay.version
		|| replay.checkpointTick != manifest.checkpointTick
		|| replay.failureTick != manifest.failureTick)
	{
		error = "manifest and replay timing/version metadata disagree";
		return false;
	}
	if (!checkpoint.is_object()
		|| checkpoint.value("format", std::string{})
			!= "barony-automatia-checkpoint")
	{
		error = "checkpoint must be a versioned application-level document";
		return false;
	}
	if (!supportedCheckpointVersion(checkpoint)
		|| checkpoint.value("map", std::string{}) != manifest.map
		|| checkpoint.value("map_instance", std::string{}) != manifest.mapInstance
		|| !checkpoint.contains("player") || !checkpoint["player"].is_object()
		|| !checkpoint.contains("world") || !checkpoint["world"].is_object()
		|| checkpoint["world"].value("format", std::string{}) != "barony-automatia-world"
		|| !checkpoint["world"].contains("sam_fingerprint")
		|| !checkpoint["world"]["sam_fingerprint"].is_string()
		|| !validateSamFingerprintFormat(
			checkpoint["world"]["sam_fingerprint"].get<std::string>(), error))
	{
		if (error.empty()) error = "checkpoint metadata or S.A.M. fingerprint is invalid";
		return false;
	}
	TimingState timing;
	if (!parseTimingState(checkpoint.value("timing", Json{}), timing, error))
	{
		return false;
	}
	if (manifest.failureTick < manifest.checkpointTick
		|| timing.ticks != manifest.checkpointTick
		|| timing.currentLevel != manifest.level)
	{
		error = "checkpoint timing disagrees with capsule manifest";
		return false;
	}
	if (checkpoint["checkpoint_version"] == FULL_STATE_CHECKPOINT_VERSION
		&& (!checkpoint.contains("runtime_state")
			|| !validateFullRuntimeState(checkpoint["runtime_state"],
				manifest.mapInstance, manifest.checkpointTick, error)))
	{
		if (error.empty()) error = "version-2 checkpoint is missing complete full runtime state";
		return false;
	}
	if (checkpoint["checkpoint_version"] == FULL_STATE_CHECKPOINT_VERSION
		&& (checkpoint["runtime_state"].value("map", std::string{}) != manifest.map
			|| checkpoint["runtime_state"].value("level", std::int32_t{}) != manifest.level
			|| !checkpoint["player"].contains("entity_uid")
			|| !checkpoint["player"]["entity_uid"].is_number_unsigned()
			|| checkpoint["player"]["entity_uid"]
				!= checkpoint["runtime_state"]["player"]["entity_uid"]))
	{
		error = "version-2 runtime state map, level, or player identity disagrees with the checkpoint manifest";
		return false;
	}
	Json manifestDocument;
	if (!manifestToJson(manifest, manifestDocument, error))
	{
		return false;
	}
	Json replayDocument;
	if (!AutomatiaReplay::serialize(replay, replayDocument, error))
	{
		return false;
	}
	Json networkDocument;
	if (networkReplay != nullptr)
	{
		if (networkReplay->checkpointTick != manifest.checkpointTick
			|| networkReplay->failureTick != manifest.failureTick)
		{ error = "network replay and capsule timing disagree"; return false; }
		if (!AutomatiaNetworkReplay::serialize(*networkReplay, networkDocument, error)) return false;
	}
	Json actionDocument;
	if (mcpActionStream != nullptr)
	{
		if (mcpActionStream->checkpointTick != manifest.checkpointTick
			|| mcpActionStream->failureTick != manifest.failureTick)
		{ error = "MCP action stream and capsule timing disagree"; return false; }
		if (!AutomatiaReplay::serializeActionStream(*mcpActionStream, actionDocument, error)) return false;
	}
	const std::filesystem::path root(directory);
	if (!writeJsonAtomic(root / "manifest.json", manifestDocument, error)
		|| !writeJsonAtomic(root / "checkpoint.json", checkpoint, error)
		|| !writeJsonAtomic(root / "replay.json", replayDocument, error)
		|| !writeJsonAtomic(root / "diagnostics.json", diagnostics, error))
	{
		return false;
	}
	if (vrReplay != nullptr)
	{
		if (!vrReplay->is_object()
			|| !writeJsonAtomic(root / "vr_replay.json", *vrReplay, error))
		{
			if (error.empty()) error = "VR replay capsule document must be an object";
			return false;
		}
	}
	if (networkReplay != nullptr
		&& !writeJsonAtomic(root / "network_replay.json", networkDocument, error)) return false;
	if (mcpActionStream != nullptr
		&& !writeJsonAtomic(root / "mcp_actions.json", actionDocument, error)) return false;
	error.clear();
	return true;
}

bool load(
	const std::string& directory,
	LoadedCapsule& capsule,
	std::string& error
)
{
	try
	{
	capsule.hasVrReplay = false;
	capsule.hasNetworkReplay = false;
	capsule.hasMcpActionStream = false;
	const std::filesystem::path root(directory);
	Json manifestDocument;
	if (!readJson(root / "manifest.json", manifestDocument, error)
		|| !manifestFromJson(manifestDocument, capsule.manifest, error))
	{
		return false;
	}
	if (!readJson(root / "checkpoint.json", capsule.checkpoint, error))
	{
		return false;
	}
		if (!capsule.checkpoint.is_object()
			|| capsule.checkpoint.value("format", std::string{})
				!= "barony-automatia-checkpoint"
			|| !supportedCheckpointVersion(capsule.checkpoint)
		|| capsule.checkpoint.value("map", std::string{}) != capsule.manifest.map
		|| capsule.checkpoint.value("map_instance", std::string{}) != capsule.manifest.mapInstance)
	{
		error = "checkpoint format or metadata is missing, corrupt, or inconsistent with the manifest";
		return false;
	}
	if (!capsule.checkpoint.contains("world")
		|| !capsule.checkpoint["world"].is_object()
		|| capsule.checkpoint["world"].value("format", std::string{})
			!= "barony-automatia-world"
		|| !capsule.checkpoint["world"].contains("sam_fingerprint")
		|| !capsule.checkpoint["world"]["sam_fingerprint"].is_string()
		|| !validateSamFingerprintFormat(
			capsule.checkpoint["world"]["sam_fingerprint"].get<std::string>(), error))
	{
		if (error.empty()) error = "checkpoint world is missing a valid S.A.M. fingerprint";
		return false;
	}
	Json characterDocument;
	if (!readJson(root / "character.json", characterDocument, error)
		|| !validateRestorePreflight(capsule.checkpoint, characterDocument, capsule.manifest, error))
	{
		return false;
	}
	Json replayDocument;
	if (!readJson(root / "replay.json", replayDocument, error)
		|| !AutomatiaReplay::deserialize(replayDocument, capsule.replay, error))
	{
		return false;
	}
	if (capsule.replay.version != capsule.manifest.replayVersion
		|| capsule.replay.checkpointTick != capsule.manifest.checkpointTick
		|| capsule.replay.failureTick != capsule.manifest.failureTick)
	{
		error = "manifest and replay timing/version metadata disagree";
		return false;
	}
	if (!readJson(root / "diagnostics.json", capsule.diagnostics, error))
	{
		return false;
	}
	std::error_code vrError;
	const std::filesystem::path vrReplayPath = root / "vr_replay.json";
	if (std::filesystem::exists(vrReplayPath, vrError))
	{
		if (vrError)
		{
			error = "unable to inspect optional VR replay: " + vrError.message();
			return false;
		}
		if (!readJson(vrReplayPath, capsule.vrReplay, error))
		{
			return false;
		}
		if (!capsule.vrReplay.is_object())
		{
			error = "optional VR replay document must be an object";
			return false;
		}
		capsule.hasVrReplay = true;
	}
	else if (vrError)
	{
		error = "unable to inspect optional VR replay: " + vrError.message();
		return false;
	}
	const auto actionPath = root / "mcp_actions.json";
	std::error_code actionError;
	if (std::filesystem::exists(actionPath, actionError))
	{
		Json actionDocument;
		if (!readJson(actionPath, actionDocument, error)
			|| !AutomatiaReplay::deserializeActionStream(actionDocument, capsule.mcpActionStream, error)) return false;
		if (capsule.mcpActionStream.checkpointTick != capsule.manifest.checkpointTick
			|| capsule.mcpActionStream.failureTick != capsule.manifest.failureTick)
		{ error = "MCP action stream and capsule timing disagree"; return false; }
		capsule.hasMcpActionStream = true;
	}
	else if (actionError)
	{
		error = "unable to inspect optional MCP action stream: " + actionError.message();
		return false;
	}
	const auto networkPath = root / "network_replay.json";
	std::error_code networkError;
	if (std::filesystem::exists(networkPath, networkError))
	{
		if (!AutomatiaNetworkReplay::load(networkPath.string(), capsule.networkReplay, error)) return false;
		if (capsule.networkReplay.checkpointTick != capsule.manifest.checkpointTick
			|| capsule.networkReplay.failureTick != capsule.manifest.failureTick)
		{ error = "network replay and capsule timing disagree"; return false; }
		capsule.hasNetworkReplay = true;
	}
	else if (networkError || capsule.manifest.featureFlags.value("multiplayer", false))
	{ error = "multiplayer capsule network replay is unavailable"; return false; }
	error.clear();
	return true;
	}
	catch (const std::exception& exception)
	{
		error = "malformed capsule data: " + std::string(exception.what());
		return false;
	}
}

} // namespace AutomatiaBugCapsule
