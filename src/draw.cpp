/*-------------------------------------------------------------------------------

	BARONY
	File: draw.cpp
	Desc: contains all drawing code

	Copyright 2013-2016 (c) Turning Wheel LLC, all rights reserved.
	See LICENSE for details.o

-------------------------------------------------------------------------------*/

#include "main.hpp"
#include "draw.hpp"
#include "files.hpp"
#include "hash.hpp"
#include "entity.hpp"
#include "player.hpp"
#include "ui/Frame.hpp"
#ifdef EDITOR
#include "editor.hpp"
#include "mod_tools.hpp"
#endif
#include "items.hpp"
#include "ui/Image.hpp"
#include "interface/consolecommand.hpp"
#include "colors.hpp"
#include "ui/Text.hpp"
#include "ui/GameUI.hpp"
#ifndef EDITOR
#include "magic/illusion_magic.hpp"
#ifdef AUTOMATIA_OPENXR
#include "vr/openxr_backend.hpp"
#endif
#endif
#include <cmath>
#include <cassert>
#include <array>
#include <algorithm>
#include <cstdlib>
#include <limits>
#include <unordered_map>
#include <vector>
const std::unordered_map<Mesh::BufferType, int> Mesh::ElementsPerVBO = {
	{Mesh::BufferType::Position, 3},
	{Mesh::BufferType::TexCoord, 2},
	{Mesh::BufferType::Color, 4},
};

framebuffer main_framebuffer;

Mesh framebuffer::mesh{
	{ // positions
		-1.f, -1.f,  0.f,
		 1.f, -1.f,  0.f,
		 1.f,  1.f,  0.f,
        -1.f, -1.f,  0.f,
         1.f,  1.f,  0.f,
		-1.f,  1.f,  0.f,
	},
	{ // texcoords
		0.f,  0.f,
		1.f,  0.f,
		1.f,  1.f,
        0.f,  0.f,
        1.f,  1.f,
		0.f,  1.f,
	},
	{ // colors
		1.f, 1.f, 1.f, 1.f,
		1.f, 1.f, 1.f, 1.f,
		1.f, 1.f, 1.f, 1.f,
        1.f, 1.f, 1.f, 1.f,
        1.f, 1.f, 1.f, 1.f,
		1.f, 1.f, 1.f, 1.f,
	}
};

Shader framebuffer::shader;
Shader framebuffer::hdrShader;
Shader voxelShader;
Shader voxelBrightShader;
Shader voxelDitheredShader;
Shader voxelBrightDitheredShader;
Shader worldShader;
Shader worldDitheredShader;
Shader worldDarkShader;
Shader skyShader;
Shader spriteShader;
Shader spriteDitheredShader;
Shader spriteBrightShader;
Shader spriteUIShader;
TempTexture* lightmapTexture[MAXPLAYERS + 1];
struct RendererVisibilityState
{
	std::vector<Uint32> visibleLayers;
	std::vector<Uint8> texturePixels;

	GLuint texture = 0;
	int width = 0;
	int height = 0;
	bool textureAllocated = false;
	bool visibilityDirty = true;
	bool visibilityAllLayers = false;
};

static bool rendererLayerIsVisible(
	const RendererVisibilityState* state,
	const map_t& map,
	int x,
	int y,
	int layer
)
{
	if ( x < 0
		|| y < 0
		|| x >= map.width
		|| y >= map.height )
	{
		// Preserve the original behavior for entities outside the map.
		return true;
	}

	if ( !state )
	{
		// Conservative fallback: do not hide entities if the layered
		// visibility map has not been generated.
		return true;
	}

	layer = std::max(0, std::min(layer, MAPLAYERS - 1));
	const size_t visibilityIndex =
		static_cast<size_t>(y)
			+ static_cast<size_t>(x) * map.height;
	const Uint32 layerBit = static_cast<Uint32>(1u) << layer;
	return (state->visibleLayers[visibilityIndex] & layerBit) != 0;
}

static std::unordered_map<
	const view_t*,
	RendererVisibilityState
> rendererVisibilityStates;

namespace
{
Image* getCachedDrawImage(const char* path, Image*& cachedImage,
	std::size_t& cachedGeneration)
{
	const std::size_t imageCacheGeneration = Image::cacheGeneration();
	if ( cachedGeneration != imageCacheGeneration || !cachedImage )
	{
		cachedImage = Image::get(path);
		cachedGeneration = Image::cacheGeneration();
	}
	return cachedImage;
}

Image* getCachedWhiteImage()
{
	static Image* whiteImage = nullptr;
	static std::size_t whiteImageGeneration = 0;
	return getCachedDrawImage(
		"images/system/white.png",
		whiteImage,
		whiteImageGeneration
	);
}

Image* getCachedFancyWindowImage()
{
	static Image* fancyWindowImage = nullptr;
	static std::size_t fancyWindowImageGeneration = 0;
	return getCachedDrawImage(
		"images/system/fancyWindow.png",
		fancyWindowImage,
		fancyWindowImageGeneration
	);
}

bool resetViewVisibilityBuffer(
	view_t& camera,
	const size_t tileCount
)
{
	std::free(camera.vismap);
	camera.vismap = nullptr;

	if ( tileCount > 0 )
	{
		camera.vismap = static_cast<bool*>(
			std::calloc(
				tileCount,
				sizeof(bool)
			)
		);
	}

	auto stateIterator =
		rendererVisibilityStates.find(
			&camera
		);

	if ( stateIterator
		!= rendererVisibilityStates.end() )
	{
		/*
		 * Keep the OpenGL texture object itself so this reset is safe and
		 * inexpensive during ordinary level travel. Mark its storage stale;
		 * bindRendererVisibilityMap() will upload the destination dimensions
		 * with glTexImage2D() on the next rendered frame.
		 */
		/*
		 * Keep a conservative all-visible CPU map until occlusionCulling()
		 * produces the first destination-frame result. Several draw helpers
		 * treat an existing cache entry as indexable immediately.
		 */
		stateIterator->second.visibleLayers.assign(
			tileCount,
			0xffffffffu
		);
		stateIterator->second.texturePixels.clear();
		stateIterator->second.width = 0;
		stateIterator->second.height = 0;
		stateIterator->second.textureAllocated = false;
		stateIterator->second.visibilityDirty = true;
		stateIterator->second.visibilityAllLayers = false;
	}

	return tileCount == 0 || camera.vismap != nullptr;
}
}

bool resetMapVisibilityState(
	const map_t& loadedMap
)
{
	if ( loadedMap.width == 0
		|| loadedMap.height == 0 )
	{
		return false;
	}

	const size_t width =
		static_cast<size_t>(loadedMap.width);

	const size_t height =
		static_cast<size_t>(loadedMap.height);

	if ( width
		> std::numeric_limits<size_t>::max()
			/ height )
	{
		printlog(
			"[Renderer] Refusing invalid visibility dimensions %u x %u.",
			loadedMap.width,
			loadedMap.height
		);
		return false;
	}

	const size_t tileCount =
		width * height;

	bool success =
		resetViewVisibilityBuffer(
			menucam,
			tileCount
		);

	for ( int player = 0;
		player < MAXPLAYERS;
		++player )
	{
		success =
			resetViewVisibilityBuffer(
				cameras[player],
				tileCount
			)
			&& success;
	}

#ifdef EDITOR
	success =
		resetViewVisibilityBuffer(
			camera,
			tileCount
		)
		&& success;
#endif

	if ( !success )
	{
		printlog(
			"[Renderer] Warning: unable to allocate every visibility buffer for %u x %u map.",
			loadedMap.width,
			loadedMap.height
		);
	}

	return success;
}

struct PreparedMapVisibilityState::Impl
{
	using VisibilityMap = decltype(rendererVisibilityStates);
	struct ViewEntry
	{
		view_t* view = nullptr;
		bool* expectedVismap = nullptr;
		bool* displacedVismap = nullptr;
		std::unique_ptr<bool, decltype(&std::free)> candidateVismap{ nullptr, &std::free };
		bool hadRendererState = false;
		bool cachePublished = false;
		bool bufferPublished = false;
		RendererVisibilityState candidateRendererState;
		VisibilityMap::node_type candidateRendererNode;
	};

	std::vector<ViewEntry> views;
	const Sint32* candidateTiles = nullptr;
	unsigned int candidateWidth = 0;
	unsigned int candidateHeight = 0;
	std::size_t tileCount = 0;
	bool prepared = false;

	~Impl()
	{
		detach();
	}

	void detach() noexcept
	{
		for (auto view = views.rbegin(); view != views.rend(); ++view)
		{
			if (view->cachePublished)
			{
				if (view->hadRendererState)
				{
				auto state = rendererVisibilityStates.find(view->view);
					if (state != rendererVisibilityStates.end())
					{
						std::swap(state->second, view->candidateRendererState);
					}
				}
				else
				{
					view->candidateRendererNode =
						rendererVisibilityStates.extract(view->view);
				}
				view->cachePublished = false;
			}
			if (view->bufferPublished)
			{
				bool* const candidateBuffer = view->view->vismap;
				view->view->vismap = view->displacedVismap;
				view->displacedVismap = nullptr;
				view->candidateVismap.reset(candidateBuffer);
				view->bufferPublished = false;
			}
		}
	}
};

PreparedMapVisibilityState::PreparedMapVisibilityState()
	: impl(new (std::nothrow) Impl)
{}

PreparedMapVisibilityState::~PreparedMapVisibilityState() = default;
PreparedMapVisibilityState::PreparedMapVisibilityState(
	PreparedMapVisibilityState&&) noexcept = default;
PreparedMapVisibilityState& PreparedMapVisibilityState::operator=(
	PreparedMapVisibilityState&&) noexcept = default;

bool PreparedMapVisibilityState::prepare(
	const map_t& candidate, std::string& error)
{
	error.clear();
	if (!impl)
	{
		error = "unable to allocate prepared visibility state";
		return false;
	}
	if (impl->prepared || std::any_of(impl->views.begin(), impl->views.end(),
		[](const Impl::ViewEntry& view) { return view.bufferPublished; }))
	{
		error = "visibility state is already prepared or published";
		return false;
	}
	impl->views.clear();
	impl->candidateTiles = nullptr;
	impl->candidateWidth = 0;
	impl->candidateHeight = 0;
	impl->tileCount = 0;
	impl->prepared = false;
	if (!candidate.tiles || candidate.width == 0 || candidate.height == 0
		|| candidate.width > 256 || candidate.height > 256)
	{
		error = "candidate visibility requires bounded map geometry";
		return false;
	}
	const std::size_t width = candidate.width;
	const std::size_t height = candidate.height;
	if (height > std::numeric_limits<std::size_t>::max() / width)
	{
		error = "candidate visibility dimensions overflow";
		return false;
	}
	const std::size_t tileCount = width * height;
	std::array<view_t*, MAXPLAYERS + 2> activeViews{};
	std::size_t viewCount = 0;
	activeViews[viewCount++] = &menucam;
	for (int player = 0; player < MAXPLAYERS; ++player)
	{
		activeViews[viewCount++] = &cameras[player];
	}
#ifdef EDITOR
	activeViews[viewCount++] = &camera;
#endif

	try
	{
		impl->views.reserve(viewCount);
		std::size_t missingRendererStates = 0;
		for (std::size_t index = 0; index < viewCount; ++index)
		{
			Impl::ViewEntry entry;
			entry.view = activeViews[index];
			entry.expectedVismap = entry.view->vismap;
			entry.candidateVismap.reset(static_cast<bool*>(
				std::calloc(tileCount, sizeof(bool))));
			if (!entry.candidateVismap)
			{
				error = "unable to allocate candidate view visibility buffer";
				return false;
			}
			auto existing = rendererVisibilityStates.find(entry.view);
			entry.hadRendererState = existing != rendererVisibilityStates.end();
			entry.candidateRendererState.visibleLayers.assign(
				tileCount, 0xffffffffu);
			entry.candidateRendererState.width = 0;
			entry.candidateRendererState.height = 0;
			entry.candidateRendererState.textureAllocated = false;
			entry.candidateRendererState.visibilityDirty = true;
			entry.candidateRendererState.visibilityAllLayers = false;
			if (entry.hadRendererState)
			{
				entry.candidateRendererState.texture = existing->second.texture;
			}
			else
			{
				Impl::VisibilityMap temporary;
				temporary.emplace(entry.view,
					std::move(entry.candidateRendererState));
				entry.candidateRendererNode = temporary.extract(entry.view);
				++missingRendererStates;
			}
			impl->views.push_back(std::move(entry));
		}
		// Ensure allocation-free insertion of prebuilt cache nodes during publish.
		rendererVisibilityStates.reserve(
			rendererVisibilityStates.size() + missingRendererStates);
	}
	catch (...)
	{
		impl->views.clear();
		error = "unable to stage candidate visibility buffers and renderer caches";
		return false;
	}
	impl->candidateTiles = candidate.tiles;
	impl->candidateWidth = candidate.width;
	impl->candidateHeight = candidate.height;
	impl->tileCount = tileCount;
	impl->prepared = true;
	return true;
}

bool PreparedMapVisibilityState::publish(
	const map_t& activeCandidate) noexcept
{
	if (!ready() || activeCandidate.tiles != impl->candidateTiles
		|| activeCandidate.width != impl->candidateWidth
		|| activeCandidate.height != impl->candidateHeight)
	{
		return false;
	}
	for (const Impl::ViewEntry& view : impl->views)
	{
		const bool cacheExists =
			rendererVisibilityStates.find(view.view) != rendererVisibilityStates.end();
		if (view.view->vismap != view.expectedVismap
			|| cacheExists != view.hadRendererState
			|| (!view.hadRendererState && view.candidateRendererNode.empty()))
		{
			return false;
		}
	}
	for (Impl::ViewEntry& view : impl->views)
	{
		view.displacedVismap = view.view->vismap;
		view.view->vismap = view.candidateVismap.release();
		view.bufferPublished = true;
		if (view.hadRendererState)
		{
			auto state = rendererVisibilityStates.find(view.view);
			std::swap(state->second, view.candidateRendererState);
		}
		else
		{
			auto inserted = rendererVisibilityStates.insert(
				std::move(view.candidateRendererNode));
			if (!inserted.inserted)
			{
				impl->detach();
				return false;
			}
			view.candidateRendererNode = std::move(inserted.node);
		}
		view.cachePublished = true;
	}
	return true;
}

void PreparedMapVisibilityState::detach() noexcept
{
    if (impl) impl->detach();
}

void PreparedMapVisibilityState::retireDisplaced() noexcept
{
	if (!impl || !impl->prepared
		|| !std::all_of(impl->views.begin(), impl->views.end(),
			[](const Impl::ViewEntry& view) {
				return view.bufferPublished && view.cachePublished;
			}))
	{
		return;
	}
	for (Impl::ViewEntry& view : impl->views)
	{
		std::free(view.displacedVismap);
		view.displacedVismap = nullptr;
		view.bufferPublished = false;
		view.cachePublished = false;
	}
	impl->prepared = false;
	impl->candidateTiles = nullptr;
	impl->candidateWidth = 0;
	impl->candidateHeight = 0;
	impl->tileCount = 0;
}

bool PreparedMapVisibilityState::ready() const noexcept
{
	return impl && impl->prepared && !impl->views.empty()
		&& impl->candidateTiles && impl->candidateWidth > 0
		&& impl->candidateHeight > 0 && impl->tileCount > 0;
}

PlayableFloorId getCameraPlayableFloor(const view_t* camera)
{
	if ( !camera )
	{
		return DEFAULT_PLAYABLE_FLOOR;
	}
#ifndef EDITOR
	if ( camera->renderPlayer >= 0
		&& camera->renderPlayer < MAXPLAYERS
		&& players[camera->renderPlayer]
		&& players[camera->renderPlayer]->entity )
	{
		return players[camera->renderPlayer]->entity->playableFloor;
	}
	for ( int player = 0; player < MAXPLAYERS; ++player )
	{
		if ( camera == &cameras[player]
			&& players[player]
			&& players[player]->entity )
		{
			return players[player]->entity->playableFloor;
		}
	}
#endif
	return DEFAULT_PLAYABLE_FLOOR;
}

real_t getCameraHudLocalZ(int player)
{
#ifndef EDITOR
	if ( player >= 0
		&& player < MAXPLAYERS
		&& players[player]
		&& players[player]->entity )
	{
		const Entity* playerEntity = players[player]->entity;
		const PlayableFloorId floor = playerEntity->playableFloor;
		if ( map.playableFloorUsesAuthoredLayerStack(floor) )
		{
			/*
			 * The authored-stack floor offset belongs to world-space camera
			 * placement. First-person/HUD entities are authored in camera-local
			 * coordinates and must continue to see the legacy local camera Z.
			 */
			return cameras[player].z
				- 2.0 * mapLayerWorldZ(playerEntity->structuralMapLayer());
		}
		return cameras[player].z;
	}
#endif
	return 0.0;
}

real_t getCameraAimLocalZ(int player)
{
#ifndef EDITOR
	if ( player >= 0
		&& player < MAXPLAYERS
		&& players[player]
		&& players[player]->entity )
	{
		const Entity* playerEntity = players[player]->entity;
		const real_t structuralCameraOffset =
			map.playableFloorUsesAuthoredLayerStack(playerEntity->playableFloor)
				? 2.0 * mapLayerWorldZ(playerEntity->structuralMapLayer())
				: 0.0;
		const real_t localCameraZ = cameras[player].z - structuralCameraOffset;
		// Legacy ground selection expresses the camera in local entity-Z units,
		// with the eye height interpolated toward the floor plane at z=4.5.
		return localCameraZ + (4.5 - localCameraZ) / 2.0;
	}
#endif
	return cameras[player].z + (4.5 - cameras[player].z) / 2.0;
}

static Shader gearShader;
static Shader lineShader;
static Mesh lineMesh = {
    {
        1.f, 1.f, 0.f, 1.f,
        1.f, 1.f, 0.f, 1.f,
    }, // positions
    {}, // texcoords
    {} // colors
};

static void buildVoxelShader(
    Shader& shader, const char* name, bool lightmap,
	const char* v, size_t size_v,
	const char* f, size_t size_f)
{
	shader.init(name);
	shader.compile(v, size_v, Shader::Type::Vertex);
	shader.compile(f, size_f, Shader::Type::Fragment);
	shader.bindAttribLocation("iPosition", 0);
	shader.bindAttribLocation("iColor", 1);
	shader.bindAttribLocation("iNormal", 2);
	shader.link();
    if (lightmap) {
        shader.bind();
        GL_CHECK_ERR(glUniform1i(shader.uniform("uLightmap"), 1));
    }
}

static void buildWorldShader(
    Shader& shader, const char* name, bool textures,
    const char* v, size_t size_v,
    const char* f, size_t size_f)
{
    shader.init(name);
    shader.compile(v, size_v, Shader::Type::Vertex);
    shader.compile(f, size_f, Shader::Type::Fragment);
    shader.bindAttribLocation("iPosition", 0);
    shader.bindAttribLocation("iTexCoord", 1);
    shader.bindAttribLocation("iColor", 2);
	shader.bindAttribLocation("iLightLayer", 3);
    shader.link();
    if (textures) {
        shader.bind();
        GL_CHECK_ERR(glUniform1i(shader.uniform("uTextures"), 2));
        GL_CHECK_ERR(glUniform1i(shader.uniform("uLightmap"), 1));
		GL_CHECK_ERR(glUniform1i(shader.uniform("uVisibilityMap"), 3));
    }
}

static void buildSpriteShader(
    Shader& shader, const char* name, bool lightmap,
    const char* v, size_t size_v,
    const char* f, size_t size_f)
{
    shader.init(name);
    shader.compile(v, size_v, Shader::Type::Vertex);
    shader.compile(f, size_f, Shader::Type::Fragment);
    shader.bindAttribLocation("iPosition", 0);
    shader.bindAttribLocation("iTexCoord", 1);
    shader.bindAttribLocation("iColor", 2);
    shader.link();
    shader.bind();
    GL_CHECK_ERR(glUniform1i(shader.uniform("uTexture"), 0));
    if (lightmap) {
        GL_CHECK_ERR(glUniform1i(shader.uniform("uLightmap"), 1));
    }
}

