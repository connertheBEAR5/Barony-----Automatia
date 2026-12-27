/*-------------------------------------------------------------------------------

	BARONY
	File: draw.hpp
	Desc: prototypes for draw.cpp, various drawing functions

	Copyright 2013-2016 (c) Turning Wheel LLC, all rights reserved.
	See LICENSE for details.

-------------------------------------------------------------------------------*/

#pragma once

#include "shader.hpp"

#include <memory>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct Vector4 {
    float x;
    float y;
    float z;
    float w;
};

vec4_t vec4_copy(const vec4_t* v);
vec4_t* mul_mat_vec4(vec4_t* result, const mat4x4_t* m, const vec4_t* v);
vec4_t* add_vec4(vec4_t* result, const vec4_t* a, const vec4_t* b);
vec4_t* sub_vec4(vec4_t* result, const vec4_t* a, const vec4_t* b);
vec4_t* mul_vec4(vec4_t* result, const vec4_t* a, const vec4_t* b);
vec4_t* div_vec4(vec4_t* result, const vec4_t* a, const vec4_t* b);
vec4_t* pow_vec4(vec4_t* result, const vec4_t* v, float f);
float dot_vec4(const vec4_t* a, const vec4_t* b);
vec4_t* cross_vec3(vec4_t* result, const vec4_t* a, const vec4_t* b);
vec4_t* cross_vec4(vec4_t* result, const vec4_t* a, const vec4_t* b);
float length_vec4(const vec4_t* v);
vec4_t* normal_vec4(vec4_t* result, const vec4_t* v);
mat4x4_t* mul_mat(mat4x4_t* result, const mat4x4_t* m1, const mat4x4_t* m2);
mat4x4_t* translate_mat(mat4x4_t* result, const mat4x4_t* m, const vec4_t* v);
mat4x4_t* rotate_mat(mat4x4_t* result, const mat4x4_t* m, float angle, const vec4_t* v);
mat4x4_t* scale_mat(mat4x4_t* result, const mat4x4_t* m, const vec4_t* v);
mat4x4_t* ortho(mat4x4_t* result, float left, float right, float bot, float top, float near, float far);
mat4x4_t* frustum(mat4x4_t* result, float left, float right, float bot, float top, float near, float far);
#define perspective fast_perspective
mat4x4_t* slow_perspective(mat4x4_t* result, float fov, float aspect, float near, float far);
mat4x4_t* fast_perspective(mat4x4_t* result, float fov, float aspect, float near, float far);
mat4x4_t* mat_from_array(mat4x4_t* result, float matArray[16]);
bool invertMatrix4x4(mat4x4_t* result, const mat4x4_t* m);
vec4_t project(
    const vec4_t* world,
    const mat4x4_t* model,
    const mat4x4_t* projview,
    const vec4_t* window);
struct ClipResult {
    enum class Direction {
        Invalid,
        Left,
        Right,
        Top,
        Bottom,
        Front,
        Behind,
    };
    Direction direction = Direction::Invalid;
    bool isBehind = false;
    vec4_t clipped_coords;
};
ClipResult project_clipped(
    const vec4_t* world,
    const mat4x4_t* model,
    const mat4x4_t* projview,
    const vec4_t* window);
ClipResult project_clipped2( // project_clipped, but will draw mirroed behind camera
    const vec4_t* world,
    const mat4x4_t* model,
    const mat4x4_t* projview,
    const vec4_t* window);
vec4_t unproject(
    const vec4_t* screenCoords,
    const mat4x4_t* model,
    const mat4x4_t* projview,
    const vec4_t* window);

// The following f16/f32 conversion functions courtesy of glm
// https://github.com/g-truc/glm

union uif32 {
	uif32() :
		i(0)
	{}
	uif32(float f_) :
		f(f_)
	{}
	uif32(unsigned int i_) :
		i(i_)
	{}

	float f;
	unsigned int i;
};

