#include <combo/oot/form_combat.h>
#include <combo/common/animation.h>
#include <combo/player.h>
#include <combo/oot/player_action.h>
#include <combo/oot/regs.h>

int Form_RunGoronPunch(FormCombatActor* combat, PlayState* play, Player* player);
int Form_RunGoronRoll(FormCombatActor* combat, PlayState* play, Player* player);
int Form_RunDekuSpin(FormCombatActor*, PlayState*, Player*);
void Form_AfterDekuHopSpin(FormCombatActor*, Player*);
int Form_RunDekuFlower(FormCombatActor* combat, PlayState* play, Player* player);

void Form_ApplyBoots(PlayState* play, Player* player, const s16 boots[2][18])
{
    u8 item = OotPlayerForm();
    int submerged = (player->stateFlags1 & PLAYER_ACTOR_STATE_WATER) &&
        (item == ITEM_OOT_FORM_GORON || gOotFormZoraSink);
    const s16* regs = boots[submerged];
    REG(19) = regs[0];
    REG(27) = item == ITEM_OOT_FORM_FIERCE_DEITY ? 1200 : 2000;
    REG(30) = regs[1];
    REG(32) = regs[2];
    REG(34) = regs[3];
    REG(35) = regs[4];
    REG(36) = regs[5];
    REG(37) = regs[6];
    REG(38) = regs[7];
    REG(39) = regs[8];
    R_DECELERATE_RATE = regs[9];
    R_RUN_SPEED_LIMIT = play->roomCtx.curRoom.behaviorType1 == 2 ? 500 : regs[10];
    REG(48) = item == ITEM_OOT_FORM_GORON ? 200 : 370;
    REG(68) = OotForm_GoronSpikes() ? -100 : regs[11];
    REG(69) = regs[12];
    IREG(66) = regs[13];
    IREG(67) = regs[14];
    IREG(68) = regs[15];
    IREG(69) = regs[16];
    MREG(95) = regs[17];
}

static void queuePose(PlayState* play, const ComboImportedPlayerAnimationHeader* animation, unsigned frame, Vec3s* joints)
{
    typedef void (*QueueFrame)(PlayState*, const ComboImportedPlayerAnimationHeader*, s32, s32, Vec3s*);
    const ComboImportedPlayerAnimationHeader* header = animation;
    if ((u32)header < 0x80000000)
        header = SEGMENTED_TO_VIRTUAL(header);
    unsigned length = header->frameCount;
    if (length)
        ((QueueFrame)0x8008b4c4)(play, animation, frame % length, 22, joints);
}

void Form_UpdateBodyBurn(PlayState* play, Player* player)
{
    if ((player->stateFlags1 & PLAYER_STATE1_DEAD) &&
        player->skelAnime.curFrame >= player->skelAnime.endFrame &&
        !play->transitionTrigger) {
        return;
    }
    if (!(player->stateFlags1 & PLAYER_STATE1_DEAD) &&
        (player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) && !player->csAction &&
        !play->transitionTrigger && !Player_InCsMode(play)) {
        if (player->cylinder.base.ocFlags1 & OC1_HIT)
            player->actor.world.pos = player->actor.prevPos;
        Player_SetupActionOoT(play, player, OverlayAddr(0x8084f88c), 0);
        player->stateFlags1 |= PLAYER_STATE1_DEAD | PLAYER_STATE1_29 | PLAYER_STATE1_31;
        player->av1.actionVar1 = 1;
        player->av2.actionVar2 = 0;
        player->speedXZ = player->actor.speed = 0.f;
        LinkAnimation_Change(play, &player->skelAnime, (void*)0x04002878,
                             1.f, 0.f, 84.f, ANIMMODE_ONCE, -6.f);
    }
    int burning = 0;
    for (unsigned i = 0; i < ARRAY_COUNT(player->flameTimers); ++i) {
        unsigned timer = player->flameTimers[i];
        if (timer) {
            f32 intensity = CLAMP(((int)timer - 25) * 0.02f, 0.f, 1.f);
            EffectSsFireTail_SpawnFlameOnPlayer(play, MIN(timer, 20) * 0.01f, i, intensity);
            burning = 1;
        }
    }
    if (burning) {
        Player_PlaySfx(player, NA_SE_EV_TORCH - SFX_FLAG);
        if ((play->gameplayFrames & 3) == 0)
            ((s32 (*)(PlayState*, s32))OverlayAddr(0x80850fa0))(play, -1);
    } else {
        player->isBurning = 0;
    }
}