void createCommonDrawResources() {
	// framebuffer shader:

	framebuffer::mesh.init();

	static const char fb_vertex_glsl[] =
		"in vec3 iPosition;"
		"in vec2 iTexCoord;"
		"out vec2 TexCoord;"
		"void main() {"
		"gl_Position = vec4(iPosition, 1.0);"
		"TexCoord = iTexCoord;"
		"}";

	static const char fb_fragment_glsl[] =
		"in vec2 TexCoord;"
		"uniform sampler2D uTexture;"
		"uniform float uBrightness;"
		"out vec4 FragColor;"
		"void main() {"
		"vec4 color = texture(uTexture, TexCoord);"
		"FragColor = vec4(color.rgb * uBrightness, color.a);"
		"}";

	framebuffer::shader.init("framebuffer");
	framebuffer::shader.compile(fb_vertex_glsl, sizeof(fb_vertex_glsl), Shader::Type::Vertex);
	framebuffer::shader.compile(fb_fragment_glsl, sizeof(fb_fragment_glsl), Shader::Type::Fragment);
	framebuffer::shader.bindAttribLocation("iPosition", 0);
	framebuffer::shader.bindAttribLocation("iTexCoord", 1);
	framebuffer::shader.link();
	framebuffer::shader.bind();
	GL_CHECK_ERR(glUniform1i(framebuffer::shader.uniform("uTexture"), 0));

	static const char fb_hdr_fragment_glsl[] =
		"in vec2 TexCoord;"
		"uniform sampler2D uTexture;"
		"uniform vec4 uBrightness;"
		"uniform float uGamma;"
		"uniform float uExposure;"
		"out vec4 FragColor;"

		"void main() {"
		"vec4 color = texture(uTexture, TexCoord);"
		"vec3 mapped = color.rgb;"

		// reinhard tone-mapping
		"mapped = vec3(1.0) - exp(-mapped * uExposure);"

		// another kind of reinhard tone mapping (pick one)
		//"mapped = mapped * (uExposure / (1.0 + mapped / uExposure));"

		// luma-based reinhard tone mapping (does not use exposure)
		//"float luma = dot(mapped, vec3(0.2126, 0.7152, 0.0722));"
		//"float toneMappedLuma = luma / (1.0 + luma);"
		//"mapped = mapped * (toneMappedLuma / luma);"

		// additional tone-mapping examples
		//https://www.shadertoy.com/view/lslGzl

		// gamma correction
		"mapped = pow(mapped, vec3(1.0 / uGamma));"

		"FragColor = vec4(mapped, color.a) * uBrightness;"
		"}";

	framebuffer::hdrShader.init("hdr framebuffer");
	framebuffer::hdrShader.compile(fb_vertex_glsl, sizeof(fb_vertex_glsl), Shader::Type::Vertex);
	framebuffer::hdrShader.compile(fb_hdr_fragment_glsl, sizeof(fb_hdr_fragment_glsl), Shader::Type::Fragment);
	framebuffer::hdrShader.bindAttribLocation("iPosition", 0);
	framebuffer::hdrShader.bindAttribLocation("iTexCoord", 1);
	framebuffer::hdrShader.link();
	framebuffer::hdrShader.bind();
	GL_CHECK_ERR(glUniform1i(framebuffer::hdrShader.uniform("uTexture"), 0));

	// create lightmap textures
	for ( int c = 0; c < MAXPLAYERS + 1; ++c ) {
		lightmapTexture[c] = new TempTexture();
	}

	// voxel shader:

	static const char vox_vertex_glsl[] =
		"in vec3 iPosition;"
		"in vec3 iColor;"
		"in vec3 iNormal;"
		"uniform mat4 uProj;"
		"uniform mat4 uView;"
		"uniform mat4 uModel;"
		"out vec3 Color;"
		"out vec4 WorldPos;"
		"out vec3 Normal;"

		"void main() {"
		"WorldPos = uModel * vec4(iPosition, 1.0);"
		"gl_Position = uProj * uView * WorldPos;"
		"Color = iColor;"
		"Normal = (uModel * vec4(iNormal, 0.0)).xyz;"
		"}";

	static const char vox_fragment_glsl[] =
		"in vec3 Color;"
		"in vec3 Normal;"
		"in vec4 WorldPos;"
		"uniform mat4 uColorRemap;"
		"uniform vec4 uLightFactor;"
		"uniform vec4 uLightColor;"
		"uniform vec4 uColorAdd;"
		"uniform vec4 uCameraPos;"
		"uniform sampler2D uLightmap;"
		"uniform vec2 uMapDims;"
		"uniform float uLightLayer;"
		"uniform float uLightHeightOrigin;"
		"uniform float uFogDistance;"
		"uniform vec4 uFogColor;"
		"out vec4 FragColor;"

		"void main() {"
		"vec3 Remapped ="
		"    (uColorRemap[0].rgb * Color.r)+"
		"    (uColorRemap[1].rgb * Color.g)+"
		"    (uColorRemap[2].rgb * Color.b);"
// Sample neighboring lightmap slices at each voxel fragment's height relative
// to its entity origin. Tall/modded models no longer inherit one flat slice.
"float ContinuousLayer = clamp(uLightLayer + (WorldPos.y - uLightHeightOrigin) / 32.0, 0.0, 31.0);"
"float LowerLayer = floor(ContinuousLayer);"
"float UpperLayer = min(LowerLayer + 1.0, 31.0);"
"vec2 LightCoord;"
"LightCoord.x = WorldPos.x / (uMapDims.x * 32.0);"
"LightCoord.y = (WorldPos.z / 32.0 + LowerLayer * uMapDims.y)"
"/ (uMapDims.y * 32.0);"
"vec4 LowerLightmap = texture(uLightmap, LightCoord);"
"LightCoord.y = (WorldPos.z / 32.0 + UpperLayer * uMapDims.y)"
"/ (uMapDims.y * 32.0);"
"vec4 UpperLightmap = texture(uLightmap, LightCoord);"
"vec4 Lightmap = mix(LowerLightmap, UpperLightmap, fract(ContinuousLayer));"
"FragColor = vec4(Remapped, 1.0) * uLightFactor * (Lightmap + uLightColor) + uColorAdd;"

		"if (uFogDistance > 0.0) {"
		"float dist = length(uCameraPos.xyz - WorldPos.xyz);"
		"float lerp = (min(dist, uFogDistance) / uFogDistance) * uFogColor.a;"
		"vec3 mixed = mix(FragColor.rgb, uFogColor.rgb, lerp);"
		"FragColor = vec4(mixed, FragColor.a);"
		"}"
		"}";

	buildVoxelShader(voxelShader, "voxelShader", true,
		vox_vertex_glsl, sizeof(vox_vertex_glsl),
		vox_fragment_glsl, sizeof(vox_fragment_glsl));

	static const char vox_bright_fragment_glsl[] =
		"in vec3 Color;"
		"in vec3 Normal;"
		"in vec4 WorldPos;"
		"uniform mat4 uColorRemap;"
		"uniform vec4 uLightFactor;"
		"uniform vec4 uLightColor;"
		"uniform vec4 uColorAdd;"
		"uniform vec4 uCameraPos;"
		"uniform float uFogDistance;"
		"uniform vec4 uFogColor;"
		"out vec4 FragColor;"

		"void main() {"
		"vec3 Remapped ="
		"    (uColorRemap[0].rgb * Color.r)+"
		"    (uColorRemap[1].rgb * Color.g)+"
		"    (uColorRemap[2].rgb * Color.b);"
		"FragColor = vec4(Remapped, 1.0) * uLightFactor * uLightColor + uColorAdd;"

		"if (uFogDistance > 0.0) {"
		"float dist = length(uCameraPos.xyz - WorldPos.xyz);"
		"float lerp = (min(dist, uFogDistance) / uFogDistance) * uFogColor.a;"
		"vec3 mixed = mix(FragColor.rgb, uFogColor.rgb, lerp);"
		"FragColor = vec4(mixed, FragColor.a);"
		"}"
		"}";

	buildVoxelShader(voxelBrightShader, "voxelBrightShader", false,
		vox_vertex_glsl, sizeof(vox_vertex_glsl),
		vox_bright_fragment_glsl, sizeof(vox_bright_fragment_glsl));

	static const char vox_dithered_fragment_glsl[] =
		"in vec3 Color;"
		"in vec3 Normal;"
		"in vec4 WorldPos;"
		"uniform float uDitherAmount;"
		"uniform mat4 uColorRemap;"
		"uniform vec4 uLightFactor;"
		"uniform vec4 uLightColor;"
		"uniform vec4 uColorAdd;"
		"uniform vec4 uCameraPos;"
		"uniform sampler2D uLightmap;"
		"uniform vec2 uMapDims;"
		"uniform float uLightLayer;"
		"uniform float uLightHeightOrigin;"
		"uniform float uFogDistance;"
		"uniform vec4 uFogColor;"
		"out vec4 FragColor;"

		"void dither(ivec2 pos, float amount) {"
		"if (amount > 1.0) {"
		"int d = int(amount) - 1;"
		"if ((pos.x & d) == 0 && (pos.y & d) == 0) { discard; }"
		"} else if (amount == 1.0) {"
		"if (((pos.x + pos.y) & 1) == 0) { discard; }"
		"} else if (amount < 1.0) {"
		"int d = int(1.0 / amount) - 1;"
		"if ((pos.x & d) != 0 || (pos.y & d) != 0) { discard; }"
		"}"
		"}"

		"void main() {"
		"dither(ivec2(gl_FragCoord), uDitherAmount);"
		"vec3 Remapped ="
		"    (uColorRemap[0].rgb * Color.r)+"
		"    (uColorRemap[1].rgb * Color.g)+"
		"    (uColorRemap[2].rgb * Color.b);"
"float ContinuousLayer = clamp(uLightLayer + (WorldPos.y - uLightHeightOrigin) / 32.0, 0.0, 31.0);"
"float LowerLayer = floor(ContinuousLayer);"
"float UpperLayer = min(LowerLayer + 1.0, 31.0);"
"vec2 LightCoord;"
"LightCoord.x = WorldPos.x / (uMapDims.x * 32.0);"
"LightCoord.y = (WorldPos.z / 32.0 + LowerLayer * uMapDims.y)"
"/ (uMapDims.y * 32.0);"
"vec4 LowerLightmap = texture(uLightmap, LightCoord);"
"LightCoord.y = (WorldPos.z / 32.0 + UpperLayer * uMapDims.y)"
"/ (uMapDims.y * 32.0);"
"vec4 UpperLightmap = texture(uLightmap, LightCoord);"
"vec4 Lightmap = mix(LowerLightmap, UpperLightmap, fract(ContinuousLayer));"
"FragColor = vec4(Remapped, 1.0) * uLightFactor * (Lightmap + uLightColor) + uColorAdd;"

		"if (uFogDistance > 0.0) {"
		"float dist = length(uCameraPos.xyz - WorldPos.xyz);"
		"float lerp = (min(dist, uFogDistance) / uFogDistance) * uFogColor.a;"
		"vec3 mixed = mix(FragColor.rgb, uFogColor.rgb, lerp);"
		"FragColor = vec4(mixed, FragColor.a);"
		"}"
		"}";

	buildVoxelShader(voxelDitheredShader, "voxelDitheredShader", true,
		vox_vertex_glsl, sizeof(vox_vertex_glsl),
		vox_dithered_fragment_glsl, sizeof(vox_dithered_fragment_glsl));

	static const char vox_bright_dithered_fragment_glsl[] =
		"in vec3 Color;"
		"in vec3 Normal;"
		"in vec4 WorldPos;"
		"uniform float uDitherAmount;"
		"uniform mat4 uColorRemap;"
		"uniform vec4 uLightFactor;"
		"uniform vec4 uLightColor;"
		"uniform vec4 uColorAdd;"
		"uniform vec4 uCameraPos;"
		"uniform sampler2D uLightmap;"
		"uniform vec2 uMapDims;"
		"uniform float uFogDistance;"
		"uniform vec4 uFogColor;"
		"out vec4 FragColor;"

		"void dither(ivec2 pos, float amount) {"
		"if (amount > 1.0) {"
		"int d = int(amount) - 1;"
		"if ((pos.x & d) == 0 && (pos.y & d) == 0) { discard; }"
		"} else if (amount == 1.0) {"
		"if (((pos.x + pos.y) & 1) == 0) { discard; }"
		"} else if (amount < 1.0) {"
		"int d = int(1.0 / amount) - 1;"
		"if ((pos.x & d) != 0 || (pos.y & d) != 0) { discard; }"
		"}"
		"}"

		"void main() {"
		"dither(ivec2(gl_FragCoord), uDitherAmount);"
		"vec3 Remapped ="
		"    (uColorRemap[0].rgb * Color.r)+"
		"    (uColorRemap[1].rgb * Color.g)+"
		"    (uColorRemap[2].rgb * Color.b);"
		"FragColor = vec4(Remapped, 1.0) * uLightFactor * uLightColor + uColorAdd;"

		"if (uFogDistance > 0.0) {"
		"float dist = length(uCameraPos.xyz - WorldPos.xyz);"
		"float lerp = (min(dist, uFogDistance) / uFogDistance) * uFogColor.a;"
		"vec3 mixed = mix(FragColor.rgb, uFogColor.rgb, lerp);"
		"FragColor = vec4(mixed, FragColor.a);"
		"}"
		"}";

	buildVoxelShader(voxelBrightDitheredShader, "voxelBrightDitheredShader", true,
		vox_vertex_glsl, sizeof(vox_vertex_glsl),
		vox_bright_dithered_fragment_glsl, sizeof(vox_bright_dithered_fragment_glsl));

	// world shader:

	static const char world_vertex_glsl[] =
"in vec3 iPosition;"
"in vec2 iTexCoord;"
"in vec3 iColor;"
"in float iLightLayer;"
"uniform mat4 uProj;"
"uniform mat4 uView;"
"out vec2 TexCoord;"
"out vec3 Color;"
"out vec4 WorldPos;"
"flat out float LightLayer;"

		"void main() {"
		"WorldPos = vec4(iPosition, 1.0);"
		"gl_Position = uProj * uView * WorldPos;"
"TexCoord = iTexCoord;"
"Color = iColor;"
"LightLayer = iLightLayer;"
"}";

	static const char world_fragment_glsl[] =
"in vec2 TexCoord;"
"in vec3 Color;"
"in vec4 WorldPos;"
"flat in float LightLayer;"
		"uniform vec4 uLightFactor;"
		"uniform sampler2D uTextures;"
		"uniform sampler2D uLightmap;"
		"uniform sampler2D uVisibilityMap;"
		"uniform vec2 uMapDims;"
		"uniform vec4 uCameraPos;"
		"uniform float uFogDistance;"
		"uniform vec4 uFogColor;"
		"out vec4 FragColor;"

		"void main() {"
"float ClampedLayer = clamp(LightLayer, 0.0, 31.0);"
"float VisibilityTileX = clamp("
"floor(WorldPos.x / 32.0),"
"0.0,"
"uMapDims.x - 1.0"
");"

"float VisibilityTileY = clamp("
"floor(WorldPos.z / 32.0),"
"0.0,"
"uMapDims.y - 1.0"
");"

"float VisibilityLayer = floor("
"ClampedLayer + 0.5"
");"

"vec2 VisibilityCoord;"
"VisibilityCoord.x = ("
"VisibilityTileX + 0.5"
") / uMapDims.x;"

"VisibilityCoord.y = ("
"VisibilityTileY + 0.5"
"+ VisibilityLayer * uMapDims.y"
") / (uMapDims.y * 32.0);"

"float VisibilityValue = texture("
"uVisibilityMap,"
"VisibilityCoord"
").r;"

/*
 * A vertical wall face lies exactly on the boundary between two map columns.
 * floor(WorldPos / 32) therefore assigns the whole face to only one side,
 * which can be the hidden side of the wall. Sample the visibility column on
 * both sides of the boundary and keep the face when either side is visible.
 * Horizontal floors and ceilings keep their exact column visibility.
 */
"float VisibilityVerticalChange ="
"abs(dFdx(WorldPos.y))"
"+ abs(dFdy(WorldPos.y));"

"if (VisibilityVerticalChange > 0.0001) {"
"float VisibilityXChange ="
"abs(dFdx(WorldPos.x))"
"+ abs(dFdy(WorldPos.x));"
"float VisibilityZChange ="
"abs(dFdx(WorldPos.z))"
"+ abs(dFdy(WorldPos.z));"

"if (VisibilityXChange < VisibilityZChange) {"
"float VisibilityTileXMinus = clamp("
"floor((WorldPos.x - 0.25) / 32.0),"
"0.0,"
"uMapDims.x - 1.0"
");"
"float VisibilityTileXPlus = clamp("
"floor((WorldPos.x + 0.25) / 32.0),"
"0.0,"
"uMapDims.x - 1.0"
");"
"vec2 VisibilityCoordMinus = vec2("
"(VisibilityTileXMinus + 0.5) / uMapDims.x,"
"VisibilityCoord.y"
");"
"vec2 VisibilityCoordPlus = vec2("
"(VisibilityTileXPlus + 0.5) / uMapDims.x,"
"VisibilityCoord.y"
");"
"VisibilityValue = max("
"VisibilityValue,"
"max("
"texture(uVisibilityMap, VisibilityCoordMinus).r,"
"texture(uVisibilityMap, VisibilityCoordPlus).r"
")"
");"
"} else {"
"float VisibilityTileYMinus = clamp("
"floor((WorldPos.z - 0.25) / 32.0),"
"0.0,"
"uMapDims.y - 1.0"
");"
"float VisibilityTileYPlus = clamp("
"floor((WorldPos.z + 0.25) / 32.0),"
"0.0,"
"uMapDims.y - 1.0"
");"
"vec2 VisibilityCoordMinus = vec2("
"VisibilityCoord.x,"
"(VisibilityTileYMinus + 0.5"
"+ VisibilityLayer * uMapDims.y)"
"/ (uMapDims.y * 32.0)"
");"
"vec2 VisibilityCoordPlus = vec2("
"VisibilityCoord.x,"
"(VisibilityTileYPlus + 0.5"
"+ VisibilityLayer * uMapDims.y)"
"/ (uMapDims.y * 32.0)"
");"
"VisibilityValue = max("
"VisibilityValue,"
"max("
"texture(uVisibilityMap, VisibilityCoordMinus).r,"
"texture(uVisibilityMap, VisibilityCoordPlus).r"
")"
");"
"}"
"}"

"if (VisibilityValue < 0.5) {"
"discard;"
"}"
// Horizontal surfaces keep their exact structural layer.
// Vertical walls interpolate between the layer below and this layer.
"float VerticalChange ="
"abs(dFdx(WorldPos.y))"
"+ abs(dFdy(WorldPos.y));"

"float IsVerticalWall ="
"step(0.0001, VerticalChange);"

"float WallLayer = clamp("
"(WorldPos.y + 16.0) / 32.0,"
"max(ClampedLayer - 1.0, 0.0),"
"ClampedLayer"
");"

"float ContinuousLayer = mix("
"ClampedLayer,"
"WallLayer,"
"IsVerticalWall"
");"
"float BaseLayer = floor(ContinuousLayer);"

"vec2 LightCoord;"
"LightCoord.x ="
"WorldPos.x / (uMapDims.x * 32.0);"

"vec4 Lightmap = vec4(0.0);"

"for (int LayerOffset = -5;"
"LayerOffset <= 5;"
"++LayerOffset)"
"{"

"float SampleLayer = clamp("
"BaseLayer + float(LayerOffset),"
"0.0,"
"31.0"
");"

"LightCoord.y = ("
"WorldPos.z / 32.0"
"+ SampleLayer * uMapDims.y"
") / (uMapDims.y * 32.0);"

"float LayerDistance ="
"abs(ContinuousLayer - SampleLayer);"

"float LayerWeight = exp("
"-0.125 * LayerDistance * LayerDistance"
");"

"Lightmap = max("
"Lightmap,"
"texture(uLightmap, LightCoord)"
"* LayerWeight"
");"
"}"

		"FragColor = texture(uTextures, TexCoord) * vec4(Color, 1.f) * uLightFactor * Lightmap;"

		"if (uFogDistance > 0.0) {"
		"float dist = length(uCameraPos.xyz - WorldPos.xyz);"
		"float lerp = (min(dist, uFogDistance) / uFogDistance) * uFogColor.a;"
		"vec3 mixed = mix(FragColor.rgb, uFogColor.rgb, lerp);"
		"FragColor = vec4(mixed, FragColor.a);"
		"}"
		"}";

	buildWorldShader(worldShader, "worldShader", true,
		world_vertex_glsl, sizeof(world_vertex_glsl),
		world_fragment_glsl, sizeof(world_fragment_glsl));

	static const char world_dithered_fragment_glsl[] =
		"in vec2 TexCoord;"
		"in vec3 Color;"
		"in vec4 WorldPos;"
		"flat in float LightLayer;"
		"uniform float uDitherAmount;"
		"uniform vec4 uLightFactor;"
		"uniform sampler2D uTextures;"
		"uniform sampler2D uLightmap;"
		"uniform sampler2D uVisibilityMap;"
		"uniform vec2 uMapDims;"
		"uniform vec4 uCameraPos;"
		"uniform float uFogDistance;"
		"uniform vec4 uFogColor;"
		"out vec4 FragColor;"

		"void dither(ivec2 pos, float amount) {"
		"if (amount > 1.0) {"
		"int d = int(amount) - 1;"
		"if ((pos.x & d) == 0 && (pos.y & d) == 0) { discard; }"
		"} else if (amount == 1.0) {"
		"if (((pos.x + pos.y) & 1) == 0) { discard; }"
		"} else if (amount < 1.0) {"
		"int d = int(1.0 / amount) - 1;"
		"if ((pos.x & d) != 0 || (pos.y & d) != 0) { discard; }"
		"}"
		"}"

		"void main() {"
		"dither(ivec2(gl_FragCoord), uDitherAmount);"
"float ClampedLayer = clamp(LightLayer, 0.0, 31.0);"
"float VisibilityTileX = clamp("
"floor(WorldPos.x / 32.0),"
"0.0,"
"uMapDims.x - 1.0"
");"

"float VisibilityTileY = clamp("
"floor(WorldPos.z / 32.0),"
"0.0,"
"uMapDims.y - 1.0"
");"

"float VisibilityLayer = floor("
"ClampedLayer + 0.5"
");"

"vec2 VisibilityCoord;"
"VisibilityCoord.x = ("
"VisibilityTileX + 0.5"
") / uMapDims.x;"

"VisibilityCoord.y = ("
"VisibilityTileY + 0.5"
"+ VisibilityLayer * uMapDims.y"
") / (uMapDims.y * 32.0);"

"float VisibilityValue = texture("
"uVisibilityMap,"
"VisibilityCoord"
").r;"

/*
 * A vertical wall face lies exactly on the boundary between two map columns.
 * floor(WorldPos / 32) therefore assigns the whole face to only one side,
 * which can be the hidden side of the wall. Sample the visibility column on
 * both sides of the boundary and keep the face when either side is visible.
 * Horizontal floors and ceilings keep their exact column visibility.
 */
"float VisibilityVerticalChange ="
"abs(dFdx(WorldPos.y))"
"+ abs(dFdy(WorldPos.y));"

"if (VisibilityVerticalChange > 0.0001) {"
"float VisibilityXChange ="
"abs(dFdx(WorldPos.x))"
"+ abs(dFdy(WorldPos.x));"
"float VisibilityZChange ="
"abs(dFdx(WorldPos.z))"
"+ abs(dFdy(WorldPos.z));"

"if (VisibilityXChange < VisibilityZChange) {"
"float VisibilityTileXMinus = clamp("
"floor((WorldPos.x - 0.25) / 32.0),"
"0.0,"
"uMapDims.x - 1.0"
");"
"float VisibilityTileXPlus = clamp("
"floor((WorldPos.x + 0.25) / 32.0),"
"0.0,"
"uMapDims.x - 1.0"
");"
"vec2 VisibilityCoordMinus = vec2("
"(VisibilityTileXMinus + 0.5) / uMapDims.x,"
"VisibilityCoord.y"
");"
"vec2 VisibilityCoordPlus = vec2("
"(VisibilityTileXPlus + 0.5) / uMapDims.x,"
"VisibilityCoord.y"
");"
"VisibilityValue = max("
"VisibilityValue,"
"max("
"texture(uVisibilityMap, VisibilityCoordMinus).r,"
"texture(uVisibilityMap, VisibilityCoordPlus).r"
")"
");"
"} else {"
"float VisibilityTileYMinus = clamp("
"floor((WorldPos.z - 0.25) / 32.0),"
"0.0,"
"uMapDims.y - 1.0"
");"
"float VisibilityTileYPlus = clamp("
"floor((WorldPos.z + 0.25) / 32.0),"
"0.0,"
"uMapDims.y - 1.0"
");"
"vec2 VisibilityCoordMinus = vec2("
"VisibilityCoord.x,"
"(VisibilityTileYMinus + 0.5"
"+ VisibilityLayer * uMapDims.y)"
"/ (uMapDims.y * 32.0)"
");"
"vec2 VisibilityCoordPlus = vec2("
"VisibilityCoord.x,"
"(VisibilityTileYPlus + 0.5"
"+ VisibilityLayer * uMapDims.y)"
"/ (uMapDims.y * 32.0)"
");"
"VisibilityValue = max("
"VisibilityValue,"
"max("
"texture(uVisibilityMap, VisibilityCoordMinus).r,"
"texture(uVisibilityMap, VisibilityCoordPlus).r"
")"
");"
"}"
"}"

"if (VisibilityValue < 0.5) {"
"discard;"
"}"
// Horizontal surfaces keep their exact structural layer.
// Vertical walls interpolate between the layer below and this layer.
"float VerticalChange ="
"abs(dFdx(WorldPos.y))"
"+ abs(dFdy(WorldPos.y));"

"float IsVerticalWall ="
"step(0.0001, VerticalChange);"

"float WallLayer = clamp("
"(WorldPos.y + 16.0) / 32.0,"
"max(ClampedLayer - 1.0, 0.0),"
"ClampedLayer"
");"

"float ContinuousLayer = mix("
"ClampedLayer,"
"WallLayer,"
"IsVerticalWall"
");"
"float BaseLayer = floor(ContinuousLayer);"

"vec2 LightCoord;"
"LightCoord.x ="
"WorldPos.x / (uMapDims.x * 32.0);"

"vec4 Lightmap = vec4(0.0);"

"for (int LayerOffset = -5;"
"LayerOffset <= 5;"
"++LayerOffset)"
"{"

"float SampleLayer = clamp("
"BaseLayer + float(LayerOffset),"
"0.0,"
"31.0"
");"

"LightCoord.y = ("
"WorldPos.z / 32.0"
"+ SampleLayer * uMapDims.y"
") / (uMapDims.y * 32.0);"

"float LayerDistance ="
"abs(ContinuousLayer - SampleLayer);"

"float LayerWeight = exp("
"-0.125 * LayerDistance * LayerDistance"
");"

"Lightmap = max("
"Lightmap,"
"texture(uLightmap, LightCoord)"
"* LayerWeight"
");"
"}"
		"FragColor = texture(uTextures, TexCoord) * vec4(Color, 1.f) * uLightFactor * Lightmap;"

		"if (uFogDistance > 0.0) {"
		"float dist = length(uCameraPos.xyz - WorldPos.xyz);"
		"float lerp = (min(dist, uFogDistance) / uFogDistance) * uFogColor.a;"
		"vec3 mixed = mix(FragColor.rgb, uFogColor.rgb, lerp);"
		"FragColor = vec4(mixed, FragColor.a);"
		"}"
		"}";

	buildWorldShader(worldDitheredShader, "worldDitheredShader", true,
		world_vertex_glsl, sizeof(world_vertex_glsl),
		world_dithered_fragment_glsl, sizeof(world_dithered_fragment_glsl));

	static const char world_dark_fragment_glsl[] =
		"in vec2 TexCoord;"
		"in vec3 Color;"
		"in vec4 WorldPos;"
		"out vec4 FragColor;"
		"void main() {"
		"FragColor = vec4(0.0, 0.0, 0.0, 1.0);"
		"}";

	buildWorldShader(worldDarkShader, "worldDarkShader", false,
		world_vertex_glsl, sizeof(world_vertex_glsl),
		world_dark_fragment_glsl, sizeof(world_dark_fragment_glsl));

	// sky shader:

	static const char sky_vertex_glsl[] =
		"in vec3 iPosition;"
		"in vec2 iTexCoord;"
		"in vec4 iColor;"
		"uniform mat4 uProj;"
		"uniform mat4 uView;"
		"uniform vec2 uScroll;"
		"out vec2 TexCoord;"
		"out vec2 Scroll;"
		"out vec4 Color;"

        "void main() {"
        "mat4 View = uView;"
        "View[3] = vec4(0.f, 0.f, 0.f, 1.f);"
        "gl_Position = uProj * View * vec4(iPosition, 1.0);"
        "TexCoord = iTexCoord;"
        "Color = iColor;"
        "Scroll = (Color.a > 0.75) ? uScroll.xx : uScroll.yy;"
        "}";
    
    static const char sky_fragment_glsl[] =
        "in vec2 TexCoord;"
        "in vec2 Scroll;"
        "in vec4 Color;"
        "uniform vec4 uLightFactor;"
        "uniform sampler2D uTexture;"
        "out vec4 FragColor;"
        "void main() {"
        "FragColor = texture(uTexture, TexCoord + Scroll) * Color * uLightFactor;"
        "}";
    
    skyShader.init("skyShader");
    skyShader.compile(sky_vertex_glsl, sizeof(sky_vertex_glsl), Shader::Type::Vertex);
    skyShader.compile(sky_fragment_glsl, sizeof(sky_fragment_glsl), Shader::Type::Fragment);
    skyShader.bindAttribLocation("iPosition", 0);
    skyShader.bindAttribLocation("iTexCoord", 1);
    skyShader.bindAttribLocation("iColor", 2);
    skyShader.link();
    skyShader.bind();
    GL_CHECK_ERR(glUniform1i(skyShader.uniform("uTexture"), 0));
    
    skyMesh.init();
    
    // sprite shader:
    
    static const char sprite_vertex_glsl[] =
        "in vec3 iPosition;"
        "in vec2 iTexCoord;"
        "uniform mat4 uProj;"
        "uniform mat4 uView;"
        "uniform mat4 uModel;"
        "out vec4 WorldPos;"
        "out vec2 TexCoord;"
    
        "void main() {"
        "WorldPos = uModel * vec4(iPosition, 1.0);"
        "TexCoord = iTexCoord;"
        "gl_Position = uProj * uView * WorldPos;"
        "}";

    static const char sprite_fragment_glsl[] =
        "in vec4 WorldPos;"
        "in vec2 TexCoord;"
        "uniform vec4 uLightFactor;"
        "uniform vec4 uLightColor;"
        "uniform vec4 uColorAdd;"
        "uniform vec4 uCameraPos;"
        "uniform sampler2D uTexture;"
        "uniform sampler2D uLightmap;"
        "uniform vec2 uMapDims;"
        "uniform float uLightLayer;"
        "uniform float uFogDistance;"
        "uniform vec4 uFogColor;"
        "out vec4 FragColor;"
    
        "void main() {"
        "vec4 Texture = texture(uTexture, TexCoord);"
"vec2 LightCoord;"
"LightCoord.x = WorldPos.x / (uMapDims.x * 32.0);"
"LightCoord.y = (WorldPos.z / 32.0 + uLightLayer * uMapDims.y)"
"/ (uMapDims.y * 32.0);"
		"vec4 Lightmap = texture(uLightmap, LightCoord);"
        "FragColor = Texture * uLightFactor * (Lightmap + uLightColor) + uColorAdd;"
        "if (FragColor.a <= 0) discard;"
        
        "if (uFogDistance > 0.0) {"
        "float dist = length(uCameraPos.xyz - WorldPos.xyz);"
        "float lerp = (min(dist, uFogDistance) / uFogDistance) * uFogColor.a;"
        "vec3 mixed = mix(FragColor.rgb, uFogColor.rgb, lerp);"
        "FragColor = vec4(mixed, FragColor.a);"
        "}"
        "}";

    buildSpriteShader(spriteShader, "spriteShader", true,
        sprite_vertex_glsl, sizeof(sprite_vertex_glsl),
        sprite_fragment_glsl, sizeof(sprite_fragment_glsl));
    
    static const char sprite_dithered_fragment_glsl[] =
        "in vec4 WorldPos;"
        "in vec2 TexCoord;"
        "uniform float uDitherAmount;"
        "uniform vec4 uLightFactor;"
        "uniform vec4 uLightColor;"
        "uniform vec4 uColorAdd;"
        "uniform vec4 uCameraPos;"
        "uniform sampler2D uTexture;"
        "uniform sampler2D uLightmap;"
        "uniform vec2 uMapDims;"
        "uniform float uLightLayer;"
        "uniform float uFogDistance;"
        "uniform vec4 uFogColor;"
        "out vec4 FragColor;"
    
        "void dither(ivec2 pos, float amount) {"
        "if (amount > 1.0) {"
        "int d = int(amount) - 1;"
        "if ((pos.x & d) == 0 && (pos.y & d) == 0) { discard; }"
        "} else if (amount == 1.0) {"
        "if (((pos.x + pos.y) & 1) == 0) { discard; }"
        "} else if (amount < 1.0) {"
        "int d = int(1.0 / amount) - 1;"
        "if ((pos.x & d) != 0 || (pos.y & d) != 0) { discard; }"
        "}"
        "}"

        "void main() {"
        "dither(ivec2(gl_FragCoord), uDitherAmount);"
        "vec4 Texture = texture(uTexture, TexCoord);"
"vec2 LightCoord;"
"LightCoord.x = WorldPos.x / (uMapDims.x * 32.0);"
"LightCoord.y = (WorldPos.z / 32.0 + uLightLayer * uMapDims.y)"
"/ (uMapDims.y * 32.0);"
"vec4 Lightmap = texture(uLightmap, LightCoord);"
        "FragColor = Texture * uLightFactor * (Lightmap + uLightColor) + uColorAdd;"
        "if (FragColor.a <= 0) discard;"
        
        "if (uFogDistance > 0.0) {"
        "float dist = length(uCameraPos.xyz - WorldPos.xyz);"
        "float lerp = (min(dist, uFogDistance) / uFogDistance) * uFogColor.a;"
        "vec3 mixed = mix(FragColor.rgb, uFogColor.rgb, lerp);"
        "FragColor = vec4(mixed, FragColor.a);"
        "}"
        "}";

    buildSpriteShader(spriteDitheredShader, "spriteDitheredShader", true,
        sprite_vertex_glsl, sizeof(sprite_vertex_glsl),
        sprite_dithered_fragment_glsl, sizeof(sprite_dithered_fragment_glsl));

    static const char sprite_bright_fragment_glsl[] =
        "in vec4 WorldPos;"
        "in vec2 TexCoord;"
        "uniform vec4 uLightFactor;"
        "uniform vec4 uLightColor;"
        "uniform vec4 uColorAdd;"
        "uniform vec4 uCameraPos;"
        "uniform sampler2D uTexture;"
        "uniform float uFogDistance;"
        "uniform vec4 uFogColor;"
        "out vec4 FragColor;"
    
        "void main() {"
        "vec4 Texture = texture(uTexture, TexCoord);"
        "FragColor = Texture * uLightFactor * uLightColor + uColorAdd;"
        "if (FragColor.a <= 0) discard;"
        
        "if (uFogDistance > 0.0) {"
        "float dist = length(uCameraPos.xyz - WorldPos.xyz);"
        "float lerp = (min(dist, uFogDistance) / uFogDistance) * uFogColor.a;"
        "vec3 mixed = mix(FragColor.rgb, uFogColor.rgb, lerp);"
        "FragColor = vec4(mixed, FragColor.a);"
        "}"
        "}";

    buildSpriteShader(spriteBrightShader, "spriteBrightShader", false,
        sprite_vertex_glsl, sizeof(sprite_vertex_glsl),
        sprite_bright_fragment_glsl, sizeof(sprite_bright_fragment_glsl));

    buildSpriteShader(spriteUIShader, "spriteUIShader", false,
        sprite_vertex_glsl, sizeof(sprite_vertex_glsl),
        sprite_bright_fragment_glsl, sizeof(sprite_bright_fragment_glsl));
    
    spriteMesh.init();
    
    // 2d lines
    lineMesh.init();
}

