#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <WinSock2.h>
#include <windows.h>
#include <unknwn.h>

#include "vr/openxr_backend.hpp"
#include "vr/vr_pose_replay.hpp"
#include "vr/vr_input.hpp"
#include "vr/vr_ui.hpp"
#include "vr/vr_ui_math.hpp"

#include <openxr/openxr_platform.h>

#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif

#include "main.hpp"
#include "automatia_evidence.hpp"
#include "draw.hpp"
#include "engine/audio/sound.hpp"
#include "ui/MainMenu.hpp"

#include <SDL_syswm.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace AutomatiaVR
{

namespace
{

// Keep a human-readable marker in the runtime log so headset captures can be
// tied to the exact VR renderer build, even when an older Steam-side install
// is still present.
constexpr const char* kVrBuildId = "openxr-motion-controls-22";
constexpr float kRoomScaleLimitMeters = 2.f * kMetersPerFoot;
ConsoleVariable<bool> cvarVrPhysicalCrouch("/vr_physical_crouch", true);
ConsoleVariable<float> cvarVrCrouchHeightMeters("/vr_crouch_height_meters", 0.30f);
// 1.40 m is the zero-offset preset for Barony's authored desktop camera.
// This value is a visual adjustment, not the physical headset calibration.
ConsoleVariable<float> cvarVrStandingEyeHeightMeters("/vr_standing_eye_height_meters", 1.40f);
// Rendering below the runtime recommendation is the safest GPU optimization
// available to the existing two-pass OpenGL renderer. It changes only XR
// swapchain allocation and leaves simulation, desktop mode and UI logic alone.

struct SwapchainResources
{
	XrSwapchain handle = XR_NULL_HANDLE;
	std::uint32_t width = 0;
	std::uint32_t height = 0;
	std::uint32_t sampleCount = 1;
	std::vector<XrSwapchainImageOpenGLKHR> images;
	std::vector<GLuint> framebuffers;
	std::vector<GLuint> depthBuffers;
};

struct BackendState
{
	XrInstance instance = XR_NULL_HANDLE;
	XrSystemId system = XR_NULL_SYSTEM_ID;
	XrSession session = XR_NULL_HANDLE;
	XrSpace localSpace = XR_NULL_HANDLE;
	XrViewConfigurationType viewConfiguration = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
	XrEnvironmentBlendMode blendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
	XrSessionState sessionState = XR_SESSION_STATE_UNKNOWN;
	PFN_xrGetOpenGLGraphicsRequirementsKHR getOpenGLGraphicsRequirements = nullptr;
	std::vector<XrViewConfigurationView> configurationViews;
	std::vector<SwapchainResources> swapchains;
	std::vector<XrView> views;
	std::string runtimeName;
	XrVersion runtimeVersion = 0;
	XrPosef trackingOrigin{};
	XrVector3f neutralEyeOffsets[2]{};
	float headYawRadians = 0.f;
	float headHeightOffsetMeters = 0.f;
	bool trackingOriginValid = false;
	bool headYawValid = false;
	bool poseDiagnosticsLogged = false;
	std::uint64_t poseDiagnosticFrame = 0;
	std::uint64_t poseRenderFrame = 0;
	bool poseReplayErrorLogged = false;
	bool sessionRunning = false;
	bool initialized = false;
	bool audioRecoveryPending = false;
	unsigned int nextAudioRecoveryTick = 0;
	bool stereoMirror = false;
	unsigned int lastMirrorFramebuffer = 0;
	GLuint mirrorTexture = 0;
	GLuint mirrorFramebuffer = 0;
	std::uint32_t lastMirrorWidth = 0;
	std::uint32_t lastMirrorHeight = 0;
};

BackendState state;

void recoverAudioAfterXrFocus()
{
#ifdef USE_OPENAL
	if (!state.audioRecoveryPending
		|| state.sessionState != XR_SESSION_STATE_FOCUSED)
	{
		return;
	}
	// Audio can be intentionally disabled or permanently unavailable. In that
	// case there is no OpenAL context to recover, and retrying every second would
	// only keep unnecessary work armed for the lifetime of the XR session.
	if (no_sound)
	{
		state.audioRecoveryPending = false;
		state.nextAudioRecoveryTick = 0;
		return;
	}
	// A failed context activation can be transient while SteamVR and Windows
	// finish returning focus. Retry at one-second intervals without spamming
	// the audio device or log.
	if (state.nextAudioRecoveryTick != 0
		&& ticks < state.nextAudioRecoveryTick
		&& state.nextAudioRecoveryTick - ticks <= TICKS_PER_SECOND * 2)
	{
		return;
	}
	state.nextAudioRecoveryTick = ticks + TICKS_PER_SECOND;

	// SDL may have muted every channel group when the desktop mirror lost
	// window focus. XR FOCUSED is authoritative for an HMD application, so
	// restore the user's configured mixer values before refreshing sources.
	setGlobalVolume(MainMenu::master_volume, musvolume, sfxvolume,
		sfxAmbientVolume, sfxEnvironmentVolume, sfxNotificationVolume);
	if (resumeOPENALAfterInterruption())
	{
		state.audioRecoveryPending = false;
		state.nextAudioRecoveryTick = 0;
	}
#else
	state.audioRecoveryPending = false;
	state.nextAudioRecoveryTick = 0;
#endif
}

bool checkResult(XrResult result, const char* operation)
{
	if (XR_SUCCEEDED(result))
	{
		return true;
	}
	printlog("[AUTOMATIA VR] %s failed with XrResult %d", operation, static_cast<int>(result));
	return false;
}

bool hasExtension(const std::vector<XrExtensionProperties>& extensions, const char* name)
{
	return std::any_of(
		extensions.begin(),
		extensions.end(),
		[name](const XrExtensionProperties& extension) {
			return std::strcmp(extension.extensionName, name) == 0;
		});
}

XrPosef identityPose()
{
	XrPosef pose{};
	pose.orientation.w = 1.f;
	return pose;
}

TrackedPose applicationPose(const XrPosef& pose, const bool valid)
{
	TrackedPose result;
	result.valid = valid;
	result.position = { pose.position.x, pose.position.y, pose.position.z };
	result.orientation = {
		pose.orientation.x, pose.orientation.y,
		pose.orientation.z, pose.orientation.w };
	return result;
}

XrPosef runtimePose(const TrackedPose& pose)
{
	XrPosef result = identityPose();
	result.position = XrVector3f{
		pose.position.x, pose.position.y, pose.position.z };
	result.orientation = XrQuaternionf{
		pose.orientation.x, pose.orientation.y,
		pose.orientation.z, pose.orientation.w };
	return result;
}

XrQuaternionf conjugate(const XrQuaternionf& quaternion)
{
	return XrQuaternionf{
		-quaternion.x,
		-quaternion.y,
		-quaternion.z,
		 quaternion.w
	};
}

XrQuaternionf multiply(const XrQuaternionf& left, const XrQuaternionf& right)
{
	return XrQuaternionf{
		left.w * right.x + left.x * right.w + left.y * right.z - left.z * right.y,
		left.w * right.y - left.x * right.z + left.y * right.w + left.z * right.x,
		left.w * right.z + left.x * right.y - left.y * right.x + left.z * right.w,
		left.w * right.w - left.x * right.x - left.y * right.y - left.z * right.z
	};
}

XrVector3f rotate(const XrQuaternionf& quaternion, const XrVector3f& vector)
{
	const XrQuaternionf vectorQuaternion{ vector.x, vector.y, vector.z, 0.f };
	const XrQuaternionf rotated = multiply(multiply(quaternion, vectorQuaternion), conjugate(quaternion));
	return XrVector3f{ rotated.x, rotated.y, rotated.z };
}

XrPosef relativePose(const XrPosef& origin, const XrPosef& pose)
{
	const XrQuaternionf inverseOrigin = conjugate(origin.orientation);
	const XrVector3f delta{
		pose.position.x - origin.position.x,
		pose.position.y - origin.position.y,
		pose.position.z - origin.position.z
	};
	XrPosef result{};
	result.orientation = multiply(inverseOrigin, pose.orientation);
	result.position = rotate(inverseOrigin, delta);
	return result;
}

XrPosef composePose(const XrPosef& origin, const XrPosef& relative)
{
	XrPosef result{};
	result.orientation = multiply(origin.orientation, relative.orientation);
	const XrVector3f rotatedPosition = rotate(origin.orientation, relative.position);
	result.position.x = origin.position.x + rotatedPosition.x;
	result.position.y = origin.position.y + rotatedPosition.y;
	result.position.z = origin.position.z + rotatedPosition.z;
	return result;
}

void destroySwapchains()
{
	for (SwapchainResources& swapchain : state.swapchains)
	{
		if (!swapchain.framebuffers.empty())
		{
			glDeleteFramebuffers(static_cast<GLsizei>(swapchain.framebuffers.size()), swapchain.framebuffers.data());
		}
		if (!swapchain.depthBuffers.empty())
		{
			glDeleteRenderbuffers(static_cast<GLsizei>(swapchain.depthBuffers.size()), swapchain.depthBuffers.data());
		}
		if (swapchain.handle != XR_NULL_HANDLE)
		{
			xrDestroySwapchain(swapchain.handle);
		}
	}
	if (state.mirrorFramebuffer != 0)
	{
		glDeleteFramebuffers(1, &state.mirrorFramebuffer);
		state.mirrorFramebuffer = 0;
	}
	if (state.mirrorTexture != 0)
	{
		glDeleteTextures(1, &state.mirrorTexture);
		state.mirrorTexture = 0;
	}
	state.lastMirrorFramebuffer = 0;
	state.lastMirrorWidth = 0;
	state.lastMirrorHeight = 0;
	state.stereoMirror = false;
	state.swapchains.clear();
}

bool createMirrorResources()
{
	if (state.swapchains.empty()
		|| state.swapchains[0].width == 0
		|| state.swapchains[0].height == 0)
	{
		return false;
	}

	glGenTextures(1, &state.mirrorTexture);
	glBindTexture(GL_TEXTURE_2D, state.mirrorTexture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexImage2D(
		GL_TEXTURE_2D,
		0,
		GL_RGBA8,
		static_cast<GLsizei>(state.swapchains[0].width * 2),
		static_cast<GLsizei>(state.swapchains[0].height),
		0,
		GL_RGBA,
		GL_UNSIGNED_BYTE,
		nullptr);

	glGenFramebuffers(1, &state.mirrorFramebuffer);
	glBindFramebuffer(GL_FRAMEBUFFER, state.mirrorFramebuffer);
	glFramebufferTexture2D(
		GL_FRAMEBUFFER,
		GL_COLOR_ATTACHMENT0,
		GL_TEXTURE_2D,
		state.mirrorTexture,
		0);
	glDrawBuffer(GL_COLOR_ATTACHMENT0);
	const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	if (!complete)
	{
		printlog("[AUTOMATIA VR] Desktop mirror framebuffer is incomplete.");
		return false;
	}

	state.lastMirrorFramebuffer = state.mirrorFramebuffer;
	state.lastMirrorWidth = state.swapchains[0].width;
	state.lastMirrorHeight = state.swapchains[0].height;
	return true;
}

bool copyEyeToMirror(
	GLuint sourceFramebuffer,
	std::uint32_t width,
	std::uint32_t height,
	std::size_t eye)
{
	if (state.mirrorFramebuffer == 0
		|| sourceFramebuffer == 0
		|| (!state.stereoMirror && eye != 0))
	{
		return false;
	}

	GLint oldReadFramebuffer = 0;
	GLint oldDrawFramebuffer = 0;
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &oldReadFramebuffer);
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &oldDrawFramebuffer);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, sourceFramebuffer);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, state.mirrorFramebuffer);
	// Keep the blit independent of whatever read/draw attachment a previous
	// renderer pass left selected on either framebuffer. OpenXR swapchain
	// images and the owned mirror target both expose their color at attachment 0.
	glReadBuffer(GL_COLOR_ATTACHMENT0);
	glDrawBuffer(GL_COLOR_ATTACHMENT0);
	const GLint destinationWidth = static_cast<GLint>(state.swapchains[0].width);
	const GLint destinationLeft = state.stereoMirror
		? static_cast<GLint>(eye) * destinationWidth
		: 0;
	glBlitFramebuffer(
		0,
		0,
		static_cast<GLint>(width),
		static_cast<GLint>(height),
		destinationLeft,
		0,
		destinationLeft + destinationWidth,
		static_cast<GLint>(state.swapchains[0].height),
		GL_COLOR_BUFFER_BIT,
		GL_NEAREST);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(oldReadFramebuffer));
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(oldDrawFramebuffer));
	return true;
}

