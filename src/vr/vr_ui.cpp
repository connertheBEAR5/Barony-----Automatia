#include "main.hpp"
#include "draw.hpp"
#include "player.hpp"
#include "ui/Frame.hpp"
#include "ui/GameUI.hpp"
#include "ui/Image.hpp"
#include "vr/openxr_backend.hpp"
#include "vr/vr_input.hpp"
#include "vr/vr_ui.hpp"
#include "vr/vr_ui_math.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace AutomatiaVR
{
ConsoleVariable<bool> cvarVrPersistentHotbar("/vr_persistent_hotbar", true);
ConsoleVariable<float> cvarVrStatusEffectScale("/vr_status_effect_scale", .80f);

namespace
{
struct StatusEffectLayout
{
    // Physical dimensions are metres at the panel plane. Keep these separate
    // from the overall user scale so adding more effects cannot produce the
    // enormous fixed-width panel used by the first VR HUD pass.
    static constexpr float iconHeightMeters = .060f;
    static constexpr int maximumRows = 2;
    static constexpr int maximumColumns = 8;
    static constexpr float minimumWidthMeters = iconHeightMeters * 5.f / 6.f;
    static constexpr float maximumWidthMeters = iconHeightMeters
        * maximumColumns / maximumRows;
    static constexpr float horizontalOffsetMeters = -.12f;
    static constexpr float verticalAngleDegrees = -7.f;
    static constexpr float distanceMeters = 1.2f;
};

framebuffer interfaceBuffer{};
Shader panelShader;
bool ready = false;
bool shaderFailed = false;
bool interfaceBufferValidated = false;
bool tablet = false;
bool tabletAnchored = false;
XrQuaternionf tabletAnchor{ 0.f, 0.f, 0.f, 1.f };
// Desktop HUD elements that become independent, comfortable VR panels.  The
// full captured surface remains the inventory/menu tablet, so nothing in the
// regular desktop UI has to be rearranged for VR.
std::array<SDL_Rect, 5> crops{}; // HP, MP, hotbar, XP (tablet only), effects
std::array<SDL_Rect, NUM_HOTBAR_SLOTS> hotbarSlots{};

struct GLState
{
    GLint read, draw, viewport[4], texture, activeTexture, vao;
    GLint srcRgb, dstRgb, srcAlpha, dstAlpha;
    GLboolean blend, depth, scissor, cull, depthMask;
    GLState()
    {
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
        glGetIntegerv(GL_BLEND_SRC_RGB, &srcRgb);
        glGetIntegerv(GL_BLEND_DST_RGB, &dstRgb);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &srcAlpha);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &dstAlpha);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
        blend = glIsEnabled(GL_BLEND);
        depth = glIsEnabled(GL_DEPTH_TEST);
        scissor = glIsEnabled(GL_SCISSOR_TEST);
        cull = glIsEnabled(GL_CULL_FACE);
    }
    ~GLState()
    {
        // Keep the engine's cached shader binding consistent as well.
        Shader::unbind();
        glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glBindVertexArray(vao);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texture);
        glActiveTexture(activeTexture);
        glBlendFuncSeparate(srcRgb, dstRgb, srcAlpha, dstAlpha);
        glDepthMask(depthMask);
        set(GL_BLEND, blend); set(GL_DEPTH_TEST, depth);
        set(GL_SCISSOR_TEST, scissor); set(GL_CULL_FACE, cull);
    }
    static void set(GLenum capability, bool enabled)
    {
        if (enabled) glEnable(capability); else glDisable(capability);
    }
};

SDL_Rect bounds(Frame* frame, int padding = 3)
{
    if (!frame) return {};
    for (auto ancestor = frame; ancestor; ancestor = ancestor->getParent())
    {
        if (ancestor->isDisabled() || ancestor->isInvisible()) return {};
    }
    auto rect = frame->getAbsoluteSize();
    rect.x -= padding; rect.y -= padding;
    rect.w += padding * 2; rect.h += padding * 2;
    const SDL_Rect screen{ 0, 0, Frame::virtualScreenX, Frame::virtualScreenY };
    SDL_IntersectRect(&rect, &screen, &rect);
    return rect;
}

