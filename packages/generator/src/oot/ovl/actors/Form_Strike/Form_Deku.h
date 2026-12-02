#ifndef FORM_DEKU_H
#define FORM_DEKU_H

#include <combo/oot/form_combat.h>

void Form_GroundEffectsInit(void);
void Form_GroundEffectsUpdate(FormCombatActor* combat, PlayState* play, Player* player);
void Form_DekuEffectsLimb(FormCombatActor* combat, PlayState* play, int limb);
void Form_GroundEffectsDraw(PlayState* play);
void Form_GroundEffectsDestroy(PlayState* play);
void Form_DekuUpdateAirPose(FormCombatActor* combat, Player* player);

#endif