void destroyCommonDrawResources() {
	framebuffer::mesh.destroy();
	framebuffer::shader.destroy();
    framebuffer::hdrShader.destroy();
    voxelShader.destroy();
    voxelBrightShader.destroy();
	voxelDitheredShader.destroy();
	voxelBrightDitheredShader.destroy();
    worldShader.destroy();
    worldDitheredShader.destroy();
    worldDarkShader.destroy();
    skyShader.destroy();
    skyMesh.destroy();
    spriteShader.destroy();
    spriteDitheredShader.destroy();
    spriteBrightShader.destroy();
    spriteUIShader.destroy();
    spriteMesh.destroy();
    lineShader.destroy();
    lineMesh.destroy();
    gearShader.destroy();
#ifndef EDITOR
	cleanupMinimapTextures();
#endif
    clearChunks();
    for (int c = 0; c < MAXPLAYERS + 1; ++c) {
        delete lightmapTexture[c];
    }
}

void Mesh::init() {
	if (isInitialized()) {
		return;
	}
    
    // NOTE: OpenGL 2.1 does not support vertex array functions
#ifdef VERTEX_ARRAYS_ENABLED
    GL_CHECK_ERR(glGenVertexArrays(1, &vao));
    GL_CHECK_ERR(glBindVertexArray(vao));
#endif

	// data buffers
    numVertices = 0;
    GL_CHECK_ERR(glGenBuffers((GLsizei)BufferType::Max, vbo));
	for (unsigned int c = 0; c < (unsigned int)BufferType::Max; ++c) {
        if (data[c].size()) {
            const auto& find = ElementsPerVBO.find((BufferType)c);
            assert(find != ElementsPerVBO.end());
            numVertices = std::max(numVertices, (unsigned int)data[c].size() / find->second);
            GL_CHECK_ERR(glBindBuffer(GL_ARRAY_BUFFER, vbo[c]));
            GL_CHECK_ERR(glBufferData(GL_ARRAY_BUFFER, data[c].size() * sizeof(float), data[c].data(), GL_STATIC_DRAW));
#ifdef VERTEX_ARRAYS_ENABLED
            GL_CHECK_ERR(glVertexAttribPointer(c, find->second, GL_FLOAT, GL_FALSE, 0, nullptr));
            GL_CHECK_ERR(glEnableVertexAttribArray(c));
#endif
        }
	}
#ifndef VERTEX_ARRAYS_ENABLED
    GL_CHECK_ERR(glBindBuffer(GL_ARRAY_BUFFER, 0));
#endif

	printlog("initialized mesh with %llu vertices", numVertices);
}

void Mesh::destroy() {
    if (vao) {
        GL_CHECK_ERR(glDeleteVertexArrays(1, &vao));
        vao = 0;
    }
	for (int c = 0; c < (int)BufferType::Max; ++c) {
		if (vbo[c]) {
            GL_CHECK_ERR(glDeleteBuffers(1, &vbo[c]));
			vbo[c] = 0;
		}
	}
}

void Mesh::draw(GLenum type, int numVertices) const {
    // NOTE: OpenGL 2.1 does not support vertex arrays!
#ifdef VERTEX_ARRAYS_ENABLED
	GL_CHECK_ERR(glBindVertexArray(vao));
#endif
    
    if (numVertices == 0) {
        numVertices = this->numVertices;
    }
    
    // bind buffers
#ifndef VERTEX_ARRAYS_ENABLED
    for (unsigned int c = 0; c < (unsigned int)BufferType::Max; ++c) {
        if (data[c].size()) {
            const auto& find = ElementsPerVBO.find((BufferType)c);
            assert(find != ElementsPerVBO.end());
            GL_CHECK_ERR(glBindBuffer(GL_ARRAY_BUFFER, vbo[c]));
            GL_CHECK_ERR(glVertexAttribPointer(c, find->second, GL_FLOAT, GL_FALSE, 0, nullptr));
            GL_CHECK_ERR(glEnableVertexAttribArray(c));
        }
    }
#endif
    
    // draw elements
    if (numVertices) {
        GL_CHECK_ERR(glDrawArrays(type, 0, numVertices));
    }
    
    // disable buffers
#ifndef VERTEX_ARRAYS_ENABLED
    for (unsigned int c = 0; c < (unsigned int)BufferType::Max; ++c) {
        if (data[c].size()) {
            GL_CHECK_ERR(glDisableVertexAttribArray(c));
        }
    }
    GL_CHECK_ERR(glBindBuffer(GL_ARRAY_BUFFER, 0));
#endif
}

void framebuffer::init(unsigned int _xsize, unsigned int _ysize, GLint minFilter, GLint magFilter) {
    if (fbo) {
        if (xsize == _xsize && ysize == _ysize) {
            return;
        }
        destroy();
    }
	xsize = _xsize;
	ysize = _ysize;
    
    GL_CHECK_ERR(glGenTextures(1, &fbo_color));
    GL_CHECK_ERR(glBindTexture(GL_TEXTURE_2D, fbo_color));
    GL_CHECK_ERR(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE));
    GL_CHECK_ERR(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE));
    GL_CHECK_ERR(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magFilter));
    GL_CHECK_ERR(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minFilter));
	GL_CHECK_ERR(glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, xsize, ysize, 0, GL_RGBA, GL_HALF_FLOAT, nullptr));
    GL_CHECK_ERR(glBindTexture(GL_TEXTURE_2D, 0));

    GL_CHECK_ERR(glGenTextures(1, &fbo_depth));
    GL_CHECK_ERR(glBindTexture(GL_TEXTURE_2D, fbo_depth));
    GL_CHECK_ERR(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE));
    GL_CHECK_ERR(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE));
    GL_CHECK_ERR(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magFilter));
    GL_CHECK_ERR(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minFilter));
    GL_CHECK_ERR(glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH32F_STENCIL8,
        xsize, ysize, 0, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV, nullptr));
    GL_CHECK_ERR(glBindTexture(GL_TEXTURE_2D, 0));
    
    GL_CHECK_ERR(glGenFramebuffers(1, &fbo));
    GL_CHECK_ERR(glBindFramebuffer(GL_FRAMEBUFFER, fbo));
    GL_CHECK_ERR(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fbo_color, 0));
    GL_CHECK_ERR(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, fbo_depth, 0));
    static const GLenum attachments[] = {GL_COLOR_ATTACHMENT0};
    GL_CHECK_ERR(glDrawBuffers(sizeof(attachments) / sizeof(GLenum), attachments));
    GL_CHECK_ERR(glReadBuffer(GL_COLOR_ATTACHMENT0));

    GL_CHECK_ERR(glBindFramebuffer(GL_FRAMEBUFFER, 0));
}

GLhalf* framebuffer::lock() {
    if (!fbo || mapped) {
        return nullptr;
    }
    
    // map data from the current pixel buffer
    if (pbos[pboindex]) {
		GL_CHECK_ERR(glBindBuffer(GL_PIXEL_PACK_BUFFER, pbos[pboindex]));
		auto result = GL_CHECK_ERR_RET(glMapBuffer(GL_PIXEL_PACK_BUFFER, GL_READ_ONLY));
		if (result) {
			mapped = true;
		}
		return (GLhalf*)result;
	} else {
		return nullptr;
	}
}

void framebuffer::unlock() {
    if (!fbo) {
        return;
    }
    
    // unmap pixel pack buffer
	if (mapped) {
		GL_CHECK_ERR(glUnmapBuffer(GL_PIXEL_PACK_BUFFER));
		mapped = false;
	}
    
    // select next pbo
    pboindex = (pboindex + 1) % NUM_PBOS;
    
    // start filling a new pixel buffer
    if (pbos[pboindex] == 0) {
        GL_CHECK_ERR(glGenBuffers(1, &pbos[pboindex]));
        GL_CHECK_ERR(glBindBuffer(GL_PIXEL_PACK_BUFFER, pbos[pboindex]));
        GL_CHECK_ERR(glBufferData(GL_PIXEL_PACK_BUFFER, xsize * ysize * 4 * sizeof(GLhalf), nullptr, GL_STREAM_READ));
    }
    GL_CHECK_ERR(glBindBuffer(GL_PIXEL_PACK_BUFFER, pbos[pboindex]));
    GL_CHECK_ERR(glReadPixels(0, 0, xsize, ysize, GL_RGBA, GL_HALF_FLOAT, nullptr));
    GL_CHECK_ERR(glBindBuffer(GL_PIXEL_PACK_BUFFER, 0));
}

void framebuffer::destroy() {
	if (mapped) {
		GL_CHECK_ERR(glUnmapBuffer(GL_PIXEL_PACK_BUFFER));
		mapped = false;
	}
    if (fbo) {
        GL_CHECK_ERR(glDeleteFramebuffers(1, &fbo));
        fbo = 0;
    }
    if (fbo_color) {
        GL_CHECK_ERR(glDeleteTextures(1, &fbo_color));
        fbo_color = 0;
    }
    if (fbo_depth) {
        GL_CHECK_ERR(glDeleteTextures(1, &fbo_depth));
        fbo_depth = 0;
    }
    for (int c = 0; c < NUM_PBOS; ++c) {
        if (pbos[c]) {
            GL_CHECK_ERR(glDeleteBuffers(1, &pbos[c]));
            pbos[c] = 0;
        }
    }
}

static std::vector<framebuffer*> fbStack;

void framebuffer::bindForWriting() {
    if (fbo) {
        GL_CHECK_ERR(glBindFramebuffer(GL_FRAMEBUFFER, fbo));
        GL_CHECK_ERR(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fbo_color, 0));
        GL_CHECK_ERR(glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, fbo_depth, 0));
        GL_CHECK_ERR(glViewport(0, 0, xsize, ysize));
        fbStack.push_back(this);
    }
}

void framebuffer::bindForReading() const {
    GL_CHECK_ERR(glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo));
    GL_CHECK_ERR(glBindTexture(GL_TEXTURE_2D, fbo_color));
}

void framebuffer::draw(float brightness) {
	shader.bind();
    GL_CHECK_ERR(glUniform1f(shader.uniform("uBrightness"), brightness));
	mesh.draw();
}

void framebuffer::hdrDraw(const Vector4& brightness, float gamma, float exposure) {
    hdrShader.bind();
    GL_CHECK_ERR(glUniform4fv(hdrShader.uniform("uBrightness"), 1, (float*)&brightness));
    GL_CHECK_ERR(glUniform1f(hdrShader.uniform("uGamma"), gamma));
    GL_CHECK_ERR(glUniform1f(hdrShader.uniform("uExposure"), exposure));
    mesh.draw();
}

void framebuffer::unbindForWriting() {
    if (!fbStack.empty()) {
        fbStack.pop_back();
    }
    if (fbStack.empty()) {
        GL_CHECK_ERR(glBindFramebuffer(GL_FRAMEBUFFER, 0));
        GL_CHECK_ERR(glViewport(0, 0, xres, yres));
    } else {
        auto fb = fbStack.back();
        fbStack.pop_back();
        fb->bindForWriting();
    }
}

void framebuffer::unbindForReading() {
    GL_CHECK_ERR(glBindFramebuffer(GL_READ_FRAMEBUFFER, 0));
    GL_CHECK_ERR(glBindTexture(GL_TEXTURE_2D, 0));
}

void framebuffer::unbindAll() {
    unbindForWriting();
    unbindForReading();
}

/*-------------------------------------------------------------------------------

	getPixel

	gets the value of a pixel at the given x,y location in the given
	SDL_Surface

-------------------------------------------------------------------------------*/

Uint32 getPixel(SDL_Surface* surface, int x, int y)
{
	int bpp = surface->format->BytesPerPixel;
	// Here p is the address to the pixel we want to retrieve
	Uint8* p = (Uint8*)surface->pixels + y * surface->pitch + x * bpp;

	switch (bpp)
	{
		case 1:
			return *p;
			break;

		case 2:
			return *(Uint16*)p;
			break;

		case 3:
			if (SDL_BYTEORDER == SDL_BIG_ENDIAN)
			{
				return p[0] << 16 | p[1] << 8 | p[2];
			}
			else
			{
				return p[0] | p[1] << 8 | p[2] << 16;
			}
			break;

		case 4:
			return *(Uint32*)p;
			break;

		default:
			return 0;	   /* shouldn't happen, but avoids warnings */
	}
}

/*-------------------------------------------------------------------------------

	putPixel

	sets the value of a pixel at the given x,y location in the given
	SDL_Surface

-------------------------------------------------------------------------------*/

void putPixel(SDL_Surface* surface, int x, int y, Uint32 pixel)
{
	int bpp = surface->format->BytesPerPixel;
	// Here p is the address to the pixel we want to set
	Uint8* p = (Uint8*)surface->pixels + y * surface->pitch + x * bpp;

	switch (bpp)
	{
		case 1:
			*p = pixel;
			break;

		case 2:
			*(Uint16*)p = pixel;
			break;

		case 3:
			if (SDL_BYTEORDER == SDL_BIG_ENDIAN)
			{
				p[0] = (pixel >> 16) & 0xff;
				p[1] = (pixel >> 8) & 0xff;
				p[2] = pixel & 0xff;
			}
			else
			{
				p[0] = pixel & 0xff;
				p[1] = (pixel >> 8) & 0xff;
				p[2] = (pixel >> 16) & 0xff;
			}
			break;

		case 4:
			*(Uint32*)p = pixel;
			break;
	}
}

/*-------------------------------------------------------------------------------

	flipSurface

	flips the contents of an SDL_Surface horizontally, vertically, or both

-------------------------------------------------------------------------------*/

SDL_Surface* flipSurface( SDL_Surface* surface, int flags )
{
	SDL_Surface* flipped = NULL;
	Uint32 pixel;
	int x, rx;
	int y, ry;

	// prepare surface for flipping
	flipped = SDL_CreateRGBSurface( SDL_SWSURFACE, surface->w, surface->h, surface->format->BitsPerPixel, surface->format->Rmask, surface->format->Gmask, surface->format->Bmask, surface->format->Amask );
	if ( SDL_MUSTLOCK( surface ) )
	{
		SDL_LockSurface( surface );
	}
	if ( SDL_MUSTLOCK( flipped ) )
	{
		SDL_LockSurface( flipped );
	}

	for ( x = 0, rx = flipped->w - 1; x < flipped->w; x++, rx-- )
	{
		for ( y = 0, ry = flipped->h - 1; y < flipped->h; y++, ry-- )
		{
			pixel = getPixel( surface, x, y );

			// copy pixel
			if ( ( flags & FLIP_VERTICAL ) && ( flags & FLIP_HORIZONTAL ) )
			{
				putPixel( flipped, rx, ry, pixel );
			}
			else if ( flags & FLIP_HORIZONTAL )
			{
				putPixel( flipped, rx, y, pixel );
			}
			else if ( flags & FLIP_VERTICAL )
			{
				putPixel( flipped, x, ry, pixel );
			}
		}
	}

	// restore image
	if ( SDL_MUSTLOCK( surface ) )
	{
		SDL_UnlockSurface( surface );
	}
	if ( SDL_MUSTLOCK( flipped ) )
	{
		SDL_UnlockSurface( flipped );
	}

	return flipped;
}

/*-------------------------------------------------------------------------------

drawCircle

draws a circle in either an opengl or SDL context

-------------------------------------------------------------------------------*/

void drawCircle( int x, int y, real_t radius, Uint32 color, Uint8 alpha )
{
	drawArc(x, y, radius, 0, 360, color, alpha);
}

/*-------------------------------------------------------------------------------

	drawArc

	draws an arc in either an opengl or SDL context

-------------------------------------------------------------------------------*/

void drawArc( int x, int y, real_t radius, real_t angle1, real_t angle2, Uint32 color, Uint8 alpha )
{
	// deprecated
}

/*-------------------------------------------------------------------------------

drawScalingFilledArc

draws an arc with a changing radius

-------------------------------------------------------------------------------*/

static void drawScalingFilledArc(int x, int y, real_t radius1, real_t radius2, real_t angle1, real_t angle2, Uint32 inner_color, Uint32 outer_color)
{
    // initialize shader if needed, then bind
    if (!gearShader.isInitialized()) {
        static const char v_glsl[] =
            "in vec4 iPosition;"
            "void main() {"
            "gl_Position = iPosition;"
            "}";
        
        static const char g_glsl[] =
            "layout (points) in;"
            "layout (triangle_strip, max_vertices = 64) out;"
        
            "uniform mat4 uProj;"
            "uniform mat4 uView;"
            "uniform vec4 uInnerColor;"
            "uniform vec4 uOuterColor;"
            "uniform float uRadius1;"
            "uniform float uRadius2;"
            "uniform float uAngle1;"
            "uniform float uAngle2;"
            "out vec4 Color;"
        
            "void Emit(vec2 position, vec4 color) {"
            "gl_Position = uProj * uView * vec4(position.x, -position.y, 0.0, 1.0);"
            "Color = color;"
            "EmitVertex();"
            "}"
        
            "void main() {"
            "vec2 position = gl_in[0].gl_Position.xy;"
			"float step = 2.0;"
            "for (float c = uAngle2; c > uAngle1; c -= step) {"
            "Emit(position, uInnerColor);"
        
            "float factor1 = (c - uAngle1) / (uAngle2 - uAngle1);"
            "float radius1 = uRadius2 * factor1 + uRadius1 * (1.0 - factor1);"
            "Emit(position + vec2(cos(radians(c)) * radius1, sin(radians(c)) * radius1), uOuterColor);"
        
            "float factor2 = (c - uAngle1 - step) / (uAngle2 - uAngle1);"
            "float radius2 = uRadius2 * factor2 + uRadius1 * (1.0 - factor2);"
            "Emit(position + vec2(cos(radians(c - step)) * radius2, sin(radians(c - step)) * radius2), uOuterColor);"
        
            "EndPrimitive();"
            "}"
            "}";
        
        static const char f_glsl[] =
            "in vec4 Color;"
            "out vec4 FragColor;"
            "void main() {"
            "FragColor = Color;"
            "}";
        
        gearShader.init("gear shader");
        gearShader.compile(v_glsl, sizeof(v_glsl), Shader::Type::Vertex);
        gearShader.compile(g_glsl, sizeof(g_glsl), Shader::Type::Geometry);
        gearShader.compile(f_glsl, sizeof(f_glsl), Shader::Type::Fragment);
        gearShader.bindAttribLocation("iPosition", 0);
        
        //gearShader.setParameter(GL_GEOMETRY_VERTICES_OUT, 64);
        //gearShader.setParameter(GL_GEOMETRY_INPUT_TYPE, GL_POINTS);
        //gearShader.setParameter(GL_GEOMETRY_OUTPUT_TYPE, GL_TRIANGLES);
        gearShader.link();
    }
    gearShader.bind();
    GL_CHECK_ERR(glEnable(GL_BLEND));
    
    // upload radii and angles
    GL_CHECK_ERR(glUniform1f(gearShader.uniform("uRadius1"), (float)radius1));
    GL_CHECK_ERR(glUniform1f(gearShader.uniform("uRadius2"), (float)radius2));
    GL_CHECK_ERR(glUniform1f(gearShader.uniform("uAngle1"), (float)angle1));
    GL_CHECK_ERR(glUniform1f(gearShader.uniform("uAngle2"), (float)angle2));
    
    Uint8 r, g, b, a;
    
    // upload color
    getColor(inner_color, &r, &g, &b, &a);
    float icv[] = {r / 255.f, g / 255.f, b / 255.f, a / 255.f};
    GL_CHECK_ERR(glUniform4fv(gearShader.uniform("uInnerColor"), 1, icv));
    getColor(outer_color, &r, &g, &b, &a);
    float ocv[] = {r / 255.f, g / 255.f, b / 255.f, a / 255.f};
    GL_CHECK_ERR(glUniform4fv(gearShader.uniform("uOuterColor"), 1, ocv));
    
    vec4_t v;
    mat4x4 m;
    
    // projection matrix
    mat4x4 proj(1.f);
    (void)ortho(&proj, 0, xres, 0, yres, -1.f, 1.f);
    GL_CHECK_ERR(glUniformMatrix4fv(gearShader.uniform("uProj"), 1, GL_FALSE, (float*)&proj));
    
    // point matrix
    mat4x4 view(1.f);
    v = {(float)x, (float)(yres - y), 0.f, 0.f};
    (void)translate_mat(&m, &view, &v); view = m;
    GL_CHECK_ERR(glUniformMatrix4fv(gearShader.uniform("uView"), 1, GL_FALSE, (float*)&view));
    
    // draw line
    lineMesh.draw(GL_POINTS, 1);
    
    // reset GL state
    GL_CHECK_ERR(glDisable(GL_BLEND));
}

/*-------------------------------------------------------------------------------

drawArcInvertedY, reversing the angle of direction in the y coordinate.

draws an arc in either an opengl or SDL context

-------------------------------------------------------------------------------*/

void drawArcInvertedY(int x, int y, real_t radius, real_t angle1, real_t angle2, Uint32 color, Uint8 alpha)
{
    // deprecated
}

/*-------------------------------------------------------------------------------

	drawLine

	draws a line in either an opengl or SDL context

-------------------------------------------------------------------------------*/

void drawLine( int x1, int y1, int x2, int y2, Uint32 color, Uint8 alpha )
{
    // read color
    Uint8 r, g, b, a;
    getColor(color, &r, &g, &b, &a);
    if (!alpha) {
        return;
    }
    
    // initialize shader if needed, then bind
    if (!lineShader.isInitialized()) {
        static const char v_glsl[] =
            "in vec4 iPosition;"
            "uniform mat4 uProj;"
            "uniform mat4 uMatrix0;"
            "uniform mat4 uMatrix1;"
            "void main() {"
            "if (gl_VertexID == 0) { gl_Position = uProj * uMatrix0 * iPosition; }"
            "else { gl_Position = uProj * uMatrix1 * iPosition; }"
            "}";
        
        static const char f_glsl[] =
            "uniform vec4 uColor;"
            "out vec4 FragColor;"
            "void main() {"
            "FragColor = uColor;"
            "}";
        
        lineShader.init("line shader");
        lineShader.compile(v_glsl, sizeof(v_glsl), Shader::Type::Vertex);
        lineShader.compile(f_glsl, sizeof(f_glsl), Shader::Type::Fragment);
        lineShader.bindAttribLocation("iPosition", 0);
        lineShader.link();
    }
    lineShader.bind();
    GL_CHECK_ERR(glEnable(GL_BLEND));
    
    // upload color
    float cv[] = {r / 255.f, g / 255.f, b / 255.f, alpha / 255.f};
    GL_CHECK_ERR(glUniform4fv(lineShader.uniform("uColor"), 1, cv));
    
    vec4_t v;
    mat4x4 m;
    
    // projection matrix
    mat4x4 proj(1.f);
    (void)ortho(&proj, 0, xres, 0, yres, -1.f, 1.f);
    GL_CHECK_ERR(glUniformMatrix4fv(lineShader.uniform("uProj"), 1, GL_FALSE, (float*)&proj));
    
    // point 1 matrix
    mat4x4 view0(1.f);
    v = {(float)x1, (float)(yres - y1), 0.f, 0.f};
    (void)translate_mat(&m, &view0, &v); view0 = m;
    GL_CHECK_ERR(glUniformMatrix4fv(lineShader.uniform("uMatrix0"), 1, GL_FALSE, (float*)&view0));
    
    // point 2 matrix
    mat4x4 view1(1.f);
    v = {(float)x2, (float)(yres - y2), 0.f, 0.f};
    (void)translate_mat(&m, &view1, &v); view1 = m;
    GL_CHECK_ERR(glUniformMatrix4fv(lineShader.uniform("uMatrix1"), 1, GL_FALSE, (float*)&view1));
    
    // draw line
    lineMesh.draw(GL_LINES, 2);
    
    // reset GL state
    GL_CHECK_ERR(glDisable(GL_BLEND));
}