SDL_Rect statusEffectBounds(const StatusEffectQueue_t& queue, int padding = 3)
{
    Frame* frame = queue.statusEffectFrame;
    const SDL_Rect& icons = queue.effectsBoundingBox;
    if (!frame || queue.effectQueue.empty() || icons.w <= 0
        || icons.y <= icons.h)
    {
        return {};
    }
    for (auto ancestor = frame; ancestor; ancestor = ancestor->getParent())
    {
        if (ancestor->isDisabled() || ancestor->isInvisible()) return {};
    }
    const auto parent = frame->getAbsoluteSize();
    SDL_Rect rect{
        parent.x + icons.x - padding,
        parent.y + icons.h - padding,
        icons.w + padding * 2,
        icons.y - icons.h + padding * 2 };
    const SDL_Rect screen{ 0, 0, Frame::virtualScreenX, Frame::virtualScreenY };
    SDL_IntersectRect(&rect, &screen, &rect);
    return rect;
}

std::array<float, 4> uvRect(const SDL_Rect& rect)
{
    return { rect.x / float(Frame::virtualScreenX),
        1.f - (rect.y + rect.h) / float(Frame::virtualScreenY),
        (rect.x + rect.w) / float(Frame::virtualScreenX),
        1.f - rect.y / float(Frame::virtualScreenY) };
}

bool initializeShader()
{
    if (shaderFailed) return false;
    if (panelShader.isInitialized()) return true;
    const char vertex[] = R"(
        in vec3 iPosition;
        in vec2 iTexCoord;
        uniform vec3 uCenter, uRight, uUp;
        uniform vec4 uFov, uUv;
        uniform float uTablet;
        out vec2 TexCoord, PanelUV;
        void main() {
            vec2 pos = iPosition.xy * (1.0 + uTablet * 0.035);
            vec3 p = uCenter + pos.x*uRight + pos.y*uUp;
            gl_Position = vec4(uFov.x*p.x + uFov.z*p.z,
                uFov.y*p.y + uFov.w*p.z, 0.0, -p.z);
            PanelUV = pos * 0.5 + 0.5;
            TexCoord = mix(uUv.xy, uUv.zw, PanelUV);
        })";
    const char fragment[] = R"(
        in vec2 TexCoord, PanelUV;
        uniform sampler2D uTexture;
        uniform float uOpacity, uTablet;
        uniform int uMask, uDigit;
        uniform vec4 uExclude[5];
        out vec4 FragColor;
        bool digitRect(vec2 p, vec4 r) {
            return p.x >= r.x && p.x <= r.z && p.y >= r.y && p.y <= r.w;
        }
        void main() {
            if (uDigit >= 0) {
                // A compact seven-segment number badge remains legible at VR
                // hotbar distance without sampling any neighbouring slot UI.
                vec2 p = PanelUV;
                bool a = uDigit != 1 && uDigit != 4;
                bool b = uDigit != 5 && uDigit != 6;
                bool c = uDigit != 2;
                bool d = uDigit != 1 && uDigit != 4 && uDigit != 7;
                bool e = uDigit == 0 || uDigit == 2 || uDigit == 6 || uDigit == 8;
                bool f = uDigit == 0 || uDigit == 4 || uDigit == 5
                    || uDigit == 6 || uDigit == 8 || uDigit == 9;
                bool g = uDigit != 0 && uDigit != 1 && uDigit != 7;
                bool lit = (a && digitRect(p, vec4(.24,.79,.76,.91)))
                    || (b && digitRect(p, vec4(.67,.50,.82,.84)))
                    || (c && digitRect(p, vec4(.67,.16,.82,.50)))
                    || (d && digitRect(p, vec4(.24,.09,.76,.21)))
                    || (e && digitRect(p, vec4(.18,.16,.33,.50)))
                    || (f && digitRect(p, vec4(.18,.50,.33,.84)))
                    || (g && digitRect(p, vec4(.24,.44,.76,.56)));
                float border = step(.05, p.x) * step(p.x, .95)
                    * step(.05, p.y) * step(p.y, .95);
                FragColor = lit ? vec4(1.0, .82, .22, 1.0)
                    : vec4(.035, .025, .018, .82 * border);
                return;
            }
            if (uTablet > 0.5 && (any(lessThan(PanelUV, vec2(0.0))) ||
                any(greaterThan(PanelUV, vec2(1.0))))) {
                FragColor = vec4(0.10, 0.12, 0.15, 1.0); return;
            }
            if (uMask != 0) {
                for (int i=0; i<5; ++i) {
                    if (all(greaterThanEqual(TexCoord, uExclude[i].xy)) &&
                        all(lessThanEqual(TexCoord, uExclude[i].zw))) discard;
                }
            }
            // The GUI framebuffer already contains the intended tablet/menu
            // pixels. Do not manufacture an opaque gray backing where that
            // capture is transparent: it flashes across the view while the
            // main-menu map, inventory, and loading UI rebuild their frames.
            vec4 c = texture(uTexture, TexCoord); // premultiplied UI capture
            FragColor = c * uOpacity;
        })";
    panelShader.init("Automatia VR interface panels");
    const bool compiled = panelShader.compile(vertex, sizeof(vertex)-1, Shader::Type::Vertex)
        && panelShader.compile(fragment, sizeof(fragment)-1, Shader::Type::Fragment);
    panelShader.bindAttribLocation("iPosition", 0);
    panelShader.bindAttribLocation("iTexCoord", 1);
    if (!compiled || !panelShader.link())
    {
        panelShader.destroy();
        shaderFailed = true;
        printlog("[AUTOMATIA VR] Interface shader failed; see shader errors above.");
        return false;
    }
    printlog("[AUTOMATIA VR] Interface: centered vitals with effects above; hotbar 24 degrees below; XP on tablet; anchored inventory tablet.");
    return true;
}