bool createSwapchainResources(const std::vector<int64_t>& formats)
{
	if (state.configurationViews.size() != 2)
	{
		printlog("[AUTOMATIA VR] Stereo view configuration did not provide two views.");
		return false;
	}

	int64_t colorFormat = 0;
	// Keep the XR color image linear. The OpenGL renderer does not enable
	// GL_FRAMEBUFFER_SRGB for these targets, and the Khronos hello_xr OpenGL
	// sample likewise skips sRGB swapchain formats.
	for (const int64_t preferred : { static_cast<int64_t>(GL_RGBA8) })
	{
		if (std::find(formats.begin(), formats.end(), preferred) != formats.end())
		{
			colorFormat = preferred;
			break;
		}
	}
	if (colorFormat == 0 && !formats.empty())
	{
		colorFormat = formats.front();
	}
	if (colorFormat == 0)
	{
		printlog("[AUTOMATIA VR] Runtime reported no usable OpenGL swapchain format.");
		return false;
	}

	state.swapchains.resize(2);
	for (std::size_t eye = 0; eye < state.swapchains.size(); ++eye)
	{
		const XrViewConfigurationView& configuration = state.configurationViews[eye];
		SwapchainResources& swapchain = state.swapchains[eye];
		// Submit the runtime's recommended native eye size. VR performance work
		// belongs in duplicated CPU/render-state work, not in silently softening
		// the image the compositor receives.
		constexpr float scale = 1.f;
		swapchain.width = configuration.recommendedImageRectWidth;
		swapchain.height = configuration.recommendedImageRectHeight;
		// Match the Khronos OpenGL hello_xr path: use a single-sample projection
		// image and let the runtime handle its own display-side filtering. This
		// keeps the submitted image a normal sampleable 2D texture and avoids an
		// application-side multisample path that the compositor does not need.
		swapchain.sampleCount = 1;
		printlog(
			"[AUTOMATIA VR] Eye %zu swapchain: %u x %u at %.0f%% render scale, samples %u, color format %lld",
			eye,
			swapchain.width,
			swapchain.height,
			scale * 100.f,
			swapchain.sampleCount,
			static_cast<long long>(colorFormat));

		XrSwapchainCreateInfo createInfo{ XR_TYPE_SWAPCHAIN_CREATE_INFO };
		createInfo.usageFlags =
			XR_SWAPCHAIN_USAGE_SAMPLED_BIT
			| XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
		createInfo.format = colorFormat;
		createInfo.sampleCount = swapchain.sampleCount;
		createInfo.width = swapchain.width;
		createInfo.height = swapchain.height;
		createInfo.faceCount = 1;
		createInfo.arraySize = 1;
		createInfo.mipCount = 1;
		if (!checkResult(xrCreateSwapchain(state.session, &createInfo, &swapchain.handle), "xrCreateSwapchain"))
		{
			return false;
		}

		std::uint32_t imageCount = 0;
		if (!checkResult(
			xrEnumerateSwapchainImages(
				swapchain.handle,
				0,
				&imageCount,
				nullptr),
			"xrEnumerateSwapchainImages(count)"))
		{
			return false;
		}
		swapchain.images.resize(imageCount);
		for (XrSwapchainImageOpenGLKHR& image : swapchain.images)
		{
			image.type = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR;
			image.next = nullptr;
			image.image = 0;
		}
		if (!checkResult(
			xrEnumerateSwapchainImages(
				swapchain.handle,
				imageCount,
				&imageCount,
				reinterpret_cast<XrSwapchainImageBaseHeader*>(swapchain.images.data())),
			"xrEnumerateSwapchainImages"))
		{
			return false;
		}

		swapchain.framebuffers.resize(imageCount, 0);
		swapchain.depthBuffers.resize(imageCount, 0);
		glGenFramebuffers(static_cast<GLsizei>(imageCount), swapchain.framebuffers.data());
		glGenRenderbuffers(static_cast<GLsizei>(imageCount), swapchain.depthBuffers.data());
		for (std::uint32_t imageIndex = 0; imageIndex < imageCount; ++imageIndex)
		{
			glBindFramebuffer(GL_FRAMEBUFFER, swapchain.framebuffers[imageIndex]);
			glBindRenderbuffer(GL_RENDERBUFFER, swapchain.depthBuffers[imageIndex]);
			if (swapchain.sampleCount > 1)
			{
				glRenderbufferStorageMultisample(
					GL_RENDERBUFFER,
					static_cast<GLsizei>(swapchain.sampleCount),
					GL_DEPTH_COMPONENT24,
					static_cast<GLsizei>(swapchain.width),
					static_cast<GLsizei>(swapchain.height));
			}
			else
			{
				glRenderbufferStorage(
					GL_RENDERBUFFER,
					GL_DEPTH_COMPONENT24,
					static_cast<GLsizei>(swapchain.width),
					static_cast<GLsizei>(swapchain.height));
			}
			const GLenum colorTarget = swapchain.sampleCount > 1
				? GL_TEXTURE_2D_MULTISAMPLE
				: GL_TEXTURE_2D;
			glFramebufferTexture2D(
				GL_FRAMEBUFFER,
				GL_COLOR_ATTACHMENT0,
				colorTarget,
				swapchain.images[imageIndex].image,
				0);
			glFramebufferRenderbuffer(
				GL_FRAMEBUFFER,
				GL_DEPTH_ATTACHMENT,
				GL_RENDERBUFFER,
				swapchain.depthBuffers[imageIndex]);
			glDrawBuffer(GL_COLOR_ATTACHMENT0);
			if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
			{
				printlog(
					"[AUTOMATIA VR] OpenGL framebuffer for eye %zu image %u is incomplete.",
					eye,
					imageIndex);
				glBindFramebuffer(GL_FRAMEBUFFER, 0);
				return false;
			}
		}
	}
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	if (!createMirrorResources())
	{
		printlog("[AUTOMATIA VR] Unable to create the desktop mirror framebuffer.");
		return false;
	}
	printlog(
		"[AUTOMATIA VR] Swapchains created: left %ux%u, right %ux%u",
		state.swapchains[0].width,
		state.swapchains[0].height,
		state.swapchains[1].width,
		state.swapchains[1].height);
	return true;
}

