#include <combo/oot/form_combat.h>
#include <combo/camera.h>
#include "Form_CameraSwing.h"

#define DEG_TO_CAMERA_ANGLE(x) ((s16)((x) * (65535.f / 360.f) + .5f))

f32 Math_FTanF(f32 radians);
f32 Math_FAtan2F(f32 y, f32 x);
f32 OLib_Vec3fDistXZ(Vec3f* a, Vec3f* b);

Vec3f OLib_Vec3fDistNormalize(Vec3f* from, Vec3f* to);
VecSphGeo OLib_Vec3fToVecGeo(Vec3f* vector);
extern s32 sCameraInterfaceField;
extern s32 sUpdateCameraDirection;

static FormCameraSwing sSwing;
static s16 sIdleTimer, sNormalFlags, sSlopePitch, sTurnTimer, sHoldTimer, sYaw;
static f32 sPreviousSpeed, sGroundY, sScreenLimit, sHeight;

static f32 clampDistance(f32 value, f32 limit)
{
    return CLAMP(value, -limit, limit);
}

static f32 quadraticAttenuation(f32 xRange, f32 x) {
    f32 y;
    f32 absX;
    f32 percent40 = 0.4f;
    f32 percent60;
    f32 xQuadratic;
    f32 xMaxQuadratic;

    absX = fabsf(x);

    if (absX > xRange) {
        y = 1.0f;
    } else {
        percent60 = 1.0f - percent40;

        if (absX < (xRange * percent60)) {
            xQuadratic = SQ(x) * (1.0f - percent40);
            xMaxQuadratic = SQ(xRange * percent60);

            y = xQuadratic / xMaxQuadratic;
        } else {
            xQuadratic = SQ(xRange - absX) * percent40;
            xMaxQuadratic = SQ(0.4f * xRange);

            y = 1.0f - (xQuadratic / xMaxQuadratic);
        }
    }
    return y;
}

static f32 stepF(f32 target, f32 cur, f32 stepScale, f32 minDiff) {
    f32 diff = target - cur;
    f32 step = diff * stepScale;

    return (fabsf(diff) >= minDiff) ? cur + step : target;
}

static s16 stepS(s16 target, s16 cur, f32 stepScale, s16 minDiff) {
    s16 diff = target - cur;
    s16 step = diff * stepScale + 0.5f;

    return (ABS(diff) >= minDiff) ? cur + step : target;
}

static void stepVector(Vec3f* target, Vec3f* cur, f32 xzStepScale, f32 yStepScale, f32 minDiff) {
    cur->x = stepF(target->x, cur->x, xzStepScale, minDiff);
    cur->y = stepF(target->y, cur->y, yStepScale, minDiff);
    cur->z = stepF(target->z, cur->z, xzStepScale, minDiff);
}

static void setAtOffset(Camera* camera, Vec3f* focalActorPos) {
    camera->playerToAtOffset.x = camera->at.x - focalActorPos->x;
    camera->playerToAtOffset.y = camera->at.y - focalActorPos->y;
    camera->playerToAtOffset.z = camera->at.z - focalActorPos->z;
}

static s32 lineInfo(Camera* camera, Vec3f* from, FormCameraCollision* to) {
    CollisionPoly* floorPoly;
    Vec3f toNewPos;
    Vec3f fromToNorm;

    if (BgCheck_CameraLineTest1(&camera->play->colCtx, from, &to->pos, &toNewPos, &to->poly, 1, 1, 1, -1,
                                &to->bgId)) {
        floorPoly = to->poly;
        to->normal.x = COLPOLY_GET_NORMAL(floorPoly->normal.x);
        to->normal.y = COLPOLY_GET_NORMAL(floorPoly->normal.y);
        to->normal.z = COLPOLY_GET_NORMAL(floorPoly->normal.z);
        to->pos = toNewPos;

        return to->bgId + 1;
    }

    fromToNorm = OLib_Vec3fDistNormalize(from, &to->pos);
    to->normal.x = -fromToNorm.x;
    to->normal.y = -fromToNorm.y;
    to->normal.z = -fromToNorm.z;

    return 0;
}

static s32 lineHit(Camera* camera, Vec3f* from, Vec3f* to) {
    CollisionContext* colCtx = &camera->play->colCtx;
    Vec3f intersect;
    s32 bgId;
    CollisionPoly* poly = NULL;

    if (BgCheck_CameraLineTest1(colCtx, from, to, &intersect, &poly, 1, 1, 1, -1, &bgId)) {
        *to = intersect;
        return 1;
    }

    return 0;
}