float foverflow();
float toFloat32(GLhalf value);
GLhalf toFloat16(float f);

class TempTexture {
private:
    GLuint _texid = 0;
    int _w = 0;
    int _h = 0;
    SDL_Surface* _loadedSurface = nullptr;
    bool _loadedClamp = false;
    bool _loadedPoint = false;
    Uint32 _loadedSourceRevision = 0;
public:
    const GLuint& texid = _texid;
    int& w = _w;
    int& h = _h;

    TempTexture() {
        GL_CHECK_ERR(glGenTextures(1, &_texid));
    }

    ~TempTexture() {
        if( _texid ) {
            GL_CHECK_ERR(glDeleteTextures(1,&_texid));
            _texid = 0;
        }
    }
    
    void setParameters(bool clamp, bool point) {
        GL_CHECK_ERR(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, clamp ? GL_CLAMP_TO_EDGE : GL_REPEAT));
        GL_CHECK_ERR(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, clamp ? GL_CLAMP_TO_EDGE : GL_REPEAT));
        GL_CHECK_ERR(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, point ? GL_NEAREST : GL_LINEAR));
        GL_CHECK_ERR(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, point ? GL_NEAREST : GL_LINEAR));
    }

    void load(SDL_Surface* surf, bool clamp, bool point) {
        SDL_LockSurface(surf);
        GL_CHECK_ERR(glBindTexture(GL_TEXTURE_2D, _texid));
        const bool dimensionsChanged = _w != surf->w || _h != surf->h;
        if ( dimensionsChanged )
        {
            GL_CHECK_ERR(glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, surf->w, surf->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, surf->pixels));
        }
        else
        {
            GL_CHECK_ERR(glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, surf->w, surf->h, GL_RGBA, GL_UNSIGNED_BYTE, surf->pixels));
        }
        setParameters(clamp, point);
        _w = surf->w;
        _h = surf->h;
        _loadedSurface = surf;
        _loadedClamp = clamp;
        _loadedPoint = point;
        _loadedSourceRevision = 0;
        SDL_UnlockSurface(surf);
    }

    void loadIfChanged(SDL_Surface* surf, bool clamp, bool point,
        Uint32 sourceRevision) {
        if ( surf
            && _loadedSurface == surf
            && _w == surf->w
            && _h == surf->h
            && _loadedClamp == clamp
            && _loadedPoint == point
            && _loadedSourceRevision == sourceRevision )
        {
            bind();
            return;
        }
        load(surf, clamp, point);
        _loadedSourceRevision = sourceRevision;
    }
    
void loadFloat(
	float* data,
	int width,
	int height,
	bool clamp,
	bool point
)
{
	GL_CHECK_ERR(
		glBindTexture(
			GL_TEXTURE_2D,
			_texid
		)
	);

	const bool dimensionsChanged =
		_w != width
		|| _h != height;

	if ( dimensionsChanged )
	{
		// Allocate texture storage only on the first upload or when
		// the atlas dimensions change.
		GL_CHECK_ERR(
			glTexImage2D(
				GL_TEXTURE_2D,
				0,
				GL_RGBA32F,
				static_cast<GLsizei>(width),
				static_cast<GLsizei>(height),
				0,
				GL_RGBA,
				GL_FLOAT,
				data
			)
		);

		_w = width;
		_h = height;
	}
	else
	{
		// Reuse the existing GPU allocation and replace only its data.
		GL_CHECK_ERR(
			glTexSubImage2D(
				GL_TEXTURE_2D,
				0,
				0,
				0,
				static_cast<GLsizei>(width),
				static_cast<GLsizei>(height),
				GL_RGBA,
				GL_FLOAT,
				data
			)
		);
	}

	setParameters(
		clamp,
		point
	);
}

    void bind() {
        GL_CHECK_ERR(glBindTexture(GL_TEXTURE_2D, _texid));
    }
};

#include <initializer_list>
#include <cassert>

