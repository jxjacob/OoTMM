#include <combo/oot/form_combat.h>
#include <combo/common/animation.h>
#include <combo/custom.h>

void Form_RecordFlowerTip(FormCombatActor* combat, int right);

extern void AnimTaskQueue_AddCopyUsingMap(PlayState*, s32, Vec3s*, Vec3s*, const u8*);

static ALIGNED(16) Vec3s sDrumPose[2][23];

static unsigned instrumentLength(const ComboImportedPlayerAnimationHeader* animation)
{
    return Animation_GetLastFrame((void*)animation) + 1;
}

const ComboImportedPlayerAnimationHeader* Form_InstrumentPose(PlayState* play, u8 item, FormInstrumentState* state, Vec3s* pose)
{
    static const ComboImportedPlayerAnimationHeader* const start[] = {
        &gPlayerAnim_pn_gakkistart, &gPlayerAnim_pg_gakkistart, &gPlayerAnim_pz_gakkistart, (void*)0x040030a0,
    };
    static const ComboImportedPlayerAnimationHeader* const playing[] = {
        &gPlayerAnim_pn_gakkiplay, &gPlayerAnim_pg_gakkiplay, &gPlayerAnim_pz_gakkiplay, (void*)0x040030a8,
    };
    static const ComboImportedPlayerAnimationHeader* const drumNotes[] = {
        &gPlayerAnim_pg_gakkiplayA, &gPlayerAnim_pg_gakkiplayL, &gPlayerAnim_pg_gakkiplayD,
        &gPlayerAnim_pg_gakkiplayU, &gPlayerAnim_pg_gakkiplayR,
    };
    static const u8 noteArms[] = { 1, 1, 1, 0, 0 };
    static const u8 armMap[2][22] = {
        { [PLAYER_LIMB_L_SHOULDER] = 1, [PLAYER_LIMB_L_FOREARM] = 1, [PLAYER_LIMB_L_HAND] = 1 },
        { [PLAYER_LIMB_R_SHOULDER] = 1, [PLAYER_LIMB_R_FOREARM] = 1, [PLAYER_LIMB_R_HAND] = 1 },
    };
    unsigned index = item - ITEM_OOT_FORM_DEKU;
    const ComboImportedPlayerAnimationHeader* anim = start[index];
    unsigned length = instrumentLength(anim);
    unsigned frame;
    SkelAnime* native = &GET_PLAYER(play)->skelAnime;
    if (native->animation == (void*)0x04003098 && !state->closing) {
        LinkAnimation_Change(play, native, (LinkAnimationHeader*)anim, -2.f / 3.f,
                             length - 1.f, 0.f, ANIMMODE_ONCE, 0.f);
        state->closing = 1;
    }
    if (state->closing) {
        state->displayFrame = native->curFrame;
        AnimTaskQueue_AddLoadPlayerFrame(play, (PlayerAnimationHeader*)anim, native->curFrame, 22, pose);
        if (native->curFrame <= 0.f)
            state->closing = 0;
        return anim;
    }
    if (!state->instrumentFrame) {
        memset(state, 0, sizeof(*state));
        state->armNotes[0] = state->armNotes[1] = -1;
        state->instrumentFrame = 1;
        if (native->animation == (void*)0x040030a0 && item != ITEM_OOT_FORM_FIERCE_DEITY)
            LinkAnimation_Change(play, native, (LinkAnimationHeader*)anim, 2.f / 3.f, 0.f, length - 1.f, ANIMMODE_ONCE, 0.f);
    }
    if (state->instrumentFrame <= length + 3) {
        state->displayFrame = MIN(state->poseFrame, length - 1.f);
        frame = state->displayFrame;
        state->poseFrame += R_UPDATE_RATE / 3.f;
        state->instrumentFrame = MIN((unsigned)state->poseFrame + 1, length + 4);
        if (state->instrumentFrame > length + 3)
            state->poseFrame = 0.f;
        AnimTaskQueue_AddLoadPlayerFrame(play, (PlayerAnimationHeader*)anim, frame, 22, pose);
        return anim;
    }

    int playback = play->msgCtx.msgMode >= MSGMODE_SONG_PLAYED &&
        play->msgCtx.msgMode <= MSGMODE_DISPLAY_SONG_PLAYED;
    OcarinaStaff* staff = play->msgCtx.ocarinaStaff;
    unsigned note = 0xff;
    if (!playback && staff && staff->pos != state->staffPosition) {
        if (staff->pos && staff->buttonIndex < ARRAY_COUNT(state->noteTimers))
            note = staff->buttonIndex;
        state->staffPosition = staff->pos;
    }
    if (playback != state->playback || (note != 0xff && item != ITEM_OOT_FORM_GORON && item != ITEM_OOT_FORM_FIERCE_DEITY))
        state->poseFrame = 0.f;
    state->playback = playback;
    for (unsigned i = 0; i < ARRAY_COUNT(state->noteTimers); ++i)
        if (state->noteTimers[i])
            --state->noteTimers[i];
    if (note != 0xff) {
        state->noteTimers[note] = 6;
        state->armNotes[noteArms[note]] = note;
    }

    anim = playing[index];
    if (!playback && item == ITEM_OOT_FORM_GORON)
        anim = &gPlayerAnim_pg_gakkiwait;
    length = instrumentLength(anim);
    int loop = playback || item == ITEM_OOT_FORM_GORON || item == ITEM_OOT_FORM_FIERCE_DEITY;
    state->displayFrame = MIN(state->poseFrame, length - 1.f);
    frame = state->displayFrame;
    AnimTaskQueue_AddLoadPlayerFrame(play, (PlayerAnimationHeader*)anim, frame, 22, pose);
    if (loop || state->poseFrame > 0.f || note != 0xff)
        state->poseFrame += R_UPDATE_RATE / 3.f;
    if (loop && state->poseFrame >= length)
        state->poseFrame -= length;

    if (!playback && item == ITEM_OOT_FORM_GORON) {
        for (unsigned arm = 0; arm < 2; ++arm) {
            int n = state->armNotes[arm];
            if (n < 0)
                continue;
            if (!state->noteTimers[n]) {
                state->armNotes[arm] = -1;
                continue;
            }
            AnimTaskQueue_AddLoadPlayerFrame(play, (PlayerAnimationHeader*)drumNotes[n],
                9 - state->noteTimers[n], 22, sDrumPose[arm]);
            AnimTaskQueue_AddCopyUsingMap(play, 22, pose, sDrumPose[arm], armMap[arm]);
        }
    }
    if (item == ITEM_OOT_FORM_ZORA) {
        Player* player = GET_PLAYER(play);
        if (!playback) {
            Input* input = &play->state.input[0];
            f32 stick = MIN(60.f, sqrtf(SQ((f32)input->rel.stick_x) + SQ((f32)input->rel.stick_y)));
            s16 yaw = stick ? Math_Atan2S(input->cur.stick_y, -input->cur.stick_x) : 0;
            if ((s16)(yaw + 0x4000) < 0) {
                yaw -= 0x8000;
                stick = -stick;
            }
            Math_SmoothStepToS(&player->upperLimbRot.x, MIN(4000.f, stick * -100.f), 4, 2000, 0);
            Math_SmoothStepToS(&player->upperLimbRot.y, CLAMP(yaw, -8000, 12000), 4, 2000, 0);
            player->headLimbRot.x = -player->upperLimbRot.x;
        }
        if (playback || note != 0xff)
            state->strumTimer = 8;
        if (state->strumTimer && --state->strumTimer) {
            state->handPhase[0] += (s16)(player->upperLimbRot.x * 2.5f);
            state->handPhase[1] += (s16)(player->upperLimbRot.y * 3.f);
        } else {
            state->handPhase[0] = state->handPhase[1] = 0;
        }
    }
    return anim;
}