/*-------------------------------------------------------------------------------

	drawRect

	draws a rectangle in either an opengl or SDL context

-------------------------------------------------------------------------------*/

int drawRect( SDL_Rect* src, Uint32 color, Uint8 alpha )
{
	SDL_Rect secondsrc;
	if ( src == NULL )
	{
		secondsrc.x = 0;
		secondsrc.y = 0;
		secondsrc.w = xres;
		secondsrc.h = yres;
		src = &secondsrc;
	}
	Uint32 c = (color & 0x00ffffff) | ((Uint32)alpha << 24);
	auto image = getCachedWhiteImage();
	image->drawColor(nullptr, *src, SDL_Rect{0, 0, xres, yres}, c);
	return 0;
}


/*-------------------------------------------------------------------------------

	drawBox

	draws the border of a rectangle

-------------------------------------------------------------------------------*/
int drawBox(SDL_Rect* src, Uint32 color, Uint8 alpha)
{
	drawLine(src->x, src->y, src->x + src->w, src->y, color, alpha); //Top.
	drawLine(src->x, src->y, src->x, src->y + src->h, color, alpha); //Left.
	drawLine(src->x + src->w, src->y, src->x + src->w, src->y + src->h, color, alpha); //Right.
	drawLine(src->x, src->y + src->h, src->x + src->w, src->y + src->h, color, alpha); //Bottom.
	return 0;
}

/*-------------------------------------------------------------------------------

	drawGear

	draws a gear (used for turning wheel splash)

-------------------------------------------------------------------------------*/

void drawGear(Sint16 x, Sint16 y, real_t size, Sint32 rotation)
{
	const Uint32 black = makeColor(0, 0, 0, 255);
	const Uint32 color_dark = makeColor(255, 32, 0, 255);
	const Uint32 color = makeColor(255, 76, 49, 255);
	const Uint32 color_bright = makeColor(255, 109, 83, 255);
	const real_t teeth_size = size + size / 3;
	const int num_teeth = 6;
	for ( int c = 0; c < num_teeth; c++ )
	{
		real_t p = 180.0 / (real_t)num_teeth;
		real_t r = (real_t)c * (p * 2.0) + (real_t)rotation;
		real_t t = 4.0;
		drawScalingFilledArc(x, y, size, size,
			r,
			r + p,
            color_bright, color);
		drawScalingFilledArc(x, y, size, teeth_size,
			r + p,
			r + p + t,
            color_bright, color);
		drawScalingFilledArc(x, y, teeth_size, teeth_size,
			r + p + t,
			r + p * 2 - t,
            color_bright, color);
		drawScalingFilledArc(x, y, teeth_size, size,
			r + p * 2 - t,
			r + p * 2,
            color_bright, color);
	}
	for (int c = 0; c < 360; c += 10) {
		drawScalingFilledArc(x, y,
			size * 1 / 3,
			size * 1 / 3,
			c, c + 10,
			color_dark, color);
		drawScalingFilledArc(x, y,
			size * 1 / 6,
			size * 1 / 6,
			c, c + 10,
			black, black);
	}
}

/*-------------------------------------------------------------------------------

	drawImageRotatedAlpha

	blits an image in either an opengl or SDL context, rotating the image
	relative to the screen and taking an alpha value

-------------------------------------------------------------------------------*/

void drawImageRotatedAlpha( SDL_Surface* image, SDL_Rect* src, SDL_Rect* pos, real_t angle, Uint8 alpha )
{
    if (!image || !pos) {
        return;
    }
    Uint32 color = makeColor(255, 255, 255, alpha);
    Image::draw(texid[(long int)image->userdata], image->w, image->h,
        src, *pos, SDL_Rect{0, 0, xres, yres}, color, angle);
}

/*-------------------------------------------------------------------------------

	drawImageColor

	blits an image in either an opengl or SDL context while colorizing it

-------------------------------------------------------------------------------*/

void drawImageColor( SDL_Surface* image, SDL_Rect* src, SDL_Rect* pos, Uint32 color )
{
    if (!image || !pos) {
        return;
    }
    Image::draw(texid[(long int)image->userdata], image->w, image->h,
        src, *pos, SDL_Rect{0, 0, xres, yres}, color);
}

/*-------------------------------------------------------------------------------

	drawImageAlpha

	blits an image in either an opengl or SDL context, taking an alpha value

-------------------------------------------------------------------------------*/

void drawImageAlpha( SDL_Surface* image, SDL_Rect* src, SDL_Rect* pos, Uint8 alpha )
{
	// deprecated
}

/*-------------------------------------------------------------------------------

	drawImage

	blits an image in either an opengl or SDL context

-------------------------------------------------------------------------------*/

void drawImage( SDL_Surface* image, SDL_Rect* src, SDL_Rect* pos )
{
    if (!image || !pos) {
        return;
    }
    Image::draw(texid[(long int)image->userdata], image->w, image->h,
        src, *pos, SDL_Rect{0, 0, xres, yres}, 0xffffffff);
}

/*-------------------------------------------------------------------------------

drawImageRing

blits an image in either an opengl or SDL context into a 2d ring.

-------------------------------------------------------------------------------*/

void drawImageRing(SDL_Surface* image, SDL_Rect* src, int radius, int thickness, int segments, real_t angStart, real_t angEnd, Uint8 alpha)
{
    // deprecated
}

/*-------------------------------------------------------------------------------

	drawImageScaled

	blits an image in either an opengl or SDL context, scaling it

-------------------------------------------------------------------------------*/

void drawImageScaled( SDL_Surface* image, SDL_Rect* src, SDL_Rect* pos )
{
    if (!image || !pos) {
        return;
    }
    Image::draw(texid[(long int)image->userdata], image->w, image->h,
        src, *pos, SDL_Rect{0, 0, xres, yres}, 0xffffffff);
}

/*-------------------------------------------------------------------------------

drawImageScaledPartial

blits an image in either an opengl or SDL context, scaling it

-------------------------------------------------------------------------------*/

void drawImageScaledPartial(SDL_Surface* image, SDL_Rect* src, SDL_Rect* pos, float percentY)
{
    // deprecated
}

/*-------------------------------------------------------------------------------

drawImageScaledColor

blits an image in either an opengl or SDL context while colorizing and scaling it

-------------------------------------------------------------------------------*/

void drawImageScaledColor(SDL_Surface* image, SDL_Rect* src, SDL_Rect* pos, Uint32 color)
{
	// deprecated
}

/*-------------------------------------------------------------------------------

	scaleSurface

	Scales an SDL_Surface to the given width and height.

-------------------------------------------------------------------------------*/

SDL_Surface* scaleSurface(SDL_Surface* Surface, Uint16 Width, Uint16 Height)
{
	Sint32 x, y, o_x, o_y;

	if (!Surface || !Width || !Height)
	{
		return NULL;
	}

	SDL_Surface* _ret = SDL_CreateRGBSurface(Surface->flags, Width, Height, Surface->format->BitsPerPixel, Surface->format->Rmask, Surface->format->Gmask, Surface->format->Bmask, Surface->format->Amask);

	real_t _stretch_factor_x = (real_t)Width / (real_t)Surface->w;
	real_t _stretch_factor_y = (real_t)Height / (real_t)Surface->h;

	for (y = 0; y < Surface->h; y++)
		for (x = 0; x < Surface->w; x++)
			for (o_y = 0; o_y < _stretch_factor_y; ++o_y)
				for (o_x = 0; o_x < _stretch_factor_x; ++o_x)
				{
					putPixel(_ret, (Sint32)(_stretch_factor_x * x) + o_x, (Sint32)(_stretch_factor_y * y) + o_y, getPixel(Surface, x, y));
				}

	free(Surface);
	return _ret;
}

/*-------------------------------------------------------------------------------

	drawImageFancy

	blits an image in either an opengl or SDL context, while coloring,
	rotating, and scaling it

-------------------------------------------------------------------------------*/

void drawImageFancy( SDL_Surface* image, Uint32 color, real_t angle, SDL_Rect* src, SDL_Rect* pos )
{
	// deprecated
}

/*-------------------------------------------------------------------------------

	drawSky3D

	Draws the sky as an image whose position depends upon the given camera
	position

-------------------------------------------------------------------------------*/

void drawSky3D( view_t* camera, SDL_Surface* tex )
{
	// deprecated
}

/*-------------------------------------------------------------------------------

	drawLayer / drawBackground / drawForeground

	Draws the world tiles that are viewable at the given camera coordinates

-------------------------------------------------------------------------------*/

void drawLayer(long camx, long camy, int z, map_t* map)
{
	long x, y;
	long minx, miny, maxx, maxy;
	int index;
	SDL_Rect pos;

	minx = std::max<long int>(camx >> TEXTUREPOWER, 0);
	maxx = std::min<long int>((camx >> TEXTUREPOWER) + xres / TEXTURESIZE + 2, map->width); //TODO: Why are long int and unsigned int being compared?
	miny = std::max<long int>(camy >> TEXTUREPOWER, 0);
	maxy = std::min<long int>((camy >> TEXTUREPOWER) + yres / TEXTURESIZE + 2, map->height); //TODO: Why are long int and unsigned int being compared?
	for ( y = miny; y < maxy; y++ )
	{
		for ( x = minx; x < maxx; x++ )
		{
			index = map->tiles[z + y * MAPLAYERS + x * MAPLAYERS * map->height];
			if ( index > 0)
			{
				pos.x = (int)((x << TEXTUREPOWER) - camx);
				pos.y = (int)((y << TEXTUREPOWER) - camy);
				pos.w = TEXTURESIZE;
				pos.h = TEXTURESIZE;
				if ( index >= 0 && index < numtiles )
				{
					if ( tiles[index] != NULL )
					{
						drawImageScaled(tiles[index], NULL, &pos);
					}
					else
					{
						drawImageScaled(sprites[0], NULL, &pos);
					}
				}
				else
				{
					drawImageScaled(sprites[0], NULL, &pos);
				}
			}
		}
	}
}

void drawBackground(long camx, long camy)
{
	for ( int z = 0; z < OBSTACLELAYER; z++ )
	{
		drawLayer(camx, camy, z, &map);
	}
}

void drawForeground(long camx, long camy)
{
	for ( int z = OBSTACLELAYER; z < MAPLAYERS; z++ )
	{
		drawLayer(camx, camy, z, &map);
	}
}

/*-------------------------------------------------------------------------------

	drawClearBuffers

	clears the screen and resets zbuffer

-------------------------------------------------------------------------------*/

void drawClearBuffers()
{
    GL_CHECK_ERR(glClearColor(0.f, 0.f, 0.f, 1.f));
    GL_CHECK_ERR(glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT));
}

/*-------------------------------------------------------------------------------

	raycast

	Performs raycasting from the given camera's position through the
	environment to update minimap

-------------------------------------------------------------------------------*/

#include <future>

#ifndef EDITOR
#include "net.hpp"
#endif

static int cameraStructuralLayer(const view_t& camera)
{
    /*
     * Camera Z is already a world-space render coordinate and advances one
     * structural light/map layer per -32 GL units. Race-height and bob
     * adjustments are small enough that rounding keeps the camera on the
     * player's actual structural layer.
     */
    return std::max(
        0,
        std::min(
            MAPLAYERS - 1,
            static_cast<int>(
                std::lround(
                    -(camera.z + 2.5) / 32.0
                )
            )
        )
    );
}

void raycast(const view_t& camera, Sint8 (*minimap)[MINIMAP_MAX_DIMENSION], bool fillWithColor)
{
    // originally we cast a ray for every column of pixels in the
    // camera viewport. now we just shoot out a few hundred rays to
    // save time. this makes this function less accurate at distance,
    // but that's good enough!
#ifdef EDITOR
    static constexpr int NumRays = 100;
    static constexpr int NumRaysPerJob = 50;
    static constexpr bool DoRaysInParallel = true;
    static constexpr bool WriteOutsSequentially = false;
#else
    static ConsoleVariable<int> cvar_numRays("/raycast_num", 100);
    static ConsoleVariable<int> cvar_numRaysPerJob("/raycast_num_per_job", 50);
    static ConsoleVariable<bool> cvar_parallelRays("/raycast_multithread", false); // note: crashes on nintendo
    static ConsoleVariable<bool> cvar_writeOutsSequentially("/raycast_write_outs_sequentially", false);
    
    static int NumRays;
    NumRays = std::max(0, *cvar_numRays);
    static int NumRaysPerJob;
    NumRaysPerJob = std::max(1, *cvar_numRaysPerJob);
    static bool DoRaysInParallel;
    DoRaysInParallel = *cvar_parallelRays;
    static bool WriteOutsSequentially;
    WriteOutsSequentially = *cvar_writeOutsSequentially;
    
    static bool TimeTest = false;
    static ConsoleCommand ccmd_raycastTime("/raycast_time", "Time the raycast() function", [](int argc, const char** argv){
        TimeTest = true;
    });
#endif
	static real_t raycastMaxDist = 16.0;
    
    // ray shooting functor
    struct outs_t {
        int x;
        int y;
        int value;
    };
    struct ins_t {
        const int sx;
        const int rayCount;
        const int mw;
        const int mh;
        const view_t camera;
        const Sint32* tiles;
        const vec4_t* lights;
        Sint8 (*minimap)[MINIMAP_MAX_DIMENSION];
		bool fillWithColor;
		const Uint8* closedBaseColumns;
	};
	    auto shoot_ray = [](const ins_t& ins, std::vector<outs_t>& result) {
	        result.clear();
	        if ( result.capacity() < static_cast<size_t>(ins.rayCount) )
	        {
	            result.reserve(static_cast<size_t>(ins.rayCount));
	        }
        
        const int& mw = ins.mw;
        const int& mh = ins.mh;
        const view_t& camera = ins.camera;
        const auto& tiles = ins.tiles;
        const auto& lights = ins.lights;
        const auto& minimap = ins.minimap;
        
        const int posx = (int)camera.x;
        const int posy = (int)camera.y; // integer coordinates
        const int cameraLayer = cameraStructuralLayer(camera);
        const int clampedCameraLayer = std::max(
            0,
            std::min(cameraLayer, MAPLAYERS - 1)
        );
        const int activeFloorLayer = std::min(
            MAPLAYERS - 1, cameraLayer + FLOORLAYER);
        const int activeObstacleLayer = std::min(
            MAPLAYERS - 1, cameraLayer + OBSTACLELAYER);
		const bool activeObstacleLayerCanBeTransparent = activeObstacleLayer > 0;
		const bool cameraAboveBaseLayer = cameraLayer > 0;
		if ( posx == 0 && posy == 0 ) { return; } // camera not initialized
        const real_t fracx = camera.x - posx;
        const real_t fracy = camera.y - posy; // fraction coordinates
        const int mapLayerStride = mh * MAPLAYERS;
        const size_t lightmapLayerBase = static_cast<size_t>(clampedCameraLayer)
            * static_cast<size_t>(mw) * static_cast<size_t>(mh);

        const real_t wfov = (fov * camera.winw / camera.winh) * PI / 180.f;
        const real_t rayStep = wfov / NumRays;
        const real_t rayStepCos = cos(rayStep);
        const real_t rayStepSin = sin(rayStep);
        constexpr real_t dstart = CLIPNEAR / 16.0;
        constexpr real_t dend = CLIPFAR / 16;

        real_t rx = cos(camera.ang - wfov / 2.f + rayStep * ins.sx);
        real_t ry = sin(camera.ang - wfov / 2.f + rayStep * ins.sx);
        for (int sx = ins.sx; sx < ins.sx + ins.rayCount; ++sx) {
            int inx = posx;
            int iny = posy;
            int inx2 = inx;
            int iny2 = iny;
            
            // new ray vector for next column
            const real_t arx = rx ? 1.0 / fabs(rx) : 0.0;
            const real_t ary = ry ? 1.0 / fabs(ry) : 0.0;
            
            // dval0=dend+1 is there to prevent infinite loops when ray is parallel to axis
            long dincx = 0;
            long dincy = 0;
            real_t dval0 = 1e32;
            real_t dval1 = 1e32;
            
            // calculate integer coordinate increments
            // x-axis:
            if (rx < 0) {
                dincx = -1;
                dval0 = fracx * arx;
            } else if (rx > 0) {
                dincx = 1;
                dval0 = (1 - fracx) * arx;
            }
            
            // y-axis:
            if (ry < 0) {
                dincy = -1;
                dval1 = fracy * ary;
            } else if (ry > 0) {
                dincy = 1;
                dval1 = (1 - fracy) * ary;
            }
            
            real_t d = 0;
            do {
                // record previous ray position
                inx2 = inx;
                iny2 = iny;
                
                // move the ray one square forward
                if (dval1 > dval0) {
                    inx += dincx;
                    d = dval0;
                    dval0 += arx;
                } else {
                    iny += dincy;
                    d = dval1;
                    dval1 += ary;
                }
                
                // check ray is within map bounds
                if (inx < 0 || iny < 0 || inx >= mw || iny >= mh) {
                    // out of map bounds
                    break;
                }

                const int tileIndex = iny * MAPLAYERS + inx * mapLayerStride;
                const int previousTileIndex =
                    iny2 * MAPLAYERS + inx2 * mapLayerStride;
                const auto& lightData = lights[
                    static_cast<size_t>(iny2)
                    + static_cast<size_t>(inx2) * static_cast<size_t>(mh)
                    + lightmapLayerBase];
				const auto light = std::max(0.f,
					std::max(lightData.x, std::max(lightData.y, lightData.z)));
				bool visible = light > 1.f;
				if ( !visible && !ins.fillWithColor )
				{
					// remote players fill in the map within 3x3 area, as they do not have ambient light
					const real_t dx = posx - inx2;
					const real_t dy = posy - iny2;
					const real_t dist = dx * dx + dy * dy;
					if ( dist < 10.0 )
					{
						visible = true;
					}
				}
                
				// Only the active obstacle layer affects the minimap here. The old
				// MAPLAYERS loop checked every layer but had no observable work for
				// any other z value.
			const Sint32 tile = tiles[tileIndex + activeObstacleLayer];
			const bool activeTileIsSolid = tile
					&& !(activeObstacleLayerCanBeTransparent && tile == TRANSPARENT_TILE);
				if ( activeTileIsSolid && d > dstart )
				{ // hit something solid
					const Sint32 previousTile =
						tiles[previousTileIndex + activeObstacleLayer];
					const bool previousTileIsSolid = previousTile
						&& !(activeObstacleLayerCanBeTransparent && previousTile == TRANSPARENT_TILE);
					if ( !previousTileIsSolid && d < raycastMaxDist && visible )
					{
						// wall space
						if ( WriteOutsSequentially )
						{
							if ( ins.fillWithColor )
							{
								result.push_back({inx, iny, 2});
							}
							else if ( minimap[iny][inx] != 2 )
							{
								result.push_back({inx, iny, 4});
							}
						}
						else
						{
							if ( ins.fillWithColor )
							{
								minimap[iny][inx] = 2;
							}
							else if ( minimap[iny][inx] != 2 )
							{
								minimap[iny][inx] = 4;
							}
						}
					}
				}
				else if ( d < raycastMaxDist )
				{
					// update minimap to show empty region
					if ( visible && tiles[tileIndex + activeFloorLayer] )
					{
						// walkable space
						if ( WriteOutsSequentially )
						{
							if ( ins.fillWithColor )
							{
								result.push_back({inx, iny, 1});
							}
							else if ( minimap[iny][inx] != 1 )
							{
								result.push_back({inx, iny, 3});
							}
						}
						else
						{
							if ( ins.fillWithColor )
							{
								minimap[iny][inx] = 1;
							}
							else if ( minimap[iny][inx] != 1 )
							{
								minimap[iny][inx] = 3;
							}
						}
					}
					else if ( tile && tile != TRANSPARENT_TILE )
					{
						// no floor
						/*if (WriteOutsSequentially) {
							result.push_back({inx, iny, 0});
						} else {
							minimap[iny][inx] = 0;
						}*/
					}
				}
                
                /*
                 * Stop at the closed room column used by ordinary dungeon
                 * geometry. The original three-layer game tested floor,
                 * obstacle and ceiling. Requiring every one of the later 32
                 * layers to be occupied made a normal wall transparent to the
                 * minimap ray, allowing a full 360-degree scan through rooms.
                 */
                const Sint32 activeLayerTile = tile;
				const bool closedActiveLayer =
					cameraAboveBaseLayer
                    && activeLayerTile != 0
                    && activeLayerTile != TRANSPARENT_TILE;
                const bool wallhit =
					ins.closedBaseColumns[
						static_cast<size_t>(iny)
							* static_cast<size_t>(mw)
						+ static_cast<size_t>(inx)]
					|| closedActiveLayer;
                if ( wallhit )
                {
                    break;
                }
            }
            while (d < dend);

            const real_t nextRx = rx * rayStepCos - ry * rayStepSin;
            ry = rx * rayStepSin + ry * rayStepCos;
            rx = nextRx;
        }
	    };
    
    auto t = std::chrono::high_resolution_clock::now();

    // shoot the rays
	const PlayableFloorId renderFloor = getCameraPlayableFloor(&camera);
	int player = camera.renderPlayer;
	if ( player < 0 || player >= MAXPLAYERS )
	{
		player = -1;
	}
	int lightmapIndex = 0;
    for (int c = 0; c < MAXPLAYERS; ++c) {
        if (player < 0 && &camera == &cameras[c]) {
			lightmapIndex = c + 1;
			player = c;
            break;
        }
    }
	if ( player >= 0 && player < MAXPLAYERS && lightmapIndex == 0 )
	{
		lightmapIndex = player + 1;
	}
	auto& rayLightmap = lightmapForPlayableFloor(
		lightmapIndex, renderFloor, map.width, map.height);
	const vec4_t* lightmap = rayLightmap.data();

	const Sint32* renderTiles = map.tilesForPlayableFloorRendering(renderFloor);
	if ( !renderTiles )
	{
		return;
	}
	static thread_local std::vector<Uint8> closedBaseColumns;
	static thread_local const map_t* closedBaseColumnCacheMap = nullptr;
	static thread_local const Sint32* closedBaseColumnCacheTiles = nullptr;
	static thread_local Uint32 closedBaseColumnCacheTick = 0;
	static thread_local unsigned int closedBaseColumnCacheWidth = 0;
	static thread_local unsigned int closedBaseColumnCacheHeight = 0;
	static thread_local bool closedBaseColumnCacheInitialized = false;
	const bool closedBaseColumnCacheValid =
		closedBaseColumnCacheInitialized
		&& closedBaseColumnCacheMap == &map
		&& closedBaseColumnCacheTiles == renderTiles
		&& closedBaseColumnCacheTick == ticks
		&& closedBaseColumnCacheWidth == map.width
		&& closedBaseColumnCacheHeight == map.height;
	if ( !closedBaseColumnCacheValid )
	{
		closedBaseColumns.resize(
			static_cast<size_t>(map.width)
			* static_cast<size_t>(map.height));
		const int mapLayerStride = map.height * MAPLAYERS;
		for ( int x = 0; x < map.width; ++x )
		{
			for ( int y = 0; y < map.height; ++y )
			{
				const int wallIndex = y * MAPLAYERS + x * mapLayerStride;
				const Sint32 floorTile = renderTiles[wallIndex];
				const Sint32 obstacleTile =
					renderTiles[wallIndex + OBSTACLELAYER];
				const Sint32 ceilingTile =
					renderTiles[wallIndex + OBSTACLELAYER + 1];
				closedBaseColumns[
					static_cast<size_t>(y) * static_cast<size_t>(map.width)
						+ static_cast<size_t>(x)] =
					floorTile != 0
					&& obstacleTile != 0
					&& ceilingTile != 0
					&& floorTile != TRANSPARENT_TILE
					&& obstacleTile != TRANSPARENT_TILE
					&& ceilingTile != TRANSPARENT_TILE;
			}
		}
		closedBaseColumnCacheMap = &map;
		closedBaseColumnCacheTiles = renderTiles;
		closedBaseColumnCacheTick = ticks;
		closedBaseColumnCacheWidth = map.width;
		closedBaseColumnCacheHeight = map.height;
		closedBaseColumnCacheInitialized = true;
	}

#ifndef EDITOR
	raycastMaxDist = 16.0;
	if ( player >= 0 )
	{
		if ( !strncmp(map.filename, "fortress", 8) )
		{
			raycastMaxDist = 6.0;
		}
		else if ( !strncmp(map.name, "Caves", 5) )
		{
			raycastMaxDist = 8.0;
		}
	}
#endif

    if (DoRaysInParallel) {
        static thread_local std::vector<std::future<void>> tasks;
        static thread_local std::vector<std::vector<outs_t>> rayResults;
        tasks.clear();
        static const unsigned int reportedCores = std::thread::hardware_concurrency();
        const unsigned int workerLimit = std::max(
            1u,
            std::min(4u, reportedCores)
        );
        const int workerCount = std::min(
            static_cast<int>(workerLimit),
            std::max(1, NumRays)
        );
        const int raysPerWorker = std::max(
            NumRaysPerJob,
            (NumRays + workerCount - 1) / workerCount
        );
        rayResults.resize(static_cast<size_t>(workerCount));
        tasks.reserve(static_cast<size_t>(workerCount));
        for (int x = 0; x < NumRays; x += raysPerWorker) {
            const int rayCount = std::min(raysPerWorker, NumRays - x);
            const size_t workerIndex = tasks.size();
            tasks.emplace_back(std::async(std::launch::async, shoot_ray,
                ins_t{x, rayCount, (int)map.width, (int)map.height, camera, renderTiles, lightmap, minimap, fillWithColor, closedBaseColumns.data()},
                std::ref(rayResults[workerIndex])));
        }
        for (int x = (int)tasks.size() - 1; x >= 0; --x) {
            tasks[x].get();
            for (auto& it : rayResults[x]) {
                minimap[it.y][it.x] = it.value;
            }
        }
        tasks.clear();
    } else {
        static thread_local std::vector<outs_t> outList;
        for (int x = 0; x < NumRays; x += NumRaysPerJob) {
            const int rayCount = std::min(NumRaysPerJob, NumRays - x);
            shoot_ray(ins_t{x, rayCount, (int)map.width, (int)map.height, camera, renderTiles, lightmap, minimap, fillWithColor, closedBaseColumns.data()}, outList);
            for (auto& it : outList) {
                minimap[it.y][it.x] = it.value;
            }
        }
    }
    
#ifndef EDITOR
    if (TimeTest) {
        TimeTest = false;
        auto duration = std::chrono::high_resolution_clock::now() - t;
        auto timer = std::chrono::duration_cast<std::chrono::microseconds>(duration).count();
        messageLocalPlayers(MESSAGE_DEBUG, "Raycast took ~%llu microseconds", timer);
    }
#endif
}

