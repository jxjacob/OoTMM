#include <combo/oot/form_combat.h>
#include <combo/camera.h>
#include <combo/enemy.h>
#include <combo/oot/player_action.h>
#include <combo/oot/regs.h>
#include <combo/common/z_anim_mat.h>
#include <combo/magic.h>
#include <combo/effect.h>
#include <combo/player.h>
#include "Form_Deku.h"
#include <combo/custom.h>
#include <combo/global.h>

#define OOTMM_FLOWER_PLACER 1
#if defined(DEBUG) && OOTMM_FLOWER_PLACER
extern void (*gFlowerPlacerDebugDraw)(PlayState*);
static void FlowerPlacer_Draw(PlayState*);
#endif

void comboEnemySfxPosition(Vec3f*, u16);
void Scene_SetRenderModeXlu(PlayState* play, s32 index, u32 flags);
int Form_GoronTransition(PlayState* play);
int Form_GoronRollHitActive(PlayState* play);
void Form_AfterGoronRoll(FormCombatActor* combat, PlayState* play, Player* player);
void Form_ZoraEffectsUpdate(PlayState* play, Player* player, FormCombatActor* combat);
void Form_ZoraEffectsDestroy(PlayState* play);
int Form_ZoraShoreContact(FormCombatActor* combat, PlayState* play, Player* player);
void Form_ZoraMeleeTrail(PlayState* play, Vec3f* tip, Vec3f* base);

typedef struct {
    FormCombatActor base;
    ColliderCylinder attack;
    ColliderCylinder barrier;
    ColliderQuad blade[2];
    WeaponInfo sweep[3];
    Vec3f punchBase;
    f32 punchRecoveryFrame;
    s16 punchYaw;
    u8 punchHitFrame;
    u8 punchSound;
    u8 swordMove;
    u8 slashCount;
    s8 swordActive;
    s8 swordComboTimer;
    u8 swordCharging;
    u8 swordChargeTime;
    u8 swordSound;
    u8 swordLunge;
    u8 swordSpinIndex;
    s8 swordSpinAngles[4];
    u32 swordInputFrame;
    f32 swordFrame;
    f32 swordSpeed;
    s16 swordYaw;
    Input flowerInput;
    u32 flowerInputFrame;
    u32 entryFrame;
    Vec3f launchOrigin;
    f32 burrowDepth;
    f32 burrowVelocity;
    f32 glideSpeed;
    f32 poundVelocity;
    s16 glideYaw;
    s16 tilt;
    s16 petalSpeed;
    u8 rotorSoundTimer;
    u8 flowerSparkleTimer;
    u8 flowerFragmentAge;
    Vec3f flowerTips[2];
    struct {
        Vec3f pos, velocity;
        s16 pitch, yaw;
    } flowerFragments[8];
    s16 bank;
    s16 bodyPitch[2];
    f32 pitchVelocity[2];
    ActorShadowFunc flowerShadow;
    f32 flowerShadowScale;
    u8 flowerShadowOwned;
    u8 budFrames;
    u8 form;
    u16 timer;
    s16 spinModelYaw;
    s16 spinSpeed;
    s32 spinRemaining;
    u8 combo;
    u8 queuedPunch;
    u8 recovering;
    u8 poseTime;
    u8 holdB;
    u8 finsInFlight;
    f32 finChangeFrame;
    f32 zoraKickSpeed;
    s16 zoraKickYaw;
    f32 zoraKickFrame;
    u8 zoraKickHitFrame;
    u8 charge;
    u8 gold;
    u8 waterLanding;
    u8 magicFlash;
    void* spinNativeAction;
    u8 barrierMagicTimer;
    u8 waterFadeOwned;
    u8 waterFadeAlpha;
    u16 waterFailFrames;
    u8 waterReturnFrames;
} FormStrike;

s32 Magic_Decrement(void);
void Magic_FlashMeterBorder(void);
static void resetFormMagic(FormStrike* this, PlayState* play)
{
    if (this->magicFlash) {
        this->magicFlash = 0;
        if (gSaveContext.magicState == MAGIC_STATE_IDLE)
            Magic_Reset(play);
    }
}

static void flashFormMagic(FormStrike* this)
{
    if (gSaveContext.magicState == MAGIC_STATE_IDLE && !comboIsChateauActive()) {
        Magic_FlashMeterBorder();
        this->magicFlash = 1;
    }
}

static ColliderCylinderInit sHitbox = {
    { COL_MATERIAL_NONE, AT_ON | AT_TYPE_PLAYER, AC_NONE, OC1_NONE, OC2_TYPE_PLAYER, COLSHAPE_CYLINDER },
    { ELEM_MATERIAL_UNK2, { DMG_DEKU_STICK, 0, 1 }, { 0, 0, 0 }, ATELEM_ON, ACELEM_NONE, OCELEM_NONE },
    { 20, 34, 0, { 0, 0, 0 } },
};

/* MM uses its shield cylinder as an AT-only Zora barrier: 50 radius,
 * 80 height, 2 base damage. OoT's light-magic bit is already translated
 * to MM's Zora barrier bit for imported MM enemies. Keep this collider
 * separate from the shared melee cylinder (including during fade-out). */
static ColliderCylinderInit sBarrierHitbox = {
    { COL_MATERIAL_NONE, AT_ON | AT_TYPE_PLAYER, AC_NONE, OC1_NONE, OC2_TYPE_PLAYER, COLSHAPE_CYLINDER },
    { ELEM_MATERIAL_UNK2, { DMG_MAGIC_LIGHT, 0, 2 }, { 0, 0, 0 }, ATELEM_ON, ACELEM_NONE, OCELEM_NONE },
    { 50, 80, 0, { 0, 0, 0 } },
};

static void registerZoraBarrier(FormStrike* this, PlayState* play, Player* p)
{
    /* Match MM's cylinder center using the last drawn feet/head and the
     * player's movement this update, even in the horizontal swim pose. */
    f32 feet = (p->bodyPartsPos[PLAYER_BODYPART_L_FOOT].y + p->bodyPartsPos[PLAYER_BODYPART_R_FOOT].y) * 0.5f;
    f32 head = p->bodyPartsPos[PLAYER_BODYPART_HEAD].y + 10.f;
    f32 deltaY = p->actor.world.pos.y - p->actor.prevPos.y;
    this->barrier.dim.yShift = (feet + head) * 0.5f + deltaY - 40.f - p->actor.world.pos.y;
    Collider_UpdateCylinder(&p->actor, &this->barrier);
    CollisionCheck_SetAT(play, &play->colChkCtx, &this->barrier.base);
}

static Actor* findItemAction(PlayState* play, s16 id, s16 params)
{
    for (Actor* a = play->actorCtx.actors[ACTORCAT_ITEMACTION].first; a; a = a->next)
        if (a->id == id && a->update && (params < 0 || a->params == params))
            return a;
    return NULL;
}

static Actor* spawnAtPlayer(PlayState* play, Player* p, s16 id, Vec3f pos, s16 yaw, s16 params)
{
    return Actor_Spawn(&play->actorCtx, play, id, pos.x, pos.y, pos.z,
        p->actor.focus.rot.x, yaw, 0, params);
}

static void throwFins(PlayState* play, Player* p)
{
    if (findItemAction(play, ACTOR_OOT_ZORA_FIN, -1)) return;
    s16 offset = p->focusActor ? 0x36b0 : -0x190;
    Actor* fins[2];
    for (int i = 0; i < 2; ++i) {
        Vec3f pos = p->bodyPartsPos[i ? PLAYER_BODYPART_R_HAND : PLAYER_BODYPART_L_HAND];
        if (i == 0) pos.y = p->actor.world.pos.y + 50.f;
        fins[i] = spawnAtPlayer(play, p, ACTOR_OOT_ZORA_FIN, pos, p->actor.shape.rot.y + offset, i);
        offset = -offset;
    }
    if (fins[0] && fins[1]) {
        fins[0]->child = fins[1];
        fins[1]->parent = fins[0];
    }
}

static void hit(FormStrike* this, PlayState* play, Player* p, u32 flags, u8 mmAttack,
                s16 radius, s16 height, f32 reach, u8 power)
{
    Vec3f pos = p->actor.world.pos;
    pos.x += reach * Math_SinS(p->actor.shape.rot.y);
    pos.z += reach * Math_CosS(p->actor.shape.rot.y);
    this->base.mmAttack = mmAttack;
    this->attack.elem.atDmgInfo.dmgFlags = flags;
    this->attack.elem.atDmgInfo.damage = power;
    this->attack.dim.pos.x = pos.x;
    this->attack.dim.pos.y = pos.y;
    this->attack.dim.pos.z = pos.z;
    this->attack.dim.radius = radius;
    this->attack.dim.height = height;
    this->attack.dim.yShift = 0;
    CollisionCheck_SetAT(play, &play->colChkCtx, &this->attack.base);
}

static void cancelBubble(FormStrike* this)
{
    Actor* held = this->base.actor.child;
    if (held && held->id == ACTOR_OOT_DEKU_BUBBLE && held->parent == &this->base.actor) {
        held->parent = NULL;
        this->base.actor.child = NULL;
        Actor_Kill(held);
    }
    this->base.bubbleCharge = 0.f;
}

static void resetWaterFade(FormStrike* this, PlayState* play)
{
    u8* color = play->envCtx.screenFillColor;
    if (this->waterFadeOwned && play->envCtx.fillScreen == 1 &&
        !color[0] && !color[1] && !color[2] && color[3] == this->waterFadeAlpha) {
        play->envCtx.fillScreen = 0;
        color[3] = 0;
    }
    this->waterFadeOwned = 0;
}

static int combatInterrupted(FormStrike* this, PlayState* play, Player* p)
{
    return this->form != OotPlayerForm() || p->csAction || Play_InCsMode(play) || OotForm_IsClimbing(p) ||
        play->msgCtx.msgMode || play->pauseCtx.state || play->transitionTrigger ||
        (p->stateFlags1 & (PLAYER_STATE1_26 | PLAYER_STATE1_DEAD | PLAYER_STATE1_TALKING |
         PLAYER_ACTOR_STATE_HOLD_ITEM | PLAYER_ACTOR_STATE_TRANSITION | PLAYER_ACTOR_STATE_CLIMB |
         PLAYER_ACTOR_STATE_CLIMB2 | PLAYER_ACTOR_STATE_GET_ITEM | PLAYER_ACTOR_STATE_FROZEN)) ||
        (p->stateFlags2 & (PLAYER_STATE2_CRAWLING | PLAYER_STATE2_USING_OCARINA));
}

static void finish(FormStrike* this, PlayState* play, Player* p)
{
    if (this->base.action == FORM_ACTION_BUBBLE) {
        this->base.aiming = 0;
        this->base.bubbleAimMode = FORM_BUBBLE_AIM_NONE;
        this->base.bubbleAimDelay = 0;
        gOotFormAimCamera = NULL;
        gFormAimCameraPrepare = NULL;
        p->upperLimbRot = p->headLimbRot = (Vec3s){0};
        p->upperLimbYawSecondary = 0;
        if (!p->focusActor) {
            p->actor.focus.rot.x = 0;
            p->actor.focus.rot.y = p->actor.shape.rot.y;
        }
    }
    resetWaterFade(this, play);
    resetFormMagic(this, play);
    cancelBubble(this);
    if (this->flowerShadowOwned) {
        if (p->actor.shape.shadowDraw == ActorShadow_DrawCircle) {
            p->actor.shape.shadowDraw = this->flowerShadow;
            p->actor.shape.shadowScale = this->flowerShadowScale;
        }
        this->flowerShadowOwned = 0;
        p->actor.shape.yOffset = 0.f;
        p->upperLimbRot.x = 0;
        if (OotPlayerForm() == ITEM_OOT_FORM_DEKU)
            Actor_SetScale(&p->actor, 0.01f);
    }
    this->swordActive = this->slashCount = this->swordComboTimer = this->swordCharging = this->swordChargeTime = this->swordLunge = 0;
    this->swordSpeed = 0.f;
    this->base.meleeRootMotion = 0;
    this->base.meleePose = NULL;
    this->base.poseUpperBody = 0;
    this->queuedPunch = this->recovering = 0;
    this->base.spinEffects = 0;
    this->base.action = FORM_ACTION_IDLE;
    this->timer = 0;
}

void Form_CancelZoraAction(FormCombatActor* combat, PlayState* play, Player* player)
{
    FormStrike* this = (FormStrike*)combat;
    if (combat->action != FORM_ACTION_ZORA_BARRIER)
        finish(this, play, player);
    combat->aiming = this->holdB = 0;
    player->upperLimbRot = player->headLimbRot = (Vec3s){0};
    player->upperLimbYawSecondary = 0;
}

s16 Camera_GetInputDirYaw(Camera* camera);

static void flowerRotor(FormStrike* this, Actor* a, s16 target)
{
    Math_StepToS(&this->petalSpeed, target, 400);
    this->base.flowerPetalAngle += this->petalSpeed;
    if (--this->rotorSoundTimer == 0) {
        comboEnemySfxPosition(&a->projectedPos, 0x1851);
        f32 factor = 2.f * (this->petalSpeed * (1.f / 6000.f));
        this->rotorSoundTimer = 4 + (s8)(2.f * (1.f - MIN(factor, 2.f)));
    }
}

void Form_RecordFlowerTip(FormCombatActor* combat, int right)
{
    FormStrike* this = (FormStrike*)combat;
    Vec3f origin = {0};
    Matrix_MultVec3f(&origin, &this->flowerTips[right]);
}

static void flowerLanding(FormStrike* this)
{
    this->flowerFragmentAge = 1;
    for (unsigned i = 0; i < ARRAY_COUNT(this->flowerFragments); ++i) {
        this->flowerFragments[i].pos = this->flowerTips[i / 4];
        this->flowerFragments[i].velocity.x = Rand_CenteredFloat(4.f);
        this->flowerFragments[i].velocity.y = Rand_ZeroFloat(2.f);
        this->flowerFragments[i].velocity.z = Rand_CenteredFloat(4.f);
        this->flowerFragments[i].pitch = Rand_ZeroFloat(314.f);
        this->flowerFragments[i].yaw = Rand_ZeroFloat(314.f);
    }
}

static void flowerFragmentUpdate(FormStrike* this, Player* p)
{
    if (!this->flowerFragmentAge) return;
    int alive = 0;
    for (unsigned i = 0; i < ARRAY_COUNT(this->flowerFragments); ++i) {
        if (this->flowerFragments[i].pitch < 0) continue;
        Vec3f* v = &this->flowerFragments[i].velocity;
        Vec3f* pos = &this->flowerFragments[i].pos;
        v->y -= .2f;
        pos->x += v->x;
        pos->y += v->y;
        pos->z += v->z;
        this->flowerFragments[i].pitch += 55;
        this->flowerFragments[i].yaw += 10;
        if (this->flowerFragmentAge > 16 && pos->y <= p->actor.floorHeight)
            this->flowerFragments[i].pitch = -1;
        else alive = 1;
    }
    this->flowerFragmentAge = alive && this->flowerFragmentAge < 200 ? this->flowerFragmentAge + 1 : 0;
}

