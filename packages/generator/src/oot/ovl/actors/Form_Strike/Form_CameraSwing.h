#ifndef FORM_CAMERA_SWING_H
#define FORM_CAMERA_SWING_H

#include <combo/oot/form_combat.h>

typedef struct {
    Vec3f pos;
    Vec3f normal;
    CollisionPoly* poly;
    VecSphGeo direction;
    s32 bgId;
} FormCameraCollision;

typedef struct {
    Vec3f closePoint;
    FormCameraCollision forward;
    FormCameraCollision reverse;
    f32 rate;
    s16 pitch;
    s16 yaw;
    s16 state;
    s16 timer;
} FormCameraSwing;

VecSphGeo OLib_Vec3fDiffToVecGeo(Vec3f* from, Vec3f* to);
Vec3f Camera_AddVecGeoToVec3f(Vec3f* origin, VecSphGeo* direction);
void Form_CameraProbeEye(Camera* camera, Vec3f* from, Vec3f* to, s32 flags);
void Form_CameraSwingUpdate(Camera* camera, VecSphGeo* next, VecSphGeo* previous, f32 minDistance,
                            f32 yawRate, FormCameraSwing* swing, s16* flags);
f32 Player_CameraRunSpeedLimit(Player* player);
s32 Form_RunTravelCamera(Camera* camera, s16 view, s32 (*update)(Camera*, s16));
s32 Form_UpdateSwimCamera(Camera* camera, s16 view);
s32 Form_UpdateFlowerCamera(Camera* camera, s16 view);

#endif