void drawPanel(const RenderTarget& target, const SDL_Rect& rect,
    const UiMath::Panel& panel, const XrQuaternionf& eyeToWorld,
    bool backdrop, bool exclude, float opacity = 1.f, int digit = -1)
{
    if (rect.w <= 0 || rect.h <= 0 || opacity <= 0.f) return;
    const XrVector3f panelCenterRelativeToEye{
        panel.center.x - target.eyePose.position.x,
        panel.center.y - target.eyePose.position.y,
        panel.center.z - target.eyePose.position.z };
    const auto center = UiMath::rotate(eyeToWorld, panelCenterRelativeToEye);
    const auto right = UiMath::rotate(eyeToWorld, panel.right);
    const auto up = UiMath::rotate(eyeToWorld, panel.up);
    glUniform3f(panelShader.uniform("uCenter"), center.x, center.y, center.z);
    glUniform3f(panelShader.uniform("uRight"), right.x, right.y, right.z);
    glUniform3f(panelShader.uniform("uUp"), up.x, up.y, up.z);
    const auto uv = uvRect(rect);
    glUniform4fv(panelShader.uniform("uUv"), 1, uv.data());
    glUniform1f(panelShader.uniform("uTablet"), backdrop ? 1.f : 0.f);
    glUniform1i(panelShader.uniform("uMask"), exclude ? 1 : 0);
    glUniform1i(panelShader.uniform("uDigit"), digit);
    glUniform1f(panelShader.uniform("uOpacity"), opacity);
    framebuffer::mesh.draw();
}
}

bool wantsInterfaceCapture()
{
    return automatiaVRModeRequested && isActive() && !splitscreen
        && Frame::virtualScreenX > 0 && Frame::virtualScreenY > 0;
}

