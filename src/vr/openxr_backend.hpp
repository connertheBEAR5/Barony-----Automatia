#pragma once

#include <cstdint>
#include <type_traits>

#include <SDL.h>

#if defined(AUTOMATIA_OPENXR)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef XR_USE_PLATFORM_WIN32
#define XR_USE_PLATFORM_WIN32
#endif
#ifndef XR_USE_GRAPHICS_API_OPENGL
#define XR_USE_GRAPHICS_API_OPENGL
#endif
#include <openxr/openxr.h>
#endif

namespace AutomatiaVR
{

#if defined(AUTOMATIA_OPENXR)

// Barony's authored geometry uses 32 OpenGL render units for one structural
// floor-to-ceiling level. Calibrate that level to eight physical feet in VR.
// Keep this separate from the unrelated 32x conversion used by view_t x/y.
constexpr float kMetersPerFoot = 0.3048f;
constexpr float kStructuralLevelRenderUnits = 32.f;
constexpr float kStructuralLevelHeightFeet = 8.f;
constexpr float kBaronyRenderUnitsPerMeter =
	kStructuralLevelRenderUnits / (kStructuralLevelHeightFeet * kMetersPerFoot);

struct RenderTarget
{
	int eye = 0;
	std::uint32_t width = 0;
	std::uint32_t height = 0;
	unsigned int framebuffer = 0;
	XrView view{ XR_TYPE_VIEW };
	// Individual eye pose in the recentered tracking space. Live HMD
	// translation is bounded to a two-foot safety radius before it reaches the
	// renderer; fixed IPD remains supplied independently for each eye.
	XrPosef eyePose{};
	XrPosef headPose{};
};

using EyeRendererCallback = bool (*)(const RenderTarget&, void*);

bool initialize(SDL_Window* window, SDL_GLContext context);
void update();
void recenter();
bool isActive();
bool getHeadYawRadians(float& yawRadians);
// Raw calibrated height remains exposed as gameplay input for physical
// crouch, independently of the bounded translation used by rendering.
bool getHeadHeightOffsetMeters(float& offsetMeters);
bool physicalCrouchEnabled();
void setPhysicalCrouchEnabled(bool enabled);
float physicalCrouchThresholdMeters();
void setPhysicalCrouchThresholdMeters(float meters);
// This preset adjusts the render camera relative to the authored desktop
// height. 1.40 m means zero offset; physical tracking is independent.
float standingEyeHeightMeters();
void setStandingEyeHeightMeters(float meters);
float renderScale();
void setRenderScale(float scale);
bool renderFrame(EyeRendererCallback renderer, void* context);

// Keep the call site ergonomic while avoiding std::function type erasure in
// the headset frame loop. The renderer object remains owned by the caller and
// is valid for the synchronous renderFrame() call.
template <typename Renderer>
bool renderFrame(Renderer&& renderer)
{
	using RendererType = std::remove_reference_t<Renderer>;
	return renderFrame(
		[](const RenderTarget& target, void* context) {
			return (*static_cast<RendererType*>(context))(target);
		},
		&renderer);
}
// Loading/map transition frames must still be submitted to OpenXR. This copies
// Barony's already-composited loading screen into both eyes without touching
// simulation or the normal world renderer.
bool renderLoadingFrame(unsigned int sourceFramebuffer, int sourceWidth, int sourceHeight);
bool mirrorToDesktop(unsigned int desktopFramebuffer, int width, int height);
void toggleStereoMirror();
void shutdown();

#endif

} // namespace AutomatiaVR