void Form_GetItemCamera(Camera* camera, f32* playerHeight)
{
    static const struct {
        s8 height, yOffset, distance, pitch, forward, fov;
    } presets[] = {
        { 36, -15, 90, -8,  0, 60 },  
        { 80,  20, 45, 55, 12, 55 },  
        { 68,  10, 70, 30,  4, 42 },  
        {124, -30, 35, 40,  6, 80 },  
    };
    u8 item = OotPlayerForm();
    if (camera->data2 != 9 || item < ITEM_OOT_FORM_DEKU || item > ITEM_OOT_FORM_FIERCE_DEITY ||
        camera->focalActor != &GET_PLAYER(camera->play)->actor)
        return;

    unsigned i = item - ITEM_OOT_FORM_DEKU;
    *playerHeight = presets[i].height + ((((Player*)camera->focalActor)->stateFlags1 & PLAYER_STATE1_23) ? 32.f : 0.f);
    f32 unit = (*playerHeight + 68.f) * 0.005f;
    struct {
        f32 yOffset, distance, pitch, yaw, forward, lerp, fov;
        s16 interface, timer;
    }* view = (void*)camera->unk_000;
    view->yOffset = presets[i].yOffset * unit;
    view->distance = presets[i].distance * unit;
    view->pitch = presets[i].pitch;
    view->yaw = 0.f;
    view->forward = presets[i].forward;
    view->lerp = 0.25f;
    view->fov = presets[i].fov;
    view->interface = (view->interface & 0xff00) | 2;
    view->timer = 6;
}

