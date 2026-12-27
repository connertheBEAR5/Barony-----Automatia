/*-------------------------------------------------------------------------------
	S.A.M Framework — Custom sound-effect registry.
	See sam_sounds.hpp for the design + the IRON no-op rule.
-------------------------------------------------------------------------------*/

#include "sam_sounds.hpp"
#include "sam_workshop.hpp"
#include "sam_logger.hpp"
#include "sam_errors.hpp"
#include "nlohmann/json.hpp"

#include <fstream>
#include <sstream>
#include <vector>
#include <map>
#include <cctype>
#include <algorithm>
#include <cstdlib>
#include "sam_items.hpp"

// Engine build: pull in the selected backend's sound globals. In the standalone/editor build these
// headers are absent, so appendSounds() compiles to a no-op stub.
#if defined(__has_include) && __has_include("main.hpp")
#	define SAM_SOUNDS_HAVE_BARONY 1
#	include "main.hpp"                  // Config (USE_FMOD), umbrella decls
#	include "engine/audio/sound.hpp"    // FMOD::Sound** sounds, Uint32 numsounds, fmod_system
#	include "entity.hpp"
#	include "stat.hpp"
#endif

using nlohmann::json;
static const char* MOD = "SOUNDS";

namespace
{
	std::string joinPath(const std::string& dir, const std::string& file)
	{
		if ( dir.empty() ) { return file; }
		if ( file.empty() ) { return dir; }
		const char last = dir[dir.size() - 1];
		if ( last == '/' || last == '\\' ) { return dir + file; }
		return dir + "/" + file;
	}
	bool readWholeFile(const std::string& path, std::string& out)
	{
		std::ifstream f(path.c_str(), std::ios::binary);
		if ( !f.good() ) { return false; }
		std::ostringstream ss;
		ss << f.rdbuf();
		out = ss.str();
		return true;
	}

	struct StagedSound
	{
		std::string id;       // "ns:sound"
		std::string absPath;  // mod-relative path to the .ogg/.wav (cwd-resolvable)
		bool loop = false;
	};

	// Registry — EMPTY in vanilla (the whole no-op guarantee).
	std::vector<StagedSound> s_staged;        // pending, filled by loadFromManifest
	struct StagedItemSoundMap
	{
		std::string itemId;
		std::string ns;
		std::vector<std::pair<std::string, std::string>> map;
		std::string where;
	};
	std::vector<StagedItemSoundMap> s_stagedItemMaps;
	// Monster sound maps staged by stageMonsterSounds(). STAGE ONLY: nothing reads this yet,
	// so monster playback routing is NOT implemented. Mirrors StagedItemSoundMap, keyed by monsterName.
	struct StagedMonsterSoundMap
	{
		std::string monsterName;
		std::string ns;
		std::vector<std::pair<std::string, std::string>> map;
		std::string where;
	};
	std::vector<StagedMonsterSoundMap> s_stagedMonsterMaps;
	std::map<std::string, int> s_index;        // "ns:sound" -> engine index (after append)
	std::map<int, std::map<int, int>> s_itemRoutes;
	// Monster routes: monster name (Stat::name) -> vanilla index -> engine index. Filled from
	// s_stagedMonsterMaps after the custom sounds are appended, read by routeForEntity.
	std::map<std::string, std::map<int, int>> s_monsterRoutes;
#ifdef SAM_SOUNDS_HAVE_BARONY
	Uint32 s_baseNumsounds = 0;                // the vanilla numsounds, captured once
	bool s_haveBase = false;
#endif
	std::string lower(std::string value)
	{
		for (char& c : value) { c = (char)std::tolower((unsigned char)c); }
		return value;
	}
	std::string groupName(std::string value)
	{
		if (value.size() >= 3 && lower(value.substr(value.size() - 3)) == "wav") { value.resize(value.size() - 3); }
		size_t end = value.size();
		while (end && std::isdigit((unsigned char)value[end - 1])) { --end; }
		if (end < value.size() && end && (value[end - 1] == 'V' || value[end - 1] == 'v')) { value.resize(end - 1); }
		end = value.size();
		while (end && std::isdigit((unsigned char)value[end - 1])) { --end; }
		if (end < value.size()) { value.resize(end); }
		while (!value.empty() && (value.back() == '-' || value.back() == '_' || value.back() == ' ')) { value.pop_back(); }
		return value;
	}
}