struct Mesh {
    enum class BufferType : unsigned int {
        Position, // vec3 float
        TexCoord, // vec2 float
        Color,    // vec4 float
        Max
    };
    static const std::unordered_map<BufferType, int> ElementsPerVBO;

    Mesh() = default;
    Mesh(
        std::initializer_list<float>&& positions,
        std::initializer_list<float>&& texcoords,
        std::initializer_list<float>&& colors) :
        data{{positions}, {texcoords}, {colors}}
        {}

    Mesh(
        const std::initializer_list<float>& positions,
        const std::initializer_list<float>& texcoords,
        const std::initializer_list<float>& colors) :
        data{{positions}, {texcoords}, {colors}}
        {}

    std::vector<float> data[(int)BufferType::Max];

    void init();
    void destroy();
    void draw(GLenum type = GL_TRIANGLES, int numVertices = 0) const;
    bool isInitialized() const { return vbo[0] != 0; }

private:
    unsigned int vao = 0; // vertex array object (mesh handle)
    unsigned int vbo[(int)BufferType::Max]; // vertex buffer objects
    unsigned int numVertices = 0; // number of vertices
};

#include "shader.hpp"

struct framebuffer {
    unsigned int fbo = 0;
    unsigned int fbo_color = 0;
    unsigned int fbo_depth = 0;
    unsigned int xsize = 1280;
    unsigned int ysize = 720;
    
    static constexpr int NUM_PBOS = 2;
    unsigned int pbos[NUM_PBOS];
    unsigned int pboindex = 0;
    bool mapped = false;

    void init(unsigned int _xsize, unsigned int _ysize, GLint minFilter, GLint magFilter);
    void destroy();
    void bindForWriting();
    void bindForReading() const;
    
    GLhalf* lock();
    void unlock();
    
    void draw(float brightness = 1.f);
    void hdrDraw(const Vector4& brightness, float gamma, float exposure);
    static void unbindForWriting();
    static void unbindForReading();
    static void unbindAll();

    static Mesh mesh;
    static Shader shader;
    static Shader hdrShader;
};

// view structure
constexpr float defaultLuminance = 0.25f;
typedef struct view_t
{
    real_t x, y, z;
    real_t ang;
    real_t vang;
    Sint32 winx, winy, winw, winh;
    real_t globalLightModifier = 0.0;
    real_t globalLightModifierEntities = 0.0;
    int globalLightModifierActive = GLOBAL_LIGHT_MODIFIER_STOPPED;
    framebuffer fb[1];
    bool* vismap = nullptr;
    float luminance = defaultLuminance;
    unsigned int drawnFrames = 0;
    mat4x4 projview, proj, proj_hud;

    // Experimental presentation backends can supply an eye-specific view and
    // projection while retaining the legacy camera fields for culling,
    // lighting, and entity-facing calculations.
    bool useCustomMatrices = false;
    bool externalRenderTarget = false;
    int renderPlayer = -1;
    mat4x4 customView;
    mat4x4 customProjection;
    // Camera-local to world rotation for presentation-backend overdraw
    // (first-person weapon, arm, shield, and magic view models).
    mat4x4 customOverdrawRotation;
} view_t;