const ComboImportedPlayerAnimationHeader* Form_SelectPose(FormCombatActor* combat, PlayState* play, Player* player, FormPoseState* state)
{
    u8 item = OotPlayerForm();
    FormGoronRollState* roll = state->goronRoll;
    const ComboImportedPlayerAnimationHeader* anim = NULL;
    unsigned frame;

    if ((u32)player->skelAnime.animation == 0x04002780 || (u32)player->skelAnime.animation == 0x04002788)
    {
        if (item == ITEM_OOT_FORM_DEKU)
        {
            static const ComboImportedPlayerAnimationHeader poses[2] = {
                { 22, 0x86, 0x08075420 }, { 22, 0x86, 0x08075fb0 },
            };
            anim = &poses[(u32)player->skelAnime.animation == 0x04002788];
            queuePose(play, anim, (unsigned)player->skelAnime.curFrame, state->joints);
            return anim;
        }
        return NULL;
    }
    if (item == ITEM_OOT_FORM_ZORA && combat->afterZoraSwim)
        combat->afterZoraSwim(combat, play, player, state->zoraSwim);
    if (item == ITEM_OOT_FORM_DEKU &&
        ((combat->action >= FORM_ACTION_BURROW && combat->action <= FORM_ACTION_GLIDE) ||
         (combat->action >= FORM_ACTION_GLIDE_STRUGGLE && combat->action <= FORM_ACTION_GLIDE_EXPIRE)))
        return NULL;
    if ((item == ITEM_OOT_FORM_DEKU || item == ITEM_OOT_FORM_GORON) &&
        !player->csAction && !play->transitionTrigger && combat->waterHop)
        combat->waterHop(&combat->actor, play, player, &gOotFormRemainingHops);
    switch (OotForm_CombatAction(play))
    {
    case FORM_ACTION_DEKU_HOP_SPIN:
    case FORM_ACTION_DEKU_SPIN: return NULL;
    case FORM_ACTION_BUBBLE: anim = &gPlayerAnim_pn_tamahakidf; break;
    case FORM_ACTION_PUNCH_LEFT: anim = item == ITEM_OOT_FORM_GORON ? &gPlayerAnim_pg_punchA : &gPlayerAnim_pz_attackA; break;
    case FORM_ACTION_PUNCH_RIGHT: anim = item == ITEM_OOT_FORM_GORON ? &gPlayerAnim_pg_punchB : &gPlayerAnim_pz_attackB; break;
    case FORM_ACTION_FINISHER: anim = item == ITEM_OOT_FORM_GORON ? &gPlayerAnim_pg_punchC : &gPlayerAnim_pz_attackC; break;
    case FORM_ACTION_FIN_AIM: anim = &gPlayerAnim_pz_cutterwaitanim; break;
    case FORM_ACTION_FIN_CATCH: anim = &gPlayerAnim_pz_cuttercatch; break;
    case FORM_ACTION_FIN_THROW: anim = &gPlayerAnim_pz_cutterattack; break;
    case FORM_ACTION_GORON_POUND: anim = &gPlayerAnim_pg_maru_change; break;
    case FORM_ACTION_ZORA_BARRIER: break;
    case FORM_ACTION_DEITY_SLASH: anim = &gPlayerAnim_link_fighter_Lnormal_kiru; break;
    }
    if (anim != state->previous)
        *state->animationFrame = 0;
    frame = (*state->animationFrame)++;
    if (item == ITEM_OOT_FORM_GORON && roll->curlFrame && roll->curlFrame < 8)
    {
        anim = &gPlayerAnim_pg_maru_change;
        frame = roll->curlFrame - 1;
    }
    if (combat->waterPose && !anim)
    {
        anim = combat->waterPose;
        frame = combat->waterFrame;
    }
    if (combat->action == FORM_ACTION_WATER_FAIL)
    {
        roll->rolling = roll->curlFrame = roll->spikes = roll->spikeCharge = 0;
        anim = combat->waterPose;
        frame = combat->waterFrame;
    }
    if (combat->meleePose)
    {
        anim = combat->meleePose;
        frame = combat->meleeFrame;
    }
    if (anim)
    {
        static Vec3s dekuWaterStart[22];
        int dekuFailed = item == ITEM_OOT_FORM_DEKU && combat->action == FORM_ACTION_WATER_FAIL;
        if (dekuFailed && frame == 0)
            memcpy(dekuWaterStart, state->previous ? state->joints : player->skelAnime.jointTable, sizeof(dekuWaterStart));
        queuePose(play, anim, frame, state->joints);
        if (dekuFailed && frame < 8)
            AnimTaskQueue_AddInterp(play, 22, state->joints, dekuWaterStart, (7.f - frame) * 0.125f);
        if (combat->meleePose == anim &&
            ((combat->action >= FORM_ACTION_PUNCH_LEFT && combat->action <= FORM_ACTION_FINISHER) || combat->meleeRootMotion))
        {
            SkelAnime* motion = &combat->rootMotion;
            motion->jointTable = state->joints;
            motion->baseTransl = player->skelAnime.baseTransl;
            int goronRecovery = item == ITEM_OOT_FORM_GORON &&
                combat->action >= FORM_ACTION_PUNCH_LEFT && combat->action <= FORM_ACTION_FINISHER &&
                anim != &gPlayerAnim_pg_punchA && anim != &gPlayerAnim_pg_punchB && anim != &gPlayerAnim_pg_punchC;
            if ((anim != state->previous || !frame) && !goronRecovery)
                motion->moveFlags = 0x10;
            ((void (*)(PlayState*, Actor*, SkelAnime*, f32))0x8008b778)(play, &player->actor, motion, 1.f);
        }
    }
    return anim;
}

static void dekuStepUp(PlayState* play, Player* player, void* previousAction, f32 previousOffset)
{
    void* stepUp = OverlayAddr(0x80843728);
    Actor* actor = &player->actor;

    if (previousAction == player->actionFunc)
    {
        if (previousAction == stepUp && actor->shape.yOffset != previousOffset)
        {
            actor->shape.yOffset = previousOffset;
            Math_SmoothStepToF(&actor->shape.yOffset, 0.f, 0.1f, 400.f, 150.f);
        }
        return;
    }

    if (previousAction == stepUp)
    {
        actor->shape.yOffset = 0.f;
    }
    else if (player->actionFunc == stepUp && (player->stateFlags1 & PLAYER_STATE1_14))
    {
        CollisionPoly* floor;
        s32 bgId;
        actor->world.pos.y += 10.f;
        f32 floorY = BgCheck_EntityRaycastDown4(&play->colCtx, &floor, &bgId, actor, &actor->world.pos);
        if (actor->world.pos.y - floorY <= 20.f)
        {
            actor->world.pos.y = floorY;
            if (bgId != BGCHECK_SCENE)
                DynaPoly_SetPlayerOnTop(&play->colCtx, bgId);
        }
        actor->velocity.y = 0.f;
    }
}