void SAMSounds::loadFromManifest(const SAMModManifest& manifest)
{
	for ( const std::string& relPath : manifest.sounds )
	{
		const std::string path = joinPath(manifest.modPath, relPath);
		std::string text;
		if ( !readWholeFile(path, text) )
		{
			SAM_ERROR(MOD, "Sound file not found: " + path + " (declared by [" + manifest.ns + "])");
			continue;
		}
		const std::string fileLabel = SAMErrors::displayFile(manifest.ns, relPath);
		json j;
		try { j = json::parse(text); }
		catch ( const json::parse_error& e )
		{
			SAMErrors::reportSyntax(MOD, fileLabel, text, e.what(), e.byte, "sound not loaded.");
			continue;
		}
		if ( !j.is_object() )
		{
			SAMErrors::reportSemantic(MOD, fileLabel, "(root)", "", "not a JSON object",
				"a JSON object: { ... }", "wrap the file contents in { }", "sound not loaded.");
			continue;
		}

		auto getStr = [&](const char* k) -> std::string {
			auto it = j.find(k);
			return (it != j.end() && it->is_string()) ? it->get<std::string>() : std::string();
		};
		auto getBool = [&](const char* k, bool dv) -> bool {
			auto it = j.find(k);
			return (it != j.end() && it->is_boolean()) ? it->get<bool>() : dv;
		};

		const std::string id = getStr("id");
		if ( id.empty() )
		{
			SAMErrors::reportSemantic(MOD, fileLabel, "/id", "", "missing (required)",
				"an id in \"namespace:sound\" form, e.g. \"" + manifest.ns + ":boom\"",
				"add an \"id\" field", "sound not loaded.");
			continue;
		}
		bool dup = (s_index.find(id) != s_index.end());
		for ( const StagedSound& s : s_staged ) { if ( s.id == id ) { dup = true; break; } }
		if ( dup )
		{
			SAM_WARN(MOD, "Duplicate sound id '" + id + "' — keeping the first, skipping this one.");
			continue;
		}

		const std::string file = getStr("file");
		if ( file.empty() )
		{
			SAMErrors::reportSemantic(MOD, fileLabel, "/file", "", "missing (required)",
				"a mod-relative path to a .ogg/.wav, e.g. \"sounds/boom.ogg\"",
				"add a \"file\" field", "sound not loaded.");
			continue;
		}
		if ( SAMErrors::relPathEscapes(file) )
		{
			SAM_WARN(MOD, "Sound [" + id + "] file path '" + file + "' escapes the mod folder — ignoring it.");
			continue;
		}

		StagedSound s;
		s.id = id;
		s.absPath = joinPath(manifest.modPath, file);
		s.loop = getBool("loop", false);
		s_staged.push_back(s);
		SAM_INFO(MOD, "Staged sound [" + id + "] <- " + s.absPath + (s.loop ? " (loop)" : ""));
	}

	// Objects in mod.json and files in sounds/ (parsed by SAMWorkshop). Only id-based entries are
	// staged here, because the local registry has no replacement path yet.
	for ( const SAMAudioDecl& d : manifest.soundDecls )
	{
		if ( d.id.empty() )
		{
			SAM_WARN(MOD, "[" + manifest.ns + "] " + d.origin + " replaces a vanilla sound, which this build does not stage yet; skipped.");
			continue;
		}
		if ( d.files.empty() ) { continue; }
		bool dup = (s_index.find(d.id) != s_index.end());
		for ( const StagedSound& s : s_staged ) { if ( s.id == d.id ) { dup = true; break; } }
		if ( dup )
		{
			SAM_WARN(MOD, "Duplicate sound id '" + d.id + "' - keeping the first, skipping this one.");
			continue;
		}
		StagedSound s;
		s.id = d.id;
		s.absPath = joinPath(manifest.modPath, d.files.front());
		s.loop = d.loop;
		s_staged.push_back(s);
		SAM_INFO(MOD, "Staged sound [" + d.id + "] <- " + s.absPath + (s.loop ? " (loop)" : ""));
	}
}