#define FLIP_VERTICAL 1
#define FLIP_HORIZONTAL 2
SDL_Surface* flipSurface(SDL_Surface* surface, int flags);
void drawCircle(int x, int y, real_t radius, Uint32 color, Uint8 alpha);
void drawArc(int x, int y, real_t radius, real_t angle1, real_t angle2, Uint32 color, Uint8 alpha);
void drawArcInvertedY(int x, int y, real_t radius, real_t angle1, real_t angle2, Uint32 color, Uint8 alpha);
void drawLine(int x1, int y1, int x2, int y2, Uint32 color, Uint8 alpha);
int drawRect(SDL_Rect* src, Uint32 color, Uint8 alpha);
int drawBox(SDL_Rect* src, Uint32 color, Uint8 alpha);
void drawGear(Sint16 x, Sint16 y, real_t size, Sint32 rotation);
void drawImage(SDL_Surface* image, SDL_Rect* src, SDL_Rect* pos);
void drawImageRing(SDL_Surface* image, SDL_Rect* src, int radius, int thickness, int segments, real_t angStart, real_t angEnd, Uint8 alpha);
void drawImageScaled(SDL_Surface* image, SDL_Rect* src, SDL_Rect* pos);
void drawImageScaledPartial(SDL_Surface* image, SDL_Rect* src, SDL_Rect* pos, float percentY);
void drawImageAlpha(SDL_Surface* image, SDL_Rect* src, SDL_Rect* pos, Uint8 alpha);
void drawImageColor(SDL_Surface* image, SDL_Rect* src, SDL_Rect* pos, Uint32 color);
void drawImageFancy(SDL_Surface* image, Uint32 color, real_t angle, SDL_Rect* src, SDL_Rect* pos);
void drawImageRotatedAlpha(SDL_Surface* image, SDL_Rect* src, SDL_Rect* pos, real_t angle, Uint8 alpha);
void drawImageScaledColor(SDL_Surface* image, SDL_Rect* src, SDL_Rect* pos, Uint32 color);
SDL_Surface* scaleSurface(SDL_Surface* Surface, Uint16 Width, Uint16 Height);
void drawSky3D(view_t* camera, SDL_Surface* tex);
void drawLayer(long camx, long camy, int z, map_t* map);
void drawBackground(long camx, long camy);
void drawForeground(long camx, long camy);
void drawClearBuffers();
void raycast(const view_t& camera, Sint8 (*minimap)[MINIMAP_MAX_DIMENSION], bool fillWithColor);
void drawFloors(view_t* camera);
void drawSky(SDL_Surface* srfc);
void drawVoxel(view_t* camera, Entity* entity);
void drawEntities3D(view_t* camera, int mode);
void drawPalette(voxel_t* model);
void drawEntities2D(long camx, long camy);
void drawGrid(int camx, int camy);
void drawEditormap(long camx, long camy);
void drawWindow(int x1, int y1, int x2, int y2);
void drawDepressed(int x1, int y1, int x2, int y2);
void drawWindowFancy(int x1, int y1, int x2, int y2);
SDL_Rect ttfPrintTextColor( TTF_Font* font, int x, int y, Uint32 color, bool outline, const char* str );
SDL_Rect ttfPrintText( TTF_Font* font, int x, int y, const char* str );
SDL_Rect ttfPrintTextFormattedColor( TTF_Font* font, int x, int y, Uint32 color, char const * const fmt, ... );
SDL_Rect ttfPrintTextFormatted( TTF_Font* font, int x, int y, char const * const fmt, ... );
void debugPrintText(int x, int y, const SDL_Rect& viewport, char const * const fmt, ...);
void printTextFormatted( SDL_Surface* font_bmp, int x, int y, char const * const fmt, ... );
void printTextFormattedAlpha(SDL_Surface* font_bmp, int x, int y, Uint8 alpha, char const * const fmt, ...);
void printTextFormattedColor(SDL_Surface* font_bmp, int x, int y, Uint32 color, char const * const fmt, ...);
void printTextFormattedFancy(SDL_Surface* font_bmp, int x, int y, Uint32 color, real_t angle, real_t scale, char* fmt, ...);
void printText( SDL_Surface* font_bmp, int x, int y, const char* str );
void drawSprite(view_t* camera, Entity* entity);
void drawTooltip(SDL_Rect* src, Uint32 optionalColor = 0);
Uint32 getPixel(SDL_Surface* surface, int x, int y);
void putPixel(SDL_Surface* surface, int x, int y, Uint32 pixel);
void getColor(Uint32 color, uint8_t* r, uint8_t* g, uint8_t* b, uint8_t* a);
bool behindCamera(const view_t& camera, real_t x, real_t y);
void occlusionCulling(map_t& map, view_t& camera);
/*
 * WorldState can swap a detached map into the legacy global `map` object
 * without passing through loadMap(). Rebuild the raw camera visibility
 * buffers and invalidate the layered renderer cache whenever that happens.
 */