static void flowerFragmentDraw(FormStrike* this, PlayState* play)
{
    if (!this->flowerFragmentAge) return;
    void* obj = comboGetObject(0x154 | MASK_FOREIGN_OBJECT);
    if (!obj) return;
    OPEN_DISPS(play->state.gfxCtx);
    Gfx_SetupDL_25Opa(play->state.gfxCtx);
    gSPSegment(POLY_OPA_DISP++, 6, obj);
    for (unsigned i = 0; i < ARRAY_COUNT(this->flowerFragments); ++i) {
        if (this->flowerFragments[i].pitch < 0) continue;
        Vec3f* pos = &this->flowerFragments[i].pos;
        Matrix_Translate(pos->x, pos->y, pos->z, MTXMODE_NEW);
        Matrix_RotateYF(this->flowerFragments[i].yaw * .01f, MTXMODE_APPLY);
        Matrix_RotateXF(this->flowerFragments[i].pitch * .01f, MTXMODE_APPLY);
        Matrix_Scale(.01f, .01f, .01f, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
        gSPDisplayList(POLY_OPA_DISP++, 0x06008860);
    }
    CLOSE_DISPS();
}

static void beginFlower(FormStrike* this, PlayState* play, Player* p, DynaPolyActor* dyna)
{
    this->base.action = FORM_ACTION_BURROW;
    this->flowerInputFrame = play->gameplayFrames;
    this->entryFrame = play->gameplayFrames;
    this->charge = this->budFrames = 0;
    this->burrowVelocity = 0.f;
    comboEnemySfxActor(&p->actor, 0x08e2);
    this->burrowDepth = 0.f;
    this->base.flowerPetalAngle = this->bank = this->tilt = 0;
    memset(this->bodyPitch, 0, sizeof(this->bodyPitch));
    memset(this->pitchVelocity, 0, sizeof(this->pitchVelocity));
    this->flowerShadow = p->actor.shape.shadowDraw;
    this->flowerShadowScale = p->actor.shape.shadowScale;
    this->flowerShadowOwned = 1;
    p->actor.shape.shadowDraw = ActorShadow_DrawCircle;
    p->actor.shape.shadowScale = 13.f;
    p->stateFlags1 &= ~(PLAYER_STATE1_PARALLEL | PLAYER_STATE1_LOCK_ON_FORCED_TO_RELEASE);
    p->actor.focus.rot.x = p->actor.focus.rot.z = 0;
    p->headLimbRot = p->upperLimbRot = (Vec3s){0};
    p->yaw = p->actor.shape.rot.y = p->actor.focus.rot.y;
    p->speedXZ = p->actor.speed = 0.f;
    LinkAnimation_Change(play, &p->skelAnime, (void*)&gPlayerAnim_pn_attack, 1.f, 0.f,
        gPlayerAnim_pn_attack.frameCount - 1.f, ANIMMODE_ONCE, -6.f);
    this->gold = !!(dyna->actor.params & 0x100);
}

static void flowerSparkles(PlayState* play, Vec3f* hand, f32 minimum, f32 drag, int life)
{
    Color_RGBA8 prim = {255, 200, 200, 0}, env = {255, 255, 0, 0};
    Vec3f pos = *hand, velocity, accel;
    f32 sign = Rand_ZeroOne() < .5f ? -1.f : 1.f;
    velocity.x = (Rand_ZeroFloat(1.f) + minimum) * sign;
    accel.x = drag * sign;
    sign = Rand_ZeroOne() < .5f ? -1.f : 1.f;
    velocity.z = (Rand_ZeroFloat(1.f) + minimum) * sign;
    accel.z = drag * sign;
    velocity.y = .3f;
    accel.y = -.025f;
    pos.y += Rand_ZeroFloat(15.f);
    EffectSsKiraKira_SpawnDispersed(play, &pos, &velocity, &accel, &prim, &env,
        Rand_ZeroOne() < .5f ? 2000 : -150, life);
}

static void glide(FormStrike* this, PlayState* play, Player* p, Input* input, int cancel)
{
    Actor* a = &p->actor;
    f32 remaining = (this->gold ? 960.f : 600.f) - Math_Vec3f_DistXZ(&a->world.pos, &this->launchOrigin);
    if (a->bgCheckFlags & BGCHECKFLAG_GROUND) {
        finish(this, play, p);
        return;
    }
    if (cancel) {
        comboEnemySfxActor(a, 0x1852);
        this->base.action = FORM_ACTION_GLIDE_CANCEL;
        p->av2.actionVar2 = -2;
        this->base.flowerPetalAngle = this->petalSpeed = this->bank = this->tilt = 0;
        p->upperLimbRot.x = 0;
        LinkAnimation_Change(play, &p->skelAnime, (void*)&gPlayerAnim_pn_kakkufinish,
            2.f / 3.f, 0.f, 0.f, ANIMMODE_ONCE, 0.f);
        return;
    }
    if (this->timer)
        --this->timer;
    int exhausted = !this->timer || remaining < 0.f;
    LinkAnimation_Update(play, &p->skelAnime);
    if (exhausted) {
        comboEnemySfxActor(a, 0x1852);
        this->base.action = FORM_ACTION_GLIDE_EXPIRE;
        p->av2.actionVar2 = -2;
        this->base.flowerPetalAngle = this->petalSpeed = this->bank = this->tilt = 0;
        p->upperLimbRot.x = 0;
        LinkAnimation_Change(play, &p->skelAnime, (void*)&gPlayerAnim_pn_rakkafinish,
            2.f / 3.f, 0.f, 0.f, ANIMMODE_ONCE, 0.f);
    } else if (remaining <= 300.f && p->skelAnime.animation != (void*)&gPlayerAnim_pn_batabata)
        LinkAnimation_Change(play, &p->skelAnime, (void*)&gPlayerAnim_pn_batabata, 2.f / 3.f, 0.f,
            gPlayerAnim_pn_batabata.frameCount - 1.f, ANIMMODE_LOOP, -6.f);
    else if (remaining > 300.f && p->skelAnime.animation != (void*)&gPlayerAnim_pn_kakku)
        LinkAnimation_Change(play, &p->skelAnime, (void*)&gPlayerAnim_pn_kakkufinish, 2.f / 3.f, 0.f, 0.f, ANIMMODE_ONCE, 0.f);
    else if (remaining > 300.f && LinkAnimation_OnFrame(&p->skelAnime, 8.f)) {
        for (int side = 0; side < 2; ++side) {
            f32 x = side ? 30.f : -30.f;
            Vec3f hand = {a->world.pos.x + x * Math_CosS(a->shape.rot.y),
                          a->world.pos.y + 50.f, a->world.pos.z - x * Math_SinS(a->shape.rot.y)};
            for (int i = 0; i < 13; ++i)
                flowerSparkles(play, &hand, .6f, .8f, 17);
        }
    } else if (remaining <= 300.f && LinkAnimation_OnFrame(&p->skelAnime, 6.f))
        comboEnemySfxActor(a, 0x09a6);
    s16 spin = 0;
    if (!exhausted) {
        this->base.action = remaining > 300.f ? FORM_ACTION_GLIDE : FORM_ACTION_GLIDE_STRUGGLE;
        spin = remaining > 300.f ? 6000 : 6000 - (s32)((300.f - remaining) * 10.f);
    }
    flowerRotor(this, a, spin);
    if (this->petalSpeed > 4000)
        this->flowerSparkleTimer += (u8)(this->petalSpeed * .01f);
    if (this->flowerSparkleTimer > 200) {
        this->flowerSparkleTimer -= 200;
        flowerSparkles(play, &p->bodyPartsPos[PLAYER_BODYPART_L_HAND], 0.f, 0.f, 32);
        flowerSparkles(play, &p->bodyPartsPos[PLAYER_BODYPART_R_HAND], 0.f, 0.f, 32);
    }
    if ((input->press.button & B_BUTTON) && !findItemAction(play, ACTOR_OOT_DEKU_BUBBLE, 2)) {
        if (gSave.info.inventory.ammo[ITS_OOT_NUTS]) {
            Actor* nut = spawnAtPlayer(play, p, ACTOR_OOT_DEKU_BUBBLE, p->bodyPartsPos[PLAYER_BODYPART_WAIST], 0, 2);
            if (nut) {
                nut->velocity.x = a->velocity.x * 1.5f;
                nut->velocity.z = a->velocity.z * 1.5f;
                Inventory_ChangeAmmo(ITEM_OOT_NUT, -1);
                comboEnemySfxActor(nut, 0x09ac);
            }
        } else PlaySound(NA_SE_SY_ERROR);
    }

    if (a->velocity.y < 0.f) {
        a->minVelocityY = exhausted ? this->petalSpeed * .0033f - 20.f : -.38f;
        a->gravity = exhausted ? this->petalSpeed * .00004f + REG(68) * .01f : -.2f;
    }
    p->fallStartHeight = a->world.pos.y;
    f32 target;
    s16 yaw;
    ((s32 (*)(Player*, f32*, s16*, f32, PlayState*))OverlayAddr(0x80835338))(p, &target, &yaw, 0.f, play);
    this->glideSpeed = sqrtf(SQ(a->velocity.x) + SQ(a->velocity.z));
    if (this->glideSpeed != 0.f) {
        this->glideYaw = Math_Atan2S(a->velocity.z, a->velocity.x);
        if (ABS((s16)(a->shape.rot.y - this->glideYaw)) > 0x4000) {
            this->glideSpeed = -this->glideSpeed;
            this->glideYaw += 0x8000;
        }
    }
    if (target > 0.f && ABS((s16)(this->glideYaw - yaw)) > 0x4000) {
        yaw += 0x8000;
        target = -target;
    }
    Math_SmoothStepToS(&this->tilt, target * 600.f, 8, 4000, 100);
    Math_ScaledStepToS(&this->glideYaw, yaw, 250);
    s16 bank = (s16)(yaw - this->glideYaw) * -2;
    Math_SmoothStepToS(&this->bank, CLAMP(bank, -8000, 8000), 20, 800, 20);
    f32 accel = target == 0.f ? 0.1f : 0.25f;
    target *= this->petalSpeed * 0.0004f * fabsf(Math_SinS(this->tilt));
    Math_StepToF(&this->glideSpeed, target, accel);
    f32 speed = sqrtf(SQ(this->glideSpeed) + SQ(a->velocity.y));
    if (speed > 8.f) {
        this->glideSpeed *= 8.f / speed;
        a->velocity.y *= 8.f / speed;
    }
    p->yaw = a->world.rot.y = a->shape.rot.y = this->glideYaw;
    p->speedXZ = a->speed = this->glideSpeed;
}

static void flowerDust(PlayState* play, Player* p, int launch)
{
    Vec3f pos = p->actor.world.pos;
    Vec3f velocity = { 0, launch ? 0.f : 3.8f, 0 };
    Vec3f accel = { 0, launch ? -1.f : -.1f, 0 };
    Color_RGBA8 prim = {255,255,55,255}, env = {100,50,0,0};
    if (!launch) pos.y += 20.f;
    EffectSsDust_Spawn(play, 0, &pos, &velocity, &accel, &prim, &env,
                       launch ? 500 : 140, launch ? 0 : 23, launch ? 8 : 15, 0);
}

static void flowerLaunchHit(FormStrike* this, PlayState* play, Player* p)
{
    f32 feet = .5f * (p->bodyPartsPos[PLAYER_BODYPART_L_FOOT].y + p->bodyPartsPos[PLAYER_BODYPART_R_FOOT].y);
    f32 head = p->bodyPartsPos[PLAYER_BODYPART_HEAD].y + 10.f;
    f32 dy = p->actor.world.pos.y - p->actor.prevPos.y;
    hit(this, play, p, DMG_HAMMER_JUMP, 17, 20, fabsf(head - feet), 0.f, 2);
    this->attack.dim.pos.y = dy + MIN(head, feet);
}

static void flower(FormStrike* this, PlayState* play, Player* p, Input* input)
{
    Actor* a = &p->actor;
    int held = !!(input->cur.button & A_BUTTON);
    int pressed = !!(input->press.button & A_BUTTON);
    input->press.button &= ~A_BUTTON;
    if (this->base.action == FORM_ACTION_GLIDE || this->base.action == FORM_ACTION_GLIDE_STRUGGLE) {
        glide(this, play, p, input, pressed);
        return;
    }
    if (this->base.action == FORM_ACTION_LAUNCH) {
        if (a->bgCheckFlags & (BGCHECKFLAG_CEILING | BGCHECKFLAG_GROUND)) {
            if (a->bgCheckFlags & BGCHECKFLAG_CEILING) a->velocity.y = MIN(0.f, a->velocity.y);
            finish(this, play, p);
        } else if (a->velocity.y > 0.f) {
            a->minVelocityY = -20.f;
            a->gravity = -5.5f;
            flowerDust(play, p, 1);
            flowerLaunchHit(this, play, p);
        } else if (this->charge >= 10) {
            a->minVelocityY = -10.f;
            a->gravity = -0.5f;
            if (a->velocity.y < 0.f)
                LinkAnimation_Update(play, &p->skelAnime);
            if (p->skelAnime.curFrame > 6.f) {
                this->base.action = FORM_ACTION_GLIDE;
                this->timer = 9999;
                this->rotorSoundTimer = 1;
                this->base.flowerPetalAngle = this->bank = this->tilt = this->petalSpeed = 0;
                this->glideSpeed = 0.f;
                this->glideYaw = a->shape.rot.y;
                a->velocity.y = 6.f;
                comboEnemySfxActor(a, 0x1850);
            }
        } else finish(this, play, p);
        return;
    }

    input->cur.button &= ~A_BUTTON;
    LinkAnimation_Update(play, &p->skelAnime);
    p->speedXZ = a->speed = 0.f;
    DynaPolyActor* floor = DynaPoly_GetActor(&play->colCtx, a->floorBgId);
    if (!floor || floor->actor.id != ACTOR_OOT_DEKU_FLOWER) {
        finish(this, play, p);
        return;
    }
    int buried = this->burrowDepth == -3900.f && this->burrowVelocity <= 0.f;
    if (this->burrowVelocity > 0.f) {
        this->burrowDepth += this->burrowVelocity;
        if (this->burrowDepth >= 0.f) {
            this->launchOrigin = a->world.pos;
            a->shape.yOffset = 0.f;
            a->bgCheckFlags &= ~(BGCHECKFLAG_GROUND | BGCHECKFLAG_GROUND_TOUCH);
            a->world.pos.y += this->burrowDepth * 0.01f;
            f32 launch = this->burrowVelocity * (this->gold ? 0.0174f : 0.01f);
            ((void (*)(Player*, void*, f32, PlayState*, u16))OverlayAddr(0x80836a40))(
                p, (void*)&gPlayerAnim_pn_kakku, launch, play, 0x6800);
            p->fallStartHeight = a->world.pos.y;
            a->shape.shadowDraw = this->flowerShadow;
            a->shape.shadowScale = this->flowerShadowScale;
            this->flowerShadowOwned = 0;
            Actor_SetScale(a, .01f);
            this->base.action = FORM_ACTION_LAUNCH;
            this->timer = 0;
            flowerLaunchHit(this, play, p);
            return;
        }
    } else if (this->burrowDepth > -1000.f) {
        this->burrowDepth = -1000.f;
        this->burrowVelocity = 0.f;
    } else if (this->burrowDepth > -3900.f) {
        this->burrowVelocity = MAX(this->burrowVelocity - 22.f, -170.f);
        this->burrowDepth = MAX(this->burrowDepth + this->burrowVelocity, -3900.f);
        if (this->burrowDepth == -3900.f) {
            a->scale.y = 0.01f;
            p->yaw = a->shape.rot.y = a->world.rot.y = Camera_GetInputDirYaw(GET_ACTIVE_CAM(play));
        } else {
            a->scale.y = 0.01f + Math_SinS((1000.f + this->burrowDepth) * -30.f) * 0.004f;
            a->scale.x = a->scale.z = 0.01f + this->burrowVelocity * 0.000015f;
            a->shape.rot.y += (s16)(this->burrowVelocity * 130.f);
            f32 dist = Math_Vec3f_DistXZ(&a->world.pos, &floor->actor.world.pos);
            if (dist > 0.f) {
                f32 step = 1.f / MAX(1.f, dist);
                a->world.pos.x += (floor->actor.world.pos.x - a->world.pos.x) * step;
                a->world.pos.z += (floor->actor.world.pos.z - a->world.pos.z) * step;
            }
        }
    } else if (held) {
        if (this->charge < 15 && ++this->charge == 10)
            flowerDust(play, p, 0);
    } else {
        Vec3f pos = a->world.pos;
        f32 ceiling;
        CollisionPoly* poly;
        s32 bgId;
        pos.y -= 20.f;
        if (BgCheck_EntityCheckCeiling(&play->colCtx, &ceiling, &pos, 30.f, &poly, &bgId, a))
            this->charge = 0;
        else {
            this->burrowVelocity = this->charge >= 10 ? 2700.f : 1450.f;
            comboEnemySfxActor(a, 0x08e3);
        }
    }
    if (buried) {
        s16 yaw;
        f32 speed;
        ((s32 (*)(Player*, f32*, s16*, f32, PlayState*))OverlayAddr(0x80835338))(p, &speed, &yaw, .018f, play);
        Math_ScaledStepToS(&p->yaw, yaw, 600);
        a->world.rot.y = a->shape.rot.y = p->yaw;
    }
    if (this->burrowDepth > -3900.f && (p->floorSfxOffset == 0 || p->floorSfxOffset == 1)) {
        Actor_SpawnFloorDustRing(play, a, &a->world.pos, 12.f, 4, 0.f, 10, 50, 1);
        EffectSsHahen_SpawnBurst(play, &a->world.pos, 3.f, 0, 4, 8, 2, -1, 10, NULL);
    }
    a->shape.yOffset = this->burrowDepth;
    if (this->burrowDepth < -1500.f && this->budFrames < 8 && ++this->budFrames == 8)
        comboEnemySfxActor(a, 0x09a0);
}

static int dekuWaterIsDeep(PlayState* play, Player* p)
{
    Actor* actor = &p->actor;
    if (actor->depthInWater <= 0.f)
        return 0;
    f32 surfaceY = actor->world.pos.y + actor->depthInWater;
    Vec3f probe = { actor->world.pos.x, surfaceY + 30.f, actor->world.pos.z };
    CollisionPoly* floorPoly = NULL;
    s32 floorBgId;
    f32 floorY = BgCheck_EntityRaycastDown4(&play->colCtx, &floorPoly, &floorBgId, actor, &probe);
    return !floorPoly || floorY > surfaceY ||
        surfaceY - floorY > ((f32*)p->ageProperties)[0x2c / sizeof(f32)];
}

int Form_RunDekuFlower(FormCombatActor* combat, PlayState* play, Player* p)
{
    FormStrike* this = (FormStrike*)combat;
    int closing = combat->action == FORM_ACTION_GLIDE_EXPIRE || combat->action == FORM_ACTION_GLIDE_CANCEL;
    if ((p->actor.bgCheckFlags & BGCHECKFLAG_GROUND) &&
        (closing || (p->actor.bgCheckFlags & BGCHECKFLAG_GROUND_TOUCH))) {
        if (closing) {
            flowerLanding(this);
            finish(this, play, p);
        }
        if ((play->state.input[0].cur.button & A_BUTTON || (this->flowerInputFrame == play->gameplayFrames &&
             (this->flowerInput.cur.button & A_BUTTON))) && !p->csAction && !Play_InCsMode(play) &&
            !play->transitionTrigger && !p->actor.parent &&
            !(p->stateFlags1 & (PLAYER_STATE1_DEAD | PLAYER_STATE1_TALKING | PLAYER_ACTOR_STATE_GET_ITEM)) &&
            (combat->action == FORM_ACTION_IDLE || combat->action == FORM_ACTION_GLIDE ||
             combat->action == FORM_ACTION_GLIDE_STRUGGLE || combat->action == FORM_ACTION_LAUNCH)) {
            DynaPolyActor* floor = DynaPoly_GetActor(&play->colCtx, p->actor.floorBgId);
            if (floor && floor->actor.id == ACTOR_OOT_DEKU_FLOWER) {
                beginFlower(this, play, p, floor);
                return 1;
            }
        }
        if (closing)
            return 0;
    }
    if (this->flowerInputFrame != play->gameplayFrames ||
        !((combat->action >= FORM_ACTION_BURROW && combat->action <= FORM_ACTION_GLIDE) ||
          combat->action == FORM_ACTION_GLIDE_STRUGGLE))
        return 0;
    if (p->csAction || Play_InCsMode(play) || play->transitionTrigger || OotForm_IsClimbing(p) ||
        (p->stateFlags1 & (PLAYER_STATE1_26 | PLAYER_STATE1_DEAD | PLAYER_STATE1_TALKING |
                          PLAYER_ACTOR_STATE_HOLD_ITEM | PLAYER_ACTOR_STATE_GET_ITEM)))
        return 0;
    if (combat->action == FORM_ACTION_BURROW && this->burrowDepth == 0.f && this->entryFrame == play->gameplayFrames)
        return 1;
    flower(this, play, p, &this->flowerInput);
    Actor* a = &p->actor;
    if (combat->action != FORM_ACTION_BURROW && a->velocity.y < 0.f &&
        dekuWaterIsDeep(play, p) && gOotFormRemainingHops && gSave.info.playerData.health &&
        (!p->talkActor || !(p->talkActor->flags & ACTOR_FLAG_TALK_OFFER_AUTO_ACCEPTED))) {
        combat->waterHop(&combat->actor, play, p, &gOotFormRemainingHops);
        return 1;
    }
    return combat->action != FORM_ACTION_IDLE;
}

static int stickDirection(PlayState* play, Player* p, Input* input)
{
    int dir = -1;
    if (SQ((int)input->rel.stick_x) + SQ((int)input->rel.stick_y) >= 55 * 55) {
        s16 stickYaw = Math_Atan2S(input->rel.stick_y, -input->rel.stick_x) + Camera_GetInputDirYaw(GET_ACTIVE_CAM(play));
        dir = (u16)(stickYaw - p->actor.shape.rot.y + 0x2000) >> 14;
    }
    return dir;
}

static void beginDekuSpin(FormStrike* this, PlayState* play, Player* p, int hop)
{
    if (!hop) {
        Player_SetupActionOoT(play, p, Player_GetIdleActionOoT(), 0);
        p->stateFlags1 &= ~(PLAYER_STATE1_PARALLEL | PLAYER_STATE1_LOCK_ON_FORCED_TO_RELEASE);
    }
    this->spinModelYaw = p->actor.shape.rot.y - p->yaw;
    p->actor.shape.rot.y = p->yaw;
    this->spinNativeAction = p->actionFunc;
    this->base.action = hop ? FORM_ACTION_DEKU_HOP_SPIN : FORM_ACTION_DEKU_SPIN;
    this->spinSpeed = 20000;
    this->spinRemaining = 0x30000;
    this->entryFrame = play->gameplayFrames;
    LinkAnimation_Change(play, &p->skelAnime, (void*)&gPlayerAnim_pn_attack, 1.f, 0.f,
                         gPlayerAnim_pn_attack.frameCount - 1.f, ANIMMODE_ONCE, -6.f);
    if (this->base.drawPose && this->base.drawPose != p->skelAnime.jointTable && p->skelAnime.morphWeight > 0.f)
        memcpy(p->skelAnime.morphTable, this->base.drawPose, p->skelAnime.limbCount * sizeof(Vec3s));
    comboEnemySfxActor(&p->actor, 0x09a9);
}

int Form_RunDekuSpin(FormCombatActor* combat, PlayState* play, Player* p)
{
    FormStrike* this = (FormStrike*)combat;
    int hop = combat->action == FORM_ACTION_DEKU_HOP_SPIN;
    if (!hop && combat->action != FORM_ACTION_DEKU_SPIN)
        return 0;
    if (p->actionFunc != this->spinNativeAction || p->csAction ||
        (!hop && !(p->actor.bgCheckFlags & BGCHECKFLAG_GROUND))) {
        finish(this, play, p);
        return 0;
    }
    if (this->entryFrame == play->gameplayFrames)
        return 1;
    if (hop)
        return 0;

    p->stateFlags2 |= PLAYER_STATE2_5 | PLAYER_STATE2_6;
    LinkAnimation_Update(play, &p->skelAnime);
    s16 yaw;
    f32 target;
    ((s32 (*)(Player*, f32*, s16*, f32, PlayState*))OverlayAddr(0x80835338))(p, &target, &yaw, .018f, play);
    target *= 1.f - .9f * ((11100.f - this->spinSpeed) / 11100.f);
    int opposite = ABS((s16)(p->yaw - yaw)) > 0x6000;
    if (!opposite || Math_StepToF(&p->speedXZ, 0.f, R_DECELERATE_RATE * .01f)) {
        if (opposite) { target = 0.f; yaw = p->yaw; }
        Math_AsymStepToF(&p->speedXZ, target, REG(19) * .01f, 1.5f);
        Math_ScaledStepToS(&p->yaw, yaw, REG(27));
    }
    this->spinSpeed -= 800;
    this->spinModelYaw += this->spinSpeed;
    p->actor.shape.rot.y = p->yaw;
    this->spinRemaining -= this->spinSpeed;
    combat->spinEffects = 3;
    if (this->spinSpeed > 9500 && p->floorSfxOffset <= 1)
        Actor_SpawnFloorDustRing(play, &p->actor, &p->actor.world.pos, 2.f, 1, 2.5f, 10, 18, 1);
    if (this->spinRemaining <= 0) {
        p->actor.shape.rot.y = p->yaw;
        finish(this, play, p);
        ((void (*)(Player*, PlayState*))OverlayAddr(0x8083b004))(p, play);
        combat->spinEffects = 1;
    } else if (p->invincibilityTimer <= 0 && !(p->stateFlags2 & PLAYER_STATE2_14)) {
        f32 dy = p->actor.world.pos.y - p->actor.prevPos.y;
        f32 feet = dy + .5f * (p->bodyPartsPos[PLAYER_BODYPART_L_FOOT].y + p->bodyPartsPos[PLAYER_BODYPART_R_FOOT].y);
        f32 head = dy + p->bodyPartsPos[PLAYER_BODYPART_HEAD].y + 10.f;
        hit(this, play, p, DMG_DEKU_STICK, 15, 30, fabsf(head - feet), 0.f, 1);
        this->attack.dim.pos.y += (s16)(MIN(feet, head) - p->actor.world.pos.y);
    }
    return 1;
}

void Form_AfterDekuHopSpin(FormCombatActor* combat, Player* p)
{
    if (combat->action != FORM_ACTION_DEKU_HOP_SPIN ||
        p->skelAnime.animation != (void*)&gPlayerAnim_pn_attack || (p->actor.bgCheckFlags & BGCHECKFLAG_GROUND))
        return;
    FormStrike* this = (FormStrike*)combat;
    p->stateFlags2 |= PLAYER_STATE2_5 | PLAYER_STATE2_6;
    this->spinSpeed -= 800;
    this->spinModelYaw += this->spinSpeed;
    p->actor.shape.rot.y = p->yaw;
}

static void deku(FormStrike* this, PlayState* play, Player* p, Input* input)
{
    int spinPressed = (input->press.button & A_BUTTON) != 0;
    if (this->base.action == FORM_ACTION_GLIDE_CANCEL || this->base.action == FORM_ACTION_GLIDE_EXPIRE) {
        if (p->skelAnime.animation != (void*)&gPlayerAnim_pn_kakkufinish &&
            p->skelAnime.animation != (void*)&gPlayerAnim_pn_rakkafinish)
            finish(this, play, p);
        return;
    }
    if ((this->base.action >= FORM_ACTION_BURROW && this->base.action <= FORM_ACTION_GLIDE) ||
        this->base.action == FORM_ACTION_GLIDE_STRUGGLE) {
        this->flowerInput = *input;
        this->flowerInputFrame = play->gameplayFrames;
        input->cur.button &= ~A_BUTTON;
        input->press.button &= ~A_BUTTON;
        input->rel.button &= ~A_BUTTON;
        return;
    }
    if (this->base.action == FORM_ACTION_DEKU_SPIN || this->base.action == FORM_ACTION_DEKU_HOP_SPIN) {
        input->cur.button &= ~A_BUTTON;
        input->press.button &= ~A_BUTTON;
        input->rel.button &= ~A_BUTTON;
        return;
    }
    Actor* bubble = this->base.actor.child;
    if (bubble && (!bubble->update || bubble->parent != &this->base.actor)) {
        if (bubble->parent == &this->base.actor)
            bubble->parent = NULL;
        bubble = this->base.actor.child = NULL;
        this->base.bubbleCharge = 0.f;
    }
    if (this->base.action == FORM_ACTION_BUBBLE) {
        if (this->base.bubbleAimMode == FORM_BUBBLE_AIM_NONE) {
            finish(this, play, p);
            return;
        }
        if (input->press.button & (A_BUTTON | R_TRIG | U_CBUTTONS | D_CBUTTONS | L_CBUTTONS | R_CBUTTONS)) {
            finish(this, play, p);
            input->cur.button &= ~A_BUTTON;
            input->press.button &= ~A_BUTTON;
            input->rel.button &= ~A_BUTTON;
            return;
        }
        if (bubble) {
            flashFormMagic(this);
            /* MM UpperAction_7 waits for the two-frame ready animation
             * (advance, then report completion) even on a quick B tap. */
            if (this->poseTime < 2)
                ++this->poseTime;
            if (this->poseTime >= 2 && !(input->cur.button & B_BUTTON)) {
                bubble->params = 1;
                bubble->parent = NULL;
                this->base.actor.child = NULL;
                this->base.bubbleCharge = 0.f;
                this->base.meleePose = &gPlayerAnim_pn_tamahaki;
                this->base.meleeFrame = 0;
                this->poseTime = 1;
                resetFormMagic(this, play);
            }
            return;
        }
        resetFormMagic(this, play);
        if (this->base.meleePose) {
            if (this->poseTime < this->base.meleePose->frameCount) {
                this->base.meleeFrame = this->poseTime++;
                return;
            }
            this->base.meleePose = NULL;
        }
    } else if (spinPressed && (p->actor.bgCheckFlags & BGCHECKFLAG_GROUND)) {
        int wallAction = (p->actor.bgCheckFlags & BGCHECKFLAG_PLAYER_WALL_INTERACT) &&
            (p->stateFlags2 & (PLAYER_STATE2_0 | PLAYER_STATE2_2));
        if (p->doorType != PLAYER_DOORTYPE_NONE || (p->interactRangeActor && p->gi != 0) ||
            (((input->cur.button & Z_TRIG) ||
              (p->stateFlags1 & (PLAYER_STATE1_HOSTILE_LOCK_ON | PLAYER_STATE1_FRIENDLY_ACTOR_FOCUS | PLAYER_STATE1_PARALLEL))) &&
             stickDirection(play, p, input) > 0) ||
            (p->stateFlags1 & (PLAYER_STATE1_ACTOR_CARRY | PLAYER_STATE1_SHIELDING | PLAYER_STATE1_20)) ||
            ((p->stateFlags2 & PLAYER_STATE2_CAN_ACCEPT_TALK_OFFER) && p->talkActor) ||
            (p->stateFlags2 & PLAYER_STATE2_DO_ACTION_ENTER) || wallAction)
            return;
        DynaPolyActor* dyna = DynaPoly_GetActor(&play->colCtx, p->actor.floorBgId);
        input->cur.button &= ~A_BUTTON;
        input->press.button &= ~A_BUTTON;
        input->rel.button &= ~A_BUTTON;
        if (dyna && dyna->actor.id == ACTOR_OOT_DEKU_FLOWER) {
            beginFlower(this, play, p, dyna);
        } else {
            beginDekuSpin(this, play, p, 0);
        }
        return;
    }
    if ((input->press.button & B_BUTTON) && !bubble && gSave.info.playerData.isMagicAcquired &&
        p->doorType == PLAYER_DOORTYPE_NONE) {
        if (Form_DekuAimMode(play, p, input, FORM_BUBBLE_AIM_NONE) == FORM_BUBBLE_AIM_NONE)
            return;
        if (gSaveContext.magicState != MAGIC_STATE_IDLE ||
            (!comboIsChateauActive() && gSave.info.playerData.magic < 2)) {
            PlaySound(NA_SE_SY_ERROR);
            return;
        }
        bubble = spawnAtPlayer(play, p, ACTOR_OOT_DEKU_BUBBLE, p->actor.focus.pos, p->actor.shape.rot.y, 0);
        if (bubble && bubble->update) {
            Magic_Decrement();
            Magic_Decrement();
            this->base.actor.child = bubble;
            bubble->parent = &this->base.actor;
            this->base.action = FORM_ACTION_BUBBLE;
            this->base.meleePose = NULL;
            this->poseTime = 0;
            this->base.aimPitch = p->actor.focus.rot.x;
            this->base.aimYaw = p->actor.shape.rot.y;
            flashFormMagic(this);
        }
    }
}

typedef struct {
    const ComboImportedPlayerAnimationHeader* swing;
    const ComboImportedPlayerAnimationHeader* end;
    const ComboImportedPlayerAnimationHeader* endTargeted;
    u8 firstHit;
    u8 lastHit;
} PunchAnimation;
#define PUNCH(name, first, last) \
    { &gPlayerAnim_##name, &gPlayerAnim_##name##end, &gPlayerAnim_##name##endR, first, last }
static const PunchAnimation kPunches[2][3] = {
    { PUNCH(pg_punchA, 6, 8), PUNCH(pg_punchB, 12, 18), PUNCH(pg_punchC, 8, 14) },
    { PUNCH(pz_attackA, 2, 5), PUNCH(pz_attackB, 3, 8), PUNCH(pz_attackC, 3, 10) },
};
#undef PUNCH

static s8 sGoronDistortionTimer = -1;

static void clearGoronDistortion(Camera* camera)
{
    if (sGoronDistortionTimer >= 0 && !camera->distortionFlags) {
        View* view = &camera->play->view;
        view->distortionOrientation = (Vec3f){ 0.f, 0.f, 0.f };
        view->distortionScale = (Vec3f){ 1.f, 1.f, 1.f };
        view->distortionSpeed = 1.f;
    }
    sGoronDistortionTimer = -1;
}

static void goronFinisherDistortion(Camera* camera)
{
    PlayState* play = camera->play;
    FormStrike* this = (FormStrike*)OotForm_CombatActor(play);
    int swinging = this && this->base.action == FORM_ACTION_FINISHER && !this->recovering &&
        OotPlayerForm() == ITEM_OOT_FORM_GORON;
    if (swinging && this->punchHitFrame >= 5 && this->punchHitFrame <= kPunches[0][2].lastHit &&
        play->mainCamera.focalActor == &GET_PLAYER(play)->actor && sGoronDistortionTimer <= 0)
        sGoronDistortionTimer = 15;
    if (sGoronDistortionTimer <= 0) {
        clearGoronDistortion(camera);
        if (!swinging)
            gFormAttackDistortion = NULL;
        return;
    }
    int remaining = sGoronDistortionTimer--;
    f32 amplitude = remaining < 5 ? (15 - remaining) / 15.f : 0.f;
    s16 phase = 0x3e8 + (16 - remaining) * 27306;  
    f32 sine = Math_SinS(phase), cosine = Math_CosS(phase);
    View* view = &camera->play->view;
    view->distortionOrientation = (Vec3f){ 0.f, 0.f, sine * (DEG_TO_RAD(0.2f) * amplitude) };
    view->distortionScale = (Vec3f){
        1.f + sine * (0.025f * amplitude), 1.f + cosine * (0.02f * amplitude),
        1.f + Math_CosS(0x2710) * (0.01f * amplitude)
    };
    view->distortionSpeed = 1.5f;
}

static void beginPunch(FormStrike* this, Player* p, int zora, unsigned stage)
{
    if (!zora && stage == 2)
        gFormAttackDistortion = goronFinisherDistortion;
    if (zora)
        this->base.zoraFinArmed = 1;
    this->base.mmAttack = zora ? 23 : 8;
    for (int i = 0; i < 3; ++i) this->sweep[i].active = 0;
    for (int i = 0; i < 2; ++i) {
        this->blade[i].elem.atDmgInfo.dmgFlags = zora ? DMG_SLASH_KOKIRI : DMG_HAMMER_SWING;
        this->blade[i].elem.atDmgInfo.damage = zora ? 1 : 2;
        this->blade[i].base.atFlags &= ~(AT_HIT | AT_BOUNCED);
    }
    this->combo = stage;
    this->punchYaw = p->actor.shape.rot.y;
    this->base.action = FORM_ACTION_PUNCH_LEFT + stage;
    this->base.meleePose = kPunches[zora][stage].swing;
    this->base.meleeFrame = this->poseTime = 0;
    this->punchRecoveryFrame = 0.f;
    this->punchHitFrame = this->punchSound = 0;
    this->queuedPunch = this->recovering = 0;
}

static int goronPunchBreakableWall(Actor* actor)
{
    return actor && (actor->id == ACTOR_BG_BOMBWALL ||
        (actor->id == ACTOR_BG_BREAKWALL && (((u16)actor->params >> 13) & 3) != 3));
}

static int goronPunchRecoil(FormStrike* this, PlayState* play, Player* p)
{
    if (this->base.action < FORM_ACTION_PUNCH_LEFT || this->base.action > FORM_ACTION_FINISHER ||
        !this->base.meleePose || this->recovering || !this->sweep[0].active)
        return 0;
    const PunchAnimation* sequence = &kPunches[0][this->combo];
    if (this->punchHitFrame < sequence->firstHit || this->punchHitFrame > sequence->lastHit)
        return 0;
    int bounced = 0;
    for (int i = 0; i < 2; ++i) {
        Collider* blade = &this->blade[i].base;
        if ((blade->atFlags & AT_BOUNCED) &&
            !((blade->atFlags & AT_HIT) && goronPunchBreakableWall(blade->at)))
            bounced = 1;
    }
    if (!bounced) {
        Vec3f from, diff, pos;
        Vec3f* tip = &this->sweep[0].tip;
        CollisionPoly* poly;
        s32 bgId;
        f32 length = Math_Vec3f_DistXYZAndStoreDiff(tip, &this->punchBase, &diff);
        if (!length || p->speedXZ < 0.f)
            return 0;
        length = (length + 10.f) / length;
        from.x = tip->x + diff.x * length;
        from.y = tip->y + diff.y * length;
        from.z = tip->z + diff.z * length;
        if (!BgCheck_EntityLineTest1(&play->colCtx, &from, tip, &pos, &poly, 1, 0, 0, 1, &bgId))
            return 0;
        int floorType = SurfaceType_GetFloorType(&play->colCtx, poly, bgId);
        if (floorType == 6 || floorType == 8)
            return 0;
        DynaPolyActor* wallActor = bgId != BG_ACTOR_MAX ? DynaPoly_GetActor(&play->colCtx, bgId) : NULL;
        int wallHit = 0;
        for (int i = 0; wallActor && i < 2; ++i) {
            if ((this->blade[i].base.atFlags & AT_HIT) && this->blade[i].base.at == &wallActor->actor)
                wallHit = 1;
        }
        if (!wallHit && wallActor && goronPunchBreakableWall(&wallActor->actor) &&
            this->punchHitFrame < sequence->lastHit)
            return 0;
        if (!play->actorCtx.freezeFlashTimer)
            play->actorCtx.freezeFlashTimer = 1;
        Rumble_Request(0.f, 255, 20, 150);
        ((void (*)(PlayState*, s32, s32, s32))OverlayAddr(0x80840a6c))(play, 27767, 7, 20);
        Actor_PlaySfx(&p->actor, NA_SE_IT_HAMMER_HIT);
        MtxF wall;
        Vec3s rotation;
        func_80038A28(poly, pos.x, pos.y, pos.z, &wall);
        Matrix_MtxFToYXZRotS(&wall, &rotation, 1);
        Actor_Spawn(&play->actorCtx, play, ACTOR_OOT_GORON_IMPACT,
            pos.x, pos.y, pos.z, rotation.x, rotation.y, rotation.z, 500);
        if (wallHit)
            return 0;
    }
    this->base.action = FORM_ACTION_PUNCH_RECOIL;
    this->timer = bounced ? 1 : 2;
    this->base.meleeRootMotion = 0;
    this->queuedPunch = 0;
    this->recovering = 1;
    for (int i = 0; i < 3; ++i) this->sweep[i].active = 0;
    for (int i = 0; i < 2; ++i) this->blade[i].base.atFlags &= ~(AT_HIT | AT_BOUNCED);
    if (!play->actorCtx.unk_02) play->actorCtx.unk_02 = 1;
    Rumble_Request(0.f, 180, 20, 100);
    return 1;
}

int Form_RunGoronPunch(FormCombatActor* combat, PlayState* play, Player* p)
{
    FormStrike* this = (FormStrike*)combat;
    int swinging = !this->recovering && combat->action >= FORM_ACTION_PUNCH_LEFT &&
        combat->action <= FORM_ACTION_FINISHER;
    if (!swinging && combat->action != FORM_ACTION_PUNCH_RECOIL)
        return 0;
    if (p->csAction || Play_InCsMode(play) || !(p->actor.bgCheckFlags & BGCHECKFLAG_GROUND) ||
        (p->stateFlags1 & (PLAYER_STATE1_26 | PLAYER_STATE1_DEAD | PLAYER_STATE1_TALKING |
                          PLAYER_ACTOR_STATE_HOLD_ITEM | PLAYER_ACTOR_STATE_GET_ITEM)))
    {
        finish(this, play, p);
        return 0;
    }
    if (swinging) {
        p->speedXZ = p->actor.speed = 0.f;
        p->actor.shape.rot.y = p->actor.world.rot.y = p->yaw = this->punchYaw;
        if (combat->meleeFrame < combat->meleePose->frameCount - 7)
            p->stateFlags2 |= PLAYER_STATE2_5;
        return 1;
    }
    if (this->timer)
    {
        p->speedXZ = this->timer == 1 ? -18.f : -13.f;
        if (this->timer == 2)
            combat->meleeFrame = this->poseTime++;
        this->timer = 0;
    }
    else
    {
        combat->meleeFrame = this->poseTime++;
        Math_StepToF(&p->speedXZ, 0.f, R_DECELERATE_RATE / 100.f);
        if (combat->meleeFrame >= 6)
        {
            PlayerAnimationHeader* swing = (PlayerAnimationHeader*)combat->meleePose;
            int frame = combat->meleeFrame;
            finish(this, play, p);
            Player_SetupActionOoT(play, p, Player_GetIdleActionOoT(), 1);
            LinkAnimationHeader* idle = Player_GetIdleAnimOoT(p);
            p->skelAnime.animation = (void*)swing;
            LinkAnimation_Change(play, &p->skelAnime, idle, 1.f, 0.f, Animation_GetLastFrame(idle), ANIMMODE_ONCE, -6.f);
            AnimTaskQueue_AddLoadPlayerFrame(play, swing, frame, p->skelAnime.limbCount, p->skelAnime.morphTable);
        }
    }
    p->actor.speed = p->speedXZ;
    p->yaw = p->actor.world.rot.y = p->actor.shape.rot.y;
    return 1;
}

static void punch(FormStrike* this, PlayState* play, Player* p, Input* input)
{
    int zora = this->form == ITEM_OOT_FORM_ZORA;
    int press = !!(input->press.button & B_BUTTON);
    int startedRecovery = 0;
    int recoiling = this->base.action == FORM_ACTION_PUNCH_RECOIL;
    if (!zora && (recoiling || goronPunchRecoil(this, play, p))) {
        input->cur.stick_x = input->cur.stick_y = input->rel.stick_x = input->rel.stick_y = 0;
        return;
    }
    if (!this->base.meleePose || this->base.action == FORM_ACTION_IDLE) {
        if (!press || !(p->actor.bgCheckFlags & BGCHECKFLAG_GROUND)) return;
        beginPunch(this, p, zora, 0);
    } else if (this->recovering && press) {
        beginPunch(this, p, zora, (this->combo + 1) % 3);
    } else if (!this->recovering && press && this->combo < 2) {
        this->queuedPunch = 1;
    }

    if (this->poseTime >= this->base.meleePose->frameCount) {
        if (this->queuedPunch) {
            beginPunch(this, p, zora, this->combo + 1);
        } else if (this->recovering) {
            finish(this, play, p);
            return;
        } else {
            const PunchAnimation* sequence = &kPunches[zora][this->combo];
            this->recovering = 1;
            if (!zora) {
                startedRecovery = 1;
                Player_SetupActionOoT(play, p, Player_GetIdleActionOoT(), 1);
                LinkAnimation_PlayOnce(play, &p->skelAnime, Player_GetIdleAnimOoT(p));
                p->yaw = p->actor.shape.rot.y;
            }
            this->poseTime = 0;
            this->punchRecoveryFrame = 0.f;
            this->base.meleePose = (p->stateFlags1 & PLAYER_STATE1_HOSTILE_LOCK_ON) ? sequence->endTargeted : sequence->end;
        }
    }
    if (this->recovering && !startedRecovery && (ABS(input->rel.stick_x) > 20 || ABS(input->rel.stick_y) > 20)) {
        finish(this, play, p);
        return;
    }
    if (!zora && this->recovering) {
        f32 last = this->base.meleePose->frameCount - 1.f;
        this->base.meleeFrame = this->punchRecoveryFrame;
        if (this->punchRecoveryFrame >= last)
            this->poseTime = this->base.meleePose->frameCount;
        else
            this->punchRecoveryFrame = MIN(last, this->punchRecoveryFrame + R_UPDATE_RATE * 0.5f);
    } else {
        this->punchHitFrame = this->base.meleeFrame;
        this->base.meleeFrame = this->poseTime++;
    }
    p->actor.speed = p->speedXZ = 0.f;
    input->cur.stick_x = input->cur.stick_y = 0;
    input->rel.stick_x = input->rel.stick_y = 0;
    if (this->recovering) return;
    const PunchAnimation* sequence = &kPunches[zora][this->combo];
    unsigned frame = zora ? this->base.meleeFrame : this->punchHitFrame;
    if ((zora && frame == sequence->firstHit) || (!zora && frame >= 5 && !this->punchSound)) {
        this->punchSound = 1;
        if (!zora || this->combo == 2) comboEnemySfxActor(&p->actor, 0x1857);
        else Actor_PlaySfx(&p->actor, NA_SE_IT_SWORD_SWING);
        comboEnemySfxActor(&p->actor, zora ? 0x68a0 : 0x68c0);
    }
    if (!zora && frame >= sequence->firstHit && frame <= sequence->lastHit)
        p->meleeWeaponAnimation = PLAYER_MWA_HAMMER_FORWARD;
}

static void goronPoundImpact(FormStrike* this, PlayState* play, Player* p)
{
    Actor* actor = &p->actor;
    Vec3f zero = { 0.f, 0.f, 0.f };
    ((void (*)(PlayState*, s32, s32, s32))OverlayAddr(0x80840a6c))(play, 27767, 7, 20);
    Rumble_Request(0.f, 255, 20, 150);
    play->actorCtx.unk_02 = 4;
    comboEnemySfxActor(actor, 0x08e8);
    Actor_PlaySfx(actor, NA_SE_PL_LAND + (p->floorSfxOffset & 15));
    EffectSsBlast_SpawnWhiteShockwave(play, &actor->world.pos, &zero, &zero);
    Actor_SpawnFloorDustRing(play, actor, &actor->world.pos, 20.f, 7, 2.f, 160, 20, 1);
    Actor_Spawn(&play->actorCtx, play, ACTOR_OOT_GORON_IMPACT,
        actor->world.pos.x, actor->floorHeight, actor->world.pos.z, 0, 0, 0, 0);
    this->timer = 10;
    OotForm_GoronPoundPose(1);
}

static int skipBodyCollision(FormCombatActor* combat, PlayState* play, Player* p)
{
    FormStrike* this = (FormStrike*)combat;
    return this->form == ITEM_OOT_FORM_GORON && combat->action == FORM_ACTION_GORON_POUND &&
        !this->timer && OotForm_GoronRolling() && !(p->actor.bgCheckFlags & BGCHECKFLAG_GROUND) &&
        !(p->stateFlags1 & PLAYER_ACTOR_STATE_WATER) && !combatInterrupted(this, play, p);
}

static void afterPoundMove(Actor* actor, PlayState* play, Player* p)
{
    FormStrike* this = (FormStrike*)actor;
    Actor* a = &p->actor;
    if (!OotForm_GoronRolling() || p->csAction || (p->stateFlags1 & (PLAYER_STATE1_DEAD | PLAYER_ACTOR_STATE_WATER)) ||
        play->transitionTrigger) {
        finish(this, play, p);
        return;
    }
    if (a->bgCheckFlags & BGCHECKFLAG_CEILING)
        this->poundVelocity = MIN(0.f, this->poundVelocity);
    if (a->bgCheckFlags & BGCHECKFLAG_GROUND) {
        if (!this->timer) goronPoundImpact(this, play, p);
        p->meleeWeaponAnimation = PLAYER_MWA_HAMMER_FORWARD;
        hit(this, play, p, DMG_HAMMER, 10, 60, 60, 0.f, 4);
        if (!--this->timer) finish(this, play, p);
    } else if (this->timer) {
        finish(this, play, p);
    }
    p->fallStartHeight = a->world.pos.y;
}

static int goronRoll(FormStrike* this, PlayState* play, Player* p, Input* input)
{
    Actor* a = &p->actor;
    if (!OotForm_GoronRolling()) {
        if (this->base.action == FORM_ACTION_GORON_POUND) finish(this, play, p);
        return 0;
    }
    if (this->base.action != FORM_ACTION_GORON_POUND) {
        if (!(input->press.button & B_BUTTON) || !(a->bgCheckFlags & BGCHECKFLAG_GROUND) || OotForm_GoronSpikes()) {
            finish(this, play, p);
            return 1;
        }
        this->base.action = FORM_ACTION_GORON_POUND;
        this->timer = 0;
        this->poundVelocity = 14.f;
        a->bgCheckFlags &= ~(BGCHECKFLAG_GROUND | BGCHECKFLAG_GROUND_TOUCH);
        p->fallStartHeight = a->world.pos.y;
        OotForm_GoronPoundPose(0);
        Actor_PlaySfx(a, NA_SE_PL_JUMP + (p->floorSfxOffset & 15));
        comboEnemySfxActor(a, 0x68c0);
        comboEnemySfxActor(a, 0x08e1);
    }
    if (this->timer) this->poundVelocity = 0.f;
    else if (this->poundVelocity > 0.f)
        this->poundVelocity = MAX(0.f, this->poundVelocity - 1.4f);
    else if (this->poundVelocity > -1.f)
        this->poundVelocity -= 0.2f;
    else this->poundVelocity = MAX(-20.f, this->poundVelocity - 10.f);
    a->velocity.y = this->poundVelocity;
    a->gravity = 0.f;
    a->minVelocityY = -20.f;
    p->speedXZ = a->speed = 0.f;
    return 1;
}

static int zoraContextAction(PlayState* play, Player* p)
{
    return p->heldActor || p->doorType ||
        (p->interactRangeActor && play->interfaceCtx.unk_1f0 == DO_ACTION_GRAB) ||
        (p->stateFlags2 & PLAYER_STATE2_CAN_ACCEPT_TALK_OFFER);
}

static int zoraTargeting(Player* p, Input* input)
{
    return (input->cur.button & Z_TRIG) || p->focusActor ||
        (p->stateFlags1 & (PLAYER_STATE1_Z_TARGETING | PLAYER_STATE1_PARALLEL | PLAYER_STATE1_HOSTILE_LOCK_ON));
}

s32 SurfaceType_GetMaterial(CollisionContext* colCtx, CollisionPoly* poly, s32 bgId);
s32 SurfaceType_IsIgnoredByEntities(CollisionContext* colCtx, CollisionPoly* poly, s32 bgId);

enum { SURFACE_MATERIAL_WOOD = 10, SURFACE_MATERIAL_DIRT_SOFT = 11 };

static void zoraKickWall(FormStrike* this, PlayState* play, Player* p)
{
    WeaponInfo* sweep = &this->sweep[0];
    if (!sweep->active || this->zoraKickSpeed < 0.f)
        return;
    int bounced = (this->blade[0].base.atFlags | this->blade[1].base.atFlags) & AT_BOUNCED;
    if (!bounced) {
        Vec3f from, diff, pos;
        CollisionPoly* poly;
        s32 bgId;
        f32 length = Math_Vec3f_DistXYZAndStoreDiff(&sweep->tip, &sweep->base, &diff);
        if (length == 0.f)
            return;
        f32 scale = (length + 10.f) / length;
        from.x = sweep->tip.x + diff.x * scale;
        from.y = sweep->tip.y + diff.y * scale;
        from.z = sweep->tip.z + diff.z * scale;
        if (!BgCheck_EntityLineTest1(&play->colCtx, &from, &sweep->tip, &pos, &poly, 1, 0, 0, 1, &bgId) ||
            SurfaceType_IsIgnoredByEntities(&play->colCtx, poly, bgId))
            return;
        int floor = SurfaceType_GetFloorType(&play->colCtx, poly, bgId);
        if (floor == 6 || floor == 8)
            return;
        s32 material = SurfaceType_GetMaterial(&play->colCtx, poly, bgId);
        if (material == SURFACE_MATERIAL_WOOD)
            CollisionCheck_SpawnShieldParticlesWood(play, &pos, &p->actor.projectedPos);
        else {
            pos.x += 8.f * COLPOLY_GET_NORMAL(poly->normal.x);
            pos.y += 8.f * COLPOLY_GET_NORMAL(poly->normal.y);
            pos.z += 8.f * COLPOLY_GET_NORMAL(poly->normal.z);
            CollisionCheck_SpawnShieldParticles(play, &pos);
            Player_PlaySfx(p, material == SURFACE_MATERIAL_DIRT_SOFT ? NA_SE_IT_WALL_HIT_SOFT : NA_SE_IT_WALL_HIT_HARD);
        }
    }
    Rumble_Request(0.f, 180, 20, 100);
    this->zoraKickSpeed = bounced ? -18.f : -14.f;
}

static int zoraJumpKick(FormStrike* this, PlayState* play, Player* p, Input* input)
{
    Actor* actor = &p->actor;
    int grounded = (actor->bgCheckFlags & BGCHECKFLAG_GROUND) != 0;
    if (this->base.action != FORM_ACTION_ZORA_JUMPKICK && this->base.action != FORM_ACTION_ZORA_JUMPKICK_LAND) {
        if (this->base.action != FORM_ACTION_IDLE || this->finsInFlight || zoraContextAction(play, p))
            return 0;
        if (grounded) {
            if ((p->stateFlags1 & PLAYER_ACTOR_STATE_WATER) ||
                !(input->press.button & A_BUTTON) ||
                !zoraTargeting(p, input) || stickDirection(play, p, input) > 0)
                return 0;
            input->press.button &= ~A_BUTTON;
        } else if (!(input->press.button & B_BUTTON))
            return 0;
        beginPunch(this, p, 1, 2);
        for (int i = 0; i < 2; ++i) {
            this->blade[i].elem.atDmgInfo.dmgFlags = DMG_JUMP_KOKIRI;
            this->blade[i].elem.atDmgInfo.damage = 2;
        }
        this->base.action = FORM_ACTION_ZORA_JUMPKICK;
        this->base.meleePose = &gPlayerAnim_pz_jumpAT;
        this->base.meleeRootMotion = 0;
        this->base.zoraFinArmed = 1;
        this->zoraKickFrame = this->zoraKickHitFrame = 0;
        actor->bgCheckFlags &= ~(BGCHECKFLAG_GROUND | BGCHECKFLAG_GROUND_TOUCH);
        ((void (*)(Player*, const ComboImportedPlayerAnimationHeader*, f32, PlayState*, u16))OverlayAddr(0x80836a40))(
            p, &gPlayerAnim_pz_jumpAT, grounded ? 4.5f : 4.05f, play, 0x6801);
        actor->velocity.y = grounded ? 4.5f : 4.05f;
        this->zoraKickSpeed = grounded ? 5.5f : 3.3f;
        this->zoraKickYaw = actor->shape.rot.y;
        p->speedXZ = actor->speed = this->zoraKickSpeed;
        p->yaw = actor->world.rot.y = this->zoraKickYaw;
    }
    if (this->base.action == FORM_ACTION_ZORA_JUMPKICK && this->zoraKickHitFrame >= 8)
        zoraKickWall(this, play, p);
    else if (this->base.action == FORM_ACTION_ZORA_JUMPKICK_LAND && this->zoraKickHitFrame == 2)
        zoraKickWall(this, play, p);
    if (this->base.action == FORM_ACTION_ZORA_JUMPKICK_LAND)
        Math_StepToF(&this->zoraKickSpeed, 0.f, 5.f);
    else if (this->zoraKickSpeed < 0.f)
        Math_StepToF(&this->zoraKickSpeed, 0.f, 0.05f);
    p->yaw = actor->world.rot.y = actor->shape.rot.y = this->zoraKickYaw;
    p->speedXZ = actor->speed = this->zoraKickSpeed;
    input->cur.stick_x = input->cur.stick_y = input->rel.stick_x = input->rel.stick_y = 0;
    input->cur.button &= ~A_BUTTON;
    input->press.button &= ~A_BUTTON;
    input->rel.button &= ~A_BUTTON;
    if (this->base.action == FORM_ACTION_ZORA_JUMPKICK)
        actor->gravity = -0.8f;
    return 1;
}

static int zoraFinChange(FormStrike* this, PlayState* play, Player* p, Input* input)
{
    if (this->base.action != FORM_ACTION_FIN_CHANGE) {
        if (this->base.action != FORM_ACTION_IDLE || this->finsInFlight || OotForm_NativeRolling(p) ||
            !(p->actor.bgCheckFlags & BGCHECKFLAG_GROUND) || zoraContextAction(play, p) || (input->cur.button & R_TRIG))
            return 0;
        int away = this->base.zoraFinArmed && (input->press.button & A_BUTTON) &&
            !(input->cur.button & Z_TRIG) && !p->focusActor &&
            ABS(input->rel.stick_x) < 20 && ABS(input->rel.stick_y) < 20;
        if (!away) {
            if (input->press.button & B_BUTTON)
                this->base.zoraFinArmed = 1;
            return 0;
        }
        finish(this, play, p);
        this->base.action = FORM_ACTION_FIN_CHANGE;
        this->base.meleePose = &gPlayerAnim_pz_bladeon;
        this->finChangeFrame = gPlayerAnim_pz_bladeon.frameCount - 1.f;
    }
    f32 previous = this->finChangeFrame;
    this->finChangeFrame = MAX(previous - 1.2f * R_UPDATE_RATE * 0.5f, 0.f);
    this->base.meleeFrame = this->finChangeFrame;
    this->base.zoraFinFrame = this->finChangeFrame;
    if (previous > 3.f && this->finChangeFrame <= 3.f) {
        this->base.zoraFinArmed = 0;
        Actor_PlaySfx(&p->actor, NA_SE_PL_CHANGE_ARMS);
    }
    input->cur.button &= ~A_BUTTON;
    input->press.button &= ~A_BUTTON;
    input->rel.button &= ~A_BUTTON;
    if (this->finChangeFrame == 0.f)
        finish(this, play, p);
    return 1;
}

static int zoraFins(FormStrike* this, PlayState* play, Player* p, Input* input)
{
    int held = (input->cur.button & B_BUTTON) != 0;
    if (this->finsInFlight && !findItemAction(play, ACTOR_OOT_ZORA_FIN, -1))
    {
        this->finsInFlight = 0;
        finish(this, play, p);
        this->base.action = FORM_ACTION_FIN_CATCH;
        this->base.meleePose = &gPlayerAnim_pz_cuttercatch;
        this->base.meleeFrame = this->poseTime = 0;
        this->finChangeFrame = 0.f;
        Actor_PlaySfx(&p->actor, NA_SE_PL_CATCH_BOOMERANG);
        comboEnemySfxActor(&p->actor, 0x68a0);
        return 1;
    }
    if (this->base.action == FORM_ACTION_FIN_AIM)
    {
        if (this->base.meleePose != &gPlayerAnim_pz_cutterwaitanim)
        {
            if (this->finChangeFrame < this->base.meleePose->frameCount - 1.f) {
                this->finChangeFrame = MIN(this->finChangeFrame + R_UPDATE_RATE * 0.5f, this->base.meleePose->frameCount - 1.f);
                this->base.meleeFrame = this->finChangeFrame;
            }
            else
            {
                this->base.meleePose = &gPlayerAnim_pz_cutterwaitanim;
                this->finChangeFrame = this->base.meleeFrame = 0;
                Form_UpdateAim(&this->base, p, input);
            }
        }
        else
        {
            this->finChangeFrame += R_UPDATE_RATE * 0.5f;
            if (this->finChangeFrame >= gPlayerAnim_pz_cutterwaitanim.frameCount)
                this->finChangeFrame -= gPlayerAnim_pz_cutterwaitanim.frameCount;
            this->base.meleeFrame = this->finChangeFrame;
            if (!held) {
                this->base.action = FORM_ACTION_FIN_THROW;
                this->base.meleePose = &gPlayerAnim_pz_cutterattack;
                this->base.meleeFrame = this->poseTime = 0;
                this->finChangeFrame = 0.f;
            }
        }
        this->base.zoraFinFrame = this->finChangeFrame;
        return 1;
    }
    if (this->base.action == FORM_ACTION_FIN_THROW || this->base.action == FORM_ACTION_FIN_CATCH)
    {
        f32 previous = this->finChangeFrame;
        this->finChangeFrame = MIN(previous + R_UPDATE_RATE * 0.5f, this->base.meleePose->frameCount - 1.f);
        this->base.zoraFinFrame = this->finChangeFrame;
        if (this->base.action == FORM_ACTION_FIN_THROW && previous < 6.f && this->finChangeFrame >= 6.f)
        {
            p->actor.focus.rot.x = this->base.aimPitch;
            if (!p->focusActor) p->actor.shape.rot.y = this->base.aimYaw;
            throwFins(play, p);
            this->finsInFlight = findItemAction(play, ACTOR_OOT_ZORA_FIN, -1) != NULL;
            if (this->finsInFlight)
            {
                Actor_PlaySfx(&p->actor, NA_SE_IT_BOOMERANG_THROW);
                comboEnemySfxActor(&p->actor, 0x68a0);
            }
        }
        if (previous < this->base.meleePose->frameCount - 1.f)
            this->base.meleeFrame = this->finChangeFrame;
        else
            finish(this, play, p);
        return 1;
    }
    if (OotForm_NativeRolling(p))
        return 1;
    if (!held || this->holdB < 7 || this->finsInFlight ||
        (input->cur.button & R_TRIG) || !(p->actor.bgCheckFlags & BGCHECKFLAG_GROUND) || p->heldActor)
        return 0;
    int punching = this->base.action >= FORM_ACTION_PUNCH_LEFT && this->base.action <= FORM_ACTION_FINISHER;
    if (punching && (this->queuedPunch || (input->press.button & B_BUTTON)))
        return 0;
    if (this->base.action != FORM_ACTION_IDLE &&
        !(punching && (this->recovering || this->poseTime >= kPunches[1][this->combo].swing->frameCount)))
        return 0;
    static const ComboImportedPlayerAnimationHeader* const ready[] = {
        &gPlayerAnim_pz_cutterwaitA, &gPlayerAnim_pz_cutterwaitB, &gPlayerAnim_pz_cutterwaitC,
    };
    const ComboImportedPlayerAnimationHeader* pose = punching ? ready[this->combo] : &gPlayerAnim_pz_cutterwaitanim;
    finish(this, play, p);
    this->base.action = FORM_ACTION_FIN_AIM;
    p->upperLimbRot = p->headLimbRot = (Vec3s){0};
    p->upperLimbYawSecondary = 0;
    p->actor.focus.rot.x = 0;
    p->actor.focus.rot.y = p->actor.shape.rot.y;
    this->base.aiming = 0;
    this->base.aimYaw = p->actor.shape.rot.y;
    this->base.aimPitch = 0;
    this->base.meleePose = pose;
    this->base.meleeFrame = this->poseTime = 0;
    this->finChangeFrame = 0.f;
    this->base.zoraFinFrame = 0.f;
    this->base.zoraFinArmed = 1;
    return 1;
}

static int zoraBarrier(FormStrike* this, PlayState* play, Player* p, Input* input)
{
    int swimming = OotForm_ZoraSwimming() || ((p->stateFlags1 & PLAYER_ACTOR_STATE_WATER) &&
        !(gOotFormZoraSink && (p->actor.bgCheckFlags & BGCHECKFLAG_GROUND)));
    int active = (input->cur.button & R_TRIG) && (swimming || (input->cur.button & B_BUTTON));
    s16 available = comboIsChateauActive() ? 16 : gSave.info.playerData.magic;
    s16 target = active && gSave.info.playerData.isMagicAcquired && gSaveContext.magicState == MAGIC_STATE_IDLE ?
        MIN(available, 16) * 255 / 16 : 0;
    int previousAlpha = this->base.barrierAlpha;
    Math_StepToS(&this->base.barrierAlpha, target, 50);
    u16 barrierSfx;
    if ((previousAlpha || this->base.barrierAlpha) && comboEnemySfxId(0x09af - SFX_FLAG, &barrierSfx))
        Player_PlaySfx(p, barrierSfx);
    if (target && this->base.action != FORM_ACTION_ZORA_BARRIER) {
        finish(this, play, p);
        this->base.action = FORM_ACTION_ZORA_BARRIER;
        this->holdB = 0;
    } else if (!target && this->base.action == FORM_ACTION_ZORA_BARRIER) {
        finish(this, play, p);
    }
    if (this->base.barrierAlpha) {
        if (!previousAlpha) {
            for (unsigned i = 0; i < 2 && gSave.info.playerData.magic > 0; ++i)
                Magic_Decrement();
            this->barrierMagicTimer = 10;
        }
        if (--this->barrierMagicTimer == 0) {
            if (gSave.info.playerData.magic > 0)
                Magic_Decrement();
            this->barrierMagicTimer = 10;
        }
        flashFormMagic(this);
    } else if (previousAlpha)
        resetFormMagic(this, play);
    return target != 0;
}

typedef struct {
    const ComboImportedPlayerAnimationHeader* attack;
    const ComboImportedPlayerAnimationHeader* recovery;
    const ComboImportedPlayerAnimationHeader* targetedRecovery;
    u8 firstHit;
    u8 lastHit;
} SwordAnimation;

extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_anchor_LLside_kiru_endL;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_anchor_LLside_kiru_finsh_endR;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_anchor_LRside_kiru_endR;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_anchor_LRside_kiru_finsh_endL;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_anchor_Lnormal_kiru_endR;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_anchor_Lnormal_kiru_finsh_endR;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_anchor_Lpierce_kiru_endL;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_anchor_Lpierce_kiru_finsh_endR;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_anchor_Lrolling_kiru_endR;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_LLside_kiru;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_LLside_kiru_end;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_LLside_kiru_finsh;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_LLside_kiru_finsh_end;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_LRside_kiru;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_LRside_kiru_end;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_LRside_kiru_finsh;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_LRside_kiru_finsh_end;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lnormal_kiru;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lnormal_kiru_end;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lnormal_kiru_finsh;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lnormal_kiru_finsh_end;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lpierce_kiru;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lpierce_kiru_end;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lpierce_kiru_finsh;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lpierce_kiru_finsh_end;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lpower_jump_kiru;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lpower_jump_kiru_end;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lpower_jump_kiru_hit;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lpower_kiru_start;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lpower_kiru_wait;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lpower_kiru_wait_end;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lrolling_kiru;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Lrolling_kiru_end;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Wrolling_kiru;
extern const ComboImportedPlayerAnimationHeader gPlayerAnim_link_fighter_Wrolling_kiru_end;

static const SwordAnimation sDeitySwordAnimations[PLAYER_MWA_MAX] = {
    [PLAYER_MWA_FORWARD_SLASH_2H] = { &gPlayerAnim_link_fighter_Lnormal_kiru,
        &gPlayerAnim_link_fighter_Lnormal_kiru_end, &gPlayerAnim_link_anchor_Lnormal_kiru_endR, 1, 4 },
    [PLAYER_MWA_FORWARD_COMBO_2H] = { &gPlayerAnim_link_fighter_Lnormal_kiru_finsh,
        &gPlayerAnim_link_fighter_Lnormal_kiru_finsh_end, &gPlayerAnim_link_anchor_Lnormal_kiru_finsh_endR, 1, 7 },
    [PLAYER_MWA_RIGHT_SLASH_2H] = { &gPlayerAnim_link_fighter_LLside_kiru,
        &gPlayerAnim_link_fighter_LLside_kiru_end, &gPlayerAnim_link_anchor_LLside_kiru_endL, 0, 5 },
    [PLAYER_MWA_RIGHT_COMBO_2H] = { &gPlayerAnim_link_fighter_LLside_kiru_finsh,
        &gPlayerAnim_link_fighter_LLside_kiru_finsh_end, &gPlayerAnim_link_anchor_LLside_kiru_finsh_endR, 3, 8 },
    [PLAYER_MWA_LEFT_SLASH_2H] = { &gPlayerAnim_link_fighter_LRside_kiru,
        &gPlayerAnim_link_fighter_LRside_kiru_end, &gPlayerAnim_link_anchor_LRside_kiru_endR, 0, 5 },
    [PLAYER_MWA_LEFT_COMBO_2H] = { &gPlayerAnim_link_fighter_LRside_kiru_finsh,
        &gPlayerAnim_link_fighter_LRside_kiru_finsh_end, &gPlayerAnim_link_anchor_LRside_kiru_finsh_endL, 1, 5 },
    [PLAYER_MWA_STAB_2H] = { &gPlayerAnim_link_fighter_Lpierce_kiru,
        &gPlayerAnim_link_fighter_Lpierce_kiru_end, &gPlayerAnim_link_anchor_Lpierce_kiru_endL, 0, 3 },
    [PLAYER_MWA_STAB_COMBO_2H] = { &gPlayerAnim_link_fighter_Lpierce_kiru_finsh,
        &gPlayerAnim_link_fighter_Lpierce_kiru_finsh_end, &gPlayerAnim_link_anchor_Lpierce_kiru_finsh_endR, 1, 8 },
    [PLAYER_MWA_JUMPSLASH_START] = { &gPlayerAnim_link_fighter_Lpower_jump_kiru,
        &gPlayerAnim_link_fighter_Lpower_jump_kiru_hit, &gPlayerAnim_link_fighter_Lpower_jump_kiru_hit, 7, 99 },
    [PLAYER_MWA_JUMPSLASH_FINISH] = { &gPlayerAnim_link_fighter_Lpower_jump_kiru_hit,
        &gPlayerAnim_link_fighter_Lpower_jump_kiru_end, &gPlayerAnim_link_fighter_Lpower_jump_kiru_end, 1, 2 },
    [PLAYER_MWA_SPIN_ATTACK_2H] = { &gPlayerAnim_link_fighter_Lrolling_kiru,
        &gPlayerAnim_link_fighter_Lrolling_kiru_end, &gPlayerAnim_link_anchor_Lrolling_kiru_endR, 0, 15 },
    [PLAYER_MWA_BIG_SPIN_2H] = { &gPlayerAnim_link_fighter_Wrolling_kiru,
        &gPlayerAnim_link_fighter_Wrolling_kiru_end, &gPlayerAnim_link_anchor_Lrolling_kiru_endR, 0, 16 },
};

static ColliderQuadInit sBlade = {
    { COL_MATERIAL_NONE, AT_ON | AT_TYPE_PLAYER, AC_NONE, OC1_NONE, OC2_TYPE_PLAYER, COLSHAPE_QUAD },
    { ELEM_MATERIAL_UNK2, { DMG_SLASH_GIANT, 0, 4 }, { 0, 0, 0 }, ATELEM_ON | ATELEM_NEAREST, ACELEM_NONE, OCELEM_NONE },
};

static void sweepMelee(FormStrike* this, PlayState* play, Player* p, Vec3f tips[3], Vec3f bases[3])
{
    for (int i = 0; i < 3; ++i) {
        if (i && this->form == ITEM_OOT_FORM_FIERCE_DEITY && this->swordActive < 0)
            continue;
        if (i && this->base.action == FORM_ACTION_ZORA_JUMPKICK && this->zoraKickHitFrame < 8)
            continue;
        if (i && this->base.action == FORM_ACTION_ZORA_JUMPKICK_LAND && this->zoraKickHitFrame < 1)
            continue;
        if (i && this->form == ITEM_OOT_FORM_ZORA && this->base.action >= FORM_ACTION_PUNCH_LEFT &&
            this->base.action <= FORM_ACTION_FINISHER && this->punchHitFrame < kPunches[1][this->combo].firstHit)
            continue;
        Vec3f tip, base;
        Matrix_MultVec3f(&tips[i], &tip);
        Matrix_MultVec3f(&bases[i], &base);
        if (!i && this->form == ITEM_OOT_FORM_GORON)
            this->punchBase = this->sweep[0].active ? this->sweep[0].base : base;
        int moved = Collider_UpdatePlayerWeapon(play, i ? &this->blade[i-1] : NULL, &this->sweep[i], &tip, &base);
        if (!i && moved && this->form == ITEM_OOT_FORM_ZORA) {
            if (!(p->stateFlags1 & PLAYER_STATE1_SHIELDING))
                Form_ZoraMeleeTrail(play, &tip, &base);
        } else if (!i && moved && this->form == ITEM_OOT_FORM_FIERCE_DEITY) {
            EffectBlure* effect = Effect_GetByIndex(p->meleeWeaponEffectIndex);
            if (effect) EffectBlure_AddVertex(effect, &tip, &base);
        }
    }
}

void Form_SweepArmFin(FormCombatActor* combat, PlayState* play, Player* p, int right)
{
    static Vec3f tips[3] = { {-2500,1400,1100}, {-2900,1000,1500}, {-2100,1800,700} };
    static Vec3f bases[3] = { {900,300,100}, {1300,700,-300}, {500,-100,500} };
    FormStrike* this = (FormStrike*)combat;
    if (combat->action == FORM_ACTION_PUNCH_LEFT + right && !this->recovering &&
        this->punchHitFrame <= kPunches[1][right].lastHit)
        sweepMelee(this, play, p, tips, bases);
}

static void drawSword(Actor* actor, PlayState* play, Player* p)
{
    FormStrike* this = (FormStrike*)actor;
    static Vec3f tips[] = { {5500,400,0}, {6700,-400,1000}, {6700,1400,-1000} };
    static Vec3f bases[] = { {0,400,0}, {0,1400,-1000}, {0,-400,1000} };
    if (!this->swordActive) {
        if (this->sweep[0].active) {
            EffectBlure* effect = Effect_GetByIndex(p->meleeWeaponEffectIndex);
            if (effect) EffectBlure_AddSpace(effect);
        }
        for (int i = 0; i < 3; ++i) this->sweep[i].active = 0;
        return;
    }
    sweepMelee(this, play, p, tips, bases);
}

static unsigned deityPoseLength(const ComboImportedPlayerAnimationHeader* pose)
{
    if ((u32)pose < 0x80000000)
        pose = SEGMENTED_TO_VIRTUAL(pose);
    return pose->frameCount;
}

static void deityReadStick(FormStrike* this, PlayState* play, Input* input)
{
    if (this->swordInputFrame + 1 != play->gameplayFrames)
        memset(this->swordSpinAngles, -1, sizeof(this->swordSpinAngles));
    this->swordInputFrame = play->gameplayFrames;
    this->swordSpinIndex = (this->swordSpinIndex + 1) % ARRAY_COUNT(this->swordSpinAngles);
    s8 angle = -1;
    if (SQ((int)input->rel.stick_x) + SQ((int)input->rel.stick_y) >= 55 * 55)
        angle = (u16)(Math_Atan2S(input->rel.stick_y, -input->rel.stick_x) + 0x2000) >> 9;
    this->swordSpinAngles[this->swordSpinIndex] = angle;
}

static int deityCanSpin(FormStrike* this)
{
    s8 angles[4];
    for (int i = 0; i < ARRAY_COUNT(angles); ++i) {
        if (this->swordSpinAngles[i] < 0) return 0;
        angles[i] = this->swordSpinAngles[i] * 2;
    }
    s8 first = angles[0] - angles[1];
    if (ABS(first) < 10) return 0;
    for (int i = 1; i < ARRAY_COUNT(angles) - 1; ++i) {
        s8 next = angles[i] - angles[i + 1];
        if (ABS(next) < 10 || next * first < 0) return 0;
    }
    return 1;
}

static void deitySetPose(FormStrike* this, const ComboImportedPlayerAnimationHeader* pose, f32 frame)
{
    this->base.meleePose = pose;
    this->swordFrame = frame;
    this->base.meleeFrame = frame;
}

static int deityAdvancePose(FormStrike* this, f32 step, int loop)
{
    f32 length = deityPoseLength(this->base.meleePose);
    if (!loop && this->swordFrame >= length - 1.f)
        return 1;
    this->swordFrame += step;
    if (loop) {
        if (this->swordFrame >= length) this->swordFrame -= length;
    } else if (this->swordFrame > length - 1.f)
        this->swordFrame = length - 1.f;
    this->base.meleeFrame = this->swordFrame;
    return 0;
}

static void endDeityPose(FormStrike* this, PlayState* play, Player* p)
{
    s8 timer = this->swordComboTimer;
    u8 combo = this->slashCount;
    finish(this, play, p);
    this->swordComboTimer = timer;
    this->slashCount = combo;
}

static void deityBeam(PlayState* play, Player* p)
{
    if (!gSave.info.playerData.isMagicAcquired || !gSave.info.playerData.magic ||
        gSaveContext.magicState != MAGIC_STATE_IDLE)
        return;
    Vec3f pos = p->bodyPartsPos[PLAYER_BODYPART_WAIST];
    s16 pitch = p->focusActor ? Math_Vec3f_Pitch(&pos, &p->focusActor->focus.pos) : 0;
    Actor* beam = Actor_Spawn(&play->actorCtx, play, ACTOR_OOT_SWORD_BEAM,
        pos.x, pos.y, pos.z, pitch, p->actor.shape.rot.y, 0, 0);
    if (beam && beam->update)
        Magic_Decrement();
}

static void beginDeitySlash(FormStrike* this, PlayState* play, Player* p, int move, int targeted)
{
    int strong = move == PLAYER_MWA_JUMPSLASH_START || move == PLAYER_MWA_JUMPSLASH_FINISH;
    int spin = move >= PLAYER_MWA_SPIN_ATTACK_1H;
    this->swordMove = move;
    this->swordYaw = p->actor.shape.rot.y;
    this->swordActive = this->swordCharging = this->swordChargeTime = this->swordSound = this->swordLunge = 0;
    this->swordSpeed = 0.f;
    this->base.action = FORM_ACTION_DEITY_SLASH;
    deitySetPose(this, sDeitySwordAnimations[move].attack, 0.f);
    this->recovering = 0;
    this->swordComboTimer = deityPoseLength(this->base.meleePose) + 4;
    this->base.mmAttack = spin ? 24 : 9;
    for (int i = 0; i < 3; ++i) this->sweep[i].active = 0;
    for (int i = 0; i < 2; ++i) {
        this->blade[i].elem.atDmgInfo.dmgFlags = strong ? DMG_JUMP_GIANT : spin ? DMG_SPIN_GIANT : DMG_SLASH_GIANT;
        this->blade[i].elem.atDmgInfo.damage = strong ? 8 : 4;
        this->blade[i].base.atFlags &= ~(AT_HIT | AT_BOUNCED);
    }
    if (targeted && !strong && !spin) deityBeam(play, p);
}

static void deitySwingSound(FormStrike* this, Player* p)
{
    if (this->swordSound) return;
    this->swordSound = 1;
    int move = this->swordMove;
    int strong = move == PLAYER_MWA_JUMPSLASH_START || move == PLAYER_MWA_JUMPSLASH_FINISH;
    int spin = move >= PLAYER_MWA_SPIN_ATTACK_1H;
    int finisher = move < PLAYER_MWA_FLIPSLASH_START && (move & 2);
    if (!strong)
        comboEnemySfxActor(&p->actor, (spin || finisher) ? 0x6801 : 0x6800);
    if (!spin)
        Actor_PlaySfx(&p->actor, finisher ? NA_SE_IT_SWORD_SWING_HARD : NA_SE_IT_HAMMER_SWING);
}

static void deitySword(FormStrike* this, PlayState* play, Player* p, Input* input)
{
    deityReadStick(this, play, input);
    int targeted = (input->cur.button & Z_TRIG) ||
        (p->stateFlags1 & (PLAYER_STATE1_HOSTILE_LOCK_ON | PLAYER_STATE1_FRIENDLY_ACTOR_FOCUS | PLAYER_STATE1_PARALLEL));
    int airborne = !(p->actor.bgCheckFlags & BGCHECKFLAG_GROUND);
    int press = !!(input->press.button & B_BUTTON);
    int held = !!(input->cur.button & B_BUTTON);
    int dir = stickDirection(play, p, input);
    int jump = !airborne && targeted && (input->press.button & A_BUTTON) &&
        dir <= 0 && !p->doorType && !p->interactRangeActor && !(p->stateFlags2 & PLAYER_STATE2_CAN_ACCEPT_TALK_OFFER);
    f32 motionSpeed = this->base.action == FORM_ACTION_DEITY_SLASH ? this->swordSpeed : p->speedXZ;
    f32 normalStep = R_UPDATE_RATE * 0.5f;
    f32 attackStep = R_UPDATE_RATE * (1.f / 3.f);
    if (this->swordComboTimer > 0) --this->swordComboTimer;
    else if (this->swordComboTimer < 0) ++this->swordComboTimer;
    else this->slashCount = 0;
    if (!held && this->swordComboTimer > 0)
        this->swordComboTimer = -this->swordComboTimer;
    this->swordActive = this->base.meleeRootMotion = 0;

    if (this->swordCharging) {
        if (this->swordCharging == 1) {
            if (deityAdvancePose(this, normalStep, 0)) {
                deitySetPose(this, &gPlayerAnim_link_fighter_Lpower_kiru_wait, 0.f);
                this->swordCharging = 2;
            }
        } else {
            deityAdvancePose(this, normalStep, 1);
        }
        if (this->swordCharging >= 2) {
            unsigned limit = gOotExtraFlags.spinUpgrade ? 50 : 25;
            if (this->swordChargeTime < limit) ++this->swordChargeTime;
            if (this->swordCharging == 2) {
                if (this->swordChargeTime >= 5) {
                    this->swordCharging = 3;
                    this->slashCount = 0;
                } else if (!held) {
                    this->swordCharging = 0;
                    this->recovering = 1;
                    deitySetPose(this, &gPlayerAnim_link_fighter_Lpower_kiru_wait_end, 0.f);
                }
            } else if (!held) {
                int move = this->swordChargeTime >= 43 || deityCanSpin(this) ?
                    PLAYER_MWA_BIG_SPIN_2H : PLAYER_MWA_SPIN_ATTACK_2H;
                this->slashCount = 1;
                beginDeitySlash(this, play, p, move, targeted);
                this->swordLunge = dir == 0;
                if (p->invincibilityTimer > -8) p->invincibilityTimer = -8;
            }
        }
        goto pose;
    }

    if (this->base.action == FORM_ACTION_DEITY_SLASH && this->base.meleePose && !this->recovering) {
        const SwordAnimation* sequence = &sDeitySwordAnimations[this->swordMove];
        if (this->swordMove == PLAYER_MWA_JUMPSLASH_START) {
            deityAdvancePose(this, attackStep, 0);
            if (!airborne) {
                this->slashCount = 3;
                beginDeitySlash(this, play, p, PLAYER_MWA_JUMPSLASH_FINISH, targeted);
            } else {
                if (this->swordFrame >= 6.f) deitySwingSound(this, p);
                if (this->swordFrame >= 6.f && this->swordFrame <= sequence->lastHit)
                    this->swordActive = this->swordFrame >= sequence->firstHit ? 1 : -1;
            }
        } else {
            deitySwingSound(this, p);
            if (this->swordLunge && this->swordFrame == 0.f) {
                this->swordLunge = 0;
                this->swordSpeed = 15.f;
            }
            Math_StepToF(&this->swordSpeed, 0.f, 5.f);
            if (this->swordFrame <= sequence->lastHit)
                this->swordActive = this->swordFrame >= sequence->firstHit ? 1 : -1;
            if (deityAdvancePose(this, attackStep, 0)) {
                this->swordActive = 0;
                this->recovering = 1;
                deitySetPose(this, (p->stateFlags1 & PLAYER_STATE1_HOSTILE_LOCK_ON) ?
                    sequence->targetedRecovery : sequence->recovery, 0.f);
            }
        }
        goto pose;
    }

    if (this->base.action == FORM_ACTION_DEITY_SLASH && this->base.meleePose && this->recovering &&
        deityAdvancePose(this, normalStep * ((p->stateFlags1 & PLAYER_ACTOR_STATE_WATER) ? 0.5f : 1.f), 0))
        endDeityPose(this, play, p);
    if (held && !airborne && this->swordComboTimer == 1) {
        this->swordCharging = 1;
        this->swordChargeTime = this->recovering = 0;
        this->swordSpeed = 0.f;
        this->swordYaw = p->actor.shape.rot.y;
        this->base.action = FORM_ACTION_DEITY_SLASH;
        deitySetPose(this, &gPlayerAnim_link_fighter_Lpower_kiru_start, 8.f);
        goto pose;
    }
    if (press || jump) {
        int move;
        if (jump || airborne) {
            move = PLAYER_MWA_JUMPSLASH_START;
            this->slashCount = 1;
        } else {
            if (deityCanSpin(this)) move = PLAYER_MWA_SPIN_ATTACK_2H;
            else if (dir < 0) move = targeted ? PLAYER_MWA_FORWARD_SLASH_2H : PLAYER_MWA_RIGHT_SLASH_2H;
            else if (dir == 0) move = targeted ? PLAYER_MWA_STAB_2H : PLAYER_MWA_FORWARD_SLASH_2H;
            else move = dir == 3 ? PLAYER_MWA_LEFT_SLASH_2H : PLAYER_MWA_RIGHT_SLASH_2H;
            if (this->swordMove != move || this->slashCount >= 3) this->slashCount = 0;
            if (++this->slashCount == 3) move += 2;
        }
        if (jump || (airborne && move == PLAYER_MWA_JUMPSLASH_START)) {
            void (*startJump)(Player*, const ComboImportedPlayerAnimationHeader*, f32, PlayState*, u16) = OverlayAddr(0x80836a40);
            input->press.button &= ~A_BUTTON;
            startJump(p, sDeitySwordAnimations[PLAYER_MWA_JUMPSLASH_START].attack, jump ? 5.f : 4.5f, play, 0x6801);
            p->actor.bgCheckFlags &= ~(BGCHECKFLAG_GROUND | BGCHECKFLAG_GROUND_TOUCH);
            p->actor.velocity.y = jump ? 5.f : 4.5f;
            p->speedXZ = p->actor.speed = jump ? 5.f : 3.f;
            p->yaw = p->actor.world.rot.y = p->actor.shape.rot.y;
            airborne = 1;
        }
        beginDeitySlash(this, play, p, move, targeted);
        this->swordLunge = !airborne && dir == 0 && move < PLAYER_MWA_FLIPSLASH_START;
    } else if (this->recovering &&
               (airborne || SQ((int)input->rel.stick_x) + SQ((int)input->rel.stick_y) > 8 * 8)) {
        endDeityPose(this, play, p);
        return;
    }

pose:
    if (this->base.action == FORM_ACTION_DEITY_SLASH && this->base.meleePose && !airborne) {
        this->base.meleeRootMotion = !this->swordCharging &&
            this->base.meleePose != &gPlayerAnim_link_fighter_Lpower_kiru_wait_end;
        p->actor.speed = p->speedXZ = motionSpeed;
        p->yaw = p->actor.world.rot.y = p->actor.shape.rot.y = this->swordYaw;
        input->cur.stick_x = input->cur.stick_y = input->rel.stick_x = input->rel.stick_y = 0;
        if (!p->doorType && !p->interactRangeActor && !(p->stateFlags2 & PLAYER_STATE2_CAN_ACCEPT_TALK_OFFER)) {
            input->cur.button &= ~A_BUTTON;
            input->press.button &= ~A_BUTTON;
            input->rel.button &= ~A_BUTTON;
        }
    }
}

static void afterDeityUpdate(FormCombatActor* combat, PlayState* play, Player* p)
{
    FormStrike* this = (FormStrike*)combat;
    if (this->form != ITEM_OOT_FORM_FIERCE_DEITY || combat->action != FORM_ACTION_DEITY_SLASH || !combat->meleePose)
        return;
    if (!this->recovering && !this->swordCharging && this->swordMove == PLAYER_MWA_JUMPSLASH_START &&
        (p->actor.bgCheckFlags & BGCHECKFLAG_GROUND)) {
        u8 pendingMovement = p->skelAnime.moveFlags & 8;
        s16 yaw = p->actor.shape.rot.y;
        Player_SetupActionOoT(play, p, Player_GetIdleActionOoT(), 0);
        ((void (*)(PlayState*, SkelAnime*, LinkAnimationHeader*))0x8008c178)(
            play, &p->skelAnime, Player_GetIdleAnimOoT(p));
        p->skelAnime.moveFlags = pendingMovement ? 0x10 : 0;
        p->actor.shape.rot.y = yaw;
        this->slashCount = 3;
        beginDeitySlash(this, play, p, PLAYER_MWA_JUMPSLASH_FINISH, 0);
        combat->meleeRootMotion = 1;
    }
    if (p->actor.bgCheckFlags & BGCHECKFLAG_GROUND) {
        p->yaw = p->actor.world.rot.y = p->actor.shape.rot.y = this->swordYaw;
        p->speedXZ = p->actor.speed = this->swordSpeed;
    }
}

static int guardBlocked(FormStrike* this, PlayState* play)
{
    if (this->form == ITEM_OOT_FORM_GORON && (OotForm_GoronRolling() || Form_GoronTransition(play)))
        return 1;
    if (this->form == ITEM_OOT_FORM_ZORA && (this->finsInFlight || findItemAction(play, ACTOR_OOT_ZORA_FIN, -1)))
        return 1;
    switch (this->base.action) {
    case FORM_ACTION_IDLE:
    case FORM_ACTION_BUBBLE:
    case FORM_ACTION_FIN_AIM:
    case FORM_ACTION_ZORA_BARRIER:
        return 0;
    case FORM_ACTION_PUNCH_LEFT:
    case FORM_ACTION_PUNCH_RIGHT:
    case FORM_ACTION_FINISHER:
        return !this->recovering;
    case FORM_ACTION_DEITY_SLASH:
        return !this->recovering && !this->swordCharging;
    default:
        return 1;
    }
}

static void combatInput(Actor* actor, PlayState* play, Player* p, Input* input)
{
    FormStrike* this = (FormStrike*)actor;
    this->base.spinEffects = 0;
    u8 form = OotPlayerForm();
    if (this->form == form && this->base.action == FORM_ACTION_WATER_FAIL &&
        !p->csAction && !(p->stateFlags1 & PLAYER_STATE1_DEAD) && (input || play->transitionTrigger)) {
        if (input)
            memset(input, 0, sizeof(*input));
        this->base.aiming = this->base.barrierAlpha = 0;
        this->base.guardBlocked = 1;
        Form_GuardReset(&this->base);
        return;
    }
    if (!input || this->form != form || Play_InCsMode(play) || play->msgCtx.msgMode || play->pauseCtx.state || OotForm_IsClimbing(p) ||
        (p->stateFlags1 & (PLAYER_STATE1_DEAD | PLAYER_STATE1_TALKING | PLAYER_ACTOR_STATE_HOLD_ITEM |
         PLAYER_ACTOR_STATE_TRANSITION | PLAYER_ACTOR_STATE_CLIMB | PLAYER_ACTOR_STATE_CLIMB2 |
         PLAYER_ACTOR_STATE_GET_ITEM | PLAYER_ACTOR_STATE_FROZEN)) || (p->stateFlags2 & PLAYER_STATE2_CRAWLING)) {
        resetFormMagic(this, play);
        Form_ResetGoronMagic(&this->base, play);
        finish(this, play, p);
        Form_GuardReset(&this->base);
        this->base.guardBlocked = 1;
        this->holdB = this->finsInFlight = 0;
        if (this->form != form || form != ITEM_OOT_FORM_ZORA || p->heldItemAction != PLAYER_IA_NONE ||
            (p->stateFlags2 & PLAYER_STATE2_USING_OCARINA))
            this->base.zoraFinArmed = 0;
        this->form = form;
        this->base.aiming = this->base.barrierAlpha = 0;
        this->base.waterPose = NULL;
        this->waterLanding = this->waterFailFrames = 0;
        return;
    }
    Form_GuardBefore(&this->base, play, p);
    this->base.guardBlocked = guardBlocked(this, play);
    int zoraBarrierInput = form == ITEM_OOT_FORM_ZORA &&
        ((input->cur.button & B_BUTTON) || this->base.barrierAlpha || OotForm_ZoraSwimming() ||
         ((p->stateFlags1 & PLAYER_ACTOR_STATE_WATER) &&
          !(gOotFormZoraSink && (p->actor.bgCheckFlags & BGCHECKFLAG_GROUND))));
    if (input->cur.button & R_TRIG) {
        if (this->base.guardBlocked) {
            input->cur.button &= ~(R_TRIG | B_BUTTON);
            input->press.button &= ~(R_TRIG | B_BUTTON);
            input->rel.button &= ~(R_TRIG | B_BUTTON);
        } else if (!zoraBarrierInput) {
            finish(this, play, p);
            this->base.aiming = this->base.barrierAlpha = this->holdB = 0;
            input->cur.button &= ~B_BUTTON;
            input->press.button &= ~B_BUTTON;
            input->rel.button &= ~B_BUTTON;
            return;
        }
    }
    u8 previousAction = this->base.action;
    Form_UpdateAim(&this->base, p, input);
    if (form == ITEM_OOT_FORM_DEKU)
        deku(this, play, p, input);
    else if (form == ITEM_OOT_FORM_GORON) {
        if (Form_GoronTransition(play)) {
            const ComboImportedPlayerAnimationHeader* pose = this->base.meleePose;
            u8 frame = this->base.meleeFrame;
            finish(this, play, p);
            this->base.meleePose = pose;
            this->base.meleeFrame = frame;
        } else if (!goronRoll(this, play, p, input))
            punch(this, play, p, input);
    } else if (form == ITEM_OOT_FORM_ZORA) {
        if (input->cur.button & B_BUTTON) {
            if (this->holdB < 30) ++this->holdB;
        } else this->holdB = 0;
        int onFloor = !OotForm_ZoraSwimming() &&
            (!(p->stateFlags1 & PLAYER_ACTOR_STATE_WATER) ||
             (gOotFormZoraSink && (p->actor.bgCheckFlags & BGCHECKFLAG_GROUND)));
        int kick = this->base.action == FORM_ACTION_ZORA_JUMPKICK ||
            this->base.action == FORM_ACTION_ZORA_JUMPKICK_LAND ||
            (!OotForm_ZoraSwimming() && gOotFormZoraSink &&
             p->actionFunc == OverlayAddr(0x808421c8));
        if (!zoraBarrier(this, play, p, input)) {
            if ((input->cur.button & R_TRIG) && onFloor) {
                finish(this, play, p);
                this->base.aiming = 0;
            } else {
                int finAction = this->finsInFlight || this->base.action == FORM_ACTION_FIN_AIM ||
                    this->base.action == FORM_ACTION_FIN_THROW || this->base.action == FORM_ACTION_FIN_CATCH;
                int fins = (onFloor || finAction) && zoraFins(this, play, p, input);
                if (!fins && (onFloor || kick) && !zoraJumpKick(this, play, p, input) && !zoraFinChange(this, play, p, input))
                    punch(this, play, p, input);
            }
        }
    }
    else if (form == ITEM_OOT_FORM_FIERCE_DEITY)
        deitySword(this, play, p, input);
    if (this->base.action != previousAction)
        Form_UpdateAim(&this->base, p, input);
    this->base.guardBlocked = guardBlocked(this, play);
    input->press.button &= ~B_BUTTON;
    input->cur.button &= ~B_BUTTON;
    input->rel.button &= ~B_BUTTON;
}

static void afterPlayerUpdate(FormCombatActor* combat, PlayState* play, Player* p)
{
    FormStrike* this = (FormStrike*)combat;
    u8 form = OotPlayerForm();
    if ((form == ITEM_OOT_FORM_DEKU || form == ITEM_OOT_FORM_ZORA) &&
        !(p->stateFlags1 & PLAYER_STATE1_DEAD) && !p->isBurning &&
        (p->actor.bgCheckFlags & BGCHECKFLAG_GROUND) && p->actor.floorPoly)
    {
        u32 (*isWallDamage)(CollisionContext*, CollisionPoly*, s32) = (void*)0x800347c8;
        CollisionPoly* poly = p->actor.floorPoly;
        s32 bgId = p->actor.floorBgId;
        s32 floorType = SurfaceType_GetFloorType(&play->colCtx, poly, bgId);
        if ((floorType == FLOOR_TYPE_2 || floorType == FLOOR_TYPE_3) &&
            SurfaceType_GetMaterial(&play->colCtx, poly, bgId) == 7 &&
            !isWallDamage(&play->colCtx, poly, bgId))
        {
            memset(p->flameTimers, 40, sizeof(p->flameTimers));
            p->isBurning = 1;
        }
    }
    combat->interrupted = 0;
    combat->poseUpperBody = 0;
    if (combat->action == FORM_ACTION_WATER_FAIL && this->form == OotPlayerForm() &&
        !p->csAction && !(p->stateFlags1 & PLAYER_STATE1_DEAD) && play->transitionTrigger)
        return;
    if (combat->action == FORM_ACTION_BUBBLE && combat->bubbleAimMode == FORM_BUBBLE_AIM_ACTOR &&
        !p->focusActor)
        finish(this, play, p);
    if (combatInterrupted(this, play, p)) {
        combat->interrupted = 1;
        Form_ResetGoronMagic(combat, play);
        finish(this, play, p);
        Form_GuardReset(combat);
        combat->guardBlocked = 1;
        combat->aiming = combat->barrierAlpha = this->holdB = 0;
        if (this->form != OotPlayerForm() || p->heldItemAction != PLAYER_IA_NONE ||
            (p->stateFlags2 & PLAYER_STATE2_USING_OCARINA))
            combat->zoraFinArmed = 0;
        combat->waterPose = NULL;
        return;
    }
    if (form == ITEM_OOT_FORM_ZORA && combat->barrierAlpha)
        registerZoraBarrier(this, play, p);
    if (this->form == ITEM_OOT_FORM_ZORA && p->heldItemAction != PLAYER_IA_NONE)
        combat->zoraFinArmed = 0;
    if (this->form == ITEM_OOT_FORM_ZORA &&
        (combat->action == FORM_ACTION_ZORA_JUMPKICK || combat->action == FORM_ACTION_ZORA_JUMPKICK_LAND)) {
        if (combat->action == FORM_ACTION_ZORA_JUMPKICK && (p->actor.bgCheckFlags & BGCHECKFLAG_GROUND)) {
            u8 pendingMovement = p->skelAnime.moveFlags & 8;
            Player_SetupActionOoT(play, p, Player_GetIdleActionOoT(), 0);
            LinkAnimation_PlayOnce(play, &p->skelAnime, Player_GetIdleAnimOoT(p));
            p->skelAnime.moveFlags = pendingMovement ? 0x10 : 0;
            combat->action = FORM_ACTION_ZORA_JUMPKICK_LAND;
            combat->meleePose = &gPlayerAnim_pz_jumpATend;
            combat->meleeFrame = this->zoraKickHitFrame = 0;
            this->zoraKickFrame = 0.f;
            combat->meleeRootMotion = 1;
        } else {
            f32 previous = this->zoraKickFrame;
            f32 last = combat->meleePose->frameCount - 1.f;
            this->zoraKickFrame = MIN(previous + R_UPDATE_RATE / 3.f, last);
            if (combat->action == FORM_ACTION_ZORA_JUMPKICK && previous < 6.f && this->zoraKickFrame >= 6.f)
                Player_PlaySfx(p, NA_SE_IT_SWORD_SWING);
            if (combat->action == FORM_ACTION_ZORA_JUMPKICK_LAND && previous == 0.f && this->zoraKickSpeed >= 0.f)
                Player_PlaySfx(p, NA_SE_IT_SWORD_SWING_HARD);
            this->zoraKickHitFrame = combat->action == FORM_ACTION_ZORA_JUMPKICK ? this->zoraKickFrame : previous;
            combat->meleeFrame = this->zoraKickFrame;
            if (combat->action == FORM_ACTION_ZORA_JUMPKICK_LAND && previous >= last)
                finish(this, play, p);
        }
        combat->zoraFinFrame = this->zoraKickFrame;
        p->yaw = p->actor.world.rot.y = p->actor.shape.rot.y = this->zoraKickYaw;
        p->speedXZ = p->actor.speed = this->zoraKickSpeed;
        if (combat->action == FORM_ACTION_ZORA_JUMPKICK)
            p->actor.gravity = -0.8f;
    }
    Form_AfterGoronRoll(combat, play, p);
    if (form == ITEM_OOT_FORM_GORON && combat->action == FORM_ACTION_IDLE && Form_GoronRollHitActive(play))
    {
        hit(this, play, p, DMG_SLASH_KOKIRI, OotForm_GoronSpikes() ? 14 : 26, 25, p->cylinder.dim.height, 0.f, 1);
        this->attack.dim.yShift = p->cylinder.dim.yShift;
    }
    Form_GuardAfter(combat, play, p);
    if (combat->afterDeityUpdate)
        combat->afterDeityUpdate(combat, play, p);
    if (combat->action == FORM_ACTION_BUBBLE || combat->action == FORM_ACTION_FIN_AIM ||
        combat->action == FORM_ACTION_FIN_THROW || combat->action == FORM_ACTION_FIN_CATCH ||
        combat->action == FORM_ACTION_FIN_CHANGE) {
        combat->poseUpperBody = p->speedXZ != 0.f ||
            (p->skelAnime.animation != Player_GetIdleAnimOoT(p) &&
             !(p->stateFlags2 & PLAYER_STATE2_IDLE_FIDGET)) || (p->skelAnime.moveFlags & 8);
    }
}

static u8 sGoronTorsoScaled;

#define FLOWER_CAMERA_UNITS(x) ((s16)((x) * (42.4f / 39.2f) + ((x) >= 0 ? .5f : -.5f)))
static const s16 sFlowerFlyCamera[] = {
    FLOWER_CAMERA_UNITS(-80),0, FLOWER_CAMERA_UNITS(280),1, FLOWER_CAMERA_UNITS(320),2,
    40,3, 20,4, 12,5, 40,6, 80,7, 80,8, 1,9,
};
static const s16 sFlowerHideCamera[] = {
    FLOWER_CAMERA_UNITS(100),0, FLOWER_CAMERA_UNITS(300),1, 40,3, 0,10, 4,4, 5,5,
    80,7, 60,8, (s16)0xff22,9, FLOWER_CAMERA_UNITS(100),11, 80,12,
};
static const s16 sFlowerFlyZCamera[] = {
    FLOWER_CAMERA_UNITS(-70),0, FLOWER_CAMERA_UNITS(350),1, 10,3, 0,10, 5,4, 5,5,
    70,7, 90,8, 0x200e,9, FLOWER_CAMERA_UNITS(-70),11, 90,12,
};

#define GORON_CAMERA_UNITS(x) ((s16)((x) * (40.8f / 37.4f) + ((x) >= 0 ? .5f : -.5f)))
static const s16 sGoronDashCamera[] = {
    GORON_CAMERA_UNITS(50),0, GORON_CAMERA_UNITS(160),1, GORON_CAMERA_UNITS(255),2,
    -2,3, 12,4, 10,5, 40,6, 92,7, 88,8, 1,9,
};
static const s16 sGoronJumpCamera[] = {
    GORON_CAMERA_UNITS(-10),0, GORON_CAMERA_UNITS(160),1, GORON_CAMERA_UNITS(400),2,
    0,3, 18,4, 12,5, 40,6, 80,7, 60,8, 0x81,9,
};
static const s16 sZoraDashCamera[] = {
    50,0, 160,1, 255,2, -2,3, 12,4, 10,5, 40,6, 92,7, 88,8, 1,9,
};
static const s16 sZoraWaterDashCamera[] = {
    -40,0, 180,1, 200,2, 5,3, 20,4, 5,5, 40,6, 80,7, 35,8, 4,9,
};
static s16 sTravelYawDelta;

static struct {
    int hold, turn, idle;
    s16 yaw;
    f32 distance, speed, radialRate, pitchRate, yawRate;
    Vec3f at;
} sMovementView;

static s16 flowerCameraStep(s16 target, s16 current, f32 rate, int threshold)
{
    s16 diff = target - current;
    return ABS(diff) >= threshold ? current + (s16)(diff / rate + .5f) : target;
}

static Vec3f flowerParallelEye(Vec3f* at, VecSphGeo* eye, VecSphGeo* old)
{
    Camera* cam = gOotMovementCamera;
    int hide = gOotMovementCameraData == sFlowerHideCamera;
    f32 height = Player_GetHeight((Player*)cam->focalActor);
    f32 normalized = .8f * height + 13.6f;
    f32 distance = (hide ? 3.f : 3.5f) * normalized;
    s16 pitch = hide ? 7282 : 1820;  
    if (!hide) {
        Vec3f focus = cam->focalActorPosRot.pos;
        focus.y += height - .7f * normalized;
        at->x = sMovementView.at.x + (focus.x - sMovementView.at.x) * cam->xzOffsetUpdateRate;
        at->z = sMovementView.at.z + (focus.z - sMovementView.at.z) * cam->xzOffsetUpdateRate;
        at->y = sMovementView.at.y + (focus.y - sMovementView.at.y) * cam->yOffsetUpdateRate;
        cam->playerToAtOffset = (Vec3f){ at->x - cam->focalActorPosRot.pos.x, at->y - cam->focalActorPosRot.pos.y,
                                        at->z - cam->focalActorPosRot.pos.z };
    }
    if (sMovementView.turn || hide)
        sMovementView.yaw = cam->focalActorPosRot.rot.y + 0x8000;
    if (sMovementView.hold) {
        --sMovementView.hold;
        *eye = old[1];
        cam->stateFlags &= ~(1 << 5);
    } else if (sMovementView.turn) {
        int turn = sMovementView.turn--;
        int triangle = turn * (turn + 1) / 2;
        eye->yaw = old[1].yaw + (s16)(sMovementView.yaw - old[1].yaw) / triangle * turn;
        eye->pitch = old[1].pitch + (s16)(pitch - old[1].pitch) / triangle * turn;
        cam->stateFlags |= 1 << 5;
    } else {
        if (!hide) {
            f32 ratio = MIN(cam->speedRatio, 1.f);
            pitch = eye->pitch * ratio + pitch * (1.f - ratio);
        }
        eye->yaw = flowerCameraStep(sMovementView.yaw, old[0].yaw, MAX(1.f, cam->yawUpdateRateInv), 200);
        eye->pitch = flowerCameraStep(pitch, old[0].pitch, MAX(1.f, cam->pitchUpdateRateInv), 5);
        eye->pitch = CLAMP(eye->pitch, -5460, 14500);
    }
    if (fabsf(distance - sMovementView.distance) < .1f)
        sMovementView.distance = distance;
    else
        sMovementView.distance += (distance - sMovementView.distance) / MAX(1.f, cam->rUpdateRateInv);
    eye->r = cam->dist = sMovementView.distance;
    return ((Vec3f (*)(Vec3f*, VecSphGeo*))0x800359a8)(at, eye);
}

static f32 flowerAttenuation(f32 range, f32 x)
{
    f32 d = fabsf(x);
    if (d > range) return 1.f;
    if (d < .6f * range) return SQ(x) * .6f / SQ(.6f * range);
    return 1.f - SQ(range - d) * .4f / SQ(.4f * range);
}

static f32 flowerCameraLerp(f32 from, f32 to, f32 scale, f32 threshold)
{
    return fabsf(to - from) >= threshold ? from + (to - from) * scale : to;
}

static Vec3f formMovementNormalEye(Vec3f* at, VecSphGeo* eye, VecSphGeo* old)
{
    Camera* cam = gOotMovementCamera;
    f32 ratio = cam->speedRatio;
    f32 acceleration = MAX(0.f, (cam->xzSpeed - sMovementView.speed) * .2f);
    f32 accelWeight = MIN(1.f, SQ(acceleration));
    f32 normalized = Player_GetHeight((Player*)cam->focalActor) * .8f + 13.6f;
    const s16* data = gOotMovementCameraData;
    int flower = data == sFlowerFlyCamera;
    int jump = data == sGoronJumpCamera;
    f32 minDist = (flower ? 2.8f : 1.6f) * normalized;
    f32 maxDist = (flower ? 3.2f : jump ? 4.f : 2.55f) * normalized;
    sMovementView.speed = cam->xzSpeed;
    if (ratio < .01f || sMovementView.idle > 1200)
        sMovementView.idle = MAX(-1200, sMovementView.idle - 1);
    else
        sMovementView.idle = 1200;
    f32 minAt = flowerCameraLerp(sMovementView.at.y, cam->playerGroundY + 10.f, cam->atLERPStepScale, .2f);
    at->y = MAX(at->y, minAt);
    f32 actual = Math_Vec3f_DistXYZ(at, &cam->eyeNext);
    f32 target = CLAMP(actual, minDist, maxDist);
    if (sMovementView.idle < 0) {
        target = flower ? 80.f : 115.f;
        sMovementView.radialRate = flowerCameraLerp(sMovementView.radialRate, 1000.f, .5f, .1f);
    } else if (actual > 1.2f * maxDist) {
        sMovementView.radialRate = MAX(10.f, 20.f * maxDist / actual);
    } else {
        sMovementView.radialRate = flowerCameraLerp(sMovementView.radialRate, target == actual ? 1.f : 20.f, .5f, .1f);
    }
    sMovementView.distance = flowerCameraLerp(sMovementView.distance, target, 1.f / sMovementView.radialRate, .1f);
    cam->dist = eye->r = sMovementView.distance;
    Vec3f offset = cam->playerToAtOffset;
    offset.y -= Player_GetHeight((Player*)cam->focalActor) + (flower ? -.8f : jump ? -.1f : .5f) * normalized;
    f32 separation = sqrtf(SQ(offset.x) + SQ(offset.y) + SQ(offset.z));
    f32 smoothing = .5f * (ratio + MIN(1.f, separation / (minDist + maxDist)));
    sMovementView.yawRate = flowerCameraLerp(sMovementView.yawRate, data[8] * (1.f - .7f * accelWeight), smoothing, .1f);
    int movingJump = jump && ratio > .01f;
    sMovementView.pitchRate = flowerCameraLerp(sMovementView.pitchRate, movingJump ? 100.f : 16.f, movingJump ? .5f : .2f, .1f);

    eye->yaw = old->yaw;
    eye->pitch = old->pitch;
    if (ratio > .1f || sMovementView.idle > 1200) {
        s16 direction = Math_Atan2S(cam->playerPosDelta.z, cam->playerPosDelta.x);
        s16 diff = direction - (s16)(old->yaw + 0x8000);
        f32 x = cam->xzSpeed > .001f ? (s16)(diff + 0x8000) / 32768.f : .3f;
        f32 weight = flowerAttenuation(.4f, x);
        weight += (1.f - weight) * accelWeight;
        eye->yaw += (s16)(diff * weight * flowerAttenuation(.5f, ratio) / MAX(1.f, sMovementView.yawRate));
        s16 slope = *(s16*)(cam->unk_000 + 0x48);
        s16 pitch = (s16)(data[6] * (32768.f / 180.f) + .5f) - (slope > 0 ? (s16)(Math_CosS(slope) * slope) : slope);
        f32 step = ABS(pitch) < ABS(old->pitch) ? 3.f : flowerAttenuation(.8f, 1.f - ABS(old->pitch) / 14500.f);
        if (step > 0.f)
            eye->pitch = flowerCameraStep(pitch, old->pitch, MAX(1.f, sMovementView.pitchRate) / step, 5);
        eye->pitch = CLAMP(eye->pitch, -14000, 14000);
    }
    if (!flower)
        sTravelYawDelta = Math_Atan2S(cam->eye.z - sMovementView.at.z, cam->eye.x - sMovementView.at.x) - eye->yaw;
    return ((Vec3f (*)(Vec3f*, VecSphGeo*))0x800359a8)(at, eye);
}

static s16 travelAngle(Camera* camera, s16 previous, s16 pitchTarget, s16 geometryPitch)
{
    if (gOotMovementCameraData == sZoraWaterDashCamera) {
        f32 weight = MIN(1.f, camera->speedRatio * 1.3f);
        s16 target = geometryPitch * weight + pitchTarget * (1.f - weight);
        return flowerCameraStep(target, previous, 1.f + camera->pitchUpdateRateInv * (1.f - weight), 5);
    }
    f32 turn = Math_SinS(sTravelYawDelta);
    s16 target = turn * turn * turn * 10000.f + (Rand_ZeroOne() - .5f) * 500.f * camera->speedRatio;
    return flowerCameraStep(target, camera->roll, 10.f, 5);
}

static s16 formMovementCameraMode(FormCombatActor* combat, Camera* camera, s16 mode)
{
    FormStrike* this = (FormStrike*)combat;
    Player* p = GET_PLAYER(camera->play);
    const s16* data = NULL;
    int field = camera->setting == CAM_SET_NORMAL0 || camera->setting == CAM_SET_NORMAL1 ||
        camera->setting == CAM_SET_NORMAL2 || camera->setting == CAM_SET_NORMAL4 ||
        camera->setting == CAM_SET_DUNGEON0 || camera->setting == CAM_SET_DUNGEON1 || camera->setting == CAM_SET_DUNGEON2;
    if (field && camera == GET_ACTIVE_CAM(camera->play) && camera->focalActor == &p->actor &&
        OotPlayerForm() == ITEM_OOT_FORM_DEKU && !p->focusActor && !p->csAction &&
        (mode == 0 || mode == 1 || mode == 13 || mode == 16 || mode == 18)) {
        if (combat->action == FORM_ACTION_BURROW && this->burrowDepth < -1500.f)
            data = sFlowerHideCamera;
        else if ((combat->action == FORM_ACTION_GLIDE || combat->action == FORM_ACTION_GLIDE_STRUGGLE ||
                  (combat->action == FORM_ACTION_LAUNCH && this->charge >= 10)) && p->actor.velocity.y < 0.f)
            data = p->stateFlags1 & (PLAYER_STATE1_PARALLEL | PLAYER_STATE1_LOCK_ON_FORCED_TO_RELEASE) ?
                sFlowerFlyZCamera : sFlowerFlyCamera;
    }
    int flower = data != NULL;
    int swimAir = 0;
    if (!flower && (field || camera->setting == CAM_SET_NORMAL3) && camera == GET_ACTIVE_CAM(camera->play) &&
        camera->focalActor == &p->actor && !p->csAction &&
        (mode == 0 || mode == 1 || mode == 2 || mode == 4 || mode == 13 || mode == 16 || mode == 18)) {
        if (field && OotForm_GoronSpikes())
            data = p->actor.bgCheckFlags & BGCHECKFLAG_GROUND ? sGoronDashCamera : sGoronJumpCamera;
        if (OotPlayerForm() == ITEM_OOT_FORM_ZORA && combat->swimState) {
            const FormZoraSwimState* swim = combat->swimState;
            swimAir = swim->phase == FORM_SWIM_AIR;
            if (!swimAir && (swim->phase == FORM_SWIM_FAST ||
                             (swim->phase == FORM_SWIM_START && swim->frame >= 13.f)))
                data = camera->setting == CAM_SET_NORMAL3 ? sZoraWaterDashCamera : sZoraDashCamera;
        }
    }
    if (gOotMovementCamera == camera && gOotMovementCameraData != data)
        camera->animState = 0;
    if (data && gOotMovementCamera != camera)
        camera->animState = 0;
    if (data && (data != gOotMovementCameraData || camera != gOotMovementCamera)) {
        sMovementView.hold = data == sFlowerHideCamera ? 20 : 0;
        sMovementView.turn = data == sFlowerHideCamera ? 6 : 20;
        sMovementView.idle = 1300;
        sMovementView.speed = camera->xzSpeed;
        sMovementView.pitchRate = MAX(1.f, camera->pitchUpdateRateInv);
        sMovementView.radialRate = MAX(1.f, camera->rUpdateRateInv);
        sMovementView.yawRate = MAX(1.f, camera->yawUpdateRateInv);
        sMovementView.distance = !flower || data == sFlowerFlyCamera ? camera->dist : MIN(camera->dist, data == sFlowerHideCamera ? 254.4f : 296.8f);
    }
    sMovementView.at = camera->at;
    gOotTravelAngle = data && !flower ? travelAngle : NULL;
    gOotMovementEye = !data || data == sZoraWaterDashCamera ? NULL :
        flower && data != sFlowerFlyCamera ? flowerParallelEye : formMovementNormalEye;
    gOotMovementCameraData = data;
    gOotMovementCamera = data ? camera : NULL;
    if (data) {
        gOotMovementCameraSetting = camera->setting;
        gOotMovementCameraMode = flower && data != sFlowerFlyCamera ? 1 : 0;
        return gOotMovementCameraMode;
    }
    if (swimAir && Camera_CheckValidMode(camera, 16))
        return 16;
    return Form_AimCameraMode(combat, camera, mode);
}

void Form_DrawFlowerBud(PlayState* play, f32 depth, int frames, int charge);

static void flowerPitch(Vec3f* anchor, const Vec3f* previous, s16 axis, s16 yaw,
                        f32 bias, s16* pitch, f32* velocity)
{
    f32 radius = 20.f * Math_SinS(axis);
    anchor->x += Math_SinS(yaw) * radius;
    anchor->z += Math_CosS(yaw) * radius;
    anchor->y -= 20.f * Math_CosS(axis);
    f32 dx = anchor->x - previous->x, dz = anchor->z - previous->z;
    f32 distance = sqrtf(dx * dx + dz * dz);
    s16 direction = distance <= 1.f ? yaw : Math_Atan2S(dz, dx);
    s16 target = Math_Atan2S(anchor->y - previous->y, Math_CosS(direction - yaw) * distance + bias);
    target = CLAMP(target, -8000, 8000);
    *velocity += *pitch < target ? 20.f : -20.f;
    *velocity = CLAMP(*velocity, -2000.f, 2000.f);
    *pitch += (s16)*velocity;
    if ((target - *pitch) * (s16)*velocity < 0)
        *pitch = target;
}

static void flowerLimb(FormStrike* this, Player* p, int limb, Gfx** dl, Vec3f* pos, Vec3s* rot)
{
    if (this->base.action == FORM_ACTION_BURROW) {
        if (limb == PLAYER_LIMB_ROOT && this->budFrames)
            Form_DrawFlowerBud(gPlay, this->burrowDepth, this->budFrames, this->charge);
        if (this->burrowDepth <= -3900.f)
            *dl = NULL;
        return;
    }
    if (this->base.action != FORM_ACTION_GLIDE && this->base.action != FORM_ACTION_GLIDE_STRUGGLE &&
        !(this->base.action == FORM_ACTION_LAUNCH && this->charge >= 10))
        return;
    if (limb == PLAYER_LIMB_ROOT) {
        Vec3f anchor = p->actor.world.pos;
        Vec3f* left = &p->bodyPartsPos[PLAYER_BODYPART_L_FOOT];
        Vec3f* right = &p->bodyPartsPos[PLAYER_BODYPART_R_FOOT];
        Vec3f feet = { (left->x + right->x) * .5f, (left->y + right->y) * .5f, (left->z + right->z) * .5f };
        anchor.y += 60.f;
        flowerPitch(&anchor, &p->bodyPartsPos[PLAYER_BODYPART_WAIST], this->tilt, p->actor.shape.rot.y,
                    0.f, &this->bodyPitch[0], &this->pitchVelocity[0]);
        flowerPitch(&anchor, &feet, this->bodyPitch[0], p->actor.shape.rot.y,
                    -1.9f, &this->bodyPitch[1], &this->pitchVelocity[1]);
        Matrix_Translate(pos->x + (anchor.x - p->actor.world.pos.x), pos->y + (anchor.y - p->actor.world.pos.y),
                         pos->z + (anchor.z - p->actor.world.pos.z), MTXMODE_APPLY);
        Matrix_RotateXS(this->bodyPitch[1], MTXMODE_APPLY);
        Matrix_RotateZS(this->bank, MTXMODE_APPLY);
        Matrix_RotateZYX(rot->x, rot->y, rot->z, MTXMODE_APPLY);
        p->upperLimbRot.x = this->bodyPitch[0] - this->bodyPitch[1];
        *pos = (Vec3f){0};
        *rot = (Vec3s){0};
    } else if (limb == PLAYER_LIMB_L_HAND || limb == PLAYER_LIMB_R_HAND) {
        rot->z -= this->tilt;
    }
}

static void combatLimb(FormCombatActor* combat, Player* p, int limb, Gfx** dl, Vec3f* pos, Vec3s* rot)
{
    if (OotPlayerForm() == ITEM_OOT_FORM_DEKU) {
        if (limb == PLAYER_LIMB_ROOT &&
            (combat->action == FORM_ACTION_DEKU_SPIN || combat->action == FORM_ACTION_DEKU_HOP_SPIN))
            Matrix_RotateYS(((FormStrike*)combat)->spinModelYaw, MTXMODE_APPLY);
        flowerLimb((FormStrike*)combat, p, limb, dl, pos, rot);
    }
    Form_AimLimb(combat, p, limb, dl, pos, rot);
    if (OotPlayerForm() == ITEM_OOT_FORM_ZORA)
        Form_ZoraLimb(combat, p, limb, dl, pos, rot);
    if (OotPlayerForm() == ITEM_OOT_FORM_GORON &&
        combat->action >= FORM_ACTION_PUNCH_LEFT && combat->action <= FORM_ACTION_FINISHER &&
        combat->drawPose && (limb == PLAYER_LIMB_L_HAND || limb == PLAYER_LIMB_R_HAND)) {
        u16 appearance = combat->drawPose[22].x;
        int left = limb == PLAYER_LIMB_L_HAND;
        int hand = (appearance >> (left ? 12 : 8)) & 0xf;
        if (hand)
            *dl = left ? (hand == 2 ? (Gfx*)0x0600a500 : (Gfx*)0x0600de68) :
                         (hand == 2 ? (Gfx*)0x06009ef8 : (Gfx*)0x0600e7e8);
        unsigned frame = combat->meleeFrame;
        f32 scale = 1.f;
        if (left && combat->meleePose == &gPlayerAnim_pg_punchA && frame >= 6 && frame <= 10)
            scale = 2.f;
        if (!left && combat->meleePose == &gPlayerAnim_pg_punchB && frame >= 15 && frame <= 17)
            scale = frame == 17 ? 1.5f : 2.f;
        if (scale != 1.f) {
            Matrix_TranslateRotateZYX(pos, rot);
            pos->x = pos->y = pos->z = 0.f;
            rot->x = rot->y = rot->z = 0;
            Matrix_Scale(scale, scale, scale, MTXMODE_APPLY);
        }
    }
    if (OotPlayerForm() == ITEM_OOT_FORM_GORON && limb == PLAYER_LIMB_TORSO &&
        combat->meleePose == &gPlayerAnim_pg_punchC) {
        f32 frame = combat->meleeFrame;
        f32 scale = frame <= 10.f || frame >= 14.f ? 1.f :
            frame < 11.f ? 1.f + (frame - 10.f) * 0.2f :
            frame <= 12.f ? 1.2f : 1.2f - (frame - 12.f) * 0.1f;
        Matrix_TranslateRotateZYX(pos, rot);
        Matrix_Push();
        pos->x = pos->y = pos->z = 0.f;
        rot->x = rot->y = rot->z = 0;
        Matrix_Scale(1.f, scale, scale, MTXMODE_APPLY);
        sGoronTorsoScaled = 1;
    }
}

static void drawAttack(Actor* actor, PlayState* play, Player* p, int limb)
{
    FormStrike* this = (FormStrike*)actor;
    if (this->form != OotPlayerForm())
        return;
    if (limb == PLAYER_LIMB_TORSO && sGoronTorsoScaled) {
        Matrix_Pop();
        sGoronTorsoScaled = 0;
    }
    Form_GuardLimb(&this->base, play, p, limb);
    Form_DekuEffectsLimb(&this->base, play, limb);
    if (this->form == ITEM_OOT_FORM_ZORA)
        Form_DrawZoraFins(&this->base, play, p, limb);
    if (this->base.action == FORM_ACTION_BUBBLE && limb == PLAYER_LIMB_HEAD) {
        Vec3f head = { 1800.f, -300.f, 0.f };
        Matrix_MultVec3f(&head, &p->bodyPartsPos[PLAYER_BODYPART_HEAD]);
        Actor* bubble = this->base.actor.child;
        if (bubble && bubble->update && bubble->parent == actor) {
            Vec3f mouth = { 1300.f, -400.f, 0.f };
            Matrix_MultVec3f(&mouth, &bubble->world.pos);
            Matrix_RotateYS(0x4000, MTXMODE_APPLY);
            Matrix_MtxFToYXZRotS(Matrix_GetCurrent(), &bubble->world.rot, 0);
            bubble->shape.rot = bubble->world.rot;
            Matrix_Pop();
        } else if (this->base.meleePose == &gPlayerAnim_pn_tamahaki) {
            Matrix_Pop();
        }
        return;
    }
    if (this->form == ITEM_OOT_FORM_FIERCE_DEITY && limb == PLAYER_LIMB_L_HAND) {
        drawSword(actor, play, p);
        return;
    }
    if ((this->base.action >= FORM_ACTION_PUNCH_LEFT && this->base.action <= FORM_ACTION_FINISHER && !this->recovering) ||
               this->base.action == FORM_ACTION_ZORA_JUMPKICK || this->base.action == FORM_ACTION_ZORA_JUMPKICK_LAND) {
        int zora = this->form == ITEM_OOT_FORM_ZORA;
        unsigned frame = this->base.meleeFrame;
        if (!zora && this->combo < 2 && limb == (this->combo ? PLAYER_LIMB_R_HAND : PLAYER_LIMB_L_HAND)) {
            static const u8 alpha[] = { 100, 200, 255, 255, 255, 200, 100 };
            unsigned age = frame - (this->combo ? 12 : 5);
            if (age < ARRAY_COUNT(alpha)) {
                OPEN_DISPS(play->state.gfxCtx);
                MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx);
                gDPSetEnvColor(POLY_XLU_DISP++, 255, 0, 0, alpha[age]);
                gSPDisplayList(POLY_XLU_DISP++, 0x06011ab8);
                CLOSE_DISPS();
            }
        }
        const PunchAnimation* seq = &kPunches[zora][this->combo];
        frame = this->punchHitFrame;
        if (this->base.action == FORM_ACTION_ZORA_JUMPKICK) {
            frame = this->zoraKickHitFrame;
            if (frame < 6) return;
        } else if (this->base.action == FORM_ACTION_ZORA_JUMPKICK_LAND) {
            frame = this->zoraKickHitFrame;
            if (frame > 2 || this->zoraKickSpeed < 0.f) {
                for (int i = 0; i < 3; ++i) this->sweep[i].active = 0;
                return;
            }
        } else if ((!zora && frame < seq->firstHit) || frame > seq->lastHit) return;
        static Vec3f ends[][6] = {
            { {0,750,750}, {1500,1500,1500}, {-2500,-2000,-3000}, {0,400,0}, {0,1400,-1000}, {0,-400,1000} },
            { {2000,0,0}, {2800,-800,-800}, {2800,800,800}, {0,0,0}, {-800,800,800}, {-800,-800,-800} },
            { {-400,1800,0}, {5000,8000,4000}, {5000,-500, -4000}, {-400,800,0}, {-5000,-500,-4000}, {-5000,8000,4000} },
        };
        unsigned geometry;
        if (this->combo == 2)
        {
            if (limb != (zora ? PLAYER_LIMB_R_SHIN : PLAYER_LIMB_WAIST)) return;
            geometry = zora ? 1 : 2;
        }
        else if (zora)
        {
            return;
        }
        else
        {
            if (limb != (this->combo ? PLAYER_LIMB_R_HAND : PLAYER_LIMB_L_HAND)) return;
            geometry = 0;
        }
        sweepMelee(this, play, p, ends[geometry], ends[geometry] + 3);
        return;
    }
}

static void drawZoraBarrier(FormCombatActor* combat, PlayState* play, u8* object, u32 oldSegment, int swimming)
{
    if (!combat->barrierAlpha)
        return;
    FormZoraSwimState* state = combat->swimState;
    if (!swimming && state && (state->phase == FORM_SWIM_FAST || state->phase == FORM_SWIM_AIR ||
        (state->phase == FORM_SWIM_START && state->frame >= 13.f)))
        return;
    int alpha = combat->barrierAlpha;
    Vtx* vertices = (Vtx*)(object + 0x11210);
    const u8* vertexAlpha = object + 0x11710;
    for (int i = 0; i < 80; ++i)
        vertices[i].v.cn[3] = (vertexAlpha[i] * alpha) >> 8;

    OPEN_DISPS(play->state.gfxCtx);
    gSPSegment(POLY_XLU_DISP++, 6, object);
    AnimatedMat_DrawXlu(play, (AnimatedMaterial*)(object + 0x12a80));
    Matrix_Push();
    Matrix_RotateXS(swimming ? -0x8000 : -0x4000, MTXMODE_APPLY);
    Matrix_Translate(0.f, 0.f, swimming ? -4000.f : -1800.f, MTXMODE_APPLY);
    f32 scale = alpha * (10.f / 51.f);
    Matrix_Scale(scale, scale, scale, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx);
    gSPDisplayList(POLY_XLU_DISP++, 0x06011760);
    gSPSegment(POLY_XLU_DISP++, 6, oldSegment);
    Matrix_Pop();
    CLOSE_DISPS();
}

static void drawGoronRoll(FormCombatActor* combat, PlayState* play, Player* p, const FormGoronRollState* roll)
{
    Actor* actor = &p->actor;
    f32 vertical = 1.f + roll->squash;
    f32 horizontal = 1.f - 0.5f * roll->squash;
    actor->focus.pos = actor->world.pos;
    actor->focus.pos.y += 24.f;
    for (unsigned i = 0; i < PLAYER_BODYPART_MAX; ++i)
        p->bodyPartsPos[i] = actor->world.pos;
    p->bodyPartsPos[PLAYER_BODYPART_HEAD].y += 24.f;
    p->bodyPartsPos[PLAYER_BODYPART_WAIST].y += 60.f;
    actor->shape.feetPos[0] = actor->shape.feetPos[1] = actor->world.pos;

    OPEN_DISPS(play->state.gfxCtx);
    Matrix_Push();
    Matrix_Translate(actor->world.pos.x, actor->world.pos.y + 1200.f * actor->scale.y * vertical,
                     actor->world.pos.z, MTXMODE_NEW);
    if (roll->driftAngle)
    {
        Matrix_RotateYS(roll->driftYaw, MTXMODE_APPLY);
        Matrix_RotateXS(roll->driftAngle, MTXMODE_APPLY);
        Matrix_RotateYS(-roll->driftYaw, MTXMODE_APPLY);
    }
    Matrix_RotateYS(actor->shape.rot.y, MTXMODE_APPLY);
    Matrix_RotateZS(actor->shape.rot.z, MTXMODE_APPLY);
    Matrix_Scale(actor->scale.x * horizontal * 1.15f, actor->scale.y * vertical * 1.15f,
                 actor->scale.z * MAX(horizontal, vertical) * 1.15f, MTXMODE_APPLY);
    Matrix_RotateXS(roll->angle, MTXMODE_APPLY);
    Scene_SetRenderModeXlu(play, 0, 1);
    gDPSetEnvColor(POLY_OPA_DISP++, 255, 255, 255, 255);
    MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
    gSPDisplayList(POLY_OPA_DISP++, 0x0600bdd8);
    if (roll->spikes)
    {
        f32 scale = MIN(1.f, roll->spikes * 0.5f);
        Matrix_Scale(scale, scale, scale, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
        gSPDisplayList(POLY_OPA_DISP++, 0x0600c540);
    }
    if (roll->spikeCharge && roll->spikes < 3)
    {
        f32 scale = roll->spikes ? 0.65f : MIN(1.f, roll->spikeCharge * 0.02f);
        u8 alpha = roll->spikes ? 255 - roll->spikes * 85 : 200.f * scale;
        Gfx_SetupDL25_Xlu(play->state.gfxCtx);
        Matrix_Scale(1.f, scale, scale, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx);
        AnimatedMat_DrawXlu(play, SEGMENTED_TO_VIRTUAL(0x06013138));
        gDPSetEnvColor(POLY_XLU_DISP++, 155, 0, 0, alpha);
        gSPDisplayList(POLY_XLU_DISP++, 0x060127b0);
        AnimatedMat_DrawXlu(play, SEGMENTED_TO_VIRTUAL(0x06014684));
        gSPDisplayList(POLY_XLU_DISP++, 0x060134d0);
    }
    Matrix_Pop();
    CLOSE_DISPS();
}

static void goronRollSurface(FormStrike* this, PlayState* play, Player* p)
{
    if (!this->base.roll || !(p->actor.bgCheckFlags & BGCHECKFLAG_GROUND) || p->actor.depthInWater > 0.f ||
        this->base.action == FORM_ACTION_GORON_POUND)
        return;
    f32 travel = p->actor.velocity.z * Math_CosS(p->yaw) + p->actor.velocity.x * Math_SinS(p->yaw);
    int slip = ABS((s32)(travel * 800.f) - this->base.roll->velocity);
    if (slip <= 0x7d0)
        return;
    if (slip > 0x1770)
        comboEnemySfxFlagged(&p->actor, 0x9ad - SFX_FLAG);
    static Color_RGBA8 white = { 255, 255, 255, 255 };
    Vec3f accel = { 0.f, 0.04f, 0.f };
    unsigned count = MIN(4, 1 + (slip >> 12));
    for (unsigned i = 0; i < count; ++i)
    {
        Vec3f pos = p->actor.world.pos;
        Vec3f velocity = { Rand_CenteredFloat(3.f), 0.f, Rand_CenteredFloat(3.f) };
        pos.x += Rand_CenteredFloat(40.f);
        pos.y += Rand_CenteredFloat(10.f);
        pos.z += Rand_CenteredFloat(40.f);
        EffectSsDust_Spawn(play, 0, &pos, &velocity, &accel, &white, &white,
                          (slip >> 7) + 160, 20, 42, 0);
    }
    comboEnemySfxFlagged(&p->actor, ((p->floorSfxOffset & 15) == 14 ? 0x9ae : 0x8c1) - SFX_FLAG);
}

static void goronWaterEntry(PlayState* play, Player* p)
{
    f32 speed = fabsf(p->actor.velocity.y);
    Vec3f surface = p->bodyPartsPos[PLAYER_BODYPART_WAIST];
    WaterBox* box;
    surface.y += 20.f;
    if (speed <= 2.f || !WaterBox_GetSurface1(play, &play->colCtx, surface.x, surface.z, &surface.y, &box))
        return;
    f32 feet = surface.y - p->bodyPartsPos[PLAYER_BODYPART_L_FOOT].y;
    if (feet > -2.f && feet < 100.f) {
        EffectSsGSplash_Spawn(play, &surface, NULL, NULL, speed <= 10.f ? 0 : 1, 500);
        Actor_PlaySfx(&p->actor, NA_SE_EV_DIVE_INTO_WATER);
        if (p->fallDistance > 800)
            OotForm_PlayVoice(p, 0x6804);
    }
}

static void waterFill(FormStrike* this, PlayState* play, u8 alpha)
{
    play->envCtx.fillScreen = 1;
    memset(play->envCtx.screenFillColor, 0, 3);
    play->envCtx.screenFillColor[3] = this->waterFadeAlpha = alpha;
    this->waterFadeOwned = 1;
}

static void returnFromWater(FormStrike* this, PlayState* play, Player* p)
{
    RoomContext* rooms = &play->roomCtx;
    OotFormWaterReturn shore = gOotFormWaterReturn;
    OotRespawnData* down = &gSaveContext.respawn[RESPAWN_MODE_DOWN];
    if (shore.room < 0 && down->entrance == gSave.entrance && down->roomIndex < play->numRooms) {
        shore.pos = down->pos;
        shore.yaw = down->yaw;
        shore.room = down->roomIndex;
    }
    if (shore.room >= 0 && shore.room < play->numRooms) {
        if (rooms->status)
            return;
        if (rooms->prevRoom.num >= 0)
            ((void (*)(PlayState*, RoomContext*))0x80080c98)(play, rooms);
        if (rooms->curRoom.num != shore.room) {
            Room_StartRoomTransition(play, rooms, shore.room);
            return;
        }
        Vec3f probe = shore.pos;
        probe.y += 5.f;
        CollisionPoly* floor;
        s32 bgId;
        f32 floorY = BgCheck_EntityRaycastDown4(&play->colCtx, &floor, &bgId, &p->actor, &probe);
        WaterBox* box;
        f32 surface = shore.pos.y;
        if (floor && bgId == BGCHECK_SCENE && fabsf(floorY - shore.pos.y) <= 5.f &&
            (!WaterBox_GetSurface1(play, &play->colCtx, shore.pos.x, shore.pos.z, &surface, &box) ||
             surface - floorY <= ((f32*)p->ageProperties)[0x2c / sizeof(f32)])) {
            shore.pos.y = floorY;
            Actor* a = &p->actor;
            ((void (*)(PlayState*, Player*))OverlayAddr(0x80830380))(play, p);
            Player_SetupActionOoT(play, p, Player_GetIdleActionOoT(), 0);
            ((void (*)(PlayState*, SkelAnime*, LinkAnimationHeader*))0x8008c178)(
                play, &p->skelAnime, Player_GetIdleAnimOoT(p));
            a->world.pos = a->prevPos = shore.pos;
            p->yaw = a->world.rot.y = a->shape.rot.y = shore.yaw;
            a->velocity = (Vec3f){0};
            a->speed = p->speedXZ = 0.f;
            p->fallDistance = 0;
            p->fallStartHeight = shore.pos.y;
            a->bgCheckFlags = 0;
            a->depthInWater = BGCHECK_Y_MIN;
            p->stateFlags1 &= ~(PLAYER_ACTOR_STATE_WATER | PLAYER_STATE1_18 | PLAYER_STATE1_19);
            p->stateFlags2 &= ~PLAYER_STATE2_10;
            this->base.waterPose = NULL;
            gOotFormRemainingHops = 5;
            ((void (*)(Camera*, Player*))0x80047c38)(play->cameraPtrs[CAM_ID_MAIN], p);
            this->waterReturnFrames = 1;
            return;
        }
    }
    resetWaterFade(this, play);
    ((void (*)(PlayState*))0x8009d9b8)(play);
    if (this->form == ITEM_OOT_FORM_GORON)
        play->transitionType = TRANS_TYPE_FADE_BLACK_FAST;
}

static void waterFailure(FormStrike* this, PlayState* play, Player* p)
{
    if (p->invincibilityTimer < 20)
        p->invincibilityTimer = 20;
    if (this->waterReturnFrames && this->base.action == FORM_ACTION_WATER_FAIL) {
        int frame = this->waterReturnFrames++;
        int fade = this->form == ITEM_OOT_FORM_GORON ? 255 * frame * R_UPDATE_RATE / 20 : (frame - 5) * 20;
        if (fade >= 255) {
            finish(this, play, p);
            this->waterReturnFrames = 0;
            p->invincibilityTimer = -40;
        } else if (fade > 0) {
            waterFill(this, play, 255 - fade);
        }
        return;
    }
    int entering = this->base.action != FORM_ACTION_WATER_FAIL;
    if (entering)
    {
        resetFormMagic(this, play);
        Form_ResetGoronMagic(&this->base, play);
        finish(this, play, p);
        this->base.action = FORM_ACTION_WATER_FAIL;
        this->base.waterPose = this->form == ITEM_OOT_FORM_GORON ? NULL : &gPlayerAnim_form_deku_landing;
        this->base.waterFrame = 0;
        this->waterFailFrames = this->waterReturnFrames = 0;
        gOotFormWaterHopActive = 0;
        if (this->form == ITEM_OOT_FORM_GORON) {
            u8 pendingMovement = p->skelAnime.moveFlags & 8;
            goronWaterEntry(play, p);
            Player_SetupActionOoT(play, p, Player_GetIdleActionOoT(), 0);
            LinkAnimation_Change(play, &p->skelAnime, (void*)&gPlayerAnim_form_goron_drown,
                                 1.f, 0.f, 84.f, ANIMMODE_ONCE, -6.f);
            p->skelAnime.moveFlags = pendingMovement ? 0x10 : 0;
            p->stateFlags1 &= ~(PLAYER_ACTOR_STATE_WATER | PLAYER_STATE1_18 | PLAYER_STATE1_19);
            p->stateFlags2 &= ~PLAYER_STATE2_10;
            Form_GuardReset(&this->base);
            this->base.guardBlocked = 1;
        }
        if (this->form == ITEM_OOT_FORM_DEKU) {
            Form_GuardReset(&this->base);
            this->base.guardBlocked = 1;
            Vec3f surface = p->actor.world.pos;
            surface.y += p->actor.depthInWater;
            EffectSsGSplash_Spawn(play, &surface, NULL, NULL, 1, 500);
            Actor_PlaySfx(&p->actor, NA_SE_EV_DIVE_INTO_WATER);
            comboEnemySfxActor(&p->actor, 0x484d);
            waterFill(this, play, 0);
        }
    }
    ++this->waterFailFrames;
    if (this->form == ITEM_OOT_FORM_GORON) {
        p->speedXZ = p->actor.speed = 0.f;
        p->actor.velocity.y = -1.f;
        p->actor.gravity = 0.f;
        if (this->waterFailFrames == 10)
            PlaySound(NA_SE_OC_ABYSS);
        if (this->waterFailFrames < 10)
            return;
        int alpha = (this->waterFailFrames - 10) * R_UPDATE_RATE * 255 / 20;
        waterFill(this, play, MIN(alpha, 255));
        if (alpha >= 255)
            returnFromWater(this, play, p);
        return;
    }
    this->base.waterFrame = MIN(this->base.waterPose->frameCount - 1.f,
        (this->waterFailFrames - 1) * R_UPDATE_RATE * 0.5f);
    int fadeFrame = this->waterFailFrames - 1;
    waterFill(this, play, MIN(255, fadeFrame * 20));
    if (fadeFrame >= 14)
        returnFromWater(this, play, p);
}

static void waterHop(Actor* actor, PlayState* play, Player* p, u8* hops)
{
    FormStrike* this = (FormStrike*)actor;
    Actor* link = &p->actor;
    if (OotForm_IsClimbing(p)) {
        this->base.waterPose = NULL;
        gOotFormWaterHopActive = 0;
        return;
    }
    if (this->base.action == FORM_ACTION_DEKU_SPIN &&
        (!(link->bgCheckFlags & BGCHECKFLAG_GROUND) ||
         (p->stateFlags1 & (PLAYER_STATE1_18 | PLAYER_ACTOR_STATE_CLIMB | PLAYER_ACTOR_STATE_CLIMB2)))) {
        finish(this, play, p);
        link->shape.rot.y = p->yaw;
    }
    if (p->actor.parent || p->csAction || play->pauseCtx.state || play->msgCtx.msgMode ||
        (p->stateFlags1 & (PLAYER_STATE1_DEAD | PLAYER_STATE1_TALKING | PLAYER_ACTOR_STATE_CLIMB | PLAYER_ACTOR_STATE_CLIMB2)))
        return;
    if (this->form == ITEM_OOT_FORM_DEKU && this->base.action != FORM_ACTION_WATER_FAIL) {
        Form_DekuUpdateAirPose(&this->base, p);
        if (this->base.action == FORM_ACTION_DEKU_HOP_SPIN &&
            ((link->bgCheckFlags & BGCHECKFLAG_GROUND) ||
             this->base.waterPose == &gPlayerAnim_form_deku_landing)) {
            finish(this, play, p);
            link->shape.rot.y = p->yaw;
        }
    }
    if (this->base.action == FORM_ACTION_WATER_FAIL) {
        waterFailure(this, play, p);
        return;
    }
    if (this->form == ITEM_OOT_FORM_DEKU && link->depthInWater > 0.f &&
        !dekuWaterIsDeep(play, p)) {
        if (link->bgCheckFlags & BGCHECKFLAG_GROUND) {
            *hops = 5;
            gOotFormWaterHopActive = 0;
            this->base.waterPose = NULL;
        }
        return;
    }
    if (link->depthInWater > ((f32*)p->ageProperties)[0x2c / sizeof(f32)] &&
        (this->form == ITEM_OOT_FORM_GORON || !*hops)) {
        waterFailure(this, play, p);
        return;
    }
    if (this->form != ITEM_OOT_FORM_DEKU)
        return;
    if (link->depthInWater <= 0.f) {
        if (link->bgCheckFlags & BGCHECKFLAG_GROUND) {
            *hops = 5;
            gOotFormWaterHopActive = 0;
        }
        return;
    }
    if ((link->bgCheckFlags & BGCHECKFLAG_GROUND) && link->depthInWater <= 24.f)
    {
        *hops = 5;
        gOotFormWaterHopActive = 0;
        this->base.waterPose = NULL;
        return;
    }
    if (!*hops || link->velocity.y > 0.f)
        return;
    if ((this->base.action >= FORM_ACTION_BURROW && this->base.action <= FORM_ACTION_GLIDE) ||
        (this->base.action >= FORM_ACTION_GLIDE_STRUGGLE && this->base.action <= FORM_ACTION_GLIDE_EXPIRE))
        finish(this, play, p);
    unsigned index = 5 - *hops;
    gOotFormWaterHopActive = 1;
    f32 speed = OotForm_DekuJumpVelocity(p->speedXZ, *hops);
    int running = p->speedXZ > 4.f && ABS((s16)(p->yaw - link->shape.rot.y)) < 0x1000;
    void* pose = running ? (void*)0x04003148 : (void*)0x04002fe0;
    this->base.waterPose = running ? &gPlayerAnim_form_deku_run_jump : &gPlayerAnim_form_deku_jump;
    this->base.waterFrame = this->waterLanding = 0;
    if (index == 4) pose = (void*)this->base.waterPose;
    link->world.pos.y += link->depthInWater;
    link->depthInWater = 0.f;
    p->stateFlags1 &= ~PLAYER_ACTOR_STATE_WATER;
    link->bgCheckFlags &= ~(BGCHECKFLAG_WATER | BGCHECKFLAG_WATER_TOUCH | BGCHECKFLAG_GROUND | BGCHECKFLAG_GROUND_TOUCH);
    ((void (*)(Player*, void*, f32, PlayState*, u16))OverlayAddr(0x80836a40))(p, pose, speed, play, 0x6814);
    link->velocity.y = speed;
    p->fallStartHeight = link->world.pos.y;
    EffectSsGSplash_Spawn(play, &link->world.pos, NULL, NULL, 1, speed * 50.f);
    comboEnemySfxActor(link, 0x9b0 + index);
    if (!--*hops) {
        finish(this, play, p);
        p->av2.actionVar2 = 1;
        beginDekuSpin(this, play, p, 1);
    }
}

static int waterOwnsAction(FormCombatActor* combat, PlayState* play, Player* p)
{
    if (p->actor.parent || p->csAction || play->pauseCtx.state || play->msgCtx.msgMode || OotForm_IsClimbing(p) ||
        (p->stateFlags1 & (PLAYER_STATE1_DEAD | PLAYER_STATE1_TALKING | PLAYER_ACTOR_STATE_CLIMB | PLAYER_ACTOR_STATE_CLIMB2)))
        return 0;
    u8 form = OotPlayerForm();
    if (form == ITEM_OOT_FORM_ZORA)
        return Form_ZoraShoreContact(combat, play, p) || combat->action == FORM_ACTION_ZORA_JUMPKICK ||
            combat->action == FORM_ACTION_ZORA_JUMPKICK_LAND ||
            (gOotFormZoraSink && p->actionFunc == OverlayAddr(0x808421c8));
    f32 threshold = ((f32*)p->ageProperties)[0x2c / sizeof(f32)];
    int failing = combat->action == FORM_ACTION_WATER_FAIL;
    if (form == ITEM_OOT_FORM_GORON && (failing || p->actor.depthInWater > threshold)) {
        if (p->invincibilityTimer < 20)
            p->invincibilityTimer = 20;
        p->state3 |= PLAYER_STATE3_2;
        return 1;
    }
    if (form == ITEM_OOT_FORM_DEKU &&
        (failing || (p->actor.depthInWater > threshold && dekuWaterIsDeep(play, p)))) {
        if (!failing && gOotFormRemainingHops) {
            waterHop(&combat->actor, play, p, &gOotFormRemainingHops);
        } else {
            if (p->invincibilityTimer < 20)
                p->invincibilityTimer = 20;
            if (failing)
                p->state3 |= PLAYER_STATE3_2;
        }
        return 1;
    }
    return 0;
}

#if defined(DEBUG) && OOTMM_FLOWER_PLACER

static u8 sFlowerPlacerLastType;
static Vec3f sFlowerPlacerLastPos;
static s16 sFlowerPlacerLastScene;
static s8 sFlowerPlacerLastRoom;

static void FlowerPlacer_Track(PlayState* play)
{
    for (Actor* actor = play->actorCtx.actors[ACTORCAT_BG].first; actor; actor = actor->next) {
        if (actor->id == ACTOR_OOT_DEKU_FLOWER && actor->update && (actor->params & 0x800)) {
            sFlowerPlacerLastType = (actor->params & 0x100) ? 2 : 1;
            sFlowerPlacerLastPos = actor->world.pos;
            sFlowerPlacerLastScene = play->sceneId;
            sFlowerPlacerLastRoom = actor->room;
            break;
        }
    }
}

static const Gfx kFlowerPlacerFontLoad[] = {
    gsDPLoadTextureTile_4b(0x09000000, G_IM_FMT_IA, 8, 12,
        0, 0, 7, 11, 0, G_TX_WRAP, G_TX_WRAP, G_TX_NOMASK,
        G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD),
    gsDPTileSync(),
    gsSPEndDisplayList(),
};

static void FlowerPlacer_Char(Gfx** gfx, int x, int y, char c)
{
    if (c < ' ' || c > '~')
        return;
    gSPSegment((*gfx)++, 9, (u8*)g.customKeep + CUSTOM_KEEP_FONT + (c - ' ') * 0x30);
    gSPDisplayList((*gfx)++, kFlowerPlacerFontLoad);
    gSPTextureRectangle((*gfx)++, x * 4, y * 4, (x + 8) * 4, (y + 12) * 4,
        G_TX_RENDERTILE, 0, 0, 1 << 10, 1 << 10);
}

static int FlowerPlacer_Text(Gfx** gfx, int x, int y, const char* str)
{
    while (*str)
    {
        FlowerPlacer_Char(gfx, x, y, *str++);
        x += 7;
    }
    return x;
}

static int FlowerPlacer_Number(Gfx** gfx, int x, int y, s32 value)
{
    char digits[12];
    int count = 0;
    u32 magnitude = value < 0 ? -(u32)value : (u32)value;
    do {
        digits[count++] = '0' + magnitude % 10;
        magnitude /= 10;
    } while (magnitude);
    if (value < 0)
        digits[count++] = '-';
    while (count)
    {
        FlowerPlacer_Char(gfx, x, y, digits[--count]);
        x += 7;
    }
    return x;
}

static void FlowerPlacer_Draw(PlayState* play)
{
    if (!g.customKeep || play->pauseCtx.state ||
        play->transitionTrigger || play->roomCtx.curRoom.num < 0)
        return;
    Player* player = GET_PLAYER(play);
    if (!player)
        return;
    /* Called by Debug_Update after normal gameplay HUD rendering. */
    GraphicsContext* ctx = play->state.gfxCtx;
    if ((u8*)ctx->polyOpa.end - (u8*)ctx->polyOpa.append < 0x3800)
        return;

    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCycleType(POLY_OPA_DISP++, G_CYC_1CYCLE);
    gDPSetRenderMode(POLY_OPA_DISP++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 0, 0, 0, 175);
    gDPFillRectangle(POLY_OPA_DISP++, 3, 178, 316, 238);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, 255);
    gDPSetEnvColor(POLY_OPA_DISP++, 0, 0, 0, 0);

    Gfx* gfx = POLY_OPA_DISP;
    int x = FlowerPlacer_Text(&gfx, 8, 184, "FLOWER SCENE ");
    x = FlowerPlacer_Number(&gfx, x, 184, play->sceneId);
    x = FlowerPlacer_Text(&gfx, x, 184, " ROOM ");
    FlowerPlacer_Number(&gfx, x, 184, play->roomCtx.curRoom.num);

    x = FlowerPlacer_Text(&gfx, 8, 196, "HERE X ");
    x = FlowerPlacer_Number(&gfx, x, 196, player->actor.world.pos.x);
    x = FlowerPlacer_Text(&gfx, x, 196, " Y ");
    x = FlowerPlacer_Number(&gfx, x, 196, player->actor.world.pos.y);
    x = FlowerPlacer_Text(&gfx, x, 196, " Z ");
    FlowerPlacer_Number(&gfx, x, 196, player->actor.world.pos.z);

    if (sFlowerPlacerLastType) {
        x = FlowerPlacer_Text(&gfx, 8, 208, sFlowerPlacerLastType == 2 ? "GOLD X " : "PINK X ");
        x = FlowerPlacer_Number(&gfx, x, 208, sFlowerPlacerLastPos.x);
        x = FlowerPlacer_Text(&gfx, x, 208, " Y ");
        x = FlowerPlacer_Number(&gfx, x, 208, sFlowerPlacerLastPos.y);
        x = FlowerPlacer_Text(&gfx, x, 208, " Z ");
        FlowerPlacer_Number(&gfx, x, 208, sFlowerPlacerLastPos.z);
        x = FlowerPlacer_Text(&gfx, 8, 220, "LAST SCENE ");
        x = FlowerPlacer_Number(&gfx, x, 220, sFlowerPlacerLastScene);
        x = FlowerPlacer_Text(&gfx, x, 220, " ROOM ");
        FlowerPlacer_Number(&gfx, x, 220, sFlowerPlacerLastRoom);
    } else {
        FlowerPlacer_Text(&gfx, 8, 208, "NO FLOWER PLACED YET");
        FlowerPlacer_Text(&gfx, 8, 220, "CHEATS > SPAWN ENEMY: PINK/GOLD");
    }
    POLY_OPA_DISP = gfx;
    /* Debug_Update will end and display this list above the game HUD. */
    CLOSE_DISPS();
}
#endif

static void Strike_Init(FormStrike* this, PlayState* play)
{
    this->base.actor.room = -1;
    Form_GroundEffectsInit();
    gFormDrawHud = Form_DrawHud;
#if defined(DEBUG) && OOTMM_FLOWER_PLACER
    gFlowerPlacerDebugDraw = FlowerPlacer_Draw;
#endif
    gFormGetItemCamera = Form_GetItemCamera;
    gFormUpdateBodyBurn = Form_UpdateBodyBurn;
    gFormUpdateHud = Form_UpdateHud;
    this->base.input = combatInput;
    this->base.afterPlayerUpdate = afterPlayerUpdate;
    this->base.cameraMode = formMovementCameraMode;
    this->base.aimLimb = combatLimb;
    this->base.afterPoundMove = afterPoundMove;
    this->base.skipBodyCollision = skipBodyCollision;
    this->base.drawAttack = drawAttack;
    this->base.waterHop = waterHop;
    this->base.waterOwnsAction = waterOwnsAction;
    this->base.playerAction = Form_RunPlayerAction;
    this->base.waterEffects = Form_ZoraWaterEffects;
    this->base.instrumentPose = Form_InstrumentPose;
    this->base.drawAppendage = Form_DrawAppendage;
    this->base.applyBoots = Form_ApplyBoots;
    this->base.selectPose = Form_SelectPose;
    this->base.drawBarrier = drawZoraBarrier;
    this->base.drawGoronRoll = drawGoronRoll;
    this->base.updateGoronRoll = Form_UpdateGoronRoll;
    this->base.afterDeityUpdate = afterDeityUpdate;
    this->base.drawGuard = Form_GuardDraw;
    this->base.updateZoraSwim = Form_UpdateZoraSwim;
    this->base.afterZoraSwim = Form_AfterZoraSwim;
    for (int i = 0; i < 2; ++i) {
        Collider_InitQuad(play, &this->blade[i]);
        Collider_SetQuad(play, &this->blade[i], &this->base.actor, &sBlade);
    }
    this->form = OotPlayerForm();
    Collider_InitCylinder(play, &this->attack);
    Collider_SetCylinder(play, &this->attack, &this->base.actor, &sHitbox);
    Collider_InitCylinder(play, &this->barrier);
    Collider_SetCylinder(play, &this->barrier, &this->base.actor, &sBarrierHitbox);
}

static void Strike_Update(FormStrike* this, PlayState* play)
{
    this->base.actor.world.pos = GET_PLAYER(play)->actor.world.pos;
#if defined(DEBUG) && OOTMM_FLOWER_PLACER
    FlowerPlacer_Track(play);
#endif
    if (OotPlayerForm() == ITEM_NONE) {
        if (this->form != ITEM_NONE) {
            resetFormMagic(this, play);
            Form_ResetGoronMagic(&this->base, play);
            finish(this, play, GET_PLAYER(play));
            Form_GuardReset(&this->base);
            Form_UpdateHud(play, -1);
            this->form = ITEM_NONE;
        }
        return;
    }
    flowerFragmentUpdate(this, GET_PLAYER(play));
    Form_GroundEffectsUpdate(&this->base, play, GET_PLAYER(play));
    Form_ZoraEffectsUpdate(play, GET_PLAYER(play), &this->base);
    if (this->form == ITEM_OOT_FORM_GORON && OotForm_GoronRolling())
        goronRollSurface(this, play, GET_PLAYER(play));
}

static void Strike_Destroy(FormStrike* this, PlayState* play)
{
    if (gOotMovementCamera && gOotMovementCamera == GET_ACTIVE_CAM(play))
        gOotMovementCamera->animState = 0;
    gOotMovementCamera = NULL;
    gOotMovementCameraData = NULL;
    gOotMovementEye = NULL;
    gOotTravelAngle = NULL;
    gOotFormAimCamera = NULL;
    gFormAimCameraPrepare = NULL;
    if (gFormAttackDistortion && play->cameraPtrs[play->activeCamId])
        clearGoronDistortion(play->cameraPtrs[play->activeCamId]);
    gFormAttackDistortion = NULL;
    resetWaterFade(this, play);
    resetFormMagic(this, play);
    Form_ResetGoronMagic(&this->base, play);
    cancelBubble(this);
    Form_GroundEffectsDestroy(play);
    Form_ZoraEffectsDestroy(play);
    Form_GuardDestroy(&this->base, play);
    Form_UpdateHud(play, -1);
    gFormDrawHud = NULL;
#if defined(DEBUG) && OOTMM_FLOWER_PLACER
    gFlowerPlacerDebugDraw = NULL;
#endif
    gFormGetItemCamera = NULL;
    gFormUpdateBodyBurn = NULL;
    gFormUpdateHud = NULL;
    for (int i = 0; i < 2; ++i) Collider_DestroyQuad(play, &this->blade[i]);
    Collider_DestroyCylinder(play, &this->attack);
    Collider_DestroyCylinder(play, &this->barrier);
}

static void Strike_Draw(FormStrike* this, PlayState* play)
{
    if (OotPlayerForm() == ITEM_NONE)
        return;
    flowerFragmentDraw(this, play);
    Form_GroundEffectsDraw(play);
}

ActorProfile FormStrike_Profile = {
    ACTOR_OOT_FORM_STRIKE, ACTORCAT_ITEMACTION, ACTOR_FLAG_UPDATE_CULLING_DISABLED | ACTOR_FLAG_DRAW_CULLING_DISABLED, OBJECT_GAMEPLAY_KEEP,
    sizeof(FormStrike), (ActorFunc)Strike_Init, (ActorFunc)Strike_Destroy, (ActorFunc)Strike_Update, (ActorFunc)Strike_Draw
};
OVL_INFO_ACTOR(ACTOR_OOT_FORM_STRIKE, FormStrike_Profile);