/*-------------------------------------------------------------------------------

	drawEntities3D

	Draws all entities in the level as either voxel models or sprites

-------------------------------------------------------------------------------*/

Uint32 ditherDisabledTime = 0;
void temporarilyDisableDithering() {
    ditherDisabledTime = ticks;
}

void drawEntities3D(view_t* camera, int mode)
{
#ifndef EDITOR
    static ConsoleVariable<bool> cvar_drawEnts("/draw_entities", true);
	if (!*cvar_drawEnts) {
	    return;
	}
#endif

	if ( map.entities->first == nullptr )
	{
		return;
	}

	enum SpriteTypes
	{
		SPRITE_ENTITY,
		SPRITE_HPBAR,
		SPRITE_DIALOGUE
	};
	static thread_local std::vector<std::tuple<real_t, void*, SpriteTypes>> spritesToDraw;
	spritesToDraw.clear();
	const std::size_t entityCount = static_cast<std::size_t>(map.entities->size);
	const std::size_t desiredSpriteCapacity = std::max<std::size_t>(
		128,
		entityCount);
	if ( spritesToDraw.capacity() < desiredSpriteCapacity )
	{
		spritesToDraw.reserve(desiredSpriteCapacity);
	}

	int currentPlayerViewport = camera->renderPlayer;
	if ( currentPlayerViewport < 0 || currentPlayerViewport >= MAXPLAYERS )
	{
		currentPlayerViewport = -1;
		for ( int c = 0; c < MAXPLAYERS; ++c )
		{
			if ( &cameras[c] == camera )
			{
				currentPlayerViewport = c;
				break;
			}
		}
	}
	const Entity* currentPlayerEntity =
		currentPlayerViewport >= 0 && players[currentPlayerViewport]
			? players[currentPlayerViewport]->entity
			: nullptr;
	const bool currentPlayerTelepath =
		currentPlayerViewport >= 0
			&& stats[currentPlayerViewport]
			&& stats[currentPlayerViewport]->getEffectActiveUnchecked(EFF_TELEPATH);
	const PlayableFloorId cameraFloor = getCameraPlayableFloor(camera);
	const auto cameraVisibilityStateIterator =
		rendererVisibilityStates.find(camera);
	const RendererVisibilityState* cameraVisibilityState =
		cameraVisibilityStateIterator == rendererVisibilityStates.end()
		? nullptr
		: &cameraVisibilityStateIterator->second;
	std::array<Sint8, MAX_PLAYABLE_FLOORS_PER_MAP> entityFloorVisibility;
	entityFloorVisibility.fill(-1);
	const auto entitySharesRenderedWorld = [&](const PlayableFloorId entityFloor)
	{
		if ( entityFloor == cameraFloor )
		{
			return true;
		}
		if ( entityFloor >= 0
			&& entityFloor < static_cast<PlayableFloorId>(MAX_PLAYABLE_FLOORS_PER_MAP) )
		{
			Sint8& cachedVisibility =
				entityFloorVisibility[static_cast<std::size_t>(entityFloor)];
			if ( cachedVisibility < 0 )
			{
				cachedVisibility = map.playableFloorsShareRenderedWorld(
					cameraFloor,
					entityFloor) ? 1 : 0;
			}
			return cachedVisibility != 0;
		}
		return map.playableFloorsShareRenderedWorld(cameraFloor, entityFloor);
	};
	const real_t cameraWorldX = camera->x * 16.0;
	const real_t cameraWorldY = camera->y * 16.0;
	const auto cameraDistanceSquared = [cameraWorldX, cameraWorldY](real_t x, real_t y) {
		const real_t dx = cameraWorldX - x;
		const real_t dy = cameraWorldY - y;
		return dx * dx + dy * dy;
	};
	static thread_local std::string localizedSlimeName;
	static thread_local std::string localizedSlimeSpriteName;
	static thread_local bool localizedSlimeNameResolved = false;
	localizedSlimeName.clear();
	localizedSlimeSpriteName.clear();
	localizedSlimeNameResolved = false;
	const auto isLocalizedSlimeName = [](const char* name)
	{
		if ( !localizedSlimeNameResolved )
		{
			localizedSlimeName = getMonsterLocalizedName(SLIME);
			localizedSlimeNameResolved = true;
		}
		return strcmp(name, localizedSlimeName.c_str()) == 0;
	};
    
    const bool ditheringDisabled = ticks - ditherDisabledTime < TICKS_PER_SECOND;

	node_t* nextnode = nullptr;
	for ( node_t* node = map.entities->first; node != nullptr; node = nextnode )
    {
        Entity* entity = (Entity*)node->element;
        nextnode = node->next;
        const auto entityBehavior = entity->behavior;
        const bool entityOverdraw = entity->flags[OVERDRAW];
        const real_t entityWorldX = entity->x;
        const real_t entityWorldY = entity->y;
#if defined(AUTOMATIA_OPENXR) && !defined(EDITOR)
        // The OpenXR path renders controller-tracked hands and equipped items
        // after the world pass. Suppress only the legacy camera-attached
        // first-person models, which otherwise appear as a second giant weapon.
        if (automatiaVRModeRequested && AutomatiaVR::isActive() && entityOverdraw
            && (entityBehavior == &actHudWeapon
                || entityBehavior == &actHudArm
                || entityBehavior == &actHudShield
                || entityBehavior == &actHudAdditional
                || entityBehavior == &actHudAdditional2
                || entityBehavior == &actHudArrowModel
                || entityBehavior == &actFlame
                || entityBehavior == &actLeftHandMagic
                || entityBehavior == &actRightHandMagic))
        {
            continue;
        }
#endif
        if ( node->next == nullptr && node->list == map.entities )
        {
            if ( map.worldUI && map.worldUI->first )
            {
                // quick way to attach worldUI to the end of map.entities.
                nextnode = map.worldUI->first;
            }
        }
        
#ifndef EDITOR
		if ( currentPlayerViewport >= 0 )
		{
			const bool entityVisibleOnCameraFloor =
				entitySharesRenderedWorld(entity->playableFloor);
			if ( !entityVisibleOnCameraFloor )
			{
				const bool viewportGlobal = entityOverdraw
					|| entityBehavior == &actHudWeapon
					|| entityBehavior == &actHudShield
					|| entityBehavior == &actHudAdditional
					|| entityBehavior == &actHudAdditional2
					|| entityBehavior == &actHudArrowModel
					|| entityBehavior == &actLeftHandMagic
					|| entityBehavior == &actRightHandMagic;
				if ( !viewportGlobal )
				{
					continue;
				}
			}
		}
#endif
		// Mirror Other/Mimic replace appearance, not identity. Keep the real
		// actor in ENTITYUIDS so targeting remains authoritative, but suppress
		// its body and directly parented limbs in the visible render pass.
#ifndef EDITOR
		if ( mode == REALCOLORS
			&& IllusionMagic::shouldHideDisguisedBody(*entity) )
		{
			continue;
		}
#endif
        if ( entity->flags[INVISIBLE] && !entity->flags[INVISIBLE_DITHER] )
        {
            continue;
        }
        if ( entity->flags[UNCLICKABLE] && mode == ENTITYUIDS )
        {
            continue;
        }
        if ( entity->flags[GENIUS] )
        {
			// genius entities are not drawn when the camera is inside their bounding box
#ifndef EDITOR
			if ( entityBehavior == &actDeathGhost )
			{
				// ghost have small collision box
				if ( camera->x >= (entityWorldX - std::max(4, entity->sizex)) / 16 && camera->x <= (entityWorldX + std::max(4, entity->sizex)) / 16 )
					if ( camera->y >= (entityWorldY - std::max(4, entity->sizey)) / 16 && camera->y <= (entityWorldY + std::max(4, entity->sizey)) / 16 )
					{
						continue;
					}
			}
			else
#endif
			{
				if ( camera->x >= (entityWorldX - entity->sizex) / 16 && camera->x <= (entityWorldX + entity->sizex) / 16 )
					if ( camera->y >= (entityWorldY - entity->sizey) / 16 && camera->y <= (entityWorldY + entity->sizey) / 16 )
					{
						continue;
					}
			}
        }
        if ( entityOverdraw && splitscreen )
        {
            // need to skip some HUD models in splitscreen.
            if ( currentPlayerViewport >= 0 )
            {
                if ( entityBehavior == &actHudWeapon
                    || entityBehavior == &actHudArm
                    || entityBehavior == &actGib
                    || entityBehavior == &actFlame
					|| entityBehavior == &actHUDMagicParticle
					|| entityBehavior == &actHUDMagicParticleCircling )
                {
                    // the gibs are from casting magic in the HUD
                    if ( entity->skill[11] != currentPlayerViewport )
                    {
                        continue;
                    }
                }
                else if ( entityBehavior == &actHudAdditional
						 || entityBehavior == &actHudAdditional2
                         || entityBehavior == &actHudArrowModel
                         || entityBehavior == &actHudShield
                         || entityBehavior == &actLeftHandMagic
                         || entityBehavior == &actRightHandMagic
						 || entityBehavior == &actMagicRangefinder)
                {
                    if ( entity->skill[2] != currentPlayerViewport )
                    {
                        continue;
                    }
                }
            }
        }

#ifndef EDITOR
		if ( currentPlayerViewport >= 0 )
		{
			if ( entityBehavior == &actTouchCastThirdPersonParticle )
			{
				if ( entity->skill[11] == currentPlayerViewport )
				{
					if ( !currentPlayerEntity || !currentPlayerEntity->skill[3] )
					{
						// gib don't draw for local player, if not third person
						continue;
					}
				}
			}
			else if ( (entityBehavior == &actGib && entity->actGibDisableDrawForLocalPlayer > 0) )
			{
				if ( (entity->actGibDisableDrawForLocalPlayer - 1) == currentPlayerViewport )
				{
					if ( !currentPlayerEntity || !currentPlayerEntity->skill[3] )
					{
						// gib don't draw for local player, if not third person
						continue;
					}
				}
			}
		}
#endif
        
        // update dithering
        auto& dither = entity->dithering[camera];
        if (ticks != dither.lastUpdateTick) {
            dither.lastUpdateTick = ticks;
            bool decrease = false;
            if ( !entityOverdraw && !entity->flags[ENTITY_SKIP_CULLING] )
            {
				const real_t entityX = entityWorldX / 16.0;
				const real_t entityY = entityWorldY / 16.0;
				const int x = entityX;
				const int y = entityY;
				const int entityLayer = entity->structuralLightmapLayer();
if ( x >= 0
	&& y >= 0
	&& x < map.width
	&& y < map.height )
{
	const bool spriteVisibleForCulling =
	rendererLayerIsVisible(
		cameraVisibilityState,
		map,
		x,
		y,
		entityLayer
	);

	if (
		!spriteVisibleForCulling
		&& entity->monsterEntityRenderAsTelepath == 0
#ifndef EDITOR
						&& !(!intro && entity->goldTelepathy > 0 && entityBehavior == &actGoldBag
							&& currentPlayerViewport >= 0 && currentPlayerViewport < MAXPLAYERS
							&& entity->goldTelepathy & (1 << currentPlayerViewport))
						&& !(!intro && entity->colliderTelepathy > 0 && entityBehavior == &actColliderDecoration
							&& currentPlayerViewport >= 0 && currentPlayerViewport < MAXPLAYERS
							&& entity->colliderTelepathy & (1 << currentPlayerViewport))
#endif
						&& !(entityBehavior == &actSpriteNametag && entity->ditheringDisabled) )
                    {
                        decrease = true;
                        goto end;
                    }
                }

				if ( behindCamera(*camera, entityX, entityY) )
				{
					decrease = true;
					goto end;
				}
            }
			end:
			if ( entity->ditheringOverride >= 0 )
			{
				dither.value = std::max(0, std::min(entity->ditheringOverride, Entity::Dither::MAX));
			}
            else if (entity->ditheringDisabled) {
                dither.value = decrease ? 0 : Entity::Dither::MAX;
            } else {
                if (ditheringDisabled) {
                    dither.value = decrease ? 0 : Entity::Dither::MAX;
                } else {
					if ( (entity->flags[INVISIBLE] && entity->flags[INVISIBLE_DITHER]) || entity->flags[STASIS_DITHER] )
					{
#ifndef EDITOR
						static ConsoleVariable<int> cvar_dither_invisibility("/dither_invisibility", 5);
						dither.value = decrease ? std::max(0, dither.value - 2) :
							std::min(*cvar_dither_invisibility, dither.value + 1);
#else
						dither.value = decrease ? std::max(0, dither.value - 2) :
							dither.value + 1;
#endif
					}
					else if ( entity->mistformGLRender >= 0.45 )
					{
#ifndef EDITOR
						static ConsoleVariable<int> cvar_dither_mistform("/dither_mistform", 6);
						dither.value = decrease ? std::max(0, dither.value - 2) :
							std::min(*cvar_dither_mistform, dither.value + 1);
#else
						dither.value = decrease ? std::max(0, dither.value - 2) :
							dither.value + 1;
#endif
					}
					else
					{
						dither.value = decrease ? std::max(0, dither.value - 2) :
						    std::min(Entity::Dither::MAX, dither.value + 2);
					}
                }
            }
        }
        if (dither.value == 0) {
            continue;
        }

		// don't draw hud weapons if we're being a telepath. they get in the way of world models
		if ( entity->flags[OVERDRAW] && currentPlayerTelepath ) {
				continue;
		}
        
		if ( entity->flags[SPRITE] == false )
		{
            GL_CHECK_ERR(glDrawVoxel(camera, entity, mode));
		}
		else
		{
			if ( entityBehavior == &actDamageGib
				&& currentPlayerViewport == entity->skill[1] ) // skill[1] is player num, don't draw gibs on me
			{
				continue;
			}
			real_t camDist = cameraDistanceSquared(entityWorldX, entityWorldY);
			spritesToDraw.emplace_back(camDist, entity, SPRITE_ENTITY);
		}
	}

#ifndef EDITOR
	for ( int i = 0; i < MAXPLAYERS; ++i )
	{
		for ( auto& enemybar : enemyHPDamageBarHandler[i].HPBars )
		{
			real_t camDist = cameraDistanceSquared(enemybar.second.worldX, enemybar.second.worldY);
			spritesToDraw.emplace_back(camDist, &enemybar, SPRITE_HPBAR);
		}
		if ( i != currentPlayerViewport )
		{
			continue;
		}
		if ( players[i]->worldUI.worldTooltipDialogue.playerDialogue.init && players[i]->worldUI.worldTooltipDialogue.playerDialogue.draw )
		{
			real_t camDist = cameraDistanceSquared(
				players[i]->worldUI.worldTooltipDialogue.playerDialogue.x,
				players[i]->worldUI.worldTooltipDialogue.playerDialogue.y);
			spritesToDraw.emplace_back(camDist, &players[i]->worldUI.worldTooltipDialogue.playerDialogue, SPRITE_DIALOGUE);
		}
		for ( auto it = players[i]->worldUI.worldTooltipDialogue.sharedDialogues.begin();
			it != players[i]->worldUI.worldTooltipDialogue.sharedDialogues.end(); ++it )
		{
			if ( it->second.init && it->second.draw )
			{
				real_t camDist = cameraDistanceSquared(it->second.x, it->second.y);
			spritesToDraw.emplace_back(camDist, &it->second, SPRITE_DIALOGUE);
			}
		}
	}
#endif

	if ( spritesToDraw.size() > 1 )
	{
		std::sort(spritesToDraw.begin(), spritesToDraw.end(), 
			[](const std::tuple<real_t, void*, SpriteTypes>& lhs, const std::tuple<real_t, void*, SpriteTypes>& rhs) {
			return lhs > rhs;
		});
	}
	for ( auto& distSpriteType : spritesToDraw )
	{
		if ( std::get<2>(distSpriteType) == SpriteTypes::SPRITE_ENTITY )
		{
			Entity* entity = (Entity*)std::get<1>(distSpriteType);
			const auto entityBehavior = entity->behavior;
			if ( entityBehavior == &actSpriteNametag )
			{
				if ( intro ) { continue; } // don't draw on main menu
#ifndef EDITOR
                auto parent = entity->parent != 0
                    ? uidToEntity(entity->parent)
                    : nullptr;
                if (parent) {
                    const auto parentBehavior = parent->behavior;
                    if (multiplayer == CLIENT) {
#ifdef USE_FMOD
#ifndef EDITOR
						if ( parentBehavior == &actPlayer || parentBehavior == &actDeathGhost )
						{
							auto voiceState = VoiceChat.getVoiceState(parent->skill[2]);
							real_t prevZ = entity->z;
							if ( entity->skill[3] == 0 )
							{
								entity->z -= 1.5;
							}
							if ( voiceState == VoiceChat_t::VOICE_STATE_ACTIVE1 )
							{
								glDrawSpriteFromImage(camera, entity, "*images/ui/HUD/Voice_Active1.png", mode, true);
							}
							else if ( voiceState == VoiceChat_t::VOICE_STATE_ACTIVE2 )
							{
								glDrawSpriteFromImage(camera, entity, "*images/ui/HUD/Voice_Active2.png", mode, true);
							}
							else if ( voiceState == VoiceChat_t::VOICE_STATE_INACTIVE_PTT )
							{
								glDrawSpriteFromImage(camera, entity, "*images/ui/HUD/Voice_Inactive.png", mode, true);
							}
							entity->z = prevZ;
						}
#endif
#endif
						if ( entity->skill[3] != 0 ) { continue; }

                        auto stats = parentBehavior == &actPlayer ?
                            parent->getStats() : (parent->clientsHaveItsStats ? parent->clientStats : nullptr);
                        if (stats && stats->name[0]) {
							if ( parentBehavior == &actMonster && entity->skill[0] == clientnum && (!players[clientnum]->entity || parent->monsterAllyIndex != clientnum) )
							{
								// previous ally but we are dead (lost the ally) or someone stole our mon
							}
							else
							{
								if ( parent->getMonsterTypeFromSprite() == SLIME )
								{
									if ( isLocalizedSlimeName(stats->name) )
								{
										localizedSlimeSpriteName = stats->name;
										camelCaseString(localizedSlimeSpriteName);
										glDrawSpriteFromImage(camera, entity, localizedSlimeSpriteName.c_str(), mode);
									}
									else
									{
										glDrawSpriteFromImage(camera, entity, stats->name, mode);
									}
								}
								else
								{
									glDrawSpriteFromImage(camera, entity, stats->name, mode);
								}
							}
                        }
                    } else {
#ifdef USE_FMOD
#ifndef EDITOR
						if ( parentBehavior == &actPlayer || parentBehavior == &actDeathGhost )
						{
							auto voiceState = VoiceChat.getVoiceState(parent->skill[2]);
							real_t prevZ = entity->z;
							if ( entity->skill[3] == 0 )
							{
								entity->z -= 1.5;
							}
							if ( voiceState == VoiceChat_t::VOICE_STATE_ACTIVE1 )
							{
								glDrawSpriteFromImage(camera, entity, "*images/ui/HUD/Voice_Active1.png", mode, true);
							}
							else if ( voiceState == VoiceChat_t::VOICE_STATE_ACTIVE2 )
							{
								glDrawSpriteFromImage(camera, entity, "*images/ui/HUD/Voice_Active2.png", mode, true);
							}
							else if ( voiceState == VoiceChat_t::VOICE_STATE_INACTIVE_PTT )
							{
								glDrawSpriteFromImage(camera, entity, "*images/ui/HUD/Voice_Inactive.png", mode, true);
							}
							entity->z = prevZ;
						}
#endif
#endif
						if ( entity->skill[3] != 0 ) { continue; }

                        auto stats = parent->getStats();
                        if (stats && stats->name[0]) {
                            auto player = stats->leader_uid ?
                                playerEntityMatchesUid(stats->leader_uid):
                                playerEntityMatchesUid(entity->parent);
                            if (player >= 0 && (!stats->leader_uid || camera == &players[player]->camera())) {
								if ( stats->type == SLIME )
								{
								if ( isLocalizedSlimeName(stats->name) )
									{
										localizedSlimeSpriteName = stats->name;
										camelCaseString(localizedSlimeSpriteName);
										glDrawSpriteFromImage(camera, entity, localizedSlimeSpriteName.c_str(), mode);
									}
									else
									{
										glDrawSpriteFromImage(camera, entity, stats->name, mode);
									}
								}
								else
								{
									glDrawSpriteFromImage(camera, entity, stats->name, mode);
								}
                            }
                        }
                    }
                }
#else // EDITOR
                glDrawSpriteFromImage(camera, entity, entity->string ? entity->string : "", mode);
#endif
			}
			else if ( entityBehavior == &actSpriteWorldTooltip )
			{
				if ( intro ) { continue; } // don't draw on main menu
				glDrawWorldUISprite(camera, entity, mode);
			}
			else if ( entityBehavior == &actDamageGib )
			{
				if ( intro ) { continue; } // don't draw on main menu
				char buf[16];
				if ( entity->skill[0] < 0 )
				{
					snprintf(buf, sizeof(buf), "+%d", -entity->skill[0]);
					glDrawSpriteFromImage(camera, entity, buf, mode);
				}
				else
				{
					if ( entity->skill[7] == 1 )
					{
						glDrawSpriteFromImage(camera, entity, Language::get(6249), mode);
					}
					else if ( entity->skill[7] == 2 )
					{
						glDrawSprite(camera, entity, mode);
					}
					else if ( entity->skill[7] == 3 )
					{
						glDrawSpriteFromImage(camera, entity, Language::get(6464), mode);
					}
					else if ( entity->skill[7] == 4 )
					{
						snprintf(buf, sizeof(buf), "DPS: %d", entity->skill[0]);
						glDrawSpriteFromImage(camera, entity, buf, mode);
					}
					else
					{
						snprintf(buf, sizeof(buf), "%d", entity->skill[0]);
						glDrawSpriteFromImage(camera, entity, buf, mode);
					}
				}
			}
			else
			{
				glDrawSprite(camera, entity, mode);
			}
		}
		else if ( std::get<2>(distSpriteType) == SpriteTypes::SPRITE_HPBAR )
		{
#ifndef EDITOR
			if ( intro ) { continue; } // don't draw on main menu
			auto enemybar = (std::pair<Uint32, EnemyHPDamageBarHandler::EnemyHPDetails>*)std::get<1>(distSpriteType);
			glDrawEnemyBarSprite(camera, mode, currentPlayerViewport, &enemybar->second);
#endif
		}
		else if ( std::get<2>(distSpriteType) == SpriteTypes::SPRITE_DIALOGUE )
		{
#ifndef EDITOR
			if ( intro ) { continue; } // don't draw on main menu
			auto dialogue = (Player::WorldUI_t::WorldTooltipDialogue_t::Dialogue_t*)std::get<1>(distSpriteType);
			glDrawWorldDialogueSprite(camera, dialogue, mode);
#endif
		}
	}
}

/*-------------------------------------------------------------------------------

	drawEntities2D

	Draws all entities in the level as sprites while accounting for the given
	camera coordinates

-------------------------------------------------------------------------------*/