void pollEvents()
{
	while (state.instance != XR_NULL_HANDLE)
	{
		XrEventDataBuffer event{ XR_TYPE_EVENT_DATA_BUFFER };
		const XrResult result = xrPollEvent(state.instance, &event);
		if (result == XR_EVENT_UNAVAILABLE)
		{
			recoverAudioAfterXrFocus();
			return;
		}
		if (!checkResult(result, "xrPollEvent"))
		{
			return;
		}

		if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED)
		{
			const auto* changed = reinterpret_cast<const XrEventDataSessionStateChanged*>(&event);
			const XrSessionState previousState = state.sessionState;
			state.sessionState = changed->state;
			const char* stateName = "UNKNOWN";
			switch (changed->state)
			{
				case XR_SESSION_STATE_IDLE: stateName = "IDLE"; break;
				case XR_SESSION_STATE_READY: stateName = "READY"; break;
				case XR_SESSION_STATE_SYNCHRONIZED: stateName = "SYNCHRONIZED"; break;
				case XR_SESSION_STATE_VISIBLE: stateName = "VISIBLE"; break;
				case XR_SESSION_STATE_FOCUSED: stateName = "FOCUSED"; break;
				case XR_SESSION_STATE_STOPPING: stateName = "STOPPING"; break;
				case XR_SESSION_STATE_LOSS_PENDING: stateName = "LOSS_PENDING"; break;
				case XR_SESSION_STATE_EXITING: stateName = "EXITING"; break;
				default: break;
			}
			printlog(
				"[AUTOMATIA VR] Session %s (%d)",
				stateName,
				static_cast<int>(changed->state));
			if (previousState == XR_SESSION_STATE_FOCUSED
				&& changed->state != XR_SESSION_STATE_FOCUSED)
			{
				// Discard stale tablet/hotbar crops while SteamVR owns focus. The
				// next focused game frame recaptures them at the recovered pose.
				resetInterfaceCapture();
				state.audioRecoveryPending = true;
				state.nextAudioRecoveryTick = 0;
			}
			if (changed->state == XR_SESSION_STATE_FOCUSED
				&& previousState != XR_SESSION_STATE_FOCUSED)
			{
				resetInterfaceCapture();
				state.audioRecoveryPending = true;
				state.nextAudioRecoveryTick = 0;
			}
			switch (changed->state)
			{
				case XR_SESSION_STATE_READY:
				{
					if (state.sessionRunning)
					{
						break;
					}
					state.trackingOriginValid = false;
					XrSessionBeginInfo beginInfo{ XR_TYPE_SESSION_BEGIN_INFO };
					beginInfo.primaryViewConfigurationType = state.viewConfiguration;
					if (checkResult(xrBeginSession(state.session, &beginInfo), "xrBeginSession"))
					{
						state.sessionRunning = true;
					}
					break;
				}
				case XR_SESSION_STATE_STOPPING:
					if (state.sessionRunning)
					{
						checkResult(xrEndSession(state.session), "xrEndSession");
						state.sessionRunning = false;
					}
					break;
				case XR_SESSION_STATE_EXITING:
				case XR_SESSION_STATE_LOSS_PENDING:
					state.sessionRunning = false;
					break;
				default:
					break;
			}
		}
	}
}

} // namespace

