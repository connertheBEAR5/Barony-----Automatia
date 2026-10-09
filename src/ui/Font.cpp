// Font.cpp

#include "../main.hpp"
#include "Font.hpp"

#include <array>
#include <string_view>

const char* Font::defaultFont = "lang/en.ttf#24";

Font::Font(const char* _name) {
	name = _name;
	size_t index = name.find('#');
	std::string path;
	if (index != std::string::npos) {
		size_t nindex = name.find('#', index + 1);
		path = name.substr(0, index);
		if (nindex != std::string::npos) {
			pointSize = std::stoi(name.substr(index + 1, nindex));
			outlineSize = std::stoi(name.substr(nindex + 1, name.length()));
		} else {
			pointSize = std::stoi(name.substr(index + 1, name.length()));
		}
	} else {
		path = name;
	}
	if ( PHYSFS_getRealDir(path.c_str()) )
	{
		std::string realPath = PHYSFS_getRealDir(path.c_str());
		path.insert(0, PHYSFS_getDirSeparator());
		path.insert(0, realPath);
	}
	else {
#ifdef NINTENDO
		path.insert(0, PHYSFS_getDirSeparator());
		path.insert(0, BASE_DATA_DIR);
#endif
	}
	if ((font = TTF_OpenFont(path.c_str(), pointSize)) == NULL) {
		printlog("failed to load '%s': %s", path.c_str(), TTF_GetError());
		return;
	}
	//TTF_SetFontHinting(font, TTF_HINTING_MONO);
	TTF_SetFontKerning(font, 1);
}

Font::~Font() {
	if (font) {
		TTF_CloseFont(font);
	}
}

int Font::sizeText(const char* str, int* out_w, int* out_h) const {
	if (out_w) {
		*out_w = 0;
	}
	if (out_h) {
		*out_h = 0;
	}
	if (font && str) {
		int result = TTF_SizeUTF8(font, str, out_w, out_h);
		if (out_w) {
			*out_w += outlineSize * 2;
		}
		if (out_h) {
			*out_h += outlineSize * 2;
		}
		return result;
	} else {
		return -1;
	}
}

int Font::height(bool withOutline) const {
	if (font) {
		if (withOutline) {
			return TTF_FontHeight(font) + outlineSize * 2;
		} else {
			return TTF_FontHeight(font);
		}
	} else {
		return 0;
	}
}

struct FontHash
{
	std::size_t operator()(const std::string& value) const noexcept
	{
		return std::hash<std::string_view>{}(value);
	}
	std::size_t operator()(const char* value) const noexcept
	{
		return std::hash<std::string_view>{}(value ? std::string_view(value) : std::string_view{});
	}
};

static std::unordered_map<std::string, Font*, FontHash> hashed_fonts;
static const int FONT_BUDGET = 50;
static size_t FONT_CACHE_GENERATION = 1;

static Font* findCachedFont(const char* name)
{
	if ( !name || hashed_fonts.empty() )
	{
		return nullptr;
	}
	const std::size_t bucketCount = hashed_fonts.bucket_count();
	const std::size_t fontHash = FontHash{}(name);
	const std::size_t bucket = !(bucketCount & (bucketCount - 1))
		? fontHash & (bucketCount - 1)
		: fontHash % bucketCount;
	for ( auto it = hashed_fonts.begin(bucket); it != hashed_fonts.end(bucket); ++it )
	{
		if ( it->first == name )
		{
			return it->second;
		}
	}
	return nullptr;
}

Font* Font::get(const char* name) {
	if (!name) {
		return nullptr;
	}
	struct RecentLookup
	{
		const char* name = nullptr;
		size_t length = 0;
		Font* font = nullptr;
		size_t generation = 0;
	};
	constexpr std::size_t recentLookupCount = 4;
	static thread_local std::array<RecentLookup, recentLookupCount> recentLookups{};
	static thread_local std::size_t nextRecentLookup = 0;
	for ( const RecentLookup& lookup : recentLookups )
	{
		if ( lookup.generation == FONT_CACHE_GENERATION
			&& lookup.font
			&& lookup.name == name
			&& name[lookup.length] == '\0'
			&& strcmp(lookup.font->getName(), name) == 0 )
		{
			return lookup.font;
		}
	}
	Font* font = nullptr;
	font = findCachedFont(name);
	if ( !font ) {
        // NOTE: We have no idea how to size this data because TTF_Font is opaque!!
		if (hashed_fonts.size() > FONT_BUDGET) {
			dumpCache();
		}
		font = new Font(name);
		hashed_fonts.insert(std::make_pair(name, font));
	}
	RecentLookup& lookup = recentLookups[nextRecentLookup];
	lookup.name = name;
	lookup.length = strlen(name);
	lookup.font = font;
	lookup.generation = FONT_CACHE_GENERATION;
	nextRecentLookup = (nextRecentLookup + 1) % recentLookupCount;
	return font;
}

void Font::dumpCache() {
	++FONT_CACHE_GENERATION;
	for (auto font : hashed_fonts) {
		delete font.second;
	}
	hashed_fonts.clear();
}

#ifndef EDITOR
#include "../net.hpp"
#include "../interface/consolecommand.hpp"
static ConsoleCommand size("/fonts_cache_size", "measure font cache",
    [](int argc, const char** argv){
    messagePlayer(clientnum, MESSAGE_MISC, "cache size is: %d fonts", (int)hashed_fonts.size());
    });
static ConsoleCommand dump("/fonts_cache_dump", "dump font cache",
    [](int argc, const char** argv){
    Font::dumpCache();
    messagePlayer(clientnum, MESSAGE_MISC, "dumped cache");
    });
#endif