bool resetMapVisibilityState(const map_t& loadedMap);
class PreparedMapVisibilityState
{
public:
    PreparedMapVisibilityState();
    ~PreparedMapVisibilityState();
    PreparedMapVisibilityState(PreparedMapVisibilityState&&) noexcept;
    PreparedMapVisibilityState& operator=(PreparedMapVisibilityState&&) noexcept;
    PreparedMapVisibilityState(const PreparedMapVisibilityState&) = delete;
    PreparedMapVisibilityState& operator=(const PreparedMapVisibilityState&) = delete;

    bool prepare(const map_t& candidate, std::string& error);
    bool publish(const map_t& activeCandidate) noexcept;
    void detach() noexcept;
    // Finalize a successful publication by releasing the displaced CPU
    // visibility buffers. The published buffers remain owned by the views.
    // Staged worlds keep the reversible state instead and must not call this.
    void retireDisplaced() noexcept;
    bool ready() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
void bindRendererVisibilityMap(
	const view_t& camera,
	const map_t& map
);
bool rendererColumnHasVisibleGeometry(
	const view_t& camera,
	const map_t& map,
	const Sint32* floorTiles,
	int x,
	int y
);
bool rendererColumnHasVisibleGeometry(
	const Uint32* visibleLayers,
	const map_t& map,
	const Sint32* floorTiles,
	int x,
	int y
);
const Uint32* rendererVisibilityLayers(const view_t& camera);
bool rendererLayerIsVisible(
	const view_t& camera,
	const map_t& map,
	int x,
	int y,
	int layer
);
constexpr Uint32 makeColor(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return ((Uint32)a << 24) | ((Uint32)b << 16) | ((Uint32)g << 8) | ((Uint32)r << 0);
}

constexpr Uint32 makeColorRGB(uint8_t r, uint8_t g, uint8_t b) {
    return 0xff000000 | ((Uint32)b << 16) | ((Uint32)g << 8) | ((Uint32)r << 0);
}

extern framebuffer main_framebuffer;
extern Shader voxelShader;
extern Shader voxelBrightShader;
extern Shader voxelDitheredShader;
extern Shader voxelBrightDitheredShader;
extern Shader worldShader;
extern Shader worldDitheredShader;
extern Shader worldDarkShader;
extern Shader skyShader;
extern Mesh skyMesh;
extern Shader spriteShader;
extern Shader spriteDitheredShader;
extern Shader spriteBrightShader;
extern Shader spriteUIShader;
extern Mesh spriteMesh;
extern TempTexture* lightmapTexture[MAXPLAYERS + 1];

#define TRANSPARENT_TILE 246

extern Uint32 ditherDisabledTime;
void temporarilyDisableDithering();

struct Chunk {
    GLuint vao = 0;
    GLuint vbo_positions = 0;
    GLuint vbo_texcoords = 0;
    GLuint vbo_colors = 0;
    GLuint vbo_lightlayers = 0;
    GLint indices = 0;
    
    Chunk() = default;
    Chunk(const Chunk&) = delete;
    Chunk& operator=(const Chunk&) = delete;
    