static f32 floorLayer(Camera* camera, Vec3f* norm, Vec3f* pos, s32* bgId) {
    CollisionPoly* floorPoly;
    CollisionContext* colCtx = &camera->play->colCtx;
    f32 floorY;

    if (camera->focalActor != NULL) {
        floorY = BgCheck_EntityRaycastDown5(camera->play, &camera->play->colCtx, &floorPoly, bgId,
                                               camera->focalActor, pos);
    } else {
        floorY = BgCheck_CameraRaycastDown2(colCtx, &floorPoly, bgId, pos);
    }

    if ((floorY == BGCHECK_Y_MIN) ||
        ((camera->playerGroundY < floorY) && !(COLPOLY_GET_NORMAL(floorPoly->normal.y) > 0.5f))) {
        norm->x = 0.0f;
        norm->y = 1.0f;
        norm->z = 0.0f;
        floorY = BGCHECK_Y_MIN;
    } else {
        norm->x = COLPOLY_GET_NORMAL(floorPoly->normal.x);
        norm->y = COLPOLY_GET_NORMAL(floorPoly->normal.y);
        norm->z = COLPOLY_GET_NORMAL(floorPoly->normal.z);
    }

    return floorY;
}

static s16 slopePitch(Camera* camera, s16 viewYaw, s16 shouldInit) {
    static f32 sFloorYNear;
    static f32 sFloorYFar;
    static FormCameraCollision sFarColChk;
    Vec3f focalActorPos;
    Vec3f nearPos;
    Vec3f floorNorm;
    f32 checkOffsetY;
    s16 pitchNear;
    s16 pitchFar;
    f32 floorYDiffFar;
    f32 viewForwardsUnitX = Math_SinS(viewYaw);
    f32 viewForwardsUnitZ = Math_CosS(viewYaw);
    s32 bgId;
    f32 nearDist;
    f32 farDist;
    f32 floorYDiffNear;
    f32 focalActorHeight = sHeight;

    checkOffsetY = focalActorHeight * 1.2f;
    nearDist = focalActorHeight * 1.0f;
    farDist = focalActorHeight * 2.5f;

    focalActorPos.x = camera->focalActorPosRot.pos.x;
    focalActorPos.y = camera->playerGroundY + checkOffsetY;
    focalActorPos.z = camera->focalActorPosRot.pos.z;

    nearPos.x = focalActorPos.x + (nearDist * viewForwardsUnitX);
    nearPos.y = focalActorPos.y;
    nearPos.z = focalActorPos.z + (nearDist * viewForwardsUnitZ);

    if (shouldInit || ((camera->play->state.frameCount % 2) == 0)) {
        sFarColChk.pos.x = focalActorPos.x + (farDist * viewForwardsUnitX);
        sFarColChk.pos.y = focalActorPos.y;
        sFarColChk.pos.z = focalActorPos.z + (farDist * viewForwardsUnitZ);

        lineInfo(camera, &focalActorPos, &sFarColChk);

        if (shouldInit) {
            sFloorYNear = sFloorYFar = camera->playerGroundY;
        }
    } else {
        farDist = OLib_Vec3fDistXZ(&focalActorPos, &sFarColChk.pos);

        sFarColChk.pos.x += sFarColChk.normal.x * 5.0f;
        sFarColChk.pos.y += sFarColChk.normal.y * 5.0f;
        sFarColChk.pos.z += sFarColChk.normal.z * 5.0f;

        if (nearDist > farDist) {
            nearDist = farDist;
            sFloorYNear = sFloorYFar = floorLayer(camera, &floorNorm, &sFarColChk.pos, &bgId);
        } else {
            sFloorYNear = floorLayer(camera, &floorNorm, &nearPos, &bgId);
            sFloorYFar = floorLayer(camera, &floorNorm, &sFarColChk.pos, &bgId);
        }

        if (sFloorYNear == BGCHECK_Y_MIN) {
            sFloorYNear = camera->playerGroundY;
        }

        if (sFloorYFar == BGCHECK_Y_MIN) {
            sFloorYFar = sFloorYNear;
        }
    }

    floorYDiffNear = (sFloorYNear - camera->playerGroundY) * 0.8f;
    floorYDiffFar = (sFloorYFar - camera->playerGroundY) * (20.0f * 0.01f);

    pitchNear = DEG_TO_CAMERA_ANGLE(RAD_TO_DEG(Math_FAtan2F(floorYDiffNear, nearDist)));
    pitchFar = DEG_TO_CAMERA_ANGLE(RAD_TO_DEG(Math_FAtan2F(floorYDiffFar, farDist)));

    return pitchNear + pitchFar;
}