void drawEntities2D(long camx, long camy)
{
	// editor only
#ifndef EDITOR
#else
	node_t* node;
	Entity* entity;
	SDL_Rect pos, box;
	int offsetx = 0;
	int offsety = 0;

	if ( map.entities->first == nullptr )
	{
		return;
	}

	// draw entities
	for ( node = map.entities->first; node != nullptr; node = node->next )
	{
		entity = (Entity*)node->element;
		if ( entity->structuralMapLayer() != drawlayer )
		{
			continue;
		}
		if ( entity->flags[INVISIBLE] )
		{
			continue;
		}
		pos.x = entity->x * (TEXTURESIZE / 16) - camx;
		pos.y = entity->y * (TEXTURESIZE / 16) - camy;
		pos.w = TEXTURESIZE;
		pos.h = TEXTURESIZE;
		//ttfPrintText(ttf8, 100, 100, inputstr); debug any errant text input in editor

		if ( entity->sprite >= 0 && entity->sprite < numsprites )
		{
			if ( sprites[entity->sprite] != nullptr )
			{
				if ( entity == selectedEntity[0] )
				{
					// draws a box around the sprite
					box.w = TEXTURESIZE;
					box.h = TEXTURESIZE;
					box.x = pos.x;
					box.y = pos.y;
					drawRect(&box, makeColorRGB(255, 0, 0), 255);
					box.w = TEXTURESIZE - 2;
					box.h = TEXTURESIZE - 2;
					box.x = pos.x + 1;
					box.y = pos.y + 1;
					drawRect(&box, makeColorRGB(0, 0, 255), 255);
				}
				
				// if item sprite and the item index is not 0 (NULL), or 1 (RANDOM)
				if ( entity->sprite == EDITOR_SPRITE_MINIMIMIC )
				{
					// Zed keeps the authored marker ID but previews it with the
					// familiar chest artwork. Runtime retains the Mini Mimic root
					// and uses scaled full-Mimic limbs through initMiniMimic().
					drawImageScaled(sprites[21], nullptr, &pos);
				}
				else if ( entity->sprite == 8 && entity->skill[10] > 1 )
				{
					// draw the item sprite in the editor layout
					Item* tmpItem = newItem(static_cast<ItemType>(entity->skill[10] - 2), static_cast<Status>(0), 0, 0, 0, 0, nullptr);
					drawImageScaled(itemSprite(tmpItem), nullptr, &pos);
					free(tmpItem);
				}
				else if ( entity->sprite == 21 )
				{
					pos.y += sprites[entity->sprite]->h / 2;
					pos.x += sprites[entity->sprite]->w / 2;
					// chest
					switch ( (int)entity->yaw )
					{
					case 0:
						pos.y += pos.h;
						drawImageRotatedAlpha(sprites[entity->sprite], nullptr, &pos, 3 * PI / 2, 255);
						break;
					case 1:
						pos.x -= pos.w;
						drawImageRotatedAlpha(sprites[entity->sprite], nullptr, &pos, 0.f, 255);
						break;
					case 2:
						pos.y -= pos.h;
						drawImageRotatedAlpha(sprites[entity->sprite], nullptr, &pos, PI / 2, 255);
						break;
					case 3:
						pos.x += pos.w;
						drawImageRotatedAlpha(sprites[entity->sprite], nullptr, &pos, PI, 255);
						break;
					default:
						// draw sprite normally from sprites list
						drawImageScaled(sprites[entity->sprite], nullptr, &pos);
						break;
					}
				}
				else if ( entity->sprite == 133 )
				{
					pos.y += sprites[entity->sprite]->h / 2;
					pos.x += sprites[entity->sprite]->w / 2;
					switch ( entity->signalInputDirection )
					{
						case 0:
							pos.x -= pos.w;
							drawImageRotatedAlpha(sprites[entity->sprite], nullptr, &pos, 0.f, 255);
							break;
						case 1:
							pos.y += pos.h;
							drawImageRotatedAlpha(sprites[entity->sprite], nullptr, &pos, 3 * PI / 2, 255);
							break;
						case 2:
							pos.x += pos.w;
							drawImageRotatedAlpha(sprites[entity->sprite], nullptr, &pos, PI, 255);
							break;
						case 3:
							pos.y -= pos.h;
							drawImageRotatedAlpha(sprites[entity->sprite], nullptr, &pos, PI / 2, 255);
							break;
					}
				}
				else if ( entity->sprite == 185 || entity->sprite == 186 || entity->sprite == 187 )
				{
					pos.y += sprites[entity->sprite]->h / 2;
					pos.x += sprites[entity->sprite]->w / 2;
					switch ( entity->signalInputDirection )
					{
					case 0:
						pos.x -= pos.w;
						drawImageRotatedAlpha(sprites[entity->sprite], nullptr, &pos, 0.f, 255);
						break;
					case 1:
						pos.y -= pos.h;
						drawImageRotatedAlpha(sprites[entity->sprite], nullptr, &pos, PI / 2, 255);
						break;
					case 2:
						pos.x += pos.w;
						drawImageRotatedAlpha(sprites[entity->sprite], nullptr, &pos, PI, 255);
						break;
					case 3:
						pos.y += pos.h;
						drawImageRotatedAlpha(sprites[entity->sprite], nullptr, &pos, 3 * PI / 2, 255);
						break;
					}
				}
				else
				{
					if ( entity->sprite == 131 ) // light source draw rgb
					{
						box.w = 12;
						box.h = 12;
						box.x = pos.x + 16;
						box.y = pos.y + 4;
						drawRect(&box, makeColorRGB(
							(entity->lightSourceRGB >> 0) & 0xFF,
							(entity->lightSourceRGB >> 8) & 0xFF,
							(entity->lightSourceRGB >> 16) & 0xFF), 255);
					}

					// draw sprite normally from sprites list
					drawImageScaled(sprites[entity->sprite], nullptr, &pos);
				}
			}
			else
			{
				if ( entity == selectedEntity[0] )
				{
					// draws a box around the sprite
					box.w = TEXTURESIZE;
					box.h = TEXTURESIZE;
					box.x = pos.x;
					box.y = pos.y;
					drawRect(&box, makeColorRGB(255, 0, 0), 255);
					box.w = TEXTURESIZE - 2;
					box.h = TEXTURESIZE - 2;
					box.x = pos.x + 1;
					box.y = pos.y + 1;
					drawRect(&box, makeColorRGB(0, 0, 255), 255);
				}
				drawImageScaled(sprites[0], nullptr, &pos);
			}
		}
		else
		{
			if ( entity == selectedEntity[0] )
			{
				// draws a box around the sprite
				box.w = TEXTURESIZE;
				box.h = TEXTURESIZE;
				box.x = pos.x;
				box.y = pos.y;
				drawRect(&box, makeColorRGB(255, 0, 0), 255);
				box.w = TEXTURESIZE - 2;
				box.h = TEXTURESIZE - 2;
				box.x = pos.x + 1;
				box.y = pos.y + 1;
				drawRect(&box, makeColorRGB(0, 0, 255), 255);
			}
			drawImageScaled(sprites[0], nullptr, &pos);
		}
	}

	// draw hover text for entities over the top of sprites.
	for ( node = map.entities->first;
		  node != nullptr
			&& (openwindow == 0
			&& savewindow == 0)
		  ;
		  node = node->next
		)
	{
		entity = (Entity*)node->element;
		const int entityLayer = entity->structuralMapLayer();
		const bool lowerTileStackLayer = alllayers
			&& entityLayer < drawlayer;
		if ( entityLayer != drawlayer && !lowerTileStackLayer )
		{
			continue;
		}
		if ( entity->flags[INVISIBLE] )
		{
			continue;
		}
		pos.x = entity->x * (TEXTURESIZE / 16) - camx;
		pos.y = entity->y * (TEXTURESIZE / 16) - camy;
		pos.w = TEXTURESIZE;
		pos.h = TEXTURESIZE;
		//ttfPrintText(ttf8, 100, 100, inputstr); debug any errant text input in editor


		if ( entity->sprite >= 0 && entity->sprite < numsprites && entity->sprite < spriteEditorNameStrings.size() )
		{
			if ( sprites[entity->sprite] != nullptr )
			{
				if ( entity == selectedEntity[0] )
				{
					int spriteType = checkSpriteType(selectedEntity[0]->sprite);
					char tmpStr[1024] = "";
					char tmpStr2[1024] = "";
					int padx = pos.x + 10;
					int pady = pos.y - 40;
					Uint32 color = makeColorRGB(255, 255, 255);
					Uint32 colorWhite = makeColorRGB(255, 255, 255);
					switch ( spriteType )
					{
						case 1: //monsters
							pady += 10;
							if ( Stat* entityStats = entity->getStats() ) {
								strcpy(tmpStr, spriteEditorNameStrings[selectedEntity[0]->sprite]);
								ttfPrintText(ttf8, padx, pady - 10, tmpStr);
								snprintf(tmpStr, sizeof(entityStats->name), "Name: %s", entityStats->name);
								ttfPrintText(ttf8, padx, pady, tmpStr);
								snprintf(tmpStr, 10, "HP: %d", entityStats->MAXHP);
								ttfPrintText(ttf8, padx, pady + 10, tmpStr);
								snprintf(tmpStr, 10, "Level: %d", entityStats->LVL);
								ttfPrintText(ttf8, padx, pady + 20, tmpStr);
							}
							break;
						case 15: // light source
							pady += 15;
							strcpy(tmpStr, spriteEditorNameStrings[selectedEntity[0]->sprite]);
							ttfPrintText(ttf8, padx, pady, tmpStr);

							snprintf(tmpStr, sizeof(tmpStr), "R: %d G: %d B: %d",
								(selectedEntity[0]->lightSourceRGB >> 0) & 0xFF,
								(selectedEntity[0]->lightSourceRGB >> 8) & 0xFF,
								(selectedEntity[0]->lightSourceRGB >> 16) & 0xFF);
							ttfPrintText(ttf8, padx, pady + 10, tmpStr);
							break;
						case 2: //chest
							pady += 5;
							strcpy(tmpStr, spriteEditorNameStrings[selectedEntity[0]->sprite]);
							ttfPrintText(ttf8, padx, pady, tmpStr);
							switch ( (int)entity->yaw )
							{
								case 0:
									strcpy(tmpStr, "Facing: EAST");
									break;
								case 1:
									strcpy(tmpStr, "Facing: SOUTH");
									break;
								case 2:
									strcpy(tmpStr, "Facing: WEST");
									break;
								case 3:
									strcpy(tmpStr, "Facing: NORTH");
									break;
								default:
									strcpy(tmpStr, "Facing: Invalid");
									break;

							}
							ttfPrintText(ttf8, padx, pady + 10, tmpStr);

							switch ( entity->skill[9] )
							{
								case 0:
									strcpy(tmpStr, "Type: Random");
									break;
								case 1:
									strcpy(tmpStr, "Type: Garbage");
									break;
								case 2:
									strcpy(tmpStr, "Type: Food");
									break;
								case 3:
									strcpy(tmpStr, "Type: Jewelry");
									break;
								case 4:
									strcpy(tmpStr, "Type: Equipment");
									break;
								case 5:
									strcpy(tmpStr, "Type: Tools");
									break;
								case 6:
									strcpy(tmpStr, "Type: Magical");
									break;
								case 7:
									strcpy(tmpStr, "Type: Potions");
									break;
								case 8:
									strcpy(tmpStr, "Type: Empty");
									break;
								default:
									strcpy(tmpStr, "Type: Random");
									break;
							}
							ttfPrintText(ttf8, padx, pady + 20, tmpStr);
							break;
						case 27: // collider
						{
							pady += 5;
							strcpy(tmpStr, spriteEditorNameStrings[selectedEntity[0]->sprite]);
							ttfPrintText(ttf8, padx, pady - 10, tmpStr);
							int model = selectedEntity[0]->colliderDecorationModel;
							if ( EditorEntityData_t::colliderData.find(selectedEntity[0]->colliderDamageTypes)
								!= EditorEntityData_t::colliderData.end() )
							{
								if ( EditorEntityData_t::colliderData[selectedEntity[0]->colliderDamageTypes].hasOverride("model") )
								{
									model = EditorEntityData_t::colliderData[selectedEntity[0]->colliderDamageTypes].getOverride("model");
								}
							}
							snprintf(tmpStr, sizeof(tmpStr), "Model: %s", modelFileNames[model].c_str());
							ttfPrintTextColor(ttf8, padx, pady, makeColorRGB(0, 255, 0), true, tmpStr);

							if ( EditorEntityData_t::colliderData.find(selectedEntity[0]->colliderDamageTypes)
								!= EditorEntityData_t::colliderData.end() )
							{

								auto& colliderData = EditorEntityData_t::colliderData[selectedEntity[0]->colliderDamageTypes];
								snprintf(tmpStr, sizeof(tmpStr), "Collider Type: %s", colliderData.name.c_str());
							}
							else
							{
								snprintf(tmpStr, sizeof(tmpStr), "Collider Type: ???");
							}
							ttfPrintTextColor(ttf8, padx, pady + 10, makeColorRGB(255, 255, 0), true, tmpStr);
							break;
						}
						case 3: //Items
							pady += 5;
							strcpy(tmpStr, itemNameStrings[selectedEntity[0]->skill[10]]);
							ttfPrintText(ttf8, padx, pady - 20, tmpStr);
							color = makeColorRGB(255, 255, 255);
							pady += 2;

							strcpy(tmpStr, "Status: ");
							ttfPrintTextColor(ttf8, padx, pady - 10, colorWhite, 1, tmpStr);
							switch ( (int)selectedEntity[0]->skill[11] )
							{
								case 1:
									strcpy(tmpStr, "Broken");
									color = makeColorRGB(255, 0, 0);
									break;
								case 2:
									strcpy(tmpStr, "Decrepit");
									color = makeColorRGB(200, 128, 0);
									break;
								case 3:
									strcpy(tmpStr, "Worn");
									color = makeColorRGB(255, 255, 0);
									break;
								case 4:
									strcpy(tmpStr, "Servicable");
									color = makeColorRGB(128, 200, 0);
									break;
								case 5:
									strcpy(tmpStr, "Excellent");
									color = makeColorRGB(0, 255, 0);
									break;
								default:
									strcpy(tmpStr, "?");
									color = makeColorRGB(0, 168, 255);
									break;
							}
							ttfPrintTextColor(ttf8, padx + 56, pady - 10, color, 1, tmpStr);

							strcpy(tmpStr, "Bless: ");
							ttfPrintTextColor(ttf8, padx, pady, colorWhite, 1, tmpStr);
							if ( selectedEntity[0]->skill[12] < 0 )
							{
								snprintf(tmpStr2, 10, "%d", selectedEntity[0]->skill[12]);
								color = makeColorRGB(255, 0, 0);
							}
							else if ( selectedEntity[0]->skill[12] == 0 )
							{
								snprintf(tmpStr2, 10, "%d", selectedEntity[0]->skill[12]);
								color = makeColorRGB(255, 255, 255);
							}
							else if ( selectedEntity[0]->skill[12] == 10 )
							{
								strcpy(tmpStr2, "?");
								color = makeColorRGB(0, 168, 255);
							}
							else
							{
								snprintf(tmpStr2, 10, "+%d", selectedEntity[0]->skill[12]);
								color = makeColorRGB(0, 255, 0);
							}
							ttfPrintTextColor(ttf8, padx + 48, pady, color, 1, tmpStr2);

							strcpy(tmpStr, "Qty: ");
							ttfPrintTextColor(ttf8, padx, pady + 10, colorWhite, 1, tmpStr);
							snprintf(tmpStr2, 10, "%d", selectedEntity[0]->skill[13]);
							ttfPrintTextColor(ttf8, padx + 32, pady + 10, colorWhite, 1, tmpStr2);

							pady += 2;
							strcpy(tmpStr, "Identified: ");
							ttfPrintTextColor(ttf8, padx, pady + 20, colorWhite, 1, tmpStr);
							if ( (int)selectedEntity[0]->skill[15] == 0 )
							{
								strcpy(tmpStr2, "No");
								color = makeColorRGB(255, 255, 0);
							}
							else if ( (int)selectedEntity[0]->skill[15] == 1 )
							{
								strcpy(tmpStr2, "Yes");
								color = makeColorRGB(0, 255, 0);
							}
							else
							{
								strcpy(tmpStr2, "?");
								color = makeColorRGB(0, 168, 255);
							}
							ttfPrintTextColor(ttf8, padx + 80, pady + 20, color, 1, tmpStr2);
							break;
						case 4: //summoning trap
							pady += 5;
							offsety = -40;
							strcpy(tmpStr, spriteEditorNameStrings[selectedEntity[0]->sprite]);
							ttfPrintText(ttf8, padx, pady + offsety, tmpStr);

							offsety += 10;
							strcpy(tmpStr, "Type: ");
							offsetx = (int)strlen(tmpStr) * 8 - 8;
							ttfPrintTextColor(ttf8, padx, pady + offsety, colorWhite, 1, tmpStr);
							strcpy(tmpStr2, monsterEditorNameStrings[entity->skill[0]]);
							ttfPrintText(ttf8, padx + offsetx, pady + offsety, tmpStr2);

							offsety += 10;
							strcpy(tmpStr, "Qty: ");
							offsetx = (int)strlen(tmpStr) * 8 - 8;
							ttfPrintTextColor(ttf8, padx, pady + offsety, colorWhite, 1, tmpStr);
							snprintf(tmpStr2, 10, "%d", selectedEntity[0]->skill[1]);
							ttfPrintText(ttf8, padx + offsetx, pady + offsety, tmpStr2);

							offsety += 10;
							strcpy(tmpStr, "Time: ");
							offsetx = (int)strlen(tmpStr) * 8 - 8;
							ttfPrintTextColor(ttf8, padx, pady + offsety, colorWhite, 1, tmpStr);
							snprintf(tmpStr2, 10, "%d", selectedEntity[0]->skill[2]);
							ttfPrintText(ttf8, padx + offsetx, pady + offsety, tmpStr2);

							offsety += 10;
							strcpy(tmpStr, "Amount: ");
							offsetx = (int)strlen(tmpStr) * 8 - 8;
							ttfPrintTextColor(ttf8, padx, pady + offsety, colorWhite, 1, tmpStr);
							snprintf(tmpStr2, 10, "%d", selectedEntity[0]->skill[3]);
							ttfPrintText(ttf8, padx + offsetx, pady + offsety, tmpStr2);

							offsety += 10;
							strcpy(tmpStr, "Power to: ");
							offsetx = (int)strlen(tmpStr) * 8 - 8;
							ttfPrintTextColor(ttf8, padx, pady + offsety, colorWhite, 1, tmpStr);
							if ( selectedEntity[0]->skill[4] == 1 )
							{
								strcpy(tmpStr2, "Spawn");
							}
							else
							{
								strcpy(tmpStr2, "Disable");
							}
							ttfPrintText(ttf8, padx + offsetx, pady + offsety, tmpStr2);

							offsety += 10;
							strcpy(tmpStr, "Stop Chance: ");
							offsetx = (int)strlen(tmpStr) * 8 - 8;
							ttfPrintTextColor(ttf8, padx, pady + offsety, colorWhite, 1, tmpStr);
							snprintf(tmpStr2, 10, "%d", selectedEntity[0]->skill[5]);
							ttfPrintText(ttf8, padx + offsetx, pady + offsety, tmpStr2);
							break;
						case 5: //power crystal
							pady += 5;
							offsety = -20;
							strcpy(tmpStr, spriteEditorNameStrings[selectedEntity[0]->sprite]);
							ttfPrintText(ttf8, padx, pady + offsety, tmpStr);

							offsety += 10;
							strcpy(tmpStr, "Facing: ");
							ttfPrintText(ttf8, padx, pady + offsety, tmpStr);
							offsetx = (int)strlen(tmpStr) * 8 - 8;
							switch ( (int)entity->yaw )
							{
								case 0:
									strcpy(tmpStr2, "EAST");
									break;
								case 1:
									strcpy(tmpStr2, "SOUTH");
									break;
								case 2:
									strcpy(tmpStr2, "WEST");
									break;
								case 3:
									strcpy(tmpStr2, "NORTH");
									break;
								default:
									strcpy(tmpStr2, "Invalid");
									break;

							}
							ttfPrintText(ttf8, padx + offsetx, pady + offsety, tmpStr2);

							offsety += 10;
							strcpy(tmpStr, "Nodes: ");
							offsetx = (int)strlen(tmpStr) * 8 - 8;
							ttfPrintTextColor(ttf8, padx, pady + offsety, colorWhite, 1, tmpStr);
							snprintf(tmpStr2, 10, "%d", selectedEntity[0]->crystalNumElectricityNodes);
							ttfPrintText(ttf8, padx + offsetx, pady + offsety, tmpStr2);

							offsety += 10;
							strcpy(tmpStr, "Rotation: ");
							offsetx = (int)strlen(tmpStr) * 8 - 8;
							ttfPrintTextColor(ttf8, padx, pady + offsety, colorWhite, 1, tmpStr);
							switch ( (int)entity->crystalTurnReverse )
							{
								case 0:
									strcpy(tmpStr2, "Clockwise");
									break;
								case 1:
									strcpy(tmpStr2, "Anti-Clockwise");
									break;
								default:
									strcpy(tmpStr2, "Invalid");
									break;

							}
							ttfPrintText(ttf8, padx + offsetx, pady + offsety, tmpStr2);

							offsety += 10;
							strcpy(tmpStr, "Spell to Activate: ");
							offsetx = (int)strlen(tmpStr) * 8 - 8;
							ttfPrintTextColor(ttf8, padx, pady + offsety, colorWhite, 1, tmpStr);
							switch ( (int)entity->crystalSpellToActivate )
							{
								case 0:
									strcpy(tmpStr2, "No");
									break;
								case 1:
									strcpy(tmpStr2, "Yes");
									break;
								default:
									strcpy(tmpStr2, "Invalid");
									break;

							}
							ttfPrintText(ttf8, padx + offsetx, pady + offsety, tmpStr2);
							break;
						case 16:
						case 13:
						{
							char buf[256] = "";
							int totalChars = 0;
							for ( int i = (spriteType == 16 ? 4 : 8); i < 60; ++i )
							{
								if ( selectedEntity[0]->skill[i] != 0 && i != 28 ) // skill[28] is circuit status.
								{
									for ( int c = 0; c < 4; ++c )
									{
										if ( static_cast<char>((selectedEntity[0]->skill[i] >> (c * 8)) & 0xFF) == '\0'
											&& i != 59 && selectedEntity[0]->skill[i + 1] != 0 )
										{
											// don't add '\0' termination unless the next skill slot is empty as we have more data to read.
										}
										else
										{
											buf[totalChars] = static_cast<char>((selectedEntity[0]->skill[i] >> (c * 8)) & 0xFF);
											++totalChars;
										}
									}
								}
							}
							if ( buf[totalChars] != '\0' )
							{
								buf[totalChars] = '\0';
							}
							std::vector<std::string> lines;
							lines.push_back(spriteEditorNameStrings[selectedEntity[0]->sprite]);

							strncpy(tmpStr, buf, 48);
							if ( strcmp(tmpStr, "") )
							{
								lines.push_back(tmpStr);
							}
							strncpy(tmpStr, buf + 48, 48);
							if ( strcmp(tmpStr, "") )
							{
								lines.push_back(tmpStr);
							}
							strncpy(tmpStr, buf + 96, 48);
							if ( strcmp(tmpStr, "") )
							{
								lines.push_back(tmpStr);
							}
							strncpy(tmpStr, buf + 144, 48);
							if ( strcmp(tmpStr, "") )
							{
								lines.push_back(tmpStr);
							}
							strncpy(tmpStr, buf + 192, 48);
							if ( strcmp(tmpStr, "") )
							{
								lines.push_back(tmpStr);
							}
							if ( lines.size() > 3 )
							{
								offsety -= (lines.size() - 2) * 5;
							}

							size_t longestLine = 0;
							for ( auto it : lines )
							{
								longestLine = std::max(longestLine, strlen(it.c_str()));
							}

							SDL_Rect tooltip;
							tooltip.x = padx + offsetx - 4;
							tooltip.w = TTF8_WIDTH * (int)longestLine + 8;
							tooltip.y = pady + offsety - 4;
							tooltip.h = (int)lines.size() * TTF8_HEIGHT + 8;

							if ( lines.size() <= 1 )
							{
								offsety += 20;
							}

							if ( spriteType == 13 )
							{
								if ( modelFileNames.find(selectedEntity[0]->floorDecorationModel) != modelFileNames.end() )
								{
									snprintf(tmpStr, sizeof(tmpStr), "Model: %s", modelFileNames[selectedEntity[0]->floorDecorationModel].c_str());
									if ( lines.size() > 1 )
									{
										ttfPrintTextColor(ttf8, padx + offsetx, tooltip.y - 16, makeColorRGB(0, 255, 0), true, tmpStr);
									}
									else
									{
										ttfPrintTextColor(ttf8, padx + offsetx, pady + offsety - 10, makeColorRGB(0, 255, 0), true, tmpStr);
									}
								}
								else
								{
									if ( lines.size() > 1 )
									{
										ttfPrintText(ttf8, padx + offsetx, tooltip.y - 16, "Model: Invalid Index");
									}
									else
									{
										ttfPrintText(ttf8, padx + offsetx, pady + offsety - 10, "Model: Invalid Index");
									}
								}
							}

							if ( lines.size() > 1 )
							{
								drawTooltip(&tooltip);
							}
							for ( auto it : lines )
							{
								ttfPrintText(ttf8, padx + offsetx, pady + offsety, it.c_str());
								offsety += 10;
							}
						}
							break;
						default:
							strcpy(tmpStr, spriteEditorNameStrings[selectedEntity[0]->sprite]);
							ttfPrintText(ttf8, padx, pady + 20, tmpStr);
							break;

					}
				}
				else if ( (omousex / TEXTURESIZE) * 32 == pos.x
						&& (omousey / TEXTURESIZE) * 32 == pos.y
						&& selectedEntity[0] == NULL
						&& entity->sprite < spriteEditorNameStrings.size()
						&& hovertext
						)
				{
					// handle mouseover sprite name tooltip in main editor screen
					int padx = pos.x + 10;
					int pady = pos.y - 20;
					int spriteType = checkSpriteType(entity->sprite);
					//offsety = 0;
					Stat* tmpStats = nullptr;
					if ( entity->structuralMapLayer() != drawlayer )
					{
						ttfPrintTextFormatted(
							ttf8,
							padx,
							pady - offsety,
							"Map layer: %d",
							entity->structuralMapLayer() + 1
						);
						offsety += 10;
					}
					if ( spriteType == 1 )
					{
						tmpStats = entity->getStats();
						if ( tmpStats != nullptr )
						{
							if ( strcmp(tmpStats->name, "") != 0 )
							{
								ttfPrintText(ttf8, padx, pady - offsety, tmpStats->name);
								offsety += 10;
							}
							ttfPrintText(ttf8, padx, pady - offsety, spriteEditorNameStrings[entity->sprite]);
							offsety += 10;
						}
					}
					else if ( spriteType == 3 )
					{
						ttfPrintText(ttf8, padx, pady - offsety, itemNameStrings[entity->skill[10]]);
						offsety += 10;
					}
					else
					{
						ttfPrintText(ttf8, padx, pady - offsety, spriteEditorNameStrings[entity->sprite]);
						offsety += 10;
					}
				}
			}
		}
	}
#endif
}

/*-------------------------------------------------------------------------------

	drawGrid

	Draws a white line grid for the tile map

-------------------------------------------------------------------------------*/

void drawGrid(int camx, int camy)
{
	Uint32 color = makeColorRGB(127, 127, 127);
	drawLine(-camx, (map.height << TEXTUREPOWER) - camy, (map.width << TEXTUREPOWER) - camx, (map.height << TEXTUREPOWER) - camy, color, 255);
	drawLine((map.width << TEXTUREPOWER) - camx, -camy, (map.width << TEXTUREPOWER) - camx, (map.height << TEXTUREPOWER) - camy, color, 255);
	for ( int y = 0; y < map.height; y++ )
	{
		for ( int x = 0; x < map.width; x++ )
		{
			drawLine((x << TEXTUREPOWER) - camx, (y << TEXTUREPOWER) - camy, ((x + 1) << TEXTUREPOWER) - camx, (y << TEXTUREPOWER) - camy, color, 255);
			drawLine((x << TEXTUREPOWER) - camx, (y << TEXTUREPOWER) - camy, (x << TEXTUREPOWER) - camx, ((y + 1) << TEXTUREPOWER) - camy, color, 255);
		}
	}
}