    Chunk(Chunk&& rhs) {
        vao = rhs.vao;
        vbo_positions = rhs.vbo_positions;
        vbo_texcoords = rhs.vbo_texcoords;
        vbo_colors = rhs.vbo_colors;
        vbo_lightlayers = rhs.vbo_lightlayers;
        indices = rhs.indices;
        x = rhs.x;
        y = rhs.y;
        w = rhs.w;
        h = rhs.h;
        playableFloor = rhs.playableFloor;
        dirtyCacheValid = rhs.dirtyCacheValid;
        dirtyCacheTick = rhs.dirtyCacheTick;
        dirtyCacheValue = rhs.dirtyCacheValue;
        
        rhs.vao = 0;
        rhs.vbo_positions = 0;
        rhs.vbo_texcoords = 0;
        rhs.vbo_colors = 0;
        rhs.vbo_lightlayers = 0;
        rhs.indices = 0;
        rhs.x = 0;
        rhs.y = 0;
        rhs.w = 0;
        rhs.h = 0;
        rhs.playableFloor = DEFAULT_PLAYABLE_FLOOR;
        rhs.dirtyCacheValid = false;
        
        tiles.swap(rhs.tiles);
        dithering.swap(rhs.dithering);
    }
    
    Chunk& operator=(Chunk&& rhs) {
        vao = rhs.vao;
        vbo_positions = rhs.vbo_positions;
        vbo_texcoords = rhs.vbo_texcoords;
        vbo_colors = rhs.vbo_colors;
        vbo_lightlayers = rhs.vbo_lightlayers;
        indices = rhs.indices;
        x = rhs.x;
        y = rhs.y;
        w = rhs.w;
        h = rhs.h;
        playableFloor = rhs.playableFloor;
        dirtyCacheValid = rhs.dirtyCacheValid;
        dirtyCacheTick = rhs.dirtyCacheTick;
        dirtyCacheValue = rhs.dirtyCacheValue;
        
        rhs.vao = 0;
        rhs.vbo_positions = 0;
        rhs.vbo_texcoords = 0;
        rhs.vbo_colors = 0;
        rhs.vbo_lightlayers = 0;
        rhs.indices = 0;
        rhs.x = 0;
        rhs.y = 0;
        rhs.w = 0;
        rhs.h = 0;
        rhs.playableFloor = DEFAULT_PLAYABLE_FLOOR;
        rhs.dirtyCacheValid = false;
        
        tiles.swap(rhs.tiles);
        dithering.swap(rhs.dithering);
        return *this;
    }
    
    ~Chunk() {
        destroyBuffers();
    }
    
    bool build(const map_t& map, bool ceiling, int startX, int startY, int w, int h,
        PlayableFloorId playableFloor = DEFAULT_PLAYABLE_FLOOR,
        const std::string& mapInstanceKey = {});
    bool buildBuffers(
	const std::vector<float>& positions,
	const std::vector<float>& texcoords,
	const std::vector<float>& colors,
	const std::vector<float>& lightLayers
);
    void destroyBuffers();
    void draw();
    bool isDirty(const map_t& map);
    
    int x = 0, y = 0, w = 0, h = 0;
    PlayableFloorId playableFloor = DEFAULT_PLAYABLE_FLOOR;
    std::vector<Sint32> tiles;
    bool dirtyCacheValid = false;
    Uint32 dirtyCacheTick = 0;
    bool dirtyCacheValue = true;
    
    struct Dither {
        static constexpr int MAX = 10;
        int value = MAX;
        Uint32 lastUpdateTick = 0;
    };
    std::unordered_map<view_t*, Dither> dithering;

private:
    bool buildInPlace(const map_t& map, bool ceiling, int startX, int startY,
        int w, int h, PlayableFloorId playableFloor,
        const std::string& mapInstanceKey);
};

struct FloorChunkCache
{
    std::vector<Chunk> chunks;
    std::uint64_t illusionVisualRevision = 0;
};

class PreparedChunkCache
{
public:
    PreparedChunkCache() = default;
    PreparedChunkCache(const PreparedChunkCache&) = delete;
    PreparedChunkCache& operator=(const PreparedChunkCache&) = delete;
    PreparedChunkCache(PreparedChunkCache&&) noexcept = default;
    PreparedChunkCache& operator=(PreparedChunkCache&&) noexcept = default;