void SAMSounds::stageItemSounds(const std::string& itemId, const std::string& ns,
	const std::vector<std::pair<std::string, std::string>>& map, const std::string& where)
{
	if ( map.empty() ) { return; }
	s_stagedItemMaps.push_back({ itemId, ns, map, where });
}

void SAMSounds::stageMonsterSounds(const std::string& monsterName, const std::string& ns,
	const std::vector<std::pair<std::string, std::string>>& map, const std::string& where)
{
	if ( map.empty() ) { return; }
	s_stagedMonsterMaps.push_back({ monsterName, ns, map, where });
}

void SAMSounds::clear()
{
	s_staged.clear();
	s_stagedItemMaps.clear();
	s_stagedMonsterMaps.clear();
	s_index.clear();
	s_itemRoutes.clear();
	s_monsterRoutes.clear();
}

unsigned short SAMSounds::routeForEntity(const Entity* entity, unsigned short soundIndex)
{
#ifdef SAM_SOUNDS_HAVE_BARONY
	if (!entity || (s_itemRoutes.empty() && s_monsterRoutes.empty())) { return soundIndex; }
	Stat* stats = const_cast<Entity*>(entity)->getStats();
	if (!stats) { return soundIndex; }
	if (entity->behavior == &actMonster && !s_monsterRoutes.empty())
	{
		auto monster = s_monsterRoutes.find(stats->name);
		if (monster != s_monsterRoutes.end())
		{
			auto sound = monster->second.find((int)soundIndex);
			if (sound != monster->second.end()) { return (unsigned short)sound->second; }
		}
	}
	Item* worn[] = { stats->weapon, stats->shield, stats->helmet, stats->breastplate,
		stats->gloves, stats->shoes, stats->cloak, stats->ring, stats->amulet, stats->mask };
	for (Item* item : worn)
	{
		if (!item) { continue; }
		auto type = s_itemRoutes.find((int)item->type);
		if (type == s_itemRoutes.end()) { continue; }
		auto sound = type->second.find((int)soundIndex);
		if (sound != type->second.end()) { return (unsigned short)sound->second; }
	}
#endif
	return soundIndex;
}

	// Case-INSENSITIVE, like the vanilla-name branch beside every caller of this. Mod ids are
	// stored exactly as written, so an exact match meant "MyMod:Sword" missed a declared
	// "mymod:sword" while "Steel_Sword" resolved fine -- an asymmetry a modder cannot see.
int SAMSounds::soundIndexForId(const std::string& id)
{
	auto it = s_index.find(id);
	if ( it != s_index.end() ) { return it->second; }
	std::string want = id;
	for ( char& c : want ) { c = (char)std::tolower((unsigned char)c); }
	for ( const auto& kv : s_index )
	{
		std::string have = kv.first;
		for ( char& c : have ) { c = (char)std::tolower((unsigned char)c); }
		if ( have == want ) { return kv.second; }
	}
	return -1;
}

int SAMSounds::count() { return static_cast<int>(s_index.size()); }
bool SAMSounds::any() { return !s_index.empty(); }

std::string SAMSounds::idAtIndex(int index)
{
	if ( index < 0 || index >= (int)s_index.size() ) { return std::string(); }
	auto it = s_index.begin();
	std::advance(it, index);
	return it->first;
}

int SAMSounds::engineIndexAtIndex(int index)
{
	if ( index < 0 || index >= (int)s_index.size() ) { return -1; }
	auto it = s_index.begin();
	std::advance(it, index);
	return it->second;
}

std::string SAMSounds::idForEngineIndex(int index)
{
#ifdef SAM_SOUNDS_HAVE_BARONY
	if ( index < 0 ) { return std::string(); }
	for ( const auto& kv : s_index )
	{
		if ( kv.second == index ) { return kv.first; }
	}
	return std::string();
#else
	(void)index;
	return std::string();
#endif
}