void captureInterface(const framebuffer& source)
{
    if (!wantsInterfaceCapture() || !source.fbo || !players[clientnum]) return;
    GLState saved;
    glDisable(GL_SCISSOR_TEST);
    const bool reuseValidatedBuffer = interfaceBufferValidated
        && interfaceBuffer.fbo != 0
        && interfaceBuffer.xsize == source.xsize
        && interfaceBuffer.ysize == source.ysize;
    interfaceBuffer.init(source.xsize, source.ysize, GL_LINEAR, GL_LINEAR);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, interfaceBuffer.fbo);
    // framebuffer::init() reuses an unchanged allocation and recreates it on
    // resize. Avoid a synchronous driver status query on every VR frame; the
    // resource is revalidated whenever that allocation changes.
    if (!reuseValidatedBuffer
        && glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        interfaceBufferValidated = false;
        ready = false;
        return;
    }
    interfaceBufferValidated = true;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, source.fbo);
    glBlitFramebuffer(0, 0, source.xsize, source.ysize,
        0, 0, source.xsize, source.ysize, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    auto& player = *players[clientnum];
    const bool newTablet = intro || gamePaused || !player.shootmode
        || player.GUI.isGameoverActive()
        || CalloutMenu[clientnum].calloutMenuIsOpen()
        || FollowerMenu[clientnum].followerMenuIsOpen();
    if (newTablet != tablet) tabletAnchored = false;
    tablet = newTablet;
    crops[0] = bounds(player.hud.hpFrame);
    crops[1] = bounds(player.hud.mpFrame);
    crops[2] = {};
    crops[3] = bounds(player.hud.xpFrame);
    // statusEffectFrame spans the upper half of the desktop HUD for normal UI
    // navigation. Cropping that parent reproduced a tiny copy of the whole HUD
    // above the VR vitals; crop only the icon queue's measured contents.
    crops[4] = statusEffectBounds(StatusEffectQueue[clientnum], 4);
    hotbarSlots.fill({});
    for (size_t slot = 0; slot < player.hotbar.hotbarSlotFrames.size(); ++slot)
    {
        auto frame = player.hotbar.hotbarSlotFrames[slot];
        // Each radial cell samples only its own desktop slot. The old 22px
        // expansion overlapped adjacent cells and turned the wheel into one
        // large, duplicated strip when a slot was selected.
        const auto rect = bounds(frame, 2);
        if (slot < hotbarSlots.size()) hotbarSlots[slot] = rect;
        if (rect.w > 0 && rect.h > 0)
        {
            if (crops[2].w == 0) crops[2] = rect;
            else SDL_UnionRect(&crops[2], &rect, &crops[2]);
        }
    }

    // The mouse hand is drawn outside Frame::draw in desktop mode. Include its
    // current visual here without running the cursor animation or input again.
    if (tablet && inputs.getVirtualMouse(clientnum)->draw_cursor)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, interfaceBuffer.fbo);
        glViewport(0, 0, source.xsize, source.ysize);
        glDisable(GL_DEPTH_TEST);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        const bool oldDrawingGui = drawingGui;
        drawingGui = false;
        if (auto cursor = Image::get("*#images/system/cursor_hand.png"))
        {
            const int w = cursor->getWidth(), h = cursor->getHeight();
            const SDL_Rect pos{ inputs.getMouse(clientnum, Inputs::X) * Frame::virtualScreenX / xres - w/2 + 4,
                inputs.getMouse(clientnum, Inputs::Y) * Frame::virtualScreenY / yres - h/2 + 4, w, h };
            cursor->draw(nullptr, pos, SDL_Rect{ 0, 0, Frame::virtualScreenX, Frame::virtualScreenY });
        }
        drawingGui = oldDrawingGui;
    }
    ready = true;
}