bool initialize(SDL_Window* window, SDL_GLContext context)
{
	if (state.initialized)
	{
		return state.session != XR_NULL_HANDLE;
	}
	if (!window || !context)
	{
		printlog("[AUTOMATIA VR] SDL OpenGL window/context is unavailable.");
		return false;
	}

	printlog("[AUTOMATIA VR] OpenXR loader initialized");
	printlog("[AUTOMATIA VR] Renderer build: %s", kVrBuildId);
	printlog("[AUTOMATIA VR] Pose model: native HMD rotation plus bounded %.2f m (2 ft) positional tracking", kRoomScaleLimitMeters);
	printlog("[AUTOMATIA VR] Locomotion: local forward/strafe follows HMD yaw");
	printlog("[AUTOMATIA VR] Virtual eye-height preset %.2f m (1.40 m = desktop camera height)", standingEyeHeightMeters());
	printlog(
		"[AUTOMATIA VR] World scale: %.4f render units/m; 32-unit level %.4f m (%.2f ft); 30-unit door panel %.4f m (%.2f ft)",
		kBaronyRenderUnitsPerMeter,
		kStructuralLevelRenderUnits / kBaronyRenderUnitsPerMeter,
		kStructuralLevelHeightFeet,
		30.f / kBaronyRenderUnitsPerMeter,
		(30.f / kBaronyRenderUnitsPerMeter) / kMetersPerFoot);
	std::uint32_t extensionCount = 0;
	if (!checkResult(
		xrEnumerateInstanceExtensionProperties(nullptr, 0, &extensionCount, nullptr),
		"xrEnumerateInstanceExtensionProperties(count)"))
	{
		return false;
	}
	std::vector<XrExtensionProperties> extensions(extensionCount);
	for (XrExtensionProperties& extension : extensions)
	{
		extension.type = XR_TYPE_EXTENSION_PROPERTIES;
		extension.next = nullptr;
	}
	if (!checkResult(
		xrEnumerateInstanceExtensionProperties(
			nullptr,
			extensionCount,
			&extensionCount,
			extensions.data()),
		"xrEnumerateInstanceExtensionProperties"))
	{
		return false;
	}
	if (!hasExtension(extensions, XR_KHR_OPENGL_ENABLE_EXTENSION_NAME))
	{
		printlog("[AUTOMATIA VR] Runtime does not expose XR_KHR_opengl_enable.");
		return false;
	}

	const char* enabledExtensions[] = { XR_KHR_OPENGL_ENABLE_EXTENSION_NAME };
	XrInstanceCreateInfo instanceInfo{ XR_TYPE_INSTANCE_CREATE_INFO };
	std::strncpy(instanceInfo.applicationInfo.applicationName, "Barony Automatia", XR_MAX_APPLICATION_NAME_SIZE - 1);
	std::strncpy(instanceInfo.applicationInfo.engineName, "Barony", XR_MAX_ENGINE_NAME_SIZE - 1);
	instanceInfo.applicationInfo.applicationVersion = 1;
	instanceInfo.applicationInfo.engineVersion = 1;
	instanceInfo.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 34);
	instanceInfo.enabledExtensionCount = 1;
	instanceInfo.enabledExtensionNames = enabledExtensions;
	if (!checkResult(xrCreateInstance(&instanceInfo, &state.instance), "xrCreateInstance"))
	{
		state.instance = XR_NULL_HANDLE;
		return false;
	}
	state.initialized = true;

	XrInstanceProperties instanceProperties{ XR_TYPE_INSTANCE_PROPERTIES };
	if (!checkResult(xrGetInstanceProperties(state.instance, &instanceProperties), "xrGetInstanceProperties"))
	{
		shutdown();
		return false;
	}
	state.runtimeName = instanceProperties.runtimeName;
	state.runtimeVersion = instanceProperties.runtimeVersion;
	printlog(
		"[AUTOMATIA VR] Runtime: %s (version %u.%u.%u)",
		state.runtimeName.c_str(),
		XR_VERSION_MAJOR(state.runtimeVersion),
		XR_VERSION_MINOR(state.runtimeVersion),
		XR_VERSION_PATCH(state.runtimeVersion));

	XrSystemGetInfo systemInfo{ XR_TYPE_SYSTEM_GET_INFO };
	systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
	if (!checkResult(xrGetSystem(state.instance, &systemInfo, &state.system), "xrGetSystem"))
	{
		shutdown();
		return false;
	}
	XrSystemProperties systemProperties{ XR_TYPE_SYSTEM_PROPERTIES };
	if (checkResult(xrGetSystemProperties(state.instance, state.system, &systemProperties), "xrGetSystemProperties"))
	{
		printlog("[AUTOMATIA VR] System: %s", systemProperties.systemName);
	}

	std::uint32_t viewCount = 0;
	if (!checkResult(
		xrEnumerateViewConfigurationViews(
			state.instance,
			state.system,
			state.viewConfiguration,
			0,
			&viewCount,
			nullptr),
		"xrEnumerateViewConfigurationViews(count)"))
	{
		shutdown();
		return false;
	}
	state.configurationViews.resize(viewCount, XrViewConfigurationView{ XR_TYPE_VIEW_CONFIGURATION_VIEW });
	if (!checkResult(
		xrEnumerateViewConfigurationViews(
			state.instance,
			state.system,
			state.viewConfiguration,
			viewCount,
			&viewCount,
			state.configurationViews.data()),
		"xrEnumerateViewConfigurationViews"))
	{
		shutdown();
		return false;
	}
	printlog("[AUTOMATIA VR] View configuration: stereo");
	for (std::size_t eye = 0; eye < state.configurationViews.size(); ++eye)
	{
		printlog(
			"[AUTOMATIA VR] Recommended %s eye: %ux%u",
			eye == 0 ? "left" : "right",
			state.configurationViews[eye].recommendedImageRectWidth,
			state.configurationViews[eye].recommendedImageRectHeight);
	}

	PFN_xrVoidFunction requirementsFunction = nullptr;
	if (!checkResult(
		xrGetInstanceProcAddr(
			state.instance,
			"xrGetOpenGLGraphicsRequirementsKHR",
			&requirementsFunction),
		"xrGetInstanceProcAddr(xrGetOpenGLGraphicsRequirementsKHR)"))
	{
		shutdown();
		return false;
	}
	state.getOpenGLGraphicsRequirements = reinterpret_cast<PFN_xrGetOpenGLGraphicsRequirementsKHR>(requirementsFunction);
	XrGraphicsRequirementsOpenGLKHR graphicsRequirements{ XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR };
	if (!checkResult(
		state.getOpenGLGraphicsRequirements(state.instance, state.system, &graphicsRequirements),
		"xrGetOpenGLGraphicsRequirementsKHR"))
	{
		shutdown();
		return false;
	}
	GLint glMajor = 0;
	GLint glMinor = 0;
	glGetIntegerv(GL_MAJOR_VERSION, &glMajor);
	glGetIntegerv(GL_MINOR_VERSION, &glMinor);
	const XrVersion currentOpenGLVersion = XR_MAKE_VERSION(glMajor, glMinor, 0);
	if (currentOpenGLVersion < graphicsRequirements.minApiVersionSupported
		|| currentOpenGLVersion > graphicsRequirements.maxApiVersionSupported)
	{
		printlog(
			"[AUTOMATIA VR] OpenGL %d.%d is outside the runtime requirement range %u.%u.%u-%u.%u.%u.",
			glMajor,
			glMinor,
			XR_VERSION_MAJOR(graphicsRequirements.minApiVersionSupported),
			XR_VERSION_MINOR(graphicsRequirements.minApiVersionSupported),
			XR_VERSION_PATCH(graphicsRequirements.minApiVersionSupported),
			XR_VERSION_MAJOR(graphicsRequirements.maxApiVersionSupported),
			XR_VERSION_MINOR(graphicsRequirements.maxApiVersionSupported),
			XR_VERSION_PATCH(graphicsRequirements.maxApiVersionSupported));
		shutdown();
		return false;
	}

	SDL_SysWMinfo windowInfo{};
	SDL_VERSION(&windowInfo.version);
	if (!SDL_GetWindowWMInfo(window, &windowInfo) || windowInfo.subsystem != SDL_SYSWM_WINDOWS)
	{
		printlog("[AUTOMATIA VR] SDL did not provide Win32 window information.");
		shutdown();
		return false;
	}
	HGLRC glContext = wglGetCurrentContext();
	if (!glContext || !windowInfo.info.win.hdc)
	{
		printlog("[AUTOMATIA VR] Win32 OpenGL device/context handles are unavailable.");
		shutdown();
		return false;
	}
	XrGraphicsBindingOpenGLWin32KHR graphicsBinding{ XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR };
	graphicsBinding.hDC = windowInfo.info.win.hdc;
	graphicsBinding.hGLRC = glContext;
	XrSessionCreateInfo sessionInfo{ XR_TYPE_SESSION_CREATE_INFO };
	sessionInfo.next = &graphicsBinding;
	sessionInfo.systemId = state.system;
	if (!checkResult(xrCreateSession(state.instance, &sessionInfo, &state.session), "xrCreateSession"))
	{
		shutdown();
		return false;
	}

	XrReferenceSpaceCreateInfo spaceInfo{ XR_TYPE_REFERENCE_SPACE_CREATE_INFO };
	spaceInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
	spaceInfo.poseInReferenceSpace = identityPose();
	if (!checkResult(xrCreateReferenceSpace(state.session, &spaceInfo, &state.localSpace), "xrCreateReferenceSpace"))
	{
		shutdown();
		return false;
	}
	// Action sets must be attached before the runtime delivers Session READY.
	// Input remains optional: the existing keyboard, mouse and gamepads retain
	// their normal behavior if a runtime exposes no Touch profile.
	if (!initializeTouchInput(state.instance, state.session, state.localSpace))
	{
		printlog("[AUTOMATIA VR] Touch controller input is unavailable; keyboard, mouse, and existing gamepads remain available.");
	}

	std::uint32_t formatCount = 0;
	if (!checkResult(xrEnumerateSwapchainFormats(state.session, 0, &formatCount, nullptr), "xrEnumerateSwapchainFormats(count)"))
	{
		shutdown();
		return false;
	}
	std::vector<int64_t> formats(formatCount);
	if (!checkResult(
		xrEnumerateSwapchainFormats(state.session, formatCount, &formatCount, formats.data()),
		"xrEnumerateSwapchainFormats"))
	{
		shutdown();
		return false;
	}
	if (!createSwapchainResources(formats))
	{
		shutdown();
		return false;
	}

	std::uint32_t blendModeCount = 0;
	if (checkResult(
		xrEnumerateEnvironmentBlendModes(
			state.instance,
			state.system,
			state.viewConfiguration,
			0,
			&blendModeCount,
			nullptr),
		"xrEnumerateEnvironmentBlendModes(count)"))
	{
		std::vector<XrEnvironmentBlendMode> blendModes(blendModeCount);
		if (checkResult(
			xrEnumerateEnvironmentBlendModes(
				state.instance,
				state.system,
				state.viewConfiguration,
				blendModeCount,
				&blendModeCount,
				blendModes.data()),
			"xrEnumerateEnvironmentBlendModes"))
		{
			if (std::find(blendModes.begin(), blendModes.end(), XR_ENVIRONMENT_BLEND_MODE_OPAQUE) == blendModes.end()
				&& !blendModes.empty())
			{
				state.blendMode = blendModes.front();
			}
		}
	}

	state.views.resize(2, XrView{ XR_TYPE_VIEW });
	printlog("[AUTOMATIA VR] OpenXR foundation initialized; waiting for Session READY");
	return true;
}