    bool readyFor(const map_t& sourceMap, PlayableFloorId playableFloor,
        const std::string& mapInstanceKey) const noexcept;

private:
    friend bool prepareChunkCache(const map_t&, PlayableFloorId,
        const std::string&, PreparedChunkCache&, std::string&);
    friend void commitPreparedChunkCache(PreparedChunkCache&) noexcept;
    friend void createChunks(PlayableFloorId);
    std::unordered_map<PlayableFloorId, FloorChunkCache> caches;
    const Sint32* sourceTiles = nullptr;
    int sourceWidth = 0;
    int sourceHeight = 0;
    PlayableFloorId sourcePlayableFloor = DEFAULT_PLAYABLE_FLOOR;
    std::size_t expectedChunkCount = 0;
    std::uint64_t illusionVisualRevision = 0;
    std::string mapInstanceKey;
    bool prepared = false;
};

bool prepareChunkCache(const map_t& sourceMap, PlayableFloorId playableFloor,
    const std::string& mapInstanceKey, PreparedChunkCache& prepared,
    std::string& error);
void commitPreparedChunkCache(PreparedChunkCache& prepared) noexcept;

void clearChunks();
void createChunks(PlayableFloorId playableFloor = DEFAULT_PLAYABLE_FLOOR);

void createCommonDrawResources();
void destroyCommonDrawResources();

extern view_t cameras[MAXPLAYERS];
extern view_t menucam;
PlayableFloorId getCameraPlayableFloor(const view_t* camera);
real_t getCameraHudLocalZ(int player);
// Convert a rendered camera height back into the active player's local floor
// space before a gameplay ray intersects the ground plane.
real_t getCameraAimLocalZ(int player);

// function prototypes for opengl.c:
#define REALCOLORS 0
#define ENTITYUIDS 1
void beginGraphics();
void glBeginCamera(view_t* camera, bool useHDR, map_t& map);
void glDrawVoxel(view_t* camera, Entity* entity, int mode);
// Draw a transient voxel asset without registering a session-local model index.
// VR authoring uses this for raw mod-relative .vox previews; gameplay models
// continue through the ordinary global model cache.
void glDrawVoxelCustom(view_t* camera, Entity* entity, int mode,
    voxel_t* model, polymodel_t* polyModel);
void glDrawSprite(view_t* camera, Entity* entity, int mode);
void glDrawWorldUISprite(view_t* camera, Entity* entity, int mode);
void glDrawWorldDialogueSprite(view_t* camera, void* worldDialogue, int mode);
void glDrawEnemyBarSprite(view_t* camera, int mode, int playerViewport, void* enemyHPBarDetails);
void glDrawSpriteFromImage(view_t* camera, Entity* entity, const std::string& text, int mode, bool useTextAsImgPath = false, bool rotate = false);
void glDrawSpriteFromImage(view_t* camera, Entity* entity, const char* text, int mode, bool useTextAsImgPath = false, bool rotate = false);
void glDrawWorld(view_t* camera, int mode);
void glEndCamera(view_t* camera, bool useHDR, map_t& map);
unsigned int GO_GetPixelU32(int x, int y, view_t& camera);

extern bool hdrEnabled;

#ifndef EDITOR
#include "interface/consolecommand.hpp"
extern ConsoleVariable<Vector4> cvar_hdrBrightness;
extern ConsoleVariable<float> cvar_fogDistance;
extern ConsoleVariable<Vector4> cvar_fogColor;
extern ConsoleVariable<float> cvar_hdrExposure;
extern ConsoleVariable<float> cvar_hdrGamma;
extern ConsoleVariable<float> cvar_hdrAdjustment;
extern ConsoleVariable<float> cvar_hdrLimitHigh;
extern ConsoleVariable<float> cvar_hdrLimitLow;
extern const Vector4 defaultBrightness;
extern const float defaultGamma;
extern const float defaultExposure;
extern const float defaultAdjustmentRate;
extern const float defaultLimitHigh;
extern const float defaultLimitLow;
#endif