void renderInterface(const RenderTarget& target)
{
    if (!ready || !wantsInterfaceCapture()) return;
    GLState saved;
    if (!initializeShader()) return;
    glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
    glViewport(0, 0, target.width, target.height);
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    panelShader.bind();
    glBindTexture(GL_TEXTURE_2D, interfaceBuffer.fbo_color);
    // Every panel in this eye uses the same inverse view orientation. Cache it
    // once instead of recomputing the quaternion for the panel center, right
    // axis, and up axis on every draw (especially costly for the 10-slot HUD
    // and radial wheel, which each draw a slot plus a digit per eye).
    const auto eyeToWorld = UiMath::inverse(target.eyePose.orientation);
    glUniform1i(panelShader.uniform("uTexture"), 0);
    const auto& f = target.view.fov;
    const float l = std::tan(f.angleLeft), r = std::tan(f.angleRight);
    const float d = std::tan(f.angleDown), u = std::tan(f.angleUp);
    glUniform4f(panelShader.uniform("uFov"), 2.f/(r-l), 2.f/(u-d), (r+l)/(r-l), (u+d)/(u-d));
    // The exclusion uniforms are retained for shader compatibility, but the
    // gameplay view no longer draws a masked copy of the entire desktop HUD.
    // That copy was the source of the tiny duplicate vitals and loose glyphs
    // visible above the intended VR panels.
    const std::array<float, 20> exclusions{};
    glUniform4fv(panelShader.uniform("uExclude[0]"), 5, exclusions.data());
    const SDL_Rect full{ 0, 0, Frame::virtualScreenX, Frame::virtualScreenY };
    const float aspect = full.w / float(full.h);
    const auto& head = target.headPose.orientation;
    if (tablet)
    {
        if (!tabletAnchored) { tabletAnchor = head; tabletAnchored = true; }
        drawPanel(target, full, UiMath::panel(tabletAnchor, 0.f, -12.f, .95f, 1.05f, aspect), eyeToWorld, true, false);
    }
    else
    {
        const auto yaw = UiMath::yawOnly(head);
        XrPosef wristPose{};
        int wristSelection = -1;
        const bool wristHotbar = getWristHotbarPose(wristPose, wristSelection);
        if (!wristHotbar && persistentHotbarEnabled())
        {
            // Build the persistent hotbar from ten isolated source cells. A
            // single union crop also captured controller glyphs and uneven
            // whitespace, which made the bar overlap and shrink unpredictably.
            constexpr float slotWidth = .075f;
            constexpr float spacing = .084f;
            // Unlike the tablet, this is a head-locked comfort HUD. Include
            // the current HMD position so leaning, recentering, and returning
            // from SteamVR's tracking bounds cannot alter its apparent range.
            const auto center = UiMath::panel(target.headPose,
                0.f, -24.f, 1.18f, 1.f, 1.f).center;
            for (int slot = 0; slot < NUM_HOTBAR_SLOTS; ++slot)
            {
                if (hotbarSlots[slot].w <= 0 || hotbarSlots[slot].h <= 0) continue;
                const float x = (slot - (NUM_HOTBAR_SLOTS - 1) * .5f) * spacing;
                UiMath::Panel slotPanel{
                    { center.x + UiMath::rotate(yaw, { x, 0.f, 0.f }).x,
                        center.y + UiMath::rotate(yaw, { x, 0.f, 0.f }).y,
                        center.z + UiMath::rotate(yaw, { x, 0.f, 0.f }).z },
                    UiMath::rotate(yaw, { slotWidth * .5f, 0.f, 0.f }),
                    UiMath::rotate(yaw, { 0.f, slotWidth * .5f
                        * hotbarSlots[slot].h / float(hotbarSlots[slot].w), 0.f }) };
                drawPanel(target, hotbarSlots[slot], slotPanel, eyeToWorld, false, false);
                const auto numberOffset = UiMath::rotate(yaw, { x, .057f, 0.f });
                UiMath::Panel numberPanel{
                    { center.x + numberOffset.x, center.y + numberOffset.y,
                        center.z + numberOffset.z },
                    UiMath::rotate(yaw, { .012f, 0.f, 0.f }),
                    UiMath::rotate(yaw, { 0.f, .019f, 0.f }) };
                drawPanel(target, full, numberPanel, eyeToWorld, false, false, 1.f,
                    slot == NUM_HOTBAR_SLOTS - 1 ? 0 : slot + 1);
            }
        }
        if (wristHotbar)
        {
            // Match the right-stick selection with a true radial wheel beside
            // the right wrist. Every key remains a separate crop on one flat
            // viewer-facing plane, avoiding the edge-on and overlapping cards
            // produced by the old 3D ring.
            constexpr float slotWidth = .082f;
            constexpr float wheelRadius = .225f;
            constexpr float twoPi = 6.2831853071795864769f;
            const auto wristOffset = UiMath::rotate(yaw, { -.08f, .13f, -.16f });
            const XrVector3f center{
                wristPose.position.x + wristOffset.x,
                wristPose.position.y + wristOffset.y,
                wristPose.position.z + wristOffset.z };
            for (int slot = 0; slot < NUM_HOTBAR_SLOTS; ++slot)
            {
                if (hotbarSlots[slot].w <= 0 || hotbarSlots[slot].h <= 0) continue;
                // This is the center of the same angular sector used by
                // vr_input.cpp, so the highlighted key always lies in the
                // direction the player is pressing.
                const float angle = -3.14159265358979323846f
                    + (slot + .5f) * twoPi / NUM_HOTBAR_SLOTS;
                const float x = std::cos(angle) * wheelRadius;
                const float y = std::sin(angle) * wheelRadius;
                const auto offset = UiMath::rotate(yaw, { x, y, 0.f });
                const float selectedScale = slot == wristSelection ? 1.18f : 1.f;
                UiMath::Panel slotPanel{
                    { center.x + offset.x, center.y + offset.y, center.z + offset.z },
                    UiMath::rotate(yaw, { slotWidth * selectedScale * .5f, 0.f, 0.f }),
                    UiMath::rotate(yaw, { 0.f, slotWidth * selectedScale * .5f
                        * hotbarSlots[slot].h / float(hotbarSlots[slot].w), 0.f }) };
                drawPanel(target, hotbarSlots[slot], slotPanel, eyeToWorld, false, false,
                    slot == wristSelection ? 1.f : .78f);
                const float numberRadius = wheelRadius + .075f;
                const auto numberOffset = UiMath::rotate(yaw,
                    { std::cos(angle) * numberRadius, std::sin(angle) * numberRadius, 0.f });
                UiMath::Panel numberPanel{
                    { center.x + numberOffset.x, center.y + numberOffset.y,
                        center.z + numberOffset.z },
                    UiMath::rotate(yaw, { .014f, 0.f, 0.f }),
                    UiMath::rotate(yaw, { 0.f, .022f, 0.f }) };
                drawPanel(target, full, numberPanel, eyeToWorld, false, false,
                    slot == wristSelection ? 1.f : .82f,
                    slot == NUM_HOTBAR_SLOTS - 1 ? 0 : slot + 1);
            }
        }
        for (int i = 0; i < 2; ++i)
        {
            if (crops[i].w > 0 && crops[i].h > 0)
                drawPanel(target, crops[i], UiMath::panel(target.headPose, -.12f, -14.f - i*3.5f,
                    1.2f, .34f, crops[i].w / float(crops[i].h)), eyeToWorld, false, false);
        }
        // Effects sit directly above the vitals rather than consuming the
        // upper view. XP is deliberately omitted here: it remains available
        // on the same tablet as inventory, character and spell screens.
        if (crops[4].w > 0 && crops[4].h > 0)
        {
            // Size from the actual crop aspect so one icon remains compact and
            // a longer queue expands only to the centralized comfort maximum.
            // The row/column limits document the desktop queue layout contract;
            // if that layout grows beyond 2x8, the width cap keeps it safe until
            // a dedicated status-panel paginator is added.
            const float effectAspect = crops[4].w / float(crops[4].h);
            const float scale = statusEffectUiScale();
            const float effectWidth = std::min(
                StatusEffectLayout::maximumWidthMeters * scale,
                std::max(StatusEffectLayout::minimumWidthMeters * scale,
                    StatusEffectLayout::iconHeightMeters * scale * effectAspect));
            drawPanel(target, crops[4], UiMath::panel(target.headPose,
                StatusEffectLayout::horizontalOffsetMeters,
                StatusEffectLayout::verticalAngleDegrees,
                StatusEffectLayout::distanceMeters, effectWidth, effectAspect),
                eyeToWorld, false, false);
        }
    }
}