void update()
{
	if (!state.initialized || state.instance == XR_NULL_HANDLE)
	{
		return;
	}
	pollEvents();
}

void recenter()
{
	if (!state.initialized || state.session == XR_NULL_HANDLE)
	{
		return;
	}
	// The next valid stereo locate becomes the new neutral headset pose.  This
	// keeps recentering independent of the active SteamVR tracking-space mode
	// and avoids writing HMD offsets into Barony's authoritative player state.
	state.trackingOriginValid = false;
	state.headYawRadians = 0.f;
	state.headYawValid = false;
	recenterInterface();
	printlog("[AUTOMATIA VR] Headset view recenter requested");
}

bool isActive()
{
	// The session is not running until the runtime sends XR_SESSION_STATE_READY.
	// Keep servicing OpenXR frames while it transitions through the state machine
	// so that READY can be observed and xrBeginSession can be called.
	return state.initialized && state.session != XR_NULL_HANDLE;
}

bool getHeadYawRadians(float& yawRadians)
{
	if (!state.initialized || !state.sessionRunning || !state.headYawValid)
	{
		return false;
	}
	yawRadians = state.headYawRadians;
	return true;
}

bool getHeadHeightOffsetMeters(float& offsetMeters)
{
	if (!state.initialized || !state.sessionRunning || !state.trackingOriginValid)
	{
		return false;
	}
	offsetMeters = state.headHeightOffsetMeters;
	return true;
}

bool physicalCrouchEnabled()
{
	return *cvarVrPhysicalCrouch;
}

void setPhysicalCrouchEnabled(bool enabled)
{
	*cvarVrPhysicalCrouch = enabled;
}

float physicalCrouchThresholdMeters()
{
	return std::max(.05f, *cvarVrCrouchHeightMeters);
}