int SAMSounds::stopLocal(const std::string& id)
{
#if defined(SAM_SOUNDS_HAVE_BARONY) && (defined(USE_FMOD) || defined(USE_OPENAL))
	const int index = soundIndexForId(id);
	if ( index < 0 || !sounds || (Uint32)index >= numsounds || !sounds[index] ) { return 0; }
	return SAM_StopSoundChannels((Uint32)index);
#else
	(void)id;
	return 0;
#endif
}

int SAMSounds::appendSounds()
{
#ifndef SAM_SOUNDS_HAVE_BARONY
	return 0;
#elif !defined(USE_FMOD) && !defined(USE_OPENAL)
	s_index.clear();
	s_itemRoutes.clear();
	s_monsterRoutes.clear();
	s_staged.clear();
	return 0;
#else
	// Capture the vanilla base the first time we ever append, so a mod reload
	// (which re-stages) resets the engine table to base instead of accumulating.
	if ( !s_haveBase ) { s_baseNumsounds = numsounds; s_haveBase = true; }

	// Drop any previously-appended sounds back to the vanilla base. Safe because a
	// mod reload happens at the menu, not mid-play.
	if ( sounds && numsounds > s_baseNumsounds )
	{
		for ( Uint32 i = s_baseNumsounds; i < numsounds; ++i )
		{
			if ( sounds[i] )
			{
				SAM_StopSoundChannels(i);
#ifdef USE_FMOD
				sounds[i]->release();
#elif defined(USE_OPENAL)
				OPENAL_Sound_Release(sounds[i]);
#endif
				sounds[i] = nullptr;
			}
		}
		numsounds = s_baseNumsounds;
	}
	s_index.clear();

	if ( s_staged.empty() ) { return 0; }
	const bool backendReady =
#ifdef USE_FMOD
		fmod_system != nullptr;
#elif defined(USE_OPENAL)
		openal_device != nullptr && openal_context != nullptr;
#endif
	if ( !backendReady || !sounds || numsounds == 0 )
	{
		SAM_ERROR(MOD, "Sound engine not initialised — cannot append " + std::to_string(s_staged.size()) + " custom sound(s).");
		return 0;
	}

	const Uint32 oldCount = numsounds;
	const int addCount = (int)s_staged.size();
#ifdef USE_FMOD
	FMOD::Sound** grown = (FMOD::Sound**)realloc(sounds, sizeof(FMOD::Sound*) * (size_t)(oldCount + (Uint32)addCount));
#elif defined(USE_OPENAL)
	OPENAL_BUFFER** grown = (OPENAL_BUFFER**)realloc(
		sounds, sizeof(OPENAL_BUFFER*) * (size_t)(oldCount + (Uint32)addCount));
#endif
	if ( !grown )
	{
		SAM_ERROR(MOD, "Out of memory growing the sound table to " + std::to_string(oldCount + addCount) + " — leaving it untouched.");
		return 0;
	}
	sounds = grown;

	for ( int i = 0; i < addCount; ++i )
	{
		const StagedSound& s = s_staged[i];
		const Uint32 idx = oldCount + (Uint32)i;
		#ifdef USE_FMOD
		FMOD_MODE flags = FMOD_DEFAULT | FMOD_3D | FMOD_LOWMEM;
		if ( s.loop ) { flags |= FMOD_LOOP_NORMAL; }
		FMOD::Sound* snd = nullptr;
		FMOD_RESULT r = fmod_system->createSound(s.absPath.c_str(), flags, nullptr, &snd);
		const bool loaded = r == FMOD_OK && snd != nullptr;
		#elif defined(USE_OPENAL)
		OPENAL_BUFFER* snd = nullptr;
		const bool loaded = OPENAL_CreateSound(s.absPath.c_str(), true, &snd) != 0
			&& snd != nullptr;
		if ( loaded )
		{
			OPENAL_Sound_SetDefaultLoop(snd, s.loop ? AL_TRUE : AL_FALSE);
		}
		#endif
		sounds[idx] = snd; // may be null on failure — play paths guard sounds[snd]==nullptr
		if ( !loaded )
		{
			SAM_ERROR(MOD, "Failed to load sound '" + s.absPath + "' for [" + s.id
				+ "] — the id resolves but plays silent. Is the file really in the mod folder?");
		}
		else
		{
			SAM_INFO(MOD, "Registered sound [" + s.id + "] -> index " + std::to_string(idx) + (s.loop ? " (loop)" : ""));
		}
		s_index[s.id] = (int)idx; // occupy the slot regardless, so ids never shift
	}

	numsounds = oldCount + (Uint32)addCount; // publish LAST — appended indices now playable
	// Resolve item maps after all custom indices exist. The vanilla sound list has
	// exactly the same line order as the engine's initial sound table.
	std::vector<std::string> vanillaNames;
	if (const char* dir = PHYSFS_getRealDir("sound/sounds.txt"))
	{
		std::ifstream file((std::string(dir) + PHYSFS_getDirSeparator() + "sound/sounds.txt").c_str());
		std::string line;
		while (vanillaNames.size() < oldCount && std::getline(file, line))
		{
			const auto slash = line.find_last_of("/\\");
			std::string name = slash == std::string::npos ? line : line.substr(slash + 1);
			const auto dot = name.find_last_of('.');
			if (dot != std::string::npos) { name.resize(dot); }
			vanillaNames.push_back(lower(name));
		}
	}
	for (const auto& staged : s_stagedItemMaps)
	{
		const int itemType = SAMItems::itemIdForIdString(staged.itemId);
		if (itemType < 0) { SAM_WARN(MOD, staged.where + ": unknown item '" + staged.itemId + "'"); continue; }
		for (const auto& mapping : staged.map)
		{
			const std::string soundId = mapping.second.find(':') == std::string::npos
				? staged.ns + ":" + mapping.second : mapping.second;
			const int replacement = soundIndexForId(soundId);
			if (replacement < 0 || !sounds[replacement])
			{
				SAM_WARN(MOD, staged.where + ": sound '" + soundId + "' was not loaded");
				continue;
			}
			std::string target = lower(mapping.first);
			const bool numeric = !target.empty() && std::all_of(target.begin(), target.end(), [](char c) { return std::isdigit((unsigned char)c); });
			if (numeric)
			{
				const long index = std::strtol(target.c_str(), nullptr, 10);
				if (index >= 0 && index < oldCount) { s_itemRoutes[itemType][(int)index] = replacement; }
				continue;
			}
			for (size_t i = 0; i < vanillaNames.size(); ++i)
			{
				if (target == vanillaNames[i] || target == lower(groupName(vanillaNames[i])))
				{ s_itemRoutes[itemType][(int)i] = replacement; }
			}
		}
	}
	for (const auto& staged : s_stagedMonsterMaps)
	{
		for (const auto& mapping : staged.map)
		{
			const std::string soundId = mapping.second.find(':') == std::string::npos
				? staged.ns + ":" + mapping.second : mapping.second;
			const int replacement = soundIndexForId(soundId);
			if (replacement < 0 || !sounds[replacement])
			{
				SAM_WARN(MOD, staged.where + ": sound '" + soundId + "' was not loaded");
				continue;
			}
			std::string target = lower(mapping.first);
			const bool numeric = !target.empty() && std::all_of(target.begin(), target.end(), [](char c) { return std::isdigit((unsigned char)c); });
			if (numeric)
			{
				const long index = std::strtol(target.c_str(), nullptr, 10);
				if (index >= 0 && index < oldCount) { s_monsterRoutes[staged.monsterName][(int)index] = replacement; }
				continue;
			}
			for (size_t i = 0; i < vanillaNames.size(); ++i)
			{
				if (target == vanillaNames[i] || target == lower(groupName(vanillaNames[i])))
				{ s_monsterRoutes[staged.monsterName][(int)i] = replacement; }
			}
		}
	}
	s_staged.clear();
	s_stagedItemMaps.clear();
	s_stagedMonsterMaps.clear();
	SAM_INFO(MOD, "Custom sounds appended: " + std::to_string(addCount) + "; numsounds "
		+ std::to_string(oldCount) + " -> " + std::to_string(numsounds) + ".");
	return addCount;
#endif
}