typedef struct { s16 frame, x, y, z; } InstrumentScale;

static const InstrumentScale sPipeBase[] = {
    { 0, 0, 0, 0 }, { 5, 0, 0, 0 }, { 7, 100, 100, 100 }, { 9, 110, 110, 110 },
    { 11, 100, 100, 100 },
};
static const InstrumentScale sPipes[] = {
    { 0, 0, 0, 0 }, { 4, 0, 0, 0 }, { 6, 120, 150, 60 }, { 8, 130, 80, 160 },
    { 9, 100, 100, 100 }, { 10, 90, 100, 90 }, { 11, 100, 100, 100 },
};
static const InstrumentScale sPipesPlaying[] = {
    { 0, 100, 100, 100 }, { 2, 120, 120, 120 }, { 6, 90, 90, 90 }, { 7, 93, 93, 93 },
};
static const InstrumentScale sDrums[] = {
    { 0, 0, 0, 0 }, { 6, 0, 0, 0 }, { 7, 60, 60, 50 }, { 8, 120, 130, 100 },
    { 9, 100, 120, 80 }, { 11, 100, 100, 100 }, { 13, 100, 100, 100 },
};
static const InstrumentScale sDrumsPlaying[] = {
    { 0, 100, 100, 100 }, { 1, 100, 100, 100 }, { 2, 90, 100, 105 }, { 4, 110, 100, 100 },
    { 5, 90, 100, 105 }, { 6, 100, 100, 100 }, { 7, 90, 100, 105 }, { 8, 100, 100, 100 },
    { 9, 90, 100, 105 }, { 10, 100, 100, 100 }, { 11, 90, 100, 105 }, { 12, 110, 100, 100 },
    { 13, 100, 100, 100 }, { 14, 90, 100, 105 }, { 15, 90, 100, 105 }, { 17, 100, 100, 100 },
};
static const InstrumentScale sDrumStrike[] = {
    { 0, 100, 100, 100 }, { 4, 100, 100, 100 }, { 5, 90, 110, 100 }, { 6, 110, 105, 100 },
    { 8, 100, 100, 100 },
};
static const InstrumentScale sGuitar[] = {
    { 0, 100, 100, 100 }, { 5, 100, 100, 100 }, { 6, 0, 0, 0 }, { 8, 100, 100, 100 },
    { 14, 100, 100, 100 },
};
static const InstrumentScale sGuitarPlaying[] = {
    { 0, 100, 100, 100 }, { 2, 95, 95, 100 }, { 3, 105, 105, 100 }, { 5, 102, 102, 102 },
    { 6, 100, 100, 100 },
};
static const InstrumentScale sGuitarFins[] = {
    { 0, 100, 100, 100 }, { 9, 100, 100, 100 }, { 10, 150, 150, 150 }, { 12, 0, 0, 0 },
    { 14, 0, 0, 0 },
};