void setPhysicalCrouchThresholdMeters(float meters)
{
	*cvarVrCrouchHeightMeters = std::max(.05f, std::min(.75f, meters));
}

float standingEyeHeightMeters()
{
	return std::max(1.0f, std::min(2.2f, *cvarVrStandingEyeHeightMeters));
}

void setStandingEyeHeightMeters(float meters)
{
	*cvarVrStandingEyeHeightMeters = std::max(1.0f, std::min(2.2f, meters));
}

float renderScale()
{
	return 1.f;
}

void setRenderScale(float)
{
	// Kept as a source-compatible no-op for older settings code/config files.
	// OpenXR swapchains now always use the runtime-recommended dimensions.
}

bool renderFrameInternal(
	EyeRendererCallback renderer,
	void* rendererContext,
	bool composeInterface,
	bool loading)
{
	if (!state.initialized || state.session == XR_NULL_HANDLE || !renderer)
	{
		return false;
	}
	pollEvents();
	if (!state.sessionRunning)
	{
		// xrWaitFrame will not run while SteamVR stops this session. Release
		// semantic holds and pointer capture even when no XR image is submitted.
		updateTouchInput(state.session, state.localSpace, 0, identityPose(),
			XrVector3f{}, false, false, true);
		return false;
	}

	XrFrameWaitInfo waitInfo{ XR_TYPE_FRAME_WAIT_INFO };
	XrFrameState frameState{ XR_TYPE_FRAME_STATE };
	if (!checkResult(xrWaitFrame(state.session, &waitInfo, &frameState), "xrWaitFrame"))
	{
		return false;
	}
	XrFrameBeginInfo beginInfo{ XR_TYPE_FRAME_BEGIN_INFO };
	if (!checkResult(xrBeginFrame(state.session, &beginInfo), "xrBeginFrame"))
	{
		return false;
	}

	bool rendered = false;
	bool inputUpdated = false;
	// Barony's OpenXR path is fixed to the primary stereo view configuration.
	// Keep this submission storage on the stack so the frame loop does not
	// allocate and free a heap vector for the same two eyes every frame.
	std::array<XrCompositionLayerProjectionView, 2> projectionViews{};
	if (frameState.shouldRender)
	{
		XrViewLocateInfo locateInfo{ XR_TYPE_VIEW_LOCATE_INFO };
		locateInfo.viewConfigurationType = state.viewConfiguration;
		locateInfo.displayTime = frameState.predictedDisplayTime;
		locateInfo.space = state.localSpace;
		XrViewState viewState{ XR_TYPE_VIEW_STATE };
		std::uint32_t viewCount = 0;
		for (XrView& view : state.views)
		{
			view = XrView{ XR_TYPE_VIEW };
		}
		if (checkResult(
			xrLocateViews(
				state.session,
				&locateInfo,
				&viewState,
				static_cast<std::uint32_t>(state.views.size()),
				&viewCount,
				state.views.data()),
			"xrLocateViews")
			&& viewCount == 2
			&& (viewState.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT) != 0
			&& (viewState.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT) != 0)
		{
			if (!state.trackingOriginValid)
			{
				state.trackingOrigin = identityPose();
				state.trackingOrigin.position.x = (state.views[0].pose.position.x + state.views[1].pose.position.x) * 0.5f;
				state.trackingOrigin.position.y = (state.views[0].pose.position.y + state.views[1].pose.position.y) * 0.5f;
				state.trackingOrigin.position.z = (state.views[0].pose.position.z + state.views[1].pose.position.z) * 0.5f;
				// A tilted headset during startup/recenter must not make the
				// room's reference space tilted. Only yaw defines the forward
				// direction; physical pitch and roll remain in the live eye poses.
				state.trackingOrigin.orientation = UiMath::yawOnly(state.views[0].pose.orientation);
				state.neutralEyeOffsets[0] = relativePose(state.trackingOrigin, state.views[0].pose).position;
				state.neutralEyeOffsets[1] = relativePose(state.trackingOrigin, state.views[1].pose).position;
				state.headYawRadians = 0.f;
				state.headYawValid = false;
				state.trackingOriginValid = true;
			}
			XrPosef rawLeftEyePose = relativePose(state.trackingOrigin, state.views[0].pose);
			XrPosef rawRightEyePose = relativePose(state.trackingOrigin, state.views[1].pose);
			XrPosef rawCenterHeadPose = rawLeftEyePose;
			rawCenterHeadPose.position.x = (rawLeftEyePose.position.x + rawRightEyePose.position.x) * 0.5f;
			rawCenterHeadPose.position.y = (rawLeftEyePose.position.y + rawRightEyePose.position.y) * 0.5f;
			rawCenterHeadPose.position.z = (rawLeftEyePose.position.z + rawRightEyePose.position.z) * 0.5f;
			const std::uint64_t poseRenderFrame = ++state.poseRenderFrame;
			PoseSample poseSample;
			poseSample.automationTick = ticks;
			poseSample.renderFrame = poseRenderFrame;
			poseSample.hmd = applicationPose(rawCenterHeadPose, true);
			const bool recordedPoseProvider =
				activeProviderKind() == ProviderKind::Recorded;
			if (recordedPoseProvider)
			{
				PoseSample recordedSample;
				if (!trackingProvider().sample(ticks, poseRenderFrame, recordedSample))
				{
					if (!state.poseReplayErrorLogged)
					{
						printlog("[AUTOMATIA VR] Recorded pose replay has no sample at tick %llu/frame %llu; stopping pose-driven frame.",
							static_cast<unsigned long long>(ticks),
							static_cast<unsigned long long>(poseRenderFrame));
						state.poseReplayErrorLogged = true;
					}
					poseSample.hmd.valid = false;
					rawCenterHeadPose = identityPose();
					rawLeftEyePose = rawCenterHeadPose;
					rawRightEyePose = rawCenterHeadPose;
				}
				else
				{
					poseSample = recordedSample;
					rawCenterHeadPose = runtimePose(poseSample.hmd);
					// Recorded HMD orientation is authoritative. IPD offsets and FOV
					// remain runtime configuration, while positions are rebuilt below.
					rawLeftEyePose = rawCenterHeadPose;
					rawRightEyePose = rawCenterHeadPose;
				}
			}
			const XrVector3f headForward = rotate(
				rawCenterHeadPose.orientation,
				XrVector3f{ 0.f, 0.f, -1.f });
			const float horizontalForwardLengthSquared =
				headForward.x * headForward.x + headForward.z * headForward.z;
			if (horizontalForwardLengthSquared > 0.000001f)
			{
				state.headYawRadians = std::atan2(headForward.x, -headForward.z);
				state.headYawValid = true;
			}
			// Crouch uses the raw calibrated height even if visual room-scale
			// movement reaches its safety boundary.
			state.headHeightOffsetMeters = rawCenterHeadPose.position.y;

			// Preserve physical leaning while limiting the local viewpoint to a
			// two-foot sphere around the gameplay body. This prevents unlimited
			// room-scale exploration through map geometry. The exact same bounded
			// poses are used for rendering and xrEndFrame submission, so enabling
			// translation cannot reintroduce the earlier projection/pose mismatch.
			XrPosef centerHeadPose = rawCenterHeadPose;
			const float translationLength = std::sqrt(
				centerHeadPose.position.x * centerHeadPose.position.x
				+ centerHeadPose.position.y * centerHeadPose.position.y
				+ centerHeadPose.position.z * centerHeadPose.position.z);
			if (translationLength > kRoomScaleLimitMeters)
			{
				const float scale = kRoomScaleLimitMeters / translationLength;
				centerHeadPose.position.x *= scale;
				centerHeadPose.position.y *= scale;
				centerHeadPose.position.z *= scale;
			}
			const XrVector3f visualPositionCorrection{
				centerHeadPose.position.x - rawCenterHeadPose.position.x,
				centerHeadPose.position.y - rawCenterHeadPose.position.y,
				centerHeadPose.position.z - rawCenterHeadPose.position.z };
			updateTouchInput(
				state.session,
				state.localSpace,
				frameState.predictedDisplayTime,
				state.trackingOrigin,
				visualPositionCorrection,
				state.trackingOriginValid,
				state.sessionState == XR_SESSION_STATE_FOCUSED,
				loading || !poseSample.hmd.valid,
				&poseSample,
				recordedPoseProvider,
				poseReplayRecordingActive()
					|| AutomatiaEvidence::controller().enabled());
			inputUpdated = true;
			if (!recordedPoseProvider && poseReplayRecordingActive())
			{
				std::string poseError;
				if (!poseReplayRecorder().record(poseSample, poseError)
					&& !state.poseReplayErrorLogged)
				{
					printlog("[AUTOMATIA VR] Pose recording stopped: %s", poseError.c_str());
					state.poseReplayErrorLogged = true;
				}
			}
			if (AutomatiaEvidence::controller().enabled()
				&& (poseRenderFrame == 1 || (poseRenderFrame % 120) == 0))
			{
				AutomatiaEvidence::controller().recordVrState(
					AutomatiaEvidence::Json{
						{"provider", providerKindName(activeProviderKind())},
						{"render_frame", poseRenderFrame},
						{"tracking_space", "recentered_local"},
						{"units", "meters"},
						{"hmd", poseToJson(poseSample.hmd)},
						{"left_grip", poseToJson(poseSample.left.grip)},
						{"left_aim", poseToJson(poseSample.left.aim)},
						{"right_grip", poseToJson(poseSample.right.grip)},
						{"right_aim", poseToJson(poseSample.right.aim)}
					}, ticks);
			}
			XrPosef leftEyePose = rawLeftEyePose;
			const XrVector3f leftIpd = rotate(rawCenterHeadPose.orientation, state.neutralEyeOffsets[0]);
			leftEyePose.position = XrVector3f{
				centerHeadPose.position.x + leftIpd.x,
				centerHeadPose.position.y + leftIpd.y,
				centerHeadPose.position.z + leftIpd.z };
			XrPosef rightEyePose = rawRightEyePose;
			const XrVector3f rightIpd = rotate(rawCenterHeadPose.orientation, state.neutralEyeOffsets[1]);
			rightEyePose.position = XrVector3f{
				centerHeadPose.position.x + rightIpd.x,
				centerHeadPose.position.y + rightIpd.y,
				centerHeadPose.position.z + rightIpd.z };
			if ((++state.poseDiagnosticFrame % 120) == 0)
			{
				printlog(
					"[AUTOMATIA VR] Head translation raw (%.4f, %.4f, %.4f), bounded (%.4f, %.4f, %.4f) m",
					rawCenterHeadPose.position.x,
					rawCenterHeadPose.position.y,
					rawCenterHeadPose.position.z,
					centerHeadPose.position.x,
					centerHeadPose.position.y,
					centerHeadPose.position.z);
			}
			if (!state.poseDiagnosticsLogged)
			{
				constexpr float radiansToDegrees = 57.29577951308232f;
				printlog(
					"[AUTOMATIA VR] View FOV left: L %.3f R %.3f D %.3f U %.3f degrees",
					state.views[0].fov.angleLeft * radiansToDegrees,
					state.views[0].fov.angleRight * radiansToDegrees,
					state.views[0].fov.angleDown * radiansToDegrees,
					state.views[0].fov.angleUp * radiansToDegrees);
				printlog(
					"[AUTOMATIA VR] View FOV right: L %.3f R %.3f D %.3f U %.3f degrees",
					state.views[1].fov.angleLeft * radiansToDegrees,
					state.views[1].fov.angleRight * radiansToDegrees,
					state.views[1].fov.angleDown * radiansToDegrees,
					state.views[1].fov.angleUp * radiansToDegrees);
				printlog(
					"[AUTOMATIA VR] Recentered eye positions: left (%.4f, %.4f, %.4f) right (%.4f, %.4f, %.4f) meters",
					leftEyePose.position.x,
					leftEyePose.position.y,
					leftEyePose.position.z,
					rightEyePose.position.x,
					rightEyePose.position.y,
					rightEyePose.position.z);
				printlog(
					"[AUTOMATIA VR] Recentered head position: (%.4f, %.4f, %.4f) meters",
					centerHeadPose.position.x,
					centerHeadPose.position.y,
					centerHeadPose.position.z);
				state.poseDiagnosticsLogged = true;
			}

			bool allEyesRendered = true;
			for (std::size_t eye = 0; eye < state.swapchains.size(); ++eye)
			{
				SwapchainResources& swapchain = state.swapchains[eye];
				std::uint32_t imageIndex = 0;
				XrSwapchainImageAcquireInfo acquireInfo{ XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO };
				XrSwapchainImageWaitInfo imageWaitInfo{ XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO };
				imageWaitInfo.timeout = XR_INFINITE_DURATION;
				const bool imageAcquired = checkResult(
					xrAcquireSwapchainImage(swapchain.handle, &acquireInfo, &imageIndex),
					"xrAcquireSwapchainImage");
				bool eyeReady = imageAcquired
					&& checkResult(
						xrWaitSwapchainImage(swapchain.handle, &imageWaitInfo),
						"xrWaitSwapchainImage");

				if (eyeReady)
				{
					RenderTarget target;
					target.eye = static_cast<int>(eye);
					target.width = swapchain.width;
					target.height = swapchain.height;
					target.framebuffer = swapchain.framebuffers[imageIndex];
					target.view = state.views[eye];
					target.eyePose = eye == 0 ? leftEyePose : rightEyePose;
					target.headPose = centerHeadPose;
					eyeReady = renderer(target, rendererContext);
					if (eyeReady && composeInterface)
					{
						renderInterface(target);
					}
					if (eyeReady && (eye == 0 || state.stereoMirror))
					{
						// Copy after the floating interface is composed. The monitor
						// mirror is therefore a genuine eye image suitable for issue
						// screenshots, rather than a separate desktop presentation.
						copyEyeToMirror(
							swapchain.framebuffers[imageIndex],
							swapchain.width,
							swapchain.height,
							eye);
					}
				}
				if (imageAcquired
					&& !checkResult(xrReleaseSwapchainImage(swapchain.handle, nullptr), "xrReleaseSwapchainImage"))
				{
					eyeReady = false;
				}
				allEyesRendered = allEyesRendered && eyeReady;

				projectionViews[eye] = XrCompositionLayerProjectionView{ XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW };
				// Submit exactly the same bounded pose used by the renderer.
				projectionViews[eye].pose = composePose(
					state.trackingOrigin,
					eye == 0 ? leftEyePose : rightEyePose);
				projectionViews[eye].fov = state.views[eye].fov;
				projectionViews[eye].subImage.swapchain = swapchain.handle;
				projectionViews[eye].subImage.imageRect.offset = XrOffset2Di{ 0, 0 };
				projectionViews[eye].subImage.imageRect.extent = XrExtent2Di{
					static_cast<int32_t>(swapchain.width),
					static_cast<int32_t>(swapchain.height) };
				projectionViews[eye].subImage.imageArrayIndex = 0;
			}

			if (allEyesRendered)
			{
				rendered = true;
				state.lastMirrorWidth = state.stereoMirror
					? state.swapchains[0].width * 2
					: state.swapchains[0].width;
				state.lastMirrorHeight = state.swapchains[0].height;
			}
		}
	}
	if (!inputUpdated)
	{
		// A non-rendered frame or invalid HMD view must not leave Attack,
		// Defend, movement, or a tablet drag latched from the last good view.
		updateTouchInput(state.session, state.localSpace, frameState.predictedDisplayTime,
			identityPose(), XrVector3f{}, false, false, true);
	}

	XrCompositionLayerProjection projectionLayer{ XR_TYPE_COMPOSITION_LAYER_PROJECTION };
	projectionLayer.space = state.localSpace;
	projectionLayer.viewCount = rendered ? 2 : 0;
	projectionLayer.views = rendered ? projectionViews.data() : nullptr;
	const XrCompositionLayerBaseHeader* layers[] = {
		reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projectionLayer)
	};
	XrFrameEndInfo endInfo{ XR_TYPE_FRAME_END_INFO };
	endInfo.displayTime = frameState.predictedDisplayTime;
	endInfo.environmentBlendMode = state.blendMode;
	endInfo.layerCount = rendered ? 1 : 0;
	endInfo.layers = rendered ? layers : nullptr;
	if (!checkResult(xrEndFrame(state.session, &endInfo), "xrEndFrame"))
	{
		return false;
	}
	return rendered;
}