static f32 atLerp(Camera* camera, f32 maxLerpScale) {
    f32 ret;

    if (camera->atLERPStepScale < 0.12f) {
        ret = 0.12f;
    } else if (camera->atLERPStepScale >= maxLerpScale) {
        ret = maxLerpScale;
    } else {
        ret = 1.1f * camera->atLERPStepScale;
    }

    return ret;
}

static f32 slopeY(Vec3f* floorNorm, s16 playerYRot, s16 eyeAtYaw, f32 adjAmt) {
    f32 tmp;
    VecSphGeo floorNormGeo;

    floorNormGeo = OLib_Vec3fToVecGeo(floorNorm);

    tmp = Math_CosS(floorNormGeo.pitch) * Math_CosS(playerYRot - floorNormGeo.yaw);

    return (fabsf(tmp) * adjAmt) * Math_CosS(playerYRot - eyeAtYaw);
}

static s32 atDefault(Camera* camera, VecSphGeo* eyeAtDir, f32 yOffset, s16 calcSlope) {
    Vec3f* at = &camera->at;
    Vec3f playerToAtOffsetTarget;
    Vec3f atTarget;

    typeof(camera->focalActorPosRot)* focalActorPosRot = &camera->focalActorPosRot;
    f32 focalActorHeight = sHeight;

    playerToAtOffsetTarget.y = focalActorHeight + yOffset;
    playerToAtOffsetTarget.x = 0.0f;
    playerToAtOffsetTarget.z = 0.0f;

    if (calcSlope) {
        playerToAtOffsetTarget.y -= clampDistance(
            slopeY(&camera->floorNorm, focalActorPosRot->rot.y, eyeAtDir->yaw, 25.0f), focalActorHeight);
    }

    stepVector(&playerToAtOffsetTarget, &camera->playerToAtOffset, camera->xzOffsetUpdateRate,
                                 camera->yOffsetUpdateRate, 0.1f);

    atTarget.x = focalActorPosRot->pos.x + camera->playerToAtOffset.x;
    atTarget.y = focalActorPosRot->pos.y + camera->playerToAtOffset.y;
    atTarget.z = focalActorPosRot->pos.z + camera->playerToAtOffset.z;

    if (atTarget.y < (camera->playerGroundY + 10.0f)) {
        atTarget.y = camera->playerGroundY + 10.0f;
    }

    stepVector(&atTarget, at, camera->atLERPStepScale, camera->atLERPStepScale, 0.2f);

    return 1;
}

static s32 atScreen(Camera* camera, f32 yOffset, f32* focalActorPosY, f32 deltaYMax) {
    f32 deltaY;
    Vec3f playerToAtOffsetTarget;
    Vec3f atTarget;

    f32 clampedDeltaY;
    f32 clampedAbsScreenY;
    s16 absScreenPosY;
    s16 screenPosY;
    typeof(camera->focalActorPosRot)* focalActorPosRot = &camera->focalActorPosRot;
    f32 focalActorHeight = sHeight;

    playerToAtOffsetTarget.y = focalActorHeight + yOffset;
    playerToAtOffsetTarget.x = 0.0f;
    playerToAtOffsetTarget.z = 0.0f;

    Actor_GetScreenPos(camera->play, camera->focalActor, &absScreenPosY, &screenPosY);
    screenPosY -= 240 / 2;
    absScreenPosY = ABS(screenPosY);

    deltaY = focalActorPosRot->pos.y - *focalActorPosY;
    clampedDeltaY = clampDistance(deltaY, deltaYMax);

    if (absScreenPosY > (240 / 4)) {
        absScreenPosY = 240 / 4;
    }

    clampedAbsScreenY = clampDistance(absScreenPosY / (f32)(240 / 4), 1.0f);

    playerToAtOffsetTarget.y -= clampedDeltaY * clampedAbsScreenY * clampedAbsScreenY;
    stepVector(&playerToAtOffsetTarget, &camera->playerToAtOffset, camera->xzOffsetUpdateRate,
                                 camera->yOffsetUpdateRate, 0.1f);

    atTarget.x = focalActorPosRot->pos.x + camera->playerToAtOffset.x;
    atTarget.y = focalActorPosRot->pos.y + camera->playerToAtOffset.y;
    atTarget.z = focalActorPosRot->pos.z + camera->playerToAtOffset.z;
    atTarget.y = MAX(atTarget.y, camera->playerGroundY + 10.0f);

    stepVector(&atTarget, &camera->at, camera->atLERPStepScale, camera->atLERPStepScale, 0.1f);

    return 1;
}