/*-------------------------------------------------------------------------------

	drawEditormap

	Draws a minimap in the upper right corner of the screen to represent
	the screen's position relative to the rest of the level

-------------------------------------------------------------------------------*/

void drawEditormap(long camx, long camy)
{
	SDL_Rect src, osrc;

	src.x = xres - 120;
	src.y = 24;
	src.w = 112;
	src.h = 112;
	drawRect(&src, makeColorRGB(0, 0, 0), 255);

	// initial box dimensions
	src.x = (xres - 120) + (((real_t)camx / TEXTURESIZE) * 112.0) / map.width;
	src.y = 24 + (((real_t)camy / TEXTURESIZE) * 112.0) / map.height;
	src.w = (112.0 / map.width) * ((real_t)xres / TEXTURESIZE);
	src.h = (112.0 / map.height) * ((real_t)yres / TEXTURESIZE);

	// clip at left edge
	if ( src.x < xres - 120 )
	{
		src.w -= (xres - 120) - src.x;
		src.x = xres - 120;
	}

	// clip at right edge
	if ( src.x + src.w > xres - 8 )
	{
		src.w = xres - 8 - src.x;
	}

	// clip at top edge
	if ( src.y < 24 )
	{
		src.h -= 24 - src.y;
		src.y = 24;
	}

	// clip at bottom edge
	if ( src.y + src.h > 136 )
	{
		src.h = 136 - src.y;
	}

	osrc.x = src.x + 1;
	osrc.y = src.y + 1;
	osrc.w = src.w - 2;
	osrc.h = src.h - 2;
	drawRect(&src, makeColorRGB(255, 255, 255), 255);
	drawRect(&osrc, makeColorRGB(0, 0, 0), 255);
}

/*-------------------------------------------------------------------------------

	drawWindow / drawDepressed

	Draws a rectangular box that fills the area inside the given screen
	coordinates

-------------------------------------------------------------------------------*/

void drawWindow(int x1, int y1, int x2, int y2)
{
	SDL_Rect src;

	src.x = x1;
	src.y = y1;
	src.w = x2 - x1;
	src.h = y2 - y1;
	drawRect(&src, makeColorRGB(160, 160, 192), 255);
	src.x = x1 + 1;
	src.y = y1 + 1;
	src.w = x2 - x1 - 1;
	src.h = y2 - y1 - 1;
	drawRect(&src, makeColorRGB(96, 96, 128), 255);
	src.x = x1 + 1;
	src.y = y1 + 1;
	src.w = x2 - x1 - 2;
	src.h = y2 - y1 - 2;
	drawRect(&src, makeColorRGB(128, 128, 160), 255);
}

void drawDepressed(int x1, int y1, int x2, int y2)
{
	SDL_Rect src;

	src.x = x1;
	src.y = y1;
	src.w = x2 - x1;
	src.h = y2 - y1;
	drawRect(&src, makeColorRGB(96, 96, 128), 255);
	src.x = x1 + 1;
	src.y = y1 + 1;
	src.w = x2 - x1 - 1;
	src.h = y2 - y1 - 1;
	drawRect(&src, makeColorRGB(160, 160, 192), 255);
	src.x = x1 + 1;
	src.y = y1 + 1;
	src.w = x2 - x1 - 2;
	src.h = y2 - y1 - 2;
	drawRect(&src, makeColorRGB(128, 128, 160), 255);
}

void drawWindowFancy(int x1, int y1, int x2, int y2)
{
    auto white = getCachedWhiteImage();
    auto backdrop = getCachedFancyWindowImage();
    
    white->drawColor(nullptr, SDL_Rect{x1, y1, x2 - x1, y2 - y1},
         SDL_Rect{0, 0, xres, yres}, makeColorRGB(63, 63, 63));
    
    white->drawColor(nullptr, SDL_Rect{x1 + 1, y1 + 1, x2 - x1 - 2, y2 - y1 - 2},
         SDL_Rect{0, 0, xres, yres}, makeColorRGB(127, 127, 127));
    
    backdrop->drawColor(nullptr, SDL_Rect{x1 + 2, y1 + 2, x2 - x1 - 4, y2 - y1 - 4},
         SDL_Rect{0, 0, xres, yres}, makeColorRGB(191, 191, 191));
}

/*-------------------------------------------------------------------------------

	ttfPrintText / ttfPrintTextColor

	Prints an unformatted utf8 string to the screen, returning the width of
	the message surface in pixels. ttfPrintTextColor() also takes a 32-bit
	color argument

-------------------------------------------------------------------------------*/

SDL_Rect ttfPrintTextColor( TTF_Font* font, int x, int y, Uint32 color, bool outline, const char* str )
{
    const char* filename = "lang/en.ttf#12#1"; // default
    if (outline) {
        if (font == ttf8) {
            filename = "lang/en.ttf#12#1";
            x -= 1;
            y -= 1;
        }
        else if (font == ttf12) {
            filename = "lang/en.ttf#16#2";
            x -= 2;
            y -= 4;
        }
        else if (font == ttf16) {
            filename = "lang/en.ttf#22#2";
            x -= 2;
            y -= 4;
        }
    } else {
        if (font == ttf8) {
            filename = "lang/en.ttf#12#0";
        }
        else if (font == ttf12) {
            filename = "lang/en.ttf#16#0";
        }
        else if (font == ttf16) {
            filename = "lang/en.ttf#22#0";
        }
    }
	int w = 0;
	int h = 0;
	char buf[1024] = { '\0' };
    char* ptr = buf;
    snprintf(buf, sizeof(buf), "%s", str);
    for (int c = 0; c < sizeof(buf) && ptr[c] != '\0'; ++c) {
        if (ptr[c] == '\n') {
            ptr[c] = '\0';
            auto text = Text::get(ptr, filename, uint32ColorWhite, uint32ColorBlack);
            text->drawColor(SDL_Rect{0, 0, 0, 0}, SDL_Rect{x, y, 0, 0}, SDL_Rect{0, 0, xres, yres}, color);
			w = std::max(w, (int)text->getWidth());
			h = std::max(h, (int)text->getHeight());
            y += text->getHeight();
            ptr += c + 1;
        }
    }
	if (ptr < buf + sizeof(buf)) {
		auto text = Text::get(ptr, filename, uint32ColorWhite, uint32ColorBlack);
		text->drawColor(SDL_Rect{ 0, 0, 0, 0 }, SDL_Rect{ x, y, 0, 0 }, SDL_Rect{ 0, 0, xres, yres }, color);
		w = std::max(w, (int)text->getWidth());
		h = std::max(h, (int)text->getHeight());
	}
    return SDL_Rect{x, y, w, h};
}

static SDL_Rect errorRect = { 0 };

SDL_Rect ttfPrintText( TTF_Font* font, int x, int y, const char* str )
{
	if ( !str )
	{
		return errorRect;
	}
	return ttfPrintTextColor(font, x, y, 0xFFFFFFFF, true, str);
}

/*-------------------------------------------------------------------------------

	ttfPrintTextFormatted / ttfPrintTextFormattedColor

	Prints a formatted utf8 string to the screen using
	ttfPrintText / ttfPrintTextColor

-------------------------------------------------------------------------------*/

SDL_Rect ttfPrintTextFormattedColor( TTF_Font* font, int x, int y, Uint32 color, char const * const fmt, ... )
{
	char str[1024] = { 0 };

	if ( !fmt )
	{
		return errorRect;
	}

	// format the string
	va_list argptr;
	va_start( argptr, fmt );
	vsnprintf( str, 1023, fmt, argptr );
	va_end( argptr );

	// print the text
	return ttfPrintTextColor(font, x, y, color, true, str);
}

SDL_Rect ttfPrintTextFormatted( TTF_Font* font, int x, int y, char const * const fmt, ... )
{
	char str[1024] = { 0 };

	if ( !fmt )
	{
		return errorRect;
	}

	// format the string
	va_list argptr;
	va_start( argptr, fmt );
	vsnprintf( str, 1023, fmt, argptr );
	va_end( argptr );

	// print the text
	return ttfPrintTextColor(font, x, y, 0xFFFFFFFF, true, str);
}

/*-------------------------------------------------------------------------------

	printText

	Prints unformatted text to the screen using a font bitmap

-------------------------------------------------------------------------------*/

void printText( SDL_Surface* font_bmp, int x, int y, const char* str )
{
	int c;
	int numbytes;
	SDL_Rect src, dest, odest;

	if ( strlen(str) > 2048 )
	{
		printlog("error: buffer overflow in printText\n");
		return;
	}

	// format the string
	numbytes = (int)strlen(str);

	// define font dimensions
	dest.x = x;
	dest.y = y;
	dest.w = font_bmp->w / 16;
	src.w = font_bmp->w / 16;
	dest.h = font_bmp->h / 16;
	src.h = font_bmp->h / 16;

	// print the characters in the string
	for ( c = 0; c < numbytes; c++ )
	{
		src.x = (str[c] * src.w) % font_bmp->w;
		src.y = (int)((str[c] * src.w) / font_bmp->w) * src.h;
		if ( str[c] != 10 && str[c] != 13 )   // LF/CR
		{
			odest.x = dest.x;
			odest.y = dest.y;
			drawImage( font_bmp, &src, &dest );
			dest.x = odest.x + src.w;
			dest.y = odest.y;
		}
		else if ( str[c] == 10 )
		{
			dest.x = x;
			dest.y += src.h;
		}
	}
}

/*-------------------------------------------------------------------------------

	printTextFormatted

	Prints formatted text to the screen using a font bitmap

-------------------------------------------------------------------------------*/

void debugPrintText(int x, int y, const SDL_Rect& viewport, char const * const fmt, ...)
{
    const auto font = font16x16_bmp;

	// format the string
	va_list argptr;
	va_start(argptr, fmt);
	char str[1024] = {'\0'};
	int size = vsnprintf(str, sizeof(str), fmt, argptr);
	va_end(argptr);

	// define font dimensions
    SDL_Rect src, dest;
	dest.x = x;
	dest.y = y;
	dest.w = font->w / 16;
	dest.h = font->h / 16;
	src.w = font->w / 16;
	src.h = font->h / 16;

	// print the characters in the string
	for (int c = 0; c < size; ++c) {
		src.x = (str[c] * src.w) % font->w;
		src.y = (int)((str[c] * src.w) / font->w) * src.h;
		if (str[c] != '\n' && str[c] != '\r') {
            SDL_Rect odest;
			odest.x = dest.x;
			odest.y = dest.y;
            Image::draw(texid[(long int)font->userdata], font->w, font->h,
                &src, dest, viewport, 0xffffffff);
			dest.x = odest.x + src.w;
			dest.y = odest.y;
		}
		else if (str[c] == '\n') {
			dest.x = x;
			dest.y += src.h;
		}
	}
}

void printTextFormatted( SDL_Surface* font_bmp, int x, int y, char const * const fmt, ... )
{
	int c;
	int numbytes;
	char str[1024] = { 0 };
	va_list argptr;
	SDL_Rect src, dest, odest;

	// format the string
	va_start( argptr, fmt );
	numbytes = vsnprintf( str, 1023, fmt, argptr );
	va_end( argptr );

	// define font dimensions
	dest.x = x;
	dest.y = y;
	dest.w = font_bmp->w / 16;
	src.w = font_bmp->w / 16;
	dest.h = font_bmp->h / 16;
	src.h = font_bmp->h / 16;

	// print the characters in the string
	for ( c = 0; c < numbytes; c++ )
	{
		src.x = (str[c] * src.w) % font_bmp->w;
		src.y = (int)((str[c] * src.w) / font_bmp->w) * src.h;
		if ( str[c] != 10 && str[c] != 13 )   // LF/CR
		{
			odest.x = dest.x;
			odest.y = dest.y;
			drawImage( font_bmp, &src, &dest );
			dest.x = odest.x + src.w;
			dest.y = odest.y;
		}
		else if ( str[c] == 10 )
		{
			dest.x = x;
			dest.y += src.h;
		}
	}
}

/*-------------------------------------------------------------------------------

	printTextFormattedAlpha

	Prints formatted text to the screen using a font bitmap and taking an
	alpha value.

-------------------------------------------------------------------------------*/

void printTextFormattedAlpha(SDL_Surface* font_bmp, int x, int y, Uint8 alpha, char const * const fmt, ...)
{
    // deprecated
}

/*-------------------------------------------------------------------------------

	printTextFormattedColor

	Prints formatted text to the screen using a font bitmap and taking a
	32-bit color value

-------------------------------------------------------------------------------*/

void printTextFormattedColor(SDL_Surface* font_bmp, int x, int y, Uint32 color, char const * const fmt, ...)
{
	int c;
	int numbytes;
	char str[1024] = { 0 };
	va_list argptr;
	SDL_Rect src, dest, odest;

	// format the string
	va_start( argptr, fmt );
	numbytes = vsnprintf( str, 1023, fmt, argptr );
	va_end( argptr );

	// define font dimensions
	dest.x = x;
	dest.y = y;
	dest.w = font_bmp->w / 16;
	src.w = font_bmp->w / 16;
	dest.h = font_bmp->h / 16;
	src.h = font_bmp->h / 16;

	// print the characters in the string
	for ( c = 0; c < numbytes; c++ )
	{
		src.x = (str[c] * src.w) % font_bmp->w;
		src.y = (int)((str[c] * src.w) / font_bmp->w) * src.h;
		if ( str[c] != 10 && str[c] != 13 )   // LF/CR
		{
			odest.x = dest.x;
			odest.y = dest.y;
			drawImageColor( font_bmp, &src, &dest, color );
			dest.x = odest.x + src.w;
			dest.y = odest.y;
		}
		else if ( str[c] == 10 )
		{
			dest.x = x;
			dest.y += src.h;
		}
	}
}

/*-------------------------------------------------------------------------------

	printTextFormattedColor

	Prints formatted text to the screen using a font bitmap, while coloring,
	rotating, and scaling it

-------------------------------------------------------------------------------*/

void printTextFormattedFancy(SDL_Surface* font_bmp, int x, int y, Uint32 color, real_t angle, real_t scale, char* fmt, ...)
{
	// deprecated
}

/*-------------------------------------------------------------------------------

	draws a tooltip

	Draws a tooltip box

-------------------------------------------------------------------------------*/

void drawTooltip(SDL_Rect* src, Uint32 optionalColor)
{
	Uint32 color = makeColorRGB(0, 192, 255);
	if ( optionalColor == 0 )
	{
		drawRect(src, 0, 250);
	}
	else
	{
		color = optionalColor;
	}
	drawLine(src->x, src->y, src->x + src->w, src->y, color, 255);
	drawLine(src->x, src->y + src->h, src->x + src->w, src->y + src->h, color, 255);
	drawLine(src->x, src->y, src->x, src->y + src->h, color, 255);
	drawLine(src->x + src->w, src->y, src->x + src->w, src->y + src->h, color, 255);
}

void getColor(Uint32 color, uint8_t* r, uint8_t* g, uint8_t* b, uint8_t* a) {
	r ? (*r = (color & 0x000000ff) >> 0) : 0;
	g ? (*g = (color & 0x0000ff00) >> 8) : 0;
	b ? (*b = (color & 0x00ff0000) >> 16) : 0;
	a ? (*a = (color & 0xff000000) >> 24) : 0;
}

struct BehindCameraFrustum
{
	real_t cameraX = 0.0;
	real_t cameraY = 0.0;
	float forwardX = 1.f;
	float forwardY = 0.f;
	float fovCosine = 0.f;
	float fovCosineSquared = 0.f;
};

static BehindCameraFrustum makeBehindCameraFrustum(const view_t& camera)
{
	const float a = camera.ang;
	const float aspect = (float)camera.winw / (float)camera.winh;
	// VR renders each eye from a moving head pose. Keep more neighboring
	// columns available so turning or leaning does not expose CPU-culling gaps;
	// retain the existing desktop margin and behavior exactly.
	// A headset can expose neighboring world columns while the player turns or
	// leans, and this legacy solver has no vertical/roll component. Keep the VR
	// cone deliberately conservative; depth testing still removes geometry that
	// is actually behind walls. Desktop retains the historical margin below.
	// A VR eye can look anywhere around the body during one frame sequence.
	// Do not discard map columns solely because they fall outside the legacy
	// horizontal camera cone; the structural ray/visibility tests below still
	// perform occlusion, while this prevents head turns from exposing holes.
	const float occlusionFovDegrees = camera.externalRenderTarget
		? 360.f
		: std::max(150.f, ((float)fov + 30.f) * aspect);
	const float wfov = occlusionFovDegrees * ((float)PI) / 180.f;

	BehindCameraFrustum frustum;
	frustum.cameraX = camera.x;
	frustum.cameraY = camera.y;
	frustum.forwardX = cosf(a);
	frustum.forwardY = sinf(a);
	frustum.fovCosine = cosf(wfov * 0.5f);
	frustum.fovCosineSquared = frustum.fovCosine * frustum.fovCosine;
	return frustum;
}

static bool behindCamera(const BehindCameraFrustum& frustum, real_t x, real_t y)
{
    const float dx = x - frustum.cameraX;
    const float dy = y - frustum.cameraY;
    const float len2 = dx*dx + dy*dy;
    if (len2 < 4) {
        return false;
    }

	// Compare the unnormalized dot product against the FOV boundary without
	// normalizing every tile direction. The sign branches preserve the result
	// for both normal and unusually wide FOVs.
	const float dotNumerator = frustum.forwardX * dx + frustum.forwardY * dy;
	if ( frustum.fovCosine > 0.0f )
	{
		if ( dotNumerator <= 0.0f )
		{
			return true;
		}
		return dotNumerator * dotNumerator
			< frustum.fovCosineSquared * len2;
	}
	if ( frustum.fovCosine < 0.0f )
	{
		if ( dotNumerator >= 0.0f )
		{
			return false;
		}
		return dotNumerator * dotNumerator
			> frustum.fovCosineSquared * len2;
	}
	return dotNumerator < 0.0f;
}

bool behindCamera(const view_t& camera, real_t x, real_t y)
{
	// Entity and tile culling query the same camera many times per render pass.
	// Cache the frustum inputs so repeated queries do not recompute sin/cos for
	// every entity or map column. The camera pointer is part of the key because
	// split-screen and VR passes use distinct view objects.
	static thread_local const view_t* cachedCamera = nullptr;
	static thread_local real_t cachedCameraX = 0.0;
	static thread_local real_t cachedCameraY = 0.0;
	static thread_local real_t cachedAngle = 0.0;
	static thread_local int cachedWindowWidth = 0;
	static thread_local int cachedWindowHeight = 0;
	static thread_local real_t cachedFov = 0.0;
	static thread_local bool cachedExternalRenderTarget = false;
	static thread_local BehindCameraFrustum cachedFrustum;
	if ( cachedCamera != &camera
		|| cachedCameraX != camera.x
		|| cachedCameraY != camera.y
		|| cachedAngle != camera.ang
		|| cachedWindowWidth != camera.winw
		|| cachedWindowHeight != camera.winh
		|| cachedFov != fov
		|| cachedExternalRenderTarget != camera.externalRenderTarget )
	{
		cachedCamera = &camera;
		cachedCameraX = camera.x;
		cachedCameraY = camera.y;
		cachedAngle = camera.ang;
		cachedWindowWidth = camera.winw;
		cachedWindowHeight = camera.winh;
		cachedFov = fov;
		cachedExternalRenderTarget = camera.externalRenderTarget;
		cachedFrustum = makeBehindCameraFrustum(camera);
	}
	return behindCamera(cachedFrustum, x, y);
}

static constexpr int LEGACY_OCCLUSION_LAYER_COUNT = 3;

static inline int rendererLegacyBandStart(
    const map_t& map,
    PlayableFloorId playableFloor)
{
    if ( map.playableFloorUsesAuthoredLayerStack(playableFloor) )
    {
        return std::max(
            0,
            std::min(
                static_cast<int>(playableFloor),
                MAPLAYERS - LEGACY_OCCLUSION_LAYER_COUNT
            )
        );
    }
    return 0;
}

static inline Uint32 rendererLegacyBandMask(
    const map_t& map,
    PlayableFloorId playableFloor)
{
    const int firstLayer = rendererLegacyBandStart(map, playableFloor);
    Uint32 mask = 0;
    for ( int offset = 0; offset < LEGACY_OCCLUSION_LAYER_COUNT; ++offset )
    {
        mask |= static_cast<Uint32>(1u) << (firstLayer + offset);
    }
    return mask;
}

static inline bool testTileOccludes(
    const map_t& map,
    int index,
    const Sint32* floorTiles,
    const int firstLayer)
{
    assert(index >= 0 && index <= map.width * map.height * MAPLAYERS - MAPLAYERS);
    if ( !floorTiles )
    {
        return true;
    }

    /*
     * Z3.3D: the legacy 2D occlusion ray follows the camera's active authored
     * structural band. Floor N views authored layers N/N+1/N+2 as its
     * floor/wall/ceiling instead of permanently testing 0/1/2.
     */
    const Sint32 floorTile = floorTiles[index + firstLayer + FLOORLAYER];
    const Sint32 obstacleTile = floorTiles[index + firstLayer + OBSTACLELAYER];
    const Sint32 ceilingTile = floorTiles[index + firstLayer + CEILINGLAYER];

    return floorTile != 0
        && obstacleTile != 0
        && ceilingTile != 0
        && floorTile != TRANSPARENT_TILE
        && obstacleTile != TRANSPARENT_TILE
        && ceilingTile != TRANSPARENT_TILE;
}

static Uint32 rendererColumnOcclusionMask(
	const map_t& map,
	int x,
	int y,
	const Uint32 legacyBandMask,
	const Uint32 layeredMask,
	const Sint32* floorTiles
)
{
	if ( x < 0
        || y < 0
        || x >= map.width
        || y >= map.height )
    {
        return layeredMask;
    }

    const int baseIndex =
        y * MAPLAYERS
        + x * MAPLAYERS * map.height;
	if ( !floorTiles )
    {
        return layeredMask;
    }

    Uint32 solidLayers = 0;
    for ( int groupStart = 0; groupStart < MAPLAYERS; groupStart += 4 )
    {
        const Uint32 groupMask =
            (layeredMask >> groupStart) & 0x0fu;
        if ( groupMask == 0 )
        {
            continue;
        }
        for ( int offset = 0; offset < 4; ++offset )
        {
            const Uint32 layerBit =
                static_cast<Uint32>(1u) << (groupStart + offset);
            if ( !(groupMask & (static_cast<Uint32>(1u) << offset)) )
            {
                continue;
            }
            const Sint32 tile = floorTiles[baseIndex + groupStart + offset];
            if ( tile != 0 && tile != TRANSPARENT_TILE )
            {
                solidLayers |= layerBit;
            }
        }
    }

    /*
     * camera.vismap owns the active three-layer band. Every other absolute
     * authored layer keeps the exact height-aware ray mask, including lower
     * structure that remains visible beneath an upstairs player. A solid
     * layered tile also exposes the layer immediately below it, matching the
     * per-layer expansion used by the original loop.
     */
    const Uint32 nonLegacySolidLayers = solidLayers & layeredMask;
    return (nonLegacySolidLayers | (nonLegacySolidLayers >> 1))
        & layeredMask;
}