bool renderFrame(EyeRendererCallback renderer, void* context)
{
	return renderFrameInternal(renderer, context, true, false);
}

namespace
{
struct LoadingFrameContext
{
	unsigned int sourceFramebuffer;
	int sourceWidth;
	int sourceHeight;
};

bool renderLoadingTarget(const RenderTarget& target, void* context)
{
	const auto& source = *static_cast<const LoadingFrameContext*>(context);
	GLint oldRead = 0;
	GLint oldDraw = 0;
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &oldRead);
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &oldDraw);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, source.sourceFramebuffer);
	if (source.sourceFramebuffer == 0)
	{
		glReadBuffer(GL_BACK);
	}
	else
	{
		glReadBuffer(GL_COLOR_ATTACHMENT0);
	}
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target.framebuffer);
	glDrawBuffer(GL_COLOR_ATTACHMENT0);
	glBlitFramebuffer(0, 0, source.sourceWidth, source.sourceHeight,
		0, 0, static_cast<GLint>(target.width), static_cast<GLint>(target.height),
		GL_COLOR_BUFFER_BIT, GL_LINEAR);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(oldRead));
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(oldDraw));
	return true;
}
}

bool renderLoadingFrame(unsigned int sourceFramebuffer, int sourceWidth, int sourceHeight)
{
	if (sourceWidth <= 0 || sourceHeight <= 0)
	{
		return false;
	}
	LoadingFrameContext context{ sourceFramebuffer, sourceWidth, sourceHeight };
	return renderFrameInternal(renderLoadingTarget, &context, false, true);
}