static s32 atNormal(Camera* camera, f32 yOffset, f32 forwardDist) {
    typeof(camera->focalActorPosRot)* focalActorPosRot = &camera->focalActorPosRot;
    Vec3f playerToAtOffsetTarget;
    Vec3f atTarget;
    Vec3f collisionFromPos;

    f32 focalActorHeight = sHeight;

    playerToAtOffsetTarget.x = Math_SinS(focalActorPosRot->rot.y) * forwardDist;
    playerToAtOffsetTarget.z = Math_CosS(focalActorPosRot->rot.y) * forwardDist;
    playerToAtOffsetTarget.y = focalActorHeight + yOffset;

    stepVector(&playerToAtOffsetTarget, &camera->playerToAtOffset, camera->xzOffsetUpdateRate,
                                 camera->yOffsetUpdateRate, 0.1f);

    atTarget.x = focalActorPosRot->pos.x + camera->playerToAtOffset.x;
    atTarget.y = focalActorPosRot->pos.y + camera->playerToAtOffset.y;
    atTarget.z = focalActorPosRot->pos.z + camera->playerToAtOffset.z;

    collisionFromPos.x = focalActorPosRot->pos.x;
    collisionFromPos.y = atTarget.y;
    collisionFromPos.z = focalActorPosRot->pos.z;

    if (lineHit(camera, &collisionFromPos, &atTarget)) {
        atTarget.x -= camera->playerToAtOffset.x - (atTarget.x - collisionFromPos.x);
        atTarget.z -= camera->playerToAtOffset.z - (atTarget.z - collisionFromPos.z);
    }

    stepVector(&atTarget, &camera->at, camera->atLERPStepScale, camera->atLERPStepScale, 0.2f);

    return 1;
}

static f32 clampRadius(Camera* camera, f32 dist, f32 minDist, f32 maxDist, s16 timer) {
    f32 distTarget;

    if (timer == 0) {
        distTarget = ((maxDist * 0.25f) > 80.0f) ? maxDist * 0.25f : 80.0f;

        camera->rUpdateRateInv = stepF(1000.0f, camera->rUpdateRateInv, 0.5f, 0.1f);
    } else if ((dist / maxDist) > 1.2f) {
        distTarget = maxDist;

        camera->rUpdateRateInv = 20.0f / (dist / maxDist);
        if ((20.0f / (dist / maxDist)) < 10.0f) {
            camera->rUpdateRateInv = 10.0f;
        }
    } else if (dist < minDist) {
        distTarget = minDist;

        camera->rUpdateRateInv = stepF(20.0f, camera->rUpdateRateInv, 0.5f, 0.1f);
    } else if (maxDist < dist) {
        distTarget = maxDist;

        camera->rUpdateRateInv = stepF(20.0f, camera->rUpdateRateInv, 0.5f, 0.1f);
    } else {
        distTarget = dist;

        camera->rUpdateRateInv = stepF(1.0f, camera->rUpdateRateInv, 0.5f, 0.1f);
    }

    return stepF(distTarget, camera->dist, 1.0f / camera->rUpdateRateInv, 0.1f);
}

static s16 defaultPitch(Camera* camera, s16 pitch, s16 flatSurfacePitchTarget, s16 slopePitchAdj) {
    f32 attenuation;
    f32 pitchStepScale;
    f32 t;
    s16 slopePitchAdjAttenuated;
    s16 pitchMag = ABS(pitch);
    s16 pitchTarget;

    slopePitchAdjAttenuated =
        (slopePitchAdj > 0) ? TRUNCF_BINANG(Math_CosS(slopePitchAdj) * slopePitchAdj) : slopePitchAdj;
    pitchTarget = flatSurfacePitchTarget - slopePitchAdjAttenuated;

    if (ABS(pitchTarget) < pitchMag) {
        pitchStepScale = (1.0f / camera->pitchUpdateRateInv) * 3.0f;
    } else {
        t = pitchMag * (1.0f / DEG_TO_BINANG(79.655f));
        attenuation =
            quadraticAttenuation(0.8f, 1.0f - t);
        pitchStepScale = (1.0f / camera->pitchUpdateRateInv) * attenuation;
    }

    return stepS(pitchTarget, pitch, pitchStepScale, 5);
}