static void dekuLedgePose(FormCombatActor* combat, PlayState* play, Player* player)
{
    SkelAnime* skel = &player->skelAnime;
    const ComboImportedPlayerAnimationHeader* animation;
    switch ((u32)skel->animation)
    {
    case 0x04002ff0: animation = &gPlayerAnim_form_ledge_hold; break;
    case 0x04003010: animation = &gPlayerAnim_form_ledge_wait; break;
    case 0x04003000: animation = &gPlayerAnim_form_ledge_up; break;
    default: animation = NULL; break;
    }
    if (animation)
        LinkAnimation_Change(play, skel, (LinkAnimationHeader*)animation,
            skel->playSpeed, skel->curFrame, animation->frameCount - 1,
            skel->mode, 0.f);
    if (animation || OotForm_IsClimbing(player))
    {
        gOotFormWaterHopActive = 0;
        combat->waterPose = NULL;
        combat->waterFrame = 0;
    }
}

int Form_RunPlayerAction(FormCombatActor* combat, PlayState* play, Player* player)
{
    if (combat->action == FORM_ACTION_WATER_FAIL && OotPlayerForm() == ITEM_OOT_FORM_GORON) {
        LinkAnimation_Update(play, &player->skelAnime);
        return 1;
    }
    if (player->stateFlags1 & PLAYER_STATE1_DEAD)
        return 0;
    if (Form_RunZoraAction(combat, play, player))
        return 1;
    u8 form = OotPlayerForm();
    if (form == ITEM_OOT_FORM_DEKU && (Form_RunDekuSpin(combat, play, player) || Form_RunDekuFlower(combat, play, player)))
        return 1;
    if (form == ITEM_OOT_FORM_GORON &&
        (Form_RunGoronRoll(combat, play, player) || Form_RunGoronPunch(combat, play, player)))
        return 1;
    if (form != ITEM_OOT_FORM_DEKU && form != ITEM_OOT_FORM_GORON)
        return 0;

    u8 climbType = player->ledgeClimbType;
    u16 wallInteract = 0;
    if (form == ITEM_OOT_FORM_GORON)
    {
        if (climbType != 1 || !(player->actor.bgCheckFlags & BGCHECKFLAG_GROUND))
            player->ledgeClimbType = 0;
        if (player->actionFunc == OverlayAddr(0x808421c8))
        {
            wallInteract = player->actor.bgCheckFlags & BGCHECKFLAG_PLAYER_WALL_INTERACT;
            player->actor.bgCheckFlags &= ~BGCHECKFLAG_PLAYER_WALL_INTERACT;
        }
    }
    else if (player->actionFunc == OverlayAddr(0x808421c8))
    {
        if (!gOotFormRemainingHops)
        {
            wallInteract = player->actor.bgCheckFlags & BGCHECKFLAG_PLAYER_WALL_INTERACT;
            player->actor.bgCheckFlags &= ~BGCHECKFLAG_PLAYER_WALL_INTERACT;
        }
        if (!gOotFormRemainingHops || player->yDistToLedge >= 150.f * ((f32*)player->ageProperties)[2])
            player->ledgeClimbType = 0;
    }
    void* previousAction = player->actionFunc;
    f32 previousOffset = player->actor.shape.yOffset;
    ((void (*)(Player*, PlayState*))previousAction)(player, play);
    Form_AfterDekuHopSpin(combat, player);
    player->ledgeClimbType = climbType;
    player->actor.bgCheckFlags |= wallInteract;
    if (form == ITEM_OOT_FORM_DEKU)
    {
        dekuStepUp(play, player, previousAction, previousOffset);
        dekuLedgePose(combat, play, player);
    }
    return 1;
}