void toggleStereoMirror()
{
	if (!state.initialized || state.swapchains.empty())
	{
		return;
	}
	state.stereoMirror = !state.stereoMirror;
	state.lastMirrorWidth = state.stereoMirror
		? state.swapchains[0].width * 2
		: state.swapchains[0].width;
	printlog(
		"[AUTOMATIA VR] Desktop mirror: %s",
		state.stereoMirror ? "left/right side-by-side" : "left eye");
}

bool mirrorToDesktop(unsigned int desktopFramebuffer, int width, int height)
{
	if (!state.lastMirrorFramebuffer || !width || !height)
	{
		return false;
	}
	GLint oldReadFramebuffer = 0;
	GLint oldDrawFramebuffer = 0;
	glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &oldReadFramebuffer);
	glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &oldDrawFramebuffer);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, state.lastMirrorFramebuffer);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, desktopFramebuffer);
	glBlitFramebuffer(
		0,
		0,
		static_cast<GLint>(state.lastMirrorWidth),
		static_cast<GLint>(state.lastMirrorHeight),
		0,
		0,
		width,
		height,
		GL_COLOR_BUFFER_BIT,
		GL_NEAREST);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(oldReadFramebuffer));
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(oldDrawFramebuffer));
	glBindFramebuffer(GL_FRAMEBUFFER, desktopFramebuffer);
	glViewport(0, 0, width, height);
	glDisable(GL_SCISSOR_TEST);
	return true;
}

void shutdown()
{
	if (state.sessionRunning && state.session != XR_NULL_HANDLE)
	{
		// OpenXR requires xrEndSession after the runtime delivers the
		// SESSION_STATE_STOPPING event. Request the transition and pump the
		// event queue briefly instead of ending a focused session directly;
		// the latter produces XR_ERROR_SESSION_NOT_STOPPING in SteamVR.
		if (state.sessionState != XR_SESSION_STATE_STOPPING)
		{
			checkResult(xrRequestExitSession(state.session), "xrRequestExitSession(shutdown)");
			for (int attempt = 0; attempt < 500 && state.sessionRunning; ++attempt)
			{
				pollEvents();
				if (state.sessionRunning)
				{
					Sleep(1);
				}
			}
		}
		if (state.sessionRunning)
		{
			printlog("[AUTOMATIA VR] Session did not reach STOPPING before shutdown timeout.");
		}
		if (state.sessionRunning && state.sessionState == XR_SESSION_STATE_STOPPING)
		{
			checkResult(xrEndSession(state.session), "xrEndSession(shutdown)");
			state.sessionRunning = false;
		}
	}
	shutdownTouchInputSessionResources();
	shutdownInterface();
	destroySwapchains();
	if (state.localSpace != XR_NULL_HANDLE)
	{
		xrDestroySpace(state.localSpace);
		state.localSpace = XR_NULL_HANDLE;
	}
	if (state.session != XR_NULL_HANDLE)
	{
		xrDestroySession(state.session);
		state.session = XR_NULL_HANDLE;
	}
	shutdownTouchInput();
	if (state.instance != XR_NULL_HANDLE)
	{
		xrDestroyInstance(state.instance);
		state.instance = XR_NULL_HANDLE;
	}
	state = BackendState{};
}

} // namespace AutomatiaVR