static s16 defaultYaw(Camera* camera, s16 yaw, s16 target, f32 attenuationYawDiffRange,
                          f32 attenuationYawDiffInterpParam) {
    f32 attenuationYawDiffAdj;
    f32 attenuationYawDiff;
    f32 attenuationYawDiffParam;
    f32 attenuationSpeedRatio;
    f32 yawUpdRate;
    s16 yawDiffToTarget;

    if (camera->xzSpeed > 0.001f) {
        yawDiffToTarget = target - BINANG_ROT180(yaw);
        attenuationYawDiffParam = BINANG_ROT180(yawDiffToTarget) / (f32)0x8000;
    } else {
        yawDiffToTarget = target - BINANG_ROT180(yaw);
        attenuationYawDiffParam = 0.3f;
    }

    attenuationYawDiff = quadraticAttenuation(attenuationYawDiffRange, attenuationYawDiffParam);
    attenuationYawDiffAdj = LERPIMP(attenuationYawDiff, 1.0f, attenuationYawDiffInterpParam);
    attenuationYawDiffAdj = MAX(attenuationYawDiffAdj, 0.0f);

    attenuationSpeedRatio = quadraticAttenuation(0.5f, camera->speedRatio);

    yawUpdRate = 1.0f / camera->yawUpdateRateInv;
    return yaw + TRUNCF_BINANG(yawDiffToTarget * attenuationYawDiffAdj * attenuationSpeedRatio * yawUpdRate);
}