static Vec3f sampleScale(const InstrumentScale* keys, unsigned count, f32 frame)
{
    unsigned i = 1;
    while (i + 1 < count && keys[i].frame < (int)frame)
        ++i;
    const InstrumentScale* a = &keys[i - 1];
    const InstrumentScale* b = &keys[i];
    f32 t = (MIN(frame, (f32)keys[count - 1].frame) - a->frame) / (b->frame - a->frame);
    return (Vec3f){ (a->x + (b->x - a->x) * t) * .01f, (a->y + (b->y - a->y) * t) * .01f,
                    (a->z + (b->z - a->z) * t) * .01f };
}
#define SAMPLE(keys, frame) sampleScale(keys, ARRAY_COUNT(keys), frame)

static const InstrumentScale sDeployHandle[] = {
    {0, 0, 0, 0}, {6, 0, 0, 0}, {8, 100, 100, 100}, {11, 100, 100, 100},
};
static const InstrumentScale sDeployPetals[] = {
    {0, 0, 0, 0}, {7, 1120, 112, 112}, {8, 140, 168, 168}, {11, 140, 140, 140},
};
static const InstrumentScale sCloseHandle[] = {
    {0, 100, 100, 100}, {7, 100, 100, 100}, {8, 70, 30, 70}, {10, 0, 0, 0}, {14, 0, 0, 0},
};
static const InstrumentScale sClosePetals[] = {
    {0, 140, 140, 140}, {1, 0, 0, 0}, {14, 0, 0, 0},
};
static const InstrumentScale sExpireHandle[] = {
    {0, 100, 100, 100}, {5, 100, 100, 100}, {6, 0, 0, 0}, {10, 0, 0, 0},
};
static const InstrumentScale sExpirePetals[] = {
    {0, 140, 140, 140}, {1, 0, 0, 0}, {10, 0, 0, 0},
};
static const InstrumentScale sFlapHandle[] = {
    {0, 100, 100, 100}, {13, 100, 100, 100},
};
static const InstrumentScale sFlapPetals[] = {
    {0, 140, 140, 140}, {13, 140, 140, 140},
};
static const InstrumentScale sBudEntry[] = {
    {0, 0, 0, 0}, {1, 80, 170, 80}, {3, 100, 80, 100}, {7, 100, 100, 100}, {8, 100, 100, 100},
};
static const InstrumentScale sBudHidden[] = {
    {0, 0, 0, 0}, {8, 0, 0, 0},
};
static const InstrumentScale sBudBase[] = {
    {0, 100, 100, 100}, {1, 100, 60, 100}, {3, 100, 140, 100}, {7, 100, 80, 100}, {9, 100, 100, 100},
};
static const InstrumentScale sBudLeaves[] = {
    {0, 100, 100, 100}, {1, 100, 70, 100}, {3, 100, 120, 100}, {6, 100, 80, 100}, {8, 100, 100, 100}, {9, 100, 100, 100},
};
static const InstrumentScale sBudTop[] = {
    {0, 0, 0, 0}, {1, 0, 0, 0}, {3, 100, 130, 100}, {5, 130, 130, 130}, {7, 80, 90, 80}, {9, 100, 100, 100},
};
void Form_DrawFlowerBud(PlayState* play, f32 depth, int frames, int charge)
{
    static const u32 layers[] = { 0x06009c48, 0x06009ab8, 0x06009db8 };
    Vec3f scales[3];
    if (charge < 6) {
        scales[0] = scales[1] = SAMPLE(sBudEntry, frames);
        scales[2] = SAMPLE(sBudHidden, frames);
    } else {
        scales[0] = SAMPLE(sBudBase, charge - 6);
        scales[1] = SAMPLE(sBudLeaves, charge - 6);
        scales[2] = SAMPLE(sBudTop, charge - 6);
    }
    OPEN_DISPS(play->state.gfxCtx);
    Matrix_Push();
    Matrix_Translate(0.f, -depth, 0.f, MTXMODE_APPLY);
    for (int i = 0; i < 3; ++i) {
        Matrix_Push();
        Matrix_Scale(scales[i].x, scales[i].y, scales[i].z, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
        gSPDisplayList(POLY_OPA_DISP++, layers[i]);
        Matrix_Pop();
    }
    Matrix_Pop();
    CLOSE_DISPS();
}

static void drawBottle(PlayState* play, Player* player, u8 form)
{
    static const Vec3s grip[] = { {0,20,-60}, {300,300,-230}, {0,90,-50}, {0,0,0} };
    static const Color_RGB8 native[] = {
        {255,255,255}, {80,80,255}, {255,100,255}, {0,0,255}, {255,0,255},
        {255,0,255}, {200,200,100}, {255,0,0}, {0,0,255}, {0,255,0},
        {255,255,255}, {255,255,255}, {80,80,255},
    };
    static const Color_RGB8 imported[] = {
        {131,0,174}, {255,255,255}, {248,200,0}, {252,238,0},
        {255,180,0}, {136,192,255}, {136,192,255}, {184,232,232},
    };
    const Color_RGB8* liquid = NULL;
    int action = player->itemAction;
    if (action > PLAYER_IA_BOTTLE && action <= PLAYER_IA_BOTTLE_FAIRY)
        liquid = &native[action - PLAYER_IA_BOTTLE];
    else if (action >= PLAYER_CUSTOM_IA_MAGIC_MUSHROOM && action <= PLAYER_CUSTOM_IA_ZORA_EGG)
        liquid = &imported[action - PLAYER_CUSTOM_IA_MAGIC_MUSHROOM];
    void* object = comboGetObject(CUSTOM_OBJECT_ID_FORM_PROJECTILES);
    if (!object) return;
    const Vec3s* offset = &grip[form - ITEM_OOT_FORM_DEKU];
    OPEN_DISPS(play->state.gfxCtx);
    Matrix_Push();
    Matrix_Translate(offset->x, offset->y, offset->z, MTXMODE_APPLY);
    MATRIX_FINALIZE_AND_LOAD(POLY_XLU_DISP++, play->state.gfxCtx);
    gSPSegment(POLY_XLU_DISP++, 6, object);
    if (liquid)
    {
        gDPSetEnvColor(POLY_XLU_DISP++, liquid->r, liquid->g, liquid->b, 0);
        gSPDisplayList(POLY_XLU_DISP++, CUSTOM_OBJECT_FORM_PROJECTILES_13);
    }
    gSPDisplayList(POLY_XLU_DISP++, CUSTOM_OBJECT_FORM_PROJECTILES_14);
    gSPSegment(POLY_XLU_DISP++, 6, gSegments[6]);
    Matrix_Pop();
    CLOSE_DISPS();
}

void Form_DrawAppendage(PlayState* play, int limb, Player* player, const ComboImportedPlayerAnimationHeader* animation, const FormInstrumentState* state)
{
    u8 item = OotPlayerForm();
    if (limb == PLAYER_LIMB_L_HAND && player->leftHandType == PLAYER_MODELTYPE_LH_BOTTLE)
        drawBottle(play, player, item);
    if (state->instrumentFrame && item == ITEM_OOT_FORM_ZORA) {
        int starting = animation == &gPlayerAnim_pz_gakkistart;
        if (limb == PLAYER_LIMB_L_HAND && (!starting || state->displayFrame >= 6.f)) {
            Vec3f scale = starting ? SAMPLE(sGuitar, state->displayFrame) : SAMPLE(sGuitarPlaying, state->displayFrame);
            OPEN_DISPS(play->state.gfxCtx);
            Matrix_Push();
            Matrix_Scale(scale.x, scale.y, scale.z, MTXMODE_APPLY);
            MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
            gSPDisplayList(POLY_OPA_DISP++, 0x0600e2a0);
            Matrix_RotateXS(Math_SinS(state->handPhase[0]) * ABS(player->upperLimbRot.x) * .2f, MTXMODE_APPLY);
            Matrix_RotateYS(Math_SinS(state->handPhase[1]) * ABS(player->upperLimbRot.y) * .15f, MTXMODE_APPLY);
            MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
            gSPDisplayList(POLY_OPA_DISP++, 0x0600e088);
            Matrix_Pop();
            CLOSE_DISPS();
        }
        if (starting && (limb == PLAYER_LIMB_L_FOREARM || limb == PLAYER_LIMB_R_FOREARM)) {
            Vec3f scale = SAMPLE(sGuitarFins, state->displayFrame);
            OPEN_DISPS(play->state.gfxCtx);
            Matrix_Push();
            Matrix_Scale(scale.x, scale.y, scale.z, MTXMODE_APPLY);
            MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
            gSPDisplayList(POLY_OPA_DISP++, limb == PLAYER_LIMB_L_FOREARM ? 0x0600cc38 : 0x0600cda0);
            Matrix_Pop();
            CLOSE_DISPS();
        }
    }
    if (state->instrumentFrame && ((item == ITEM_OOT_FORM_DEKU && limb == PLAYER_LIMB_HEAD) ||
        (item == ITEM_OOT_FORM_GORON && limb == PLAYER_LIMB_TORSO)))
    {
        static const u32 instruments[2][6] = {
            { 0x06007390, 0x06007a28, 0x060077d0, 0x06007548, 0x06007900, 0x060076a0 },
            { 0x0600fc18, 0x06010590, 0x06010368, 0x06010140, 0x0600ff18, 0x0600fcf0 },
        };
        unsigned goron = item == ITEM_OOT_FORM_GORON;
        OPEN_DISPS(play->state.gfxCtx);
        for (unsigned i = 0; i < 6; i++)
        {
            Vec3f scale = {1.f, 1.f, 1.f};
            if (animation == &gPlayerAnim_pg_gakkistart)
                scale = SAMPLE(sDrums, state->displayFrame);
            else if (animation == &gPlayerAnim_pn_gakkistart)
                scale = i ? SAMPLE(sPipes, state->displayFrame) : SAMPLE(sPipeBase, state->displayFrame);
            else if (goron && state->playback)
                scale = SAMPLE(sDrumsPlaying, state->displayFrame);
            else if (goron && i)
                scale = SAMPLE(sDrumStrike, MIN(8, 10 - state->noteTimers[i - 1]));
            else if (!goron && i && state->playback)
                scale = SAMPLE(sPipesPlaying, state->displayFrame);
            else if (!goron && i && state->noteTimers[i - 1])
                scale.x = scale.y = scale.z = 1.f + (state->noteTimers[i - 1] - 1) * .04f;
            Matrix_Push();
            Matrix_Scale(scale.x, scale.y, scale.z, MTXMODE_APPLY);
            MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
            gSPDisplayList(POLY_OPA_DISP++, instruments[goron][i]);
            Matrix_Pop();
        }
        CLOSE_DISPS();
    }
    if (item == ITEM_OOT_FORM_DEKU && (limb == PLAYER_LIMB_L_HAND || limb == PLAYER_LIMB_R_HAND))
    {
        void* clip = player->skelAnime.animation;
        f32 frame = player->skelAnime.curFrame;
        Vec3f handle, petals;
        if (clip == (void*)&gPlayerAnim_pn_kakku) {
            handle = SAMPLE(sDeployHandle, frame);
            petals = SAMPLE(sDeployPetals, frame);
        } else if (clip == (void*)&gPlayerAnim_pn_kakkufinish) {
            handle = SAMPLE(sCloseHandle, frame);
            petals = SAMPLE(sClosePetals, frame);
        } else if (clip == (void*)&gPlayerAnim_pn_rakkafinish) {
            handle = SAMPLE(sExpireHandle, frame);
            petals = SAMPLE(sExpirePetals, frame);
        } else if (clip == (void*)&gPlayerAnim_pn_batabata) {
            handle = SAMPLE(sFlapHandle, frame);
            petals = SAMPLE(sFlapPetals, frame);
        } else return;
        FormCombatActor* combat = OotForm_CombatActor(play);
        if (!combat) return;
        OPEN_DISPS(play->state.gfxCtx);
        Matrix_Push();
        Matrix_Translate(0.f, 150.f, 0.f, MTXMODE_APPLY);
        Matrix_Scale(handle.x, handle.y, handle.z, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
        gSPDisplayList(POLY_OPA_DISP++, limb == PLAYER_LIMB_L_HAND ? 0x06008760 : 0x06008660);
        Matrix_Translate(2150.f, 0.f, 0.f, MTXMODE_APPLY);
        Matrix_RotateXS(combat->flowerPetalAngle, MTXMODE_APPLY);
        Matrix_Scale(petals.x, petals.y, petals.z, MTXMODE_APPLY);
        MATRIX_FINALIZE_AND_LOAD(POLY_OPA_DISP++, play->state.gfxCtx);
        gSPDisplayList(POLY_OPA_DISP++, player->actor.velocity.y < -6.f ? 0x06008aa0 : 0x06008c50);
        Form_RecordFlowerTip(combat, limb == PLAYER_LIMB_R_HAND);
        Matrix_Pop();
        CLOSE_DISPS();
    }
}