void recenterInterface() { tabletAnchored = false; }

void resetInterfaceCapture()
{
    ready = false;
    tablet = false;
    tabletAnchored = false;
    crops.fill({});
    hotbarSlots.fill({});
}

bool isTabletInterfaceVisible()
{
    return ready && tablet && tabletAnchored;
}

bool persistentHotbarEnabled()
{
    return *cvarVrPersistentHotbar;
}

void setPersistentHotbarEnabled(const bool enabled)
{
    *cvarVrPersistentHotbar = enabled;
}

float statusEffectUiScale()
{
    return std::max(.40f, std::min(1.20f, *cvarVrStatusEffectScale));
}

void setStatusEffectUiScale(const float scale)
{
    *cvarVrStatusEffectScale = std::max(.40f, std::min(1.20f, scale));
}

bool pointInterface(const XrPosef& rayPose, XrVector2f& uv)
{
    if (!isTabletInterfaceVisible() || Frame::virtualScreenX <= 0 || Frame::virtualScreenY <= 0)
    {
        return false;
    }
    const float aspect = Frame::virtualScreenX / float(Frame::virtualScreenY);
    return UiMath::intersect(UiMath::panel(tabletAnchor, 0.f, -12.f, .95f, 1.05f, aspect), rayPose, uv);
}

bool touchInterface(const XrPosef& controllerPose, XrVector2f& uv,
    float& signedDistanceMeters)
{
    if (!isTabletInterfaceVisible() || Frame::virtualScreenX <= 0 || Frame::virtualScreenY <= 0)
    {
        return false;
    }
    const float aspect = Frame::virtualScreenX / float(Frame::virtualScreenY);
    // Nine centimetres approximates the controller-to-index-tip reach. A
    // five-centimetre capture shell is close enough to suppress the ray
    // without letting the controller body or palm press distant widgets.
    return UiMath::touch(UiMath::panel(tabletAnchor, 0.f, -12.f, .95f, 1.05f, aspect),
        controllerPose, .09f, .05f, uv, signedDistanceMeters);
}

void shutdownInterface()
{
    interfaceBuffer.destroy();
    Shader::unbind();
    panelShader.destroy();
    resetInterfaceCapture();
    shaderFailed = false;
    interfaceBufferValidated = false;
}
}