static s32 updateNormal(Camera* cam)
{
    const f32 heightScale = sHeight * .01f * (.8f - (68.f / sHeight) * -.2f);
    const f32 minRadius = 280.f * heightScale;
    const f32 maxRadius = 320.f * heightScale;
    f32 y = -80.f * heightScale;
    VecSphGeo actual = OLib_Vec3fDiffToVecGeo(&cam->at, &cam->eye);
    VecSphGeo previous = OLib_Vec3fDiffToVecGeo(&cam->at, &cam->eyeNext);
    VecSphGeo next;
    Vec3f offset = cam->playerToAtOffset;
    f32 speed, acceleration, ratio, rate, swingRate, floor;
    s16 wobble;
    CollisionPoly* poly;
    s32 bgId;
    s32 critical = gSave.info.playerData.health <= 0x10;

    sCameraInterfaceField = 0x83;
    if (cam->animState == 20) {
        cam->rUpdateRateInv = cam->yawUpdateRateInv = 50.f;
        cam->pitchUpdateRateInv = 100.f;
        cam->yOffsetUpdateRate = cam->fovUpdateRate = .01f;
        cam->xzOffsetUpdateRate = .1f;
        cam->speedRatio = MIN(cam->speedRatio, 1.f);
    }
    if (cam->animState == 0 || cam->animState == 10 || cam->animState == 20) {
        sNormalFlags = cam->animState == 0 ? 0x1001 : cam->animState == 20;
        sSlopePitch = 0;
        sSwing.yaw = sSwing.pitch = sSwing.state = sSwing.timer = 0;
        sIdleTimer = 1300;
        sSwing.rate = 20.f;
        sPreviousSpeed = cam->xzSpeed;
    }
    cam->animState = 1;
    sUpdateCameraDirection = 1;
    if (cam->speedRatio < .01f || sIdleTimer > 1200) {
        if (sIdleTimer > -1200)
            sIdleTimer--;
    } else {
        sIdleTimer = 1200;
    }

    speed = (sNormalFlags & 0x1000) ? cam->speedRatio : (cam->speedRatio * 3.f + 1.f) * .25f;
    offset.y -= sHeight + y;
    ratio = sqrtf(SQ(offset.x) + SQ(offset.y) + SQ(offset.z)) / (minRadius + maxRadius);
    ratio = MIN(ratio, 1.f);
    acceleration = MAX((cam->xzSpeed - sPreviousSpeed) * .2f, 0.f);
    acceleration = MIN(SQ(acceleration), 1.f);
    rate = .5f * speed + .5f * ratio;
    cam->yOffsetUpdateRate = stepF(.05f, cam->yOffsetUpdateRate, rate, .0001f);
    cam->xzOffsetUpdateRate = stepF(.05f, cam->xzOffsetUpdateRate, rate, .0001f);
    cam->fovUpdateRate = stepF(.05f, cam->fovUpdateRate, rate, .0001f);
    swingRate = sSwing.state == 1 ? .5f : rate;
    sPreviousSpeed = cam->xzSpeed;
    if (sSwing.timer) {
        cam->yawUpdateRateInv = stepF(sSwing.rate + 2 * sSwing.timer, cam->yawUpdateRateInv, swingRate, .1f);
        cam->pitchUpdateRateInv = stepF(16.f + 2 * sSwing.timer, cam->pitchUpdateRateInv, .2f, .1f);
        sSwing.timer--;
    } else {
        cam->yawUpdateRateInv = stepF(sSwing.rate - sSwing.rate * .7f * acceleration, cam->yawUpdateRateInv, swingRate, .1f);
        cam->pitchUpdateRateInv = stepF(16.f, cam->pitchUpdateRateInv, .2f, .1f);
    }
    sSlopePitch = stepS(slopePitch(cam, BINANG_ROT180(actual.yaw), sNormalFlags & 1), sSlopePitch,
                        (1.f / 12.f) * .7f + (1.f / 12.f) * .3f * (1.f - cam->speedRatio), 5);
    if (sSwing.state == 1 && y > -40.f) {
        f32 sinPitch = Math_SinS(sSwing.pitch);
        y = -40.f * sinPitch + y * (1.f - sinPitch);
        cam->yawUpdateRateInv = cam->pitchUpdateRateInv = 80.f;
    }
    if (sIdleTimer < 0) {
        f32 idle = sIdleTimer / -1200.f;
        atNormal(cam, y - (y - (.8f - (68.f / sHeight) * -.2f) * sHeight * -.45f) * idle * .75f, 10.f * idle);
    } else {
        atDefault(cam, &previous, y, 1);
    }
    next = OLib_Vec3fDiffToVecGeo(&cam->at, &cam->eyeNext);
    cam->dist = next.r = sIdleTimer < 0 ? clampRadius(cam, next.r, 66.f, 66.f, 0)
                                         : clampRadius(cam, next.r, minRadius, maxRadius, 1);
    if (sSwing.state) {
        next.pitch = stepS(sSwing.pitch, previous.pitch, 1.f / cam->yawUpdateRateInv, 5);
        next.yaw = stepS(sSwing.yaw, previous.yaw, 1.f / cam->yawUpdateRateInv, 5);
    } else if (cam->speedRatio > .1f || sIdleTimer > 1200) {
        VecSphGeo travel = OLib_Vec3fToVecGeo(&cam->playerPosDelta);
        next.yaw = defaultYaw(cam, previous.yaw, travel.yaw, .4f, acceleration);
        next.pitch = defaultPitch(cam, previous.pitch, DEG_TO_CAMERA_ANGLE(40), sSlopePitch);
    } else {
        next.yaw = previous.yaw;
        next.pitch = previous.pitch;
    }
    next.pitch = CLAMP(next.pitch, -14000, 14000);
    cam->eyeNext = Camera_AddVecGeoToVec3f(&cam->at, &next);
    if (cam->status == 7 && ratio <= .9f) {
        Form_CameraSwingUpdate(cam, &next, &previous, minRadius, 20.f, &sSwing, &sNormalFlags);
        floor = BgCheck_CameraRaycastDown2(&cam->play->colCtx, &poly, &bgId, &cam->eye);
        if (floor != BGCHECK_Y_MIN && cam->eye.y - floor < 5.f)
            cam->eye.y = floor + 5.f;
        else if (cam->waterYPos != cam->playerGroundY && fabsf(cam->eye.y - cam->waterYPos) < 5.f)
            cam->eye.y = cam->waterYPos + 5.f;
        actual = OLib_Vec3fDiffToVecGeo(&cam->eye, &cam->at);
        cam->inputDir.x = actual.pitch;
        cam->inputDir.y = actual.yaw;
        cam->inputDir.z = 0;
        if (critical)
            cam->inputDir.y += ((s32)(cam->play->state.frameCount << 24) >> 21) & 0xfd68;
    } else {
        sSwing.rate = 20.f;
        sSwing.state = 0;
        sUpdateCameraDirection = 0;
        cam->eye = cam->eyeNext;
    }
    cam->fov = stepF(critical ? 64.f : 80.f, cam->fov, cam->fovUpdateRate, .1f);
    wobble = critical ? (Rand_ZeroOne() - .5f) * 100.f * cam->speedRatio : 0;
    cam->roll = stepS(wobble, cam->roll, .2f, 5);
    cam->atLERPStepScale = atLerp(cam, .8f);
    sNormalFlags &= ~1;
    return 1;
}

