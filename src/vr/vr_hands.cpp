#include "vr/vr_hands.hpp"

#if defined(AUTOMATIA_OPENXR)

#include "draw.hpp"
#include "entity.hpp"
#include "items.hpp"
#include "player.hpp"
#include "stat.hpp"
#include "vr/openxr_backend.hpp"
#include "vr/vr_input.hpp"
#include "vr/vr_item_pose.hpp"
#include "vr/vr_model_viewer.hpp"
#include "vr/vr_network.hpp"
#include "vr/vr_ui_math.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace AutomatiaVR
{
ConsoleVariable<float> cvarVrHandModelScale("/vr_hand_model_scale", .34f);
ConsoleVariable<float> cvarVrHeldItemModelScale("/vr_held_item_model_scale", .38f);
namespace
{
list_t renderOnlyHands{};
Entity* handEntities[2]{};
Entity* remoteHandEntities[MAXPLAYERS][2]{};
Entity* handFlameEntities[MAXPLAYERS][2]{};
Entity* viewerEntityInstance{};

struct LoggedItemPose
{
    bool initialized = false;
    bool equipped = false;
    int itemType = -1;
    int category = -1;
    int model = -1;
    std::string interactionProfile;
    ItemPoses::Transform pose{};
    float finalScale = 0.f;
};
std::array<LoggedItemPose, 2> loggedItemPoses{};

Entity& handEntity(int index)
{
    if (!handEntities[index])
    {
        handEntities[index] = new Entity(0, 1, &renderOnlyHands, nullptr);
        handEntities[index]->flags[PASSABLE] = true;
        handEntities[index]->flags[NOUPDATE] = true;
        handEntities[index]->flags[UNCLICKABLE] = true;
        handEntities[index]->flags[ENTITY_SKIP_CULLING] = true;
        handEntities[index]->flags[BRIGHT] = true;
    }
    return *handEntities[index];
}

Entity& remoteHandEntity(int player, int index)
{
    if (!remoteHandEntities[player][index])
    {
        remoteHandEntities[player][index] = new Entity(0, 1, &renderOnlyHands, nullptr);
        remoteHandEntities[player][index]->flags[PASSABLE] = true;
        remoteHandEntities[player][index]->flags[NOUPDATE] = true;
        remoteHandEntities[player][index]->flags[UNCLICKABLE] = true;
        remoteHandEntities[player][index]->flags[ENTITY_SKIP_CULLING] = true;
        remoteHandEntities[player][index]->flags[BRIGHT] = true;
    }
    return *remoteHandEntities[player][index];
}

Entity& handFlameEntity(int player, int index)
{
    if (!handFlameEntities[player][index])
    {
        handFlameEntities[player][index] = new Entity(0, 1, &renderOnlyHands, nullptr);
        handFlameEntities[player][index]->sprite = SPRITE_FLAME;
        handFlameEntities[player][index]->flags[PASSABLE] = true;
        handFlameEntities[player][index]->flags[NOUPDATE] = true;
        handFlameEntities[player][index]->flags[UNCLICKABLE] = true;
        handFlameEntities[player][index]->flags[ENTITY_SKIP_CULLING] = true;
        handFlameEntities[player][index]->flags[SPRITE] = true;
        handFlameEntities[player][index]->flags[BRIGHT] = true;
        handFlameEntities[player][index]->ditheringDisabled = true;
    }
    return *handFlameEntities[player][index];
}

Entity& viewerEntity()
{
    if (!viewerEntityInstance)
    {
        viewerEntityInstance = new Entity(0, 1, &renderOnlyHands, nullptr);
        viewerEntityInstance->flags[PASSABLE] = true;
        viewerEntityInstance->flags[NOUPDATE] = true;
        viewerEntityInstance->flags[UNCLICKABLE] = true;
        viewerEntityInstance->flags[ENTITY_SKIP_CULLING] = true;
        viewerEntityInstance->flags[BRIGHT] = true;
    }
    return *viewerEntityInstance;
}

int bareHandModel(int player, bool right)
{
    if (player < 0 || player >= MAXPLAYERS || !players[player]
        || !players[player]->entity || !stats[player])
    {
        return right ? 635 : 657;
    }
    auto race = players[player]->entity->getMonsterFromPlayerRace(stats[player]->playerRace);
    int appearance = stats[player]->stat_appearance;
    if (players[player]->entity->effectShapeshift != NOTHING)
    {
        race = static_cast<Monster>(players[player]->entity->effectShapeshift);
    }
    else if (players[player]->entity->effectPolymorph != NOTHING)
    {
        if (players[player]->entity->effectPolymorph > NUMMONSTERS)
        {
            race = HUMAN;
            appearance = players[player]->entity->effectPolymorph - 100;
        }
        else
        {
            race = static_cast<Monster>(players[player]->entity->effectPolymorph);
        }
    }

    int left = 657;
    bool humanArmSet = false;
    switch (race)
    {
        case SKELETON: left = 773; break;
        case INCUBUS: left = 775; break;
        case SUCCUBUS: left = 777; break;
        case GOBLIN: left = 779; break;
        case AUTOMATON: left = 781; break;
        case INSECTOID: left = stats[player]->sex == FEMALE ? 785 : 783; break;
        case GOATMAN: left = 787; break;
        case VAMPIRE: left = 789; break;
        case DRYAD: left = 2319; break;
        case MYCONID: left = 2327; break;
        case GREMLIN: left = stats[clientnum]->sex == FEMALE ? 2323 : 2325; break;
        case SALAMANDER: left = 2329; break;
        case GNOME: left = 2321; break;
        case HUMAN:
        default:
            left = appearance / 6 == 0 ? 656 : appearance / 6 == 1 ? 657 : 658;
            humanArmSet = true;
            break;
    }
    // Human first-person arm colors are stored in two separate three-model
    // ranges. Other humanoid skin hands are adjacent left/right pairs.
    return right ? (humanArmSet ? left - 22 : left + 1) : left;
}

Item* handItem(int player, bool right, bool dominantLeft)
{
    if (player < 0 || player >= MAXPLAYERS || !stats[player]) return nullptr;
    const bool dominantPhysicalHand = right != dominantLeft;
    return dominantPhysicalHand ? stats[player]->weapon : stats[player]->shield;
}

int handModel(int player, bool right, bool dominantLeft)
{
    Item* equipped = handItem(player, right, dominantLeft);
    const int model = equipped ? itemModelFirstperson(equipped) : 0;
    return model > 0 ? model : bareHandModel(player, right);
}

XrVector3f transformDirection(const mat4x4_t& matrix, const XrVector3f& direction)
{
    vec4_t input(direction.x, direction.y, direction.z, 0.f), output;
    mul_mat_vec4(&output, &matrix, &input);
    return { static_cast<float>(output.x), static_cast<float>(output.y), static_cast<float>(output.z) };
}

XrVector3f normalized(const XrVector3f& value)
{
    const float length = std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    if (length < .00001f) return { 0.f, 1.f, 0.f };
    return { value.x / length, value.y / length, value.z / length };
}

float dot(const XrVector3f& a, const XrVector3f& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

XrVector3f cross(const XrVector3f& a, const XrVector3f& b)
{
    return { a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x };
}

XrVector3f rotateControllerCorrection(XrVector3f value,
    const std::array<float, 3>& degrees)
{
    constexpr float toRadians = PI / 180.f;
    const float rx = degrees[0] * toRadians;
    const float ry = degrees[1] * toRadians;
    const float rz = degrees[2] * toRadians;

    const float cx = std::cos(rx), sx = std::sin(rx);
    value = { value.x, value.y * cx - value.z * sx,
        value.y * sx + value.z * cx };
    const float cy = std::cos(ry), sy = std::sin(ry);
    value = { value.x * cy + value.z * sy, value.y,
        -value.x * sy + value.z * cy };
    const float cz = std::cos(rz), sz = std::sin(rz);
    return { value.x * cz - value.y * sz,
        value.x * sz + value.y * cz, value.z };
}

void controllerModelAxes(bool equipped, const ItemPoses::Transform& pose,
    const XrQuaternionf& orientation, XrVector3f& modelX, XrVector3f& modelY)
{
    const auto configuredForward = rotateControllerCorrection(
        { pose.modelForward[0], pose.modelForward[1], pose.modelForward[2] },
        pose.rotationDegrees);
    const auto configuredUp = rotateControllerCorrection(
        { pose.modelUp[0], pose.modelUp[1], pose.modelUp[2] },
        pose.rotationDegrees);
    const XrVector3f forward = normalized(UiMath::rotate(orientation,
        configuredForward));
    XrVector3f up = normalized(UiMath::rotate(orientation, configuredUp));

    if (equipped)
    {
        // Barony's first-person items are authored along voxel Z. Their handle
        // is at high Z, so model -Z points from the grip toward the blade/head.
        const XrVector3f modelZ{ -forward.x, -forward.y, -forward.z };
        up = normalized({ up.x - modelZ.x * dot(up, modelZ),
            up.y - modelZ.y * dot(up, modelZ),
            up.z - modelZ.z * dot(up, modelZ) });
        modelX = normalized(cross(up, modelZ));
        modelY = normalized(cross(modelZ, modelX));
    }
    else
    {
        modelX = forward;
        modelY = normalized({ up.x - modelX.x * dot(up, modelX),
            up.y - modelX.y * dot(up, modelX),
            up.z - modelX.z * dot(up, modelX) });
    }
}

void solveEntityOrientation(Entity& entity, XrVector3f worldModelX,
    XrVector3f worldModelY)
{
    worldModelX = normalized(worldModelX);
    worldModelY = normalized({
        worldModelY.x - worldModelX.x * dot(worldModelY, worldModelX),
        worldModelY.y - worldModelX.y * dot(worldModelY, worldModelX),
        worldModelY.z - worldModelX.z * dot(worldModelY, worldModelX) });
    const float horizontal = std::sqrt(worldModelX.x * worldModelX.x
        + worldModelX.z * worldModelX.z);
    entity.yaw = std::atan2(worldModelX.z, worldModelX.x);
    entity.pitch = -std::atan2(worldModelX.y, std::max(.0001f, horizontal));

    mat4x4_t noRoll(1.f), scratch, identity(1.f);
    rotate_mat(&scratch, &noRoll, 360.f - entity.yaw * 180.f / PI, &identity.y);
    noRoll = scratch;
    rotate_mat(&scratch, &noRoll, 360.f - entity.pitch * 180.f / PI, &identity.z);
    XrVector3f noRollModelY = normalized(transformDirection(scratch,
        { 0.f, 1.f, 0.f }));
    noRollModelY = normalized({
        noRollModelY.x - worldModelX.x * dot(noRollModelY, worldModelX),
        noRollModelY.y - worldModelX.y * dot(noRollModelY, worldModelX),
        noRollModelY.z - worldModelX.z * dot(noRollModelY, worldModelX) });
    entity.roll = std::atan2(dot(worldModelX, cross(noRollModelY, worldModelY)),
        dot(noRollModelY, worldModelY));
}

void applyModelAnchor(Entity& entity, const ItemPoses::Transform& pose,
    float scale, const voxel_t* customModel = nullptr)
{
    entity.focalx = pose.focal[0];
    entity.focaly = pose.focal[1];
    entity.focalz = pose.focal[2];
    const voxel_t* model = customModel;
    if (!model && entity.sprite > 0
        && static_cast<unsigned int>(entity.sprite) < nummodels)
    {
        model = models[entity.sprite];
    }
    if (!pose.useGripPoint || !model)
    {
        return;
    }

    const auto focal = ItemPoses::focalForGripPoint(pose.gripPoint,
        { static_cast<float>(model->sizex), static_cast<float>(model->sizey),
            static_cast<float>(model->sizez) }, scale);
    entity.focalx = focal[0];
    entity.focaly = focal[1];
    entity.focalz = focal[2];
}

void logResolvedItemPose(int index, bool right, bool equipped, int itemType,
    int category, int model, const char* interactionProfile,
    const ItemPoses::Transform& pose, float finalScale)
{
    LoggedItemPose& logged = loggedItemPoses[index];
    const std::string profile = interactionProfile ? interactionProfile : "";
    const auto sameVec = [](const std::array<float, 3>& lhs,
        const std::array<float, 3>& rhs)
    {
        return lhs == rhs;
    };
    const bool samePose = sameVec(logged.pose.positionMeters, pose.positionMeters)
        && sameVec(logged.pose.rotationDegrees, pose.rotationDegrees)
        && sameVec(logged.pose.focal, pose.focal)
        && sameVec(logged.pose.modelForward, pose.modelForward)
        && sameVec(logged.pose.modelUp, pose.modelUp)
        && sameVec(logged.pose.gripPoint, pose.gripPoint)
        && logged.pose.useGripPoint == pose.useGripPoint
        && logged.pose.scale == pose.scale
        && logged.finalScale == finalScale;
    if (logged.initialized && logged.equipped == equipped
        && logged.itemType == itemType && logged.category == category
        && logged.model == model && logged.interactionProfile == profile
        && samePose)
    {
        return;
    }
    logged.initialized = true;
    logged.equipped = equipped;
    logged.itemType = itemType;
    logged.category = category;
    logged.model = model;
    logged.interactionProfile = profile;
    logged.pose = pose;
    logged.finalScale = finalScale;
    printlog("[AUTOMATIA VR ITEM] hand=%s equipped=%d item=%d category=%d model=%d profile=%s position_m=(%.4f,%.4f,%.4f) rotation_deg=(%.2f,%.2f,%.2f) grip=%s(%.3f,%.3f,%.3f) model_forward=(%.2f,%.2f,%.2f) model_up=(%.2f,%.2f,%.2f) final_scale=%.4f",
        right ? "right" : "left", equipped ? 1 : 0, itemType, category,
        model, profile.empty() ? "<none>" : profile.c_str(),
        pose.positionMeters[0], pose.positionMeters[1], pose.positionMeters[2],
        pose.rotationDegrees[0], pose.rotationDegrees[1], pose.rotationDegrees[2],
        pose.useGripPoint ? "" : "disabled:", pose.gripPoint[0],
        pose.gripPoint[1], pose.gripPoint[2], pose.modelForward[0],
        pose.modelForward[1], pose.modelForward[2], pose.modelUp[0],
        pose.modelUp[1], pose.modelUp[2], finalScale);
}

void renderHeldFlame(view_t& camera, int player, int index,
    const Entity& heldEntity, const Item* item,
    const XrVector3f& worldForward, const ItemPoses::Transform& pose,
    float modelScale)
{
    if (!item || (item->type != TOOL_TORCH && item->type != TOOL_LANTERN)
        || heldEntity.sprite <= 0
        || static_cast<unsigned int>(heldEntity.sprite) >= nummodels
        || !models[heldEntity.sprite])
    {
        return;
    }

    // The held model is anchored at its grip. Put the flame at the opposite
    // end of the authored voxel-Z axis, in the same controller-derived frame.
    // This particle is drawn directly from the render-only hand list and can
    // never become a map entity or projectile blocker.
    const voxel_t& model = *models[heldEntity.sprite];
    const float gripAlongModel = pose.useGripPoint ? pose.gripPoint[2] : .82f;
    const float tipDistance = std::max(.25f,
        (gripAlongModel - .04f) * model.sizez * modelScale * .5f);
    Entity& flame = handFlameEntity(player, index);
    flame.x = heldEntity.x + worldForward.x * tipDistance;
    flame.z = heldEntity.z - worldForward.y * tipDistance;
    flame.y = heldEntity.y + worldForward.z * tipDistance;
    const float flicker = .20f + .025f * std::sin(static_cast<float>(ticks + index * 7));
    flame.scalex = flicker;
    flame.scaley = flicker;
    flame.scalez = flicker;
    flame.dithering[&camera].value = Entity::Dither::MAX;
    flame.dithering[&camera].lastUpdateTick = ticks;
    glDrawSprite(&camera, &flame, REALCOLORS);
}

XrVector3f bodyDirectionToWorld(const XrVector3f& value, float yaw)
{
    const float forward = -value.z;
    const float right = value.x;
    return { std::cos(yaw) * forward - std::sin(yaw) * right,
        value.y,
        std::sin(yaw) * forward + std::cos(yaw) * right };
}
}

void renderTrackedHands(view_t& camera, const mat4x4_t& neutralWorldToView,
    const XrPosef& headPose)
{
    mat4x4_t viewToWorld;
    if (!invertMatrix4x4(&viewToWorld, &neutralWorldToView)) return;

    // Direct voxel draws happen after the ordinary entity pass. Force the
    // renderer's program cache and the actual OpenGL binding back into sync;
    // a stale cached bright-voxel binding generated GL_INVALID_OPERATION for
    // every tracked hand in the previous build.
    Shader::unbind();

    const voxel_t* viewerVoxel = nullptr;
    const polymodel_t* viewerPoly = nullptr;
    ItemPoses::Transform viewerTransform{};
    bool viewerAttached = false;
    bool viewerRight = true;
    XrPosef viewerAnchor{};
    const bool viewerActive = ModelViewer::renderData(viewerVoxel, viewerPoly,
        viewerTransform, viewerAttached, viewerRight, viewerAnchor, headPose);

    for (int index = 0; index < 2; ++index)
    {
        const bool right = index == 1;
        TrackedHandPose tracked{};
        if (!getTrackedHandPose(right, tracked)) continue;
        if (spellGestureHandsSuppressed()) continue;

        Entity& entity = handEntity(index);
        const bool authoringModel = viewerActive && viewerAttached
            && viewerRight == right && viewerVoxel && viewerPoly;
        Item* equippedItem = authoringModel || spellGestureActive() ? nullptr
            : handItem(clientnum, right, dominantHandIsLeft());
        const int equippedModel = equippedItem ? itemModelFirstperson(equippedItem) : 0;
        const bool equipped = authoringModel || (equippedItem && equippedModel > 0);
        entity.sprite = authoringModel ? 1
            : (equipped ? equippedModel : bareHandModel(clientnum, right));
        if (!authoringModel && (entity.sprite <= 0
            || static_cast<unsigned int>(entity.sprite) >= nummodels)) continue;

        const int itemType = equippedItem ? static_cast<int>(equippedItem->type) : -1;
        const int category = equippedItem
            ? static_cast<int>(itemCategory(equippedItem)) : -1;
        const auto pose = authoringModel ? viewerTransform
            : ItemPoses::resolve(equipped, itemType, category,
                entity.sprite, right, currentInteractionProfile(right));
        const auto configuredOffset = UiMath::rotate(tracked.pose.orientation,
            { pose.positionMeters[0], pose.positionMeters[1], pose.positionMeters[2] });

        const XrVector3f localRender{
            (tracked.pose.position.x + configuredOffset.x) * kBaronyRenderUnitsPerMeter,
            (tracked.pose.position.y + configuredOffset.y) * kBaronyRenderUnitsPerMeter,
            (tracked.pose.position.z + configuredOffset.z) * kBaronyRenderUnitsPerMeter };
        const XrVector3f worldOffset = transformDirection(viewToWorld, localRender);
        const float cameraRenderX = static_cast<float>(camera.x * 32.0);
        const float cameraRenderY = static_cast<float>(-camera.z);
        const float cameraRenderZ = static_cast<float>(camera.y * 32.0);
        entity.x = (cameraRenderX + worldOffset.x) * .5f;
        entity.z = -(cameraRenderY + worldOffset.y + 1.f) * .5f;
        entity.y = (cameraRenderZ + worldOffset.z) * .5f;

        XrVector3f controllerModelX{}, controllerModelY{};
        controllerModelAxes(equipped, pose, tracked.pose.orientation,
            controllerModelX, controllerModelY);
        solveEntityOrientation(entity,
            transformDirection(viewToWorld, controllerModelX),
            transformDirection(viewToWorld, controllerModelY));
        const XrVector3f worldForward = transformDirection(viewToWorld,
            UiMath::rotate(tracked.pose.orientation, rotateControllerCorrection(
                { pose.modelForward[0], pose.modelForward[1], pose.modelForward[2] },
                pose.rotationDegrees)));
        const float scale = (equipped ? heldItemModelScale() : handModelScale())
            * pose.scale;
        logResolvedItemPose(index, right, equipped, itemType, category,
            authoringModel ? -1 : entity.sprite, currentInteractionProfile(right), pose, scale);
        applyModelAnchor(entity, pose, scale, authoringModel ? viewerVoxel : nullptr);
        entity.scalex = scale;
        entity.scaley = scale;
        entity.scalez = scale;
        entity.dithering[&camera].value = Entity::Dither::MAX;
        entity.dithering[&camera].lastUpdateTick = ticks;
        if (authoringModel)
            glDrawVoxelCustom(&camera, &entity, REALCOLORS,
                const_cast<voxel_t*>(viewerVoxel), const_cast<polymodel_t*>(viewerPoly));
        else
        {
            glDrawVoxel(&camera, &entity, REALCOLORS);
            renderHeldFlame(camera, clientnum, index, entity, equippedItem,
                worldForward, pose, scale);
        }
    }

    if (viewerActive && !viewerAttached && viewerVoxel && viewerPoly)
    {
        Entity& entity = viewerEntity();
        const XrVector3f localRender{
            viewerAnchor.position.x * kBaronyRenderUnitsPerMeter,
            viewerAnchor.position.y * kBaronyRenderUnitsPerMeter,
            viewerAnchor.position.z * kBaronyRenderUnitsPerMeter };
        const XrVector3f worldOffset = transformDirection(viewToWorld, localRender);
        entity.x = (static_cast<float>(camera.x * 32.0) + worldOffset.x) * .5f;
        entity.z = -(static_cast<float>(-camera.z) + worldOffset.y + 1.f) * .5f;
        entity.y = (static_cast<float>(camera.y * 32.0) + worldOffset.z) * .5f;
        XrVector3f modelX{}, modelY{};
        controllerModelAxes(true, viewerTransform, viewerAnchor.orientation, modelX, modelY);
        solveEntityOrientation(entity, transformDirection(viewToWorld, modelX),
            transformDirection(viewToWorld, modelY));
        const float longest = static_cast<float>(std::max({ viewerVoxel->sizex,
            viewerVoxel->sizey, viewerVoxel->sizez, 1 }));
        const float scale = std::min(.8f, 7.f / longest) * viewerTransform.scale;
        entity.focalx = entity.focaly = entity.focalz = 0.f;
        entity.scalex = entity.scaley = entity.scalez = scale;
        entity.dithering[&camera].value = Entity::Dither::MAX;
        entity.dithering[&camera].lastUpdateTick = ticks;
        glDrawVoxelCustom(&camera, &entity, REALCOLORS,
            const_cast<voxel_t*>(viewerVoxel), const_cast<polymodel_t*>(viewerPoly));
    }
    renderRemoteTrackedHands(camera);
}

void renderRemoteTrackedHands(view_t& camera)
{
	Shader::unbind();
	// Remote hand poses are presentation-only. Desktop Automatia peers receive
	// the same packets and render these models without needing an XR runtime.
	for (int player = 0; player < MAXPLAYERS; ++player)
	{
		NetworkHands::RemoteState remote{};
		if (!NetworkHands::remoteState(player, remote) || !players[player]
			|| !players[player]->entity || !stats[player]) continue;
		const Entity& body = *players[player]->entity;
		const float bodyYaw = static_cast<float>(body.yaw);
		const float unitsPerMeter = kBaronyRenderUnitsPerMeter * .5f;
		for (int index = 0; index < 2; ++index)
		{
			if (!remote.valid[index]) continue;
			const bool right = index == 1;
			Entity& entity = remoteHandEntity(player, index);
			Item* equippedItem = handItem(player, right, remote.dominantLeft);
			const int equippedModel = equippedItem ? itemModelFirstperson(equippedItem) : 0;
			const bool equipped = equippedItem && equippedModel > 0;
			entity.sprite = equipped ? equippedModel : bareHandModel(player, right);
			if (entity.sprite <= 0 || static_cast<unsigned int>(entity.sprite) >= nummodels) continue;
			const auto& pose = remote.hands[index];
			const int itemType = equipped ? static_cast<int>(equippedItem->type) : -1;
			const int category = equipped
				? static_cast<int>(itemCategory(equippedItem)) : -1;
			const auto configured = ItemPoses::resolve(equipped, itemType,
				category, entity.sprite, right);
			const auto configuredOffset = UiMath::rotate(pose.orientation,
				{ configured.positionMeters[0], configured.positionMeters[1],
					configured.positionMeters[2] });
			const XrVector3f configuredPosition{
				pose.position.x + configuredOffset.x,
				pose.position.y + configuredOffset.y,
				pose.position.z + configuredOffset.z };
			const float lateral = configuredPosition.x * unitsPerMeter;
			const float configuredForward = -configuredPosition.z * unitsPerMeter;
			entity.x = body.x + std::cos(bodyYaw) * configuredForward - std::sin(bodyYaw) * lateral;
			entity.y = body.y + std::sin(bodyYaw) * configuredForward + std::cos(bodyYaw) * lateral;
			entity.z = body.z - 4.5f - configuredPosition.y * unitsPerMeter;

            XrVector3f controllerModelX{}, controllerModelY{};
            controllerModelAxes(equipped, configured, pose.orientation,
                controllerModelX, controllerModelY);
            solveEntityOrientation(entity,
                bodyDirectionToWorld(controllerModelX, bodyYaw),
                bodyDirectionToWorld(controllerModelY, bodyYaw));
			const XrVector3f worldForward = bodyDirectionToWorld(
				UiMath::rotate(pose.orientation, rotateControllerCorrection(
					{ configured.modelForward[0], configured.modelForward[1],
						configured.modelForward[2] }, configured.rotationDegrees)),
				bodyYaw);
            const float scale = (equipped ? heldItemModelScale() : handModelScale())
                * configured.scale;
            applyModelAnchor(entity, configured, scale);
            entity.scalex = entity.scaley = entity.scalez = scale;
			entity.dithering[&camera].value = Entity::Dither::MAX;
			entity.dithering[&camera].lastUpdateTick = ticks;
			glDrawVoxel(&camera, &entity, REALCOLORS);
			renderHeldFlame(camera, player, index, entity, equippedItem,
				worldForward, configured, scale);
		}
	}
}

float handModelScale()
{
    return std::max(.20f, std::min(.60f, *cvarVrHandModelScale));
}

void setHandModelScale(float scale)
{
    *cvarVrHandModelScale = std::max(.20f, std::min(.60f, scale));
}

float heldItemModelScale()
{
    return std::max(.20f, std::min(.70f, *cvarVrHeldItemModelScale));
}

void setHeldItemModelScale(float scale)
{
    *cvarVrHeldItemModelScale = std::max(.20f, std::min(.70f, scale));
}
}

#endif