static Uint32 rendererVisibilityRay(
	const map_t& map,
	int startX,
	int startY,
	int destinationX,
	int destinationY,
	const Uint32 layeredBandMask,
	const Uint32* columnOcclusionMasks
)
{
	int x = startX;
	int y = startY;

	const int dx =
		abs(destinationX - startX);

	const int dy =
		abs(destinationY - startY);

	const int stepX =
		startX < destinationX
			? 1
			: -1;

	const int stepY =
		startY < destinationY
			? 1
			: -1;

	int error = dx - dy;

	Uint32 blockedLayers = 0;

	while ( x != destinationX
		|| y != destinationY )
	{
		const int doubledError =
			error * 2;

		if ( doubledError > -dy )
		{
			error -= dy;
			x += stepX;
		}

		if ( doubledError < dx )
		{
			error += dx;
			y += stepY;
		}

		// The destination geometry must remain drawable.
		// Only tiles between the camera and destination block it.
		if ( x == destinationX
			&& y == destinationY )
		{
			break;
		}

		blockedLayers |= columnOcclusionMasks[
			static_cast<size_t>(y)
				+ static_cast<size_t>(x) * map.height
		];
		if ( blockedLayers == layeredBandMask )
		{
			break;
		}
	}

	return ~blockedLayers;
}
static void updateRendererVisibilityMap(
	const map_t& map,
	const view_t& camera,
	bool cullingDisabled
)
{
	auto& state =
		rendererVisibilityStates[
			&camera
		];

	const PlayableFloorId playableFloor = getCameraPlayableFloor(&camera);
	const size_t tileCount =
		static_cast<size_t>(map.width)
		* static_cast<size_t>(map.height);

	const bool visibilitySizeChanged = state.visibleLayers.size() != tileCount;
	state.visibleLayers.resize(
		tileCount
	);
	if ( visibilitySizeChanged )
	{
		state.visibilityDirty = true;
	}

	if ( cullingDisabled )
	{
		if ( state.visibilityAllLayers
			&& state.visibleLayers.size() == tileCount )
		{
			return;
		}

		bool visibilityChanged = visibilitySizeChanged;
		for ( size_t index = 0; index < state.visibleLayers.size(); ++index )
		{
			if ( state.visibleLayers[index] != 0xffffffffu )
			{
				visibilityChanged = true;
				state.visibleLayers[index] = 0xffffffffu;
			}
		}
		if ( visibilityChanged )
		{
			state.visibilityDirty = true;
		}
		state.visibilityAllLayers = true;

		return;
	}
	state.visibilityAllLayers = false;

	const int cameraX =
		std::min(
			std::max(
				0,
				static_cast<int>(camera.x)
			),
			static_cast<int>(map.width) - 1
		);

	const int cameraY =
		std::min(
			std::max(
				0,
				static_cast<int>(camera.y)
			),
			static_cast<int>(map.height) - 1
		);

	const Uint32 legacyBandMask =
		rendererLegacyBandMask(map, playableFloor);
	const Uint32 layeredBandMask = ~legacyBandMask;
	const Sint32* floorTiles = map.tilesForPlayableFloorRendering(playableFloor);
	const BehindCameraFrustum frustum = makeBehindCameraFrustum(camera);
	static thread_local std::vector<Uint32> columnOcclusionMasks;
	static thread_local const map_t* columnOcclusionCacheMap = nullptr;
	static thread_local const Sint32* columnOcclusionCacheTiles = nullptr;
	static thread_local Uint32 columnOcclusionCacheTick = 0;
	static thread_local unsigned int columnOcclusionCacheWidth = 0;
	static thread_local unsigned int columnOcclusionCacheHeight = 0;
	static thread_local PlayableFloorId columnOcclusionCacheFloor =
		DEFAULT_PLAYABLE_FLOOR;
	static thread_local Uint32 columnOcclusionCacheLegacyMask = 0;
	static thread_local bool columnOcclusionCacheInitialized = false;
	const bool columnOcclusionCacheValid =
		columnOcclusionCacheInitialized
		&& columnOcclusionCacheMap == &map
		&& columnOcclusionCacheTiles == floorTiles
		&& columnOcclusionCacheTick == ticks
		&& columnOcclusionCacheWidth == map.width
		&& columnOcclusionCacheHeight == map.height
		&& columnOcclusionCacheFloor == playableFloor
		&& columnOcclusionCacheLegacyMask == legacyBandMask;
	if ( !columnOcclusionCacheValid )
	{
		columnOcclusionMasks.resize(tileCount);
		for ( int x = 0; x < map.width; ++x )
		{
			const size_t columnBase = static_cast<size_t>(x) * map.height;
			for ( int y = 0; y < map.height; ++y )
			{
				columnOcclusionMasks[
					columnBase + static_cast<size_t>(y)
				] = rendererColumnOcclusionMask(
					map,
					x,
					y,
					legacyBandMask,
					layeredBandMask,
					floorTiles
				);
			}
		}
		columnOcclusionCacheMap = &map;
		columnOcclusionCacheTiles = floorTiles;
		columnOcclusionCacheTick = ticks;
		columnOcclusionCacheWidth = map.width;
		columnOcclusionCacheHeight = map.height;
		columnOcclusionCacheFloor = playableFloor;
		columnOcclusionCacheLegacyMask = legacyBandMask;
		columnOcclusionCacheInitialized = true;
	}

	for ( int x = 0;
		x < map.width;
		++x )
	{
		const size_t columnBase = static_cast<size_t>(x) * map.height;
		for ( int y = 0;
			y < map.height;
			++y )
		{
			const size_t index = columnBase + static_cast<size_t>(y);

			if ( behindCamera(
				frustum,
				static_cast<real_t>(x) + 0.5,
				static_cast<real_t>(y) + 0.5
			) )
			{
				if ( state.visibleLayers[index] != 0u )
				{
					state.visibilityDirty = true;
				}
				state.visibleLayers[index] = 0;
				continue;
			}

			/*
			 * Hybrid visibility:
			 * - the camera floor's three-layer structural band uses the proven
			 *   legacy 2D occlusion map and its conservative expansion;
			 * - every other authored layer uses the exact per-height ray mask.
			 *
			 * This restores long-hallway floor/wall/ceiling rendering without
			 * allowing a ground-floor wall to cull a tower above it.
			 */
			const Uint32 legacyVisibility =
				camera.vismap[index]
					? legacyBandMask
					: 0u;

			const Uint32 layeredVisibility =
				rendererVisibilityRay(
					map,
					cameraX,
					cameraY,
					x,
					y,
					layeredBandMask,
					columnOcclusionMasks.data()
				)
				& layeredBandMask;

			const Uint32 visibility =
				legacyVisibility
					| layeredVisibility;
			if ( state.visibleLayers[index] != visibility )
			{
				state.visibilityDirty = true;
			}
			state.visibleLayers[index] = visibility;
		}
	}

	/*
	 * Do not expand the per-layer visibility map into neighbouring columns.
	 * The destination wall itself is already visible because the ray test
	 * excludes destination geometry from the blocker set. Expanding masks by
	 * one tile caused high layers from the far side of a closed wall to become
	 * drawable and produced the cyan/teal geometry leaks seen while turning.
	 * The legacy 2D camera.vismap retains its own conservative expansion for
	 * chunk fade-in; the shader-level layer mask remains exact.
	 */
}
void bindRendererVisibilityMap(
	const view_t& camera,
	const map_t& map
)
{
	auto stateIterator =
		rendererVisibilityStates.find(
			&camera
		);

	if ( stateIterator
		== rendererVisibilityStates.end() )
	{
		// Conservative fallback: never hide geometry if the CPU
		// visibility pass has not run yet.
		updateRendererVisibilityMap(
			map,
			camera,
			true
		);

		stateIterator =
			rendererVisibilityStates.find(
				&camera
			);
	}

	auto& state =
		stateIterator->second;

	const size_t tileCount =
		static_cast<size_t>(map.width)
		* static_cast<size_t>(map.height);

	const size_t atlasPixelCount =
		tileCount
		* static_cast<size_t>(MAPLAYERS);

	const bool dimensionsChanged =
		!state.textureAllocated
		|| state.width != map.width
		|| state.height != map.height;

	if ( state.texture == 0 )
	{
		GL_CHECK_ERR(
			glGenTextures(
				1,
				&state.texture
			)
		);
	}

	GL_CHECK_ERR(
		glActiveTexture(
			GL_TEXTURE3
		)
	);

	GL_CHECK_ERR(
		glBindTexture(
			GL_TEXTURE_2D,
			state.texture
		)
	);

	if ( !state.visibilityDirty && !dimensionsChanged )
	{
		GL_CHECK_ERR(
			glActiveTexture(
				GL_TEXTURE0
			)
		);
		return;
	}

	state.texturePixels.resize(
		atlasPixelCount
	);

	for ( int layer = 0;
		layer < MAPLAYERS;
		++layer )
	{
		const Uint32 layerBit =
			static_cast<Uint32>(1u)
				<< layer;
		const size_t layerOffset =
			static_cast<size_t>(layer)
				* map.width
				* map.height;

		for ( int y = 0;
			y < map.height;
			++y )
		{
			size_t visibilityIndex = static_cast<size_t>(y);
			size_t textureIndex = layerOffset
			+ static_cast<size_t>(y) * map.width;
			for ( int x = 0;
				x < map.width;
				++x, visibilityIndex += map.height, ++textureIndex )
			{
				state.texturePixels[
					textureIndex
				] =
					(
						state.visibleLayers[
							visibilityIndex
						] & layerBit
					)
					? 255
					: 0;
			}
		}
	}

	// GL_R8 has one byte per pixel. Alignment 1 is required for
	// maps whose width is not divisible by four.
	GL_CHECK_ERR(
		glPixelStorei(
			GL_UNPACK_ALIGNMENT,
			1
		)
	);

	if ( dimensionsChanged )
	{
		GL_CHECK_ERR(
			glTexImage2D(
				GL_TEXTURE_2D,
				0,
				GL_R8,
				static_cast<GLsizei>(
					map.width
				),
				static_cast<GLsizei>(
					map.height
						* MAPLAYERS
				),
				0,
				GL_RED,
				GL_UNSIGNED_BYTE,
				state.texturePixels.data()
			)
		);

		GL_CHECK_ERR(
			glTexParameteri(
				GL_TEXTURE_2D,
				GL_TEXTURE_WRAP_S,
				GL_CLAMP_TO_EDGE
			)
		);

		GL_CHECK_ERR(
			glTexParameteri(
				GL_TEXTURE_2D,
				GL_TEXTURE_WRAP_T,
				GL_CLAMP_TO_EDGE
			)
		);

		GL_CHECK_ERR(
			glTexParameteri(
				GL_TEXTURE_2D,
				GL_TEXTURE_MIN_FILTER,
				GL_NEAREST
			)
		);

		GL_CHECK_ERR(
			glTexParameteri(
				GL_TEXTURE_2D,
				GL_TEXTURE_MAG_FILTER,
				GL_NEAREST
			)
		);

		state.width = map.width;
		state.height = map.height;
		state.textureAllocated = true;
	}
	else
	{
		GL_CHECK_ERR(
			glTexSubImage2D(
				GL_TEXTURE_2D,
				0,
				0,
				0,
				static_cast<GLsizei>(
					map.width
				),
				static_cast<GLsizei>(
					map.height
						* MAPLAYERS
				),
				GL_RED,
				GL_UNSIGNED_BYTE,
				state.texturePixels.data()
			)
		);
	}
	state.visibilityDirty = false;

	GL_CHECK_ERR(
		glPixelStorei(
			GL_UNPACK_ALIGNMENT,
			4
		)
	);

	GL_CHECK_ERR(
		glActiveTexture(
			GL_TEXTURE0
		)
	);
}
bool rendererColumnHasVisibleGeometry(
	const Uint32* visibleLayers,
	const map_t& map,
	const Sint32* floorTiles,
	int x,
	int y
)
{
	if ( x < 0
		|| y < 0
		|| x >= map.width
		|| y >= map.height )
	{
		return false;
	}

	if ( !visibleLayers )
	{
		// Do not hide a chunk if visibility has not been generated.
		return true;
	}

	const size_t visibilityIndex =
		static_cast<size_t>(y)
		+ static_cast<size_t>(x)
			* map.height;

	const Uint32 visibleLayerMask =
		visibleLayers[visibilityIndex];
	if ( visibleLayerMask == 0 )
	{
		return false;
	}

	const int baseIndex =
		y * MAPLAYERS
		+ x * MAPLAYERS
			* map.height;
	if ( !floorTiles )
	{
		return false;
	}

	for ( int groupStart = 0; groupStart < MAPLAYERS; groupStart += 4 )
	{
		const Uint32 groupMask =
			(visibleLayerMask >> groupStart) & 0x0fu;
		if ( groupMask == 0 )
		{
			continue;
		}
		for ( int offset = 0; offset < 4; ++offset )
		{
			if ( !(groupMask & (static_cast<Uint32>(1u) << offset)) )
			{
				continue;
			}
			const Sint32 tile = floorTiles[baseIndex + groupStart + offset];
			if ( tile != 0 && tile != TRANSPARENT_TILE )
			{
				return true;
			}
		}
	}

	return false;
}
bool rendererColumnHasVisibleGeometry(
	const view_t& camera,
	const map_t& map,
	const Sint32* floorTiles,
	int x,
	int y
)
{
	return rendererColumnHasVisibleGeometry(
		rendererVisibilityLayers(camera),
		map,
		floorTiles,
		x,
		y
	);
}
const Uint32* rendererVisibilityLayers(const view_t& camera)
{
	const auto stateIterator = rendererVisibilityStates.find(&camera);
	if ( stateIterator == rendererVisibilityStates.end()
		|| stateIterator->second.visibleLayers.empty() )
	{
		return nullptr;
	}
	return stateIterator->second.visibleLayers.data();
}
bool rendererLayerIsVisible(
	const view_t& camera,
	const map_t& map,
	int x,
	int y,
	int layer
)
{
	const auto stateIterator =
		rendererVisibilityStates.find(
			&camera
		);
	return rendererLayerIsVisible(
		stateIterator == rendererVisibilityStates.end()
			? nullptr
			: &stateIterator->second,
		map,
		x,
		y,
		layer
	);
}
void occlusionCulling(map_t& map, view_t& camera)
{
	// cvars
#ifndef EDITOR
    static ConsoleVariable<bool> disabled("/skipculling", false);
	static ConsoleVariable<bool> disableInWalls("/disable_culling_in_walls", false);
#else
	static bool ed_disabled = false;
	static bool ed_disableInWalls = true;
    auto* disabled = &ed_disabled;
	auto* disableInWalls = &ed_disableInWalls;
#endif

	const int size = map.width * map.height;
	const PlayableFloorId playableFloor = getCameraPlayableFloor(&camera);
	/*
	 * Correctness gate: the legacy CPU solver projects columns into a mostly 2D
	 * mask. Once a map has a derived authored stack, that approximation can hide
	 * valid geometry both above and below the camera. Submit the complete stack
	 * from every camera floor and let normal depth/geometry provide occlusion.
	 * Legacy one-floor and explicit-FLOR maps retain the original CPU culling.
	 */
	const bool authoredStackWorld =
		map.playableFloorUsesAuthoredLayerStack(playableFloor)
		&& map.hasAuthoredPlayableFloorStack();
	bool rendererCullingDisabled =
		*disabled || authoredStackWorld;
if ( rendererCullingDisabled )
{
	const auto visibilityState = rendererVisibilityStates.find(&camera);
	const bool vismapAlreadyAllVisible = visibilityState != rendererVisibilityStates.end()
		&& visibilityState->second.visibilityAllLayers
		&& visibilityState->second.visibleLayers.size() == static_cast<size_t>(size);
	if ( !vismapAlreadyAllVisible )
	{
		memset(
			camera.vismap,
			1,
			sizeof(bool) * size
		);
	}

	updateRendererVisibilityMap(
		map,
		camera,
		true
	);

	return;
}

    const int camx = std::min(std::max(0, (int)camera.x), (int)map.width - 1);
    const int camy = std::min(std::max(0, (int)camera.y), (int)map.height - 1);
    const int firstLayer = rendererLegacyBandStart(map, playableFloor);
    const Sint32* floorTiles = map.tilesForPlayableFloorRendering(playableFloor);

    // don't do culling if camera in wall
if ( *disableInWalls )
{
	if ( map.tileAt(camx, camy, OBSTACLELAYER, playableFloor) != 0 )
	{
		memset(
			camera.vismap,
			1,
			sizeof(bool) * size
		);

		updateRendererVisibilityMap(
			map,
			camera,
			true
		);

		return;
	}
}

	static thread_local std::vector<Uint32> occlusionTileMarks;
	static thread_local std::vector<Uint8> occlusionTileValues;
	static thread_local Uint32 occlusionTileGeneration = 0;
	const size_t occlusionTileStorageSize = static_cast<size_t>(size) * MAPLAYERS;
	occlusionTileMarks.resize(occlusionTileStorageSize);
	occlusionTileValues.resize(occlusionTileStorageSize);
	static thread_local const map_t* occlusionTileCacheMap = nullptr;
	static thread_local const Sint32* occlusionTileCacheTiles = nullptr;
	static thread_local Uint32 occlusionTileCacheTick = 0;
	static thread_local int occlusionTileCacheWidth = 0;
	static thread_local int occlusionTileCacheHeight = 0;
	static thread_local int occlusionTileCacheFirstLayer = 0;
	static thread_local bool occlusionTileCacheInitialized = false;
	const bool occlusionTileCacheValid =
		occlusionTileCacheInitialized
		&& occlusionTileCacheMap == &map
		&& occlusionTileCacheTiles == floorTiles
		&& occlusionTileCacheTick == ticks
		&& occlusionTileCacheWidth == map.width
		&& occlusionTileCacheHeight == map.height
		&& occlusionTileCacheFirstLayer == firstLayer;
	if ( !occlusionTileCacheValid && ++occlusionTileGeneration == 0 )
	{
		std::fill(occlusionTileMarks.begin(), occlusionTileMarks.end(), 0);
		occlusionTileGeneration = 1;
	}
	if ( !occlusionTileCacheValid )
	{
		occlusionTileCacheMap = &map;
		occlusionTileCacheTiles = floorTiles;
		occlusionTileCacheTick = ticks;
		occlusionTileCacheWidth = map.width;
		occlusionTileCacheHeight = map.height;
		occlusionTileCacheFirstLayer = firstLayer;
		occlusionTileCacheInitialized = true;
	}
	const auto tileOccludes = [&](const int index) {
		const size_t cacheIndex = static_cast<size_t>(index);
		if ( occlusionTileMarks[cacheIndex] != occlusionTileGeneration )
		{
			occlusionTileMarks[cacheIndex] = occlusionTileGeneration;
			occlusionTileValues[cacheIndex] = testTileOccludes(map, index, floorTiles, firstLayer);
		}
		return occlusionTileValues[cacheIndex] != 0;
	};

    // clear vismap
    memset(camera.vismap, 0, sizeof(bool) * size);
	camera.vismap[camy + camx * map.height] = true;

    const int hoff = MAPLAYERS;
    const int woff = MAPLAYERS * map.height;
    const BehindCameraFrustum frustum = makeBehindCameraFrustum(camera);
	std::array<int, 9> cameraNeighborX{};
	std::array<int, 9> cameraNeighborY{};
	std::array<bool, 9> cameraNeighborOccludes{};
	int cameraNeighborIndex = 0;
	for ( int foo = -1; foo <= 1; ++foo )
	{
		for ( int bar = -1; bar <= 1; ++bar )
		{
			const int x = std::min(std::max(0, camx + foo), (int)map.width - 1);
			const int y = std::min(std::max(0, camy + bar), (int)map.height - 1);
			cameraNeighborX[cameraNeighborIndex] = x;
			cameraNeighborY[cameraNeighborIndex] = y;
			cameraNeighborOccludes[cameraNeighborIndex] =
				tileOccludes(y * hoff + x * woff);
			++cameraNeighborIndex;
		}
	}
    
	// making these static saves a lot of redundant
	// putting up / pulling down of structures in
	// memory, which saves measurable time on more
	// constrained platforms like nintendo.
	// plus this function isn't threaded so who cares.
	static std::vector<std::pair<int, int>> open;
	static std::vector<Uint32> closed;
	static Uint32 closedGeneration = 0;
	open.clear();
	if ( open.capacity() < static_cast<size_t>(size) )
	{
		open.reserve(static_cast<size_t>(size));
	}
	closed.resize(size);
	if ( ++closedGeneration == 0 )
	{
		std::fill(closed.begin(), closed.end(), 0);
		closedGeneration = 1;
	}
    open.emplace_back(camx, camy);
    closed[camy + camx * map.height] = closedGeneration;

    // do line tests throughout the map
    while (!open.empty()) {
        const int u = open.back().first;
        const int v = open.back().second;
        const int uvindex = v * hoff + u * woff;
        const int visibilityIndex = v + u * map.height;
        open.pop_back();
        if (camera.vismap[visibilityIndex]) {
            goto next;
        }
        if (behindCamera(frustum, (real_t)u + 0.5, (real_t)v + 0.5)) {
            goto next;
        }
        for (int foo = -1; foo <= 1; ++foo) {
            for (int bar = -1; bar <= 1; ++bar) {
				const int neighborIndex = (foo + 1) * 3 + (bar + 1);
				const int x = cameraNeighborX[neighborIndex];
				const int y = cameraNeighborY[neighborIndex];
				if ( cameraNeighborOccludes[neighborIndex] ) {
                    continue;
                }
                const int dx = u - x;
                const int dy = v - y;
                const int sdx = sgn(dx);
                const int sdy = sgn(dy);
                const int dxabs = abs(dx);
                const int dyabs = abs(dy);
                bool wallhit = false;
                if (dxabs >= dyabs) { // the line is more horizontal than vertical
                    int a = dxabs >> 1;
                    int index = uvindex;
                    for (int i = 1; i < dxabs; ++i) {
                        index -= woff * sdx;
                        a += dyabs;
                        if (a >= dxabs) {
                            a -= dxabs;
                            index -= hoff * sdy;
                        }
                        if (tileOccludes(index)) {
                            wallhit = true;
                            break;
                        }
                    }
                } else { // the line is more vertical than horizontal
                    int a = dyabs >> 1;
                    int index = uvindex;
                    for (int i = 1; i < dyabs; ++i) {
                        index -= hoff * sdy;
                        a += dxabs;
                        if (a >= dyabs) {
                            a -= dyabs;
                            index -= woff * sdx;
                        }
                        if (tileOccludes(index)) {
                            wallhit = true;
                            break;
                        }
                    }
                }
                if (!wallhit) {
                    camera.vismap[visibilityIndex] = true;
                    goto next;
                }
            }
        }
    
    next:
        // if the vis check succeeded, explore adjacent tiles
        if (camera.vismap[visibilityIndex]) {
            if (u < map.width - 1) { // check tiles to the east
                const int index = visibilityIndex + map.height;
                if (closed[index] != closedGeneration) {
                    closed[index] = closedGeneration;
                    if (!tileOccludes(uvindex + woff)) {
                        open.emplace_back(u + 1, v);
                    }
                }
            }
            if (v < map.height - 1) { // check tiles to the south
                const int index = visibilityIndex + 1;
                if (closed[index] != closedGeneration) {
                    closed[index] = closedGeneration;
                    if (!tileOccludes(uvindex + hoff)) {
                        open.emplace_back(u, v + 1);
                    }
                }
            }
            if (u > 0) { // check tiles to the west
                const int index = visibilityIndex - map.height;
                if (closed[index] != closedGeneration) {
                    closed[index] = closedGeneration;
                    if (!tileOccludes(uvindex - woff)) {
                        open.emplace_back(u - 1, v);
                    }
                }
            }
            if (v > 0) { // check tiles to the north
                const int index = visibilityIndex - 1;
                if (closed[index] != closedGeneration) {
                    closed[index] = closedGeneration;
                    if (!tileOccludes(uvindex - hoff)) {
                        open.emplace_back(u, v - 1);
                    }
                }
            }
        }
    }

	// expand vismap one tile in each direction
	constexpr int VMAP_MAX_DIMENSION = 128;
	static bool vmap[VMAP_MAX_DIMENSION * VMAP_MAX_DIMENSION];
	assert(size <= sizeof(vmap) / sizeof(vmap[0]));
	const int w = map.width;
	const int w1 = map.width - 1;
	const int h = map.height;
	const int h1 = map.height - 1;
    for (int u = 0; u < w; u++) {
        for (int v = 0; v < h; v++) {
            const int index = v + u * h;
	        vmap[index] = camera.vismap[index];
		    if (!vmap[index]) {
		        if (v >= 1) {
		            if (camera.vismap[index - 1]) {
		                vmap[index] = true;
		                continue;
		            }
                    if (u >= 1 && camera.vismap[index - h - 1]) {
                        vmap[index] = true;
                        continue;
                    }
                    if (u < w1 && camera.vismap[index + h - 1]) {
                        vmap[index] = true;
                        continue;
                    }
		        }
		        if (v < h1) {
		            if (camera.vismap[index + 1]) {
		                vmap[index] = true;
		                continue;
		            }
                    if (u >= 1 && camera.vismap[index - h + 1]) {
                        vmap[index] = true;
                        continue;
                    }
                    if (u < w1 && camera.vismap[index + h + 1]) {
                        vmap[index] = true;
                        continue;
                    }
		        }
		        if (u >= 1 && camera.vismap[index - h]) {
		            vmap[index] = true;
		            continue;
		        }
		        if (u < w1 && camera.vismap[index + h]) {
		            vmap[index] = true;
		            continue;
		        }
		    }
		}
	}
	memcpy(camera.vismap, vmap, size);
	updateRendererVisibilityMap(
	map,
	camera,
	false
);
}

float foverflow() {
	float f = 1e10;
	for (int i = 0; i < 10; ++i) {
		f = f * f; // this will overflow before the for loop terminates
	}
	return f;
}

float toFloat32(GLhalf value) {
	int s = (value >> 15) & 0x00000001;
	int e = (value >> 10) & 0x0000001f;
	int m = value & 0x000003ff;

	if (e == 0) {
		if (m == 0) {
			// Plus or minus zero
			uif32 result;
			result.i = static_cast<unsigned int>(s << 31);
			return result.f;
		}
		else {
			// Denormalized number -- renormalize it
			while (!(m & 0x00000400)) {
				m <<= 1;
				e -= 1;
			}
			e += 1;
			m &= ~0x00000400;
		}
	}
	else if (e == 31) {
		if (m == 0) {
			// Positive or negative infinity
			uif32 result;
			result.i = static_cast<unsigned int>((s << 31) | 0x7f800000);
			return result.f;
		}
		else {
			// Nan -- preserve sign and significand bits
			uif32 result;
			result.i = static_cast<unsigned int>((s << 31) | 0x7f800000 | (m << 13));
			return result.f;
		}
	}

	// Normalized number
	e = e + (127 - 15);
	m = m << 13;

	// Assemble s, e and m.
	uif32 result;
	result.i = static_cast<unsigned int>((s << 31) | (e << 23) | m);
	return result.f;
}

GLhalf toFloat16(float f) {
	uif32 entry;
	entry.f = f;
	int i = static_cast<int>(entry.i);

	// Our floating point number, f, is represented by the bit
	// pattern in integer i.  Disassemble that bit pattern into
	// the sign, s, the exponent, e, and the significand, m.
	// Shift s into the position where it will go in the
	// resulting half number.
	// Adjust e, accounting for the different exponent bias
	// of float and half (127 versus 15).
	int s = (i >> 16) & 0x00008000;
	int e = ((i >> 23) & 0x000000ff) - (127 - 15);
	int m = i & 0x007fffff;

	// Now reassemble s, e and m into a half:
	if (e <= 0) {
		if (e < -10) {
			// E is less than -10.  The absolute value of f is
			// less than half_MIN (f may be a small normalized
			// float, a denormalized float or a zero).
			// We convert f to a half zero.
			return GLhalf(s);
		}

		// E is between -10 and 0.  F is a normalized float,
		// whose magnitude is less than __half_NRM_MIN.
		// We convert f to a denormalized half.
		m = (m | 0x00800000) >> (1 - e);

		// Round to nearest, round "0.5" up.
		// Rounding may cause the significand to overflow and make
		// our number normalized.  Because of the way a half's bits
		// are laid out, we don't have to treat this case separately;
		// the code below will handle it correctly.
		if (m & 0x00001000) {
			m += 0x00002000;
		}

		// Assemble the half from s, e (zero) and m.
		return GLhalf(s | (m >> 13));
	}
	else if (e == 0xff - (127 - 15)) {
		if (m == 0) {
			// F is an infinity; convert f to a half
			// infinity with the same sign as f.
			return GLhalf(s | 0x7c00);
		}
		else {
			// F is a NAN; we produce a half NAN that preserves
			// the sign bit and the 10 leftmost bits of the
			// significand of f, with one exception: If the 10
			// leftmost bits are all zero, the NAN would turn
			// into an infinity, so we have to set at least one
			// bit in the significand.
			m >>= 13;
			return GLhalf(s | 0x7c00 | m | (m == 0));
		}
	}
	else {
		// E is greater than zero.  F is a normalized float.
		// We try to convert f to a normalized half.
		// Round to nearest, round "0.5" up
		if (m & 0x00001000) {
			m += 0x00002000;
			if (m & 0x00800000) {
				m = 0;      // overflow in significand,
				e += 1;     // adjust exponent
			}
		}

		// Handle exponent overflow
		if (e > 30) {
			foverflow();        // Cause a hardware floating point overflow;

			// if this returns, the half becomes an
			// infinity with the same sign as f.
			return GLhalf(s | 0x7c00);
		}

		// Assemble the half from s, e and m.
		return GLhalf(s | (e << 10) | (m >> 13));
	}
}