typedef struct {
    s16 offset, radius, xzLimit, pitch, yawRate, fov, groundLerp, airLerp, interface;
} ParallelPreset;

static const ParallelPreset sParallelPresets[] = {
    { -70, 350, 10, 10, 5, 70, 90, 90, 0x200e },
    { 100, 300, -20, 40, 4, 80, 60, 80, (s16)0xff22 },
    { -50, 280, 40, 10, 15, 60, 100, 80, 0x2003 },
};

static s32 updateParallel(Camera* cam, s16 view)
{
    const ParallelPreset* preset = &sParallelPresets[view - 2];
    Player* p = (Player*)cam->focalActor;
    f32 scale = .8f - (68.f / sHeight) * -.2f;
    f32 radius = preset->radius * .01f * sHeight * scale;
    f32 y = preset->offset * .01f * sHeight * scale;
    VecSphGeo actual = OLib_Vec3fDiffToVecGeo(&cam->at, &cam->eye);
    VecSphGeo previous = OLib_Vec3fDiffToVecGeo(&cam->at, &cam->eyeNext);
    VecSphGeo next;
    s16 pitch = DEG_TO_CAMERA_ANGLE(preset->pitch);
    s32 flight = view == 2, hide = view == 3;
    f32 xzRate = cam->speedRatio * .2f, yRate = cam->speedRatio * .5f;
    s32 nearGround = fabsf(cam->focalActorPosRot.pos.y - cam->playerGroundY) < 11.f ||
                     p->actor.gravity > -.1f || (p->stateFlags1 & PLAYER_STATE1_21);
    s32 airborne = !hide && !nearGround && !(p->stateFlags1 & PLAYER_STATE1_CHARGING_SPIN_ATTACK);
    s32 useWaist = p->stateFlags1 & (PLAYER_STATE1_14 | PLAYER_STATE1_2);
    Vec3f target;

    if (cam->animState == 0 || cam->animState == 10 || cam->animState == 20) {
        cam->yOffsetUpdateRate = cam->xzOffsetUpdateRate = .5f;
        sScreenLimit = 200.f;
        if (2.f * radius < cam->dist) {
            cam->dist = previous.r = actual.r = 2.f * radius;
            cam->eye = Camera_AddVecGeoToVec3f(&cam->at, &actual);
            cam->eyeNext = cam->eye;
        }
        sSlopePitch = 0;
        sTurnTimer = flight ? 20 : 6;
        sHoldTimer = hide ? 20 : 0;
        sGroundY = cam->focalActorPosRot.pos.y - cam->playerPosDelta.y;
        sCameraInterfaceField = preset->interface;
    }
    cam->animState = 1;
    if (sTurnTimer || hide)
        sYaw = BINANG_ROT180(cam->focalActorPosRot.rot.y);

    cam->rUpdateRateInv = stepF(20.f, cam->rUpdateRateInv, hide ? .5f : yRate, .1f);
    cam->yawUpdateRateInv = stepF(preset->yawRate, cam->yawUpdateRateInv, hide ? .5f : yRate, .1f);
    cam->pitchUpdateRateInv = stepF(hide ? 20.f : 2.f, cam->pitchUpdateRateInv, hide ? .5f : xzRate, .1f);
    cam->yOffsetUpdateRate = stepF(flight ? .1f : .05f, cam->yOffsetUpdateRate, yRate, .0001f);
    cam->xzOffsetUpdateRate = stepF(flight ? .1f : .05f, cam->xzOffsetUpdateRate, xzRate, .0001f);
    cam->fovUpdateRate = stepF(.05f, cam->fovUpdateRate, cam->speedRatio * .05f, .0001f);
    if (view == 4) {
        sSlopePitch = stepS(slopePitch(cam, BINANG_ROT180(actual.yaw), 1), sSlopePitch,
                            .2f * .6f + .2f * .4f * (1.f - cam->speedRatio), 5);
        pitch -= sSlopePitch;
    }
    if (!airborne)
        sGroundY = cam->focalActorPosRot.pos.y;
    if (useWaist || flight) {
        target = useWaist ? p->bodyPartsPos[PLAYER_BODYPART_WAIST] : cam->focalActorPosRot.pos;
        target.y += (useWaist ? sHeight * .6f : sHeight) + y;
        stepVector(&target, &cam->at, cam->xzOffsetUpdateRate, cam->yOffsetUpdateRate, .0001f);
        setAtOffset(cam, &cam->focalActorPosRot.pos);
    } else if (sTurnTimer) {
        atDefault(cam, &previous, y, 0);
        sScreenLimit = 200.f;
    } else if (!airborne) {
        Vec3f offset = cam->playerToAtOffset;
        f32 x = offset.x + cam->playerPosDelta.x;
        f32 z = offset.z + cam->playerPosDelta.z;
        if (sqrtf(SQ(x) + SQ(z)) < preset->xzLimit * .01f * sHeight * scale) {
            offset.x = x;
            offset.z = z;
        }
        offset.y = sHeight + y;
        if (nearGround) {
            sGroundY = stepF(cam->focalActorPosRot.pos.y, sGroundY, .4f, .1f);
            offset.y -= cam->focalActorPosRot.pos.y - sGroundY;
        } else {
            f32 delta = cam->focalActorPosRot.pos.y - sGroundY;
            f32 visibleHeight = Math_FTanF(DEG_TO_RAD(cam->fov * .4f)) * OLib_Vec3fDistXZ(&cam->at, &cam->eye);
            f32 adjusted = clampDistance(delta, visibleHeight);
            sGroundY += delta - adjusted;
            offset.y -= adjusted;
            cam->xzOffsetUpdateRate = .3f;
            cam->yOffsetUpdateRate = .2f;
        }
        stepVector(&offset, &cam->playerToAtOffset, cam->xzOffsetUpdateRate, cam->yOffsetUpdateRate, .1f);
        Math_Vec3f_Sum(&cam->focalActorPosRot.pos, &cam->playerToAtOffset, &target);
        stepVector(&target, &cam->at, cam->atLERPStepScale, cam->atLERPStepScale, .2f);
        sScreenLimit = 200.f;
    } else {
        atScreen(cam, y, &sGroundY, sScreenLimit);
        if (sScreenLimit > 10.f)
            sScreenLimit--;
    }
    cam->dist = stepF(radius, cam->dist, 1.f / cam->rUpdateRateInv, .1f);
    if (sTurnTimer) {
        next = actual;
        if (!sHoldTimer) {
            s16 triangle = (sTurnTimer + 1) * sTurnTimer / 2;
            cam->stateFlags |= 1 << 5;
            next.yaw += ((s16)(sYaw - actual.yaw) / triangle) * sTurnTimer;
            next.pitch += ((s16)(pitch - actual.pitch) / triangle) * sTurnTimer;
            sTurnTimer--;
        }
    } else {
        next = OLib_Vec3fDiffToVecGeo(&cam->at, &cam->eyeNext);
        next.yaw = stepS(sYaw, previous.yaw, 1.f / cam->yawUpdateRateInv, 200);
        if (flight) {
            f32 weight = MIN(cam->speedRatio, 1.f);
            pitch = next.pitch * weight + pitch * (1.f - weight);
        }
        next.pitch = stepS(pitch, previous.pitch, 1.f / cam->pitchUpdateRateInv, 5);
        next.pitch = CLAMP(next.pitch, -DEG_TO_BINANG(29.995f), DEG_TO_BINANG(79.655f));
    }
    if (sHoldTimer)
        sHoldTimer--;
    next.r = cam->dist;
    cam->eyeNext = Camera_AddVecGeoToVec3f(&cam->at, &next);
    if (cam->status == 7) {
        target = cam->at;
        if (!cam->play->envCtx.skyboxDisabled && useWaist)
            target.y += sHeight;
        cam->eye = cam->eyeNext;
        Form_CameraProbeEye(cam, &target, &cam->eye, cam->play->envCtx.skyboxDisabled ? 3 : 0);
        sUpdateCameraDirection = sTurnTimer != 0;
    }
    cam->fov = stepF(preset->fov, cam->fov, cam->fovUpdateRate, .1f);
    cam->roll = stepS(0, cam->roll, .5f, 5);
    cam->atLERPStepScale = atLerp(cam, (airborne ? preset->airLerp : preset->groundLerp) * .01f);
    return 1;
}

s32 Form_UpdateFlowerCamera(Camera* cam, s16 view)
{
    sHeight = view == 4 ? 68.f : 36.f;
    return view == 1 ? updateNormal(cam) : updateParallel(cam, view);
}
