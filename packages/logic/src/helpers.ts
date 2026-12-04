import type { Settings } from '@ootmm/core';
import type { Entrance } from '@ootmm/data';

export function isEntranceShuffle(settings: Settings) {
  if (settings.erBoss !== 'none')
    return true;
  if (settings.erMajorDungeons)
    return true;
  if (settings.erMinorDungeons)
    return true;
  if (settings.erSpiderHouses)
    return true;
  if (settings.erPirateFortress)
    return true;
  if (settings.erBeneathWell)
    return true;
  if (settings.erIkanaCastle)
    return true;
  if (settings.erSecretShrine)
    return true;
  if (settings.erGanonCastle)
    return true;
  if (settings.erGanonTower)
    return true;
  if (settings.erMoon)
    return true;
  if (settings.erRegions !== 'none')
    return true;
  if (settings.erIndoorsMajor)
    return true;
  if (settings.erIndoorsExtra)
    return true;
  if (settings.erIndoorsTelescopes)
    return true;
  if (settings.erWarps !== 'none')
    return true;
  if (settings.erOneWaysMajor)
    return true;
  if (settings.erOneWaysIkana)
    return true;
  if (settings.erOneWaysSongs)
    return true;
  if (settings.erOneWaysStatues)
    return true;
  if (settings.erOneWaysOwls)
    return true;
  if (settings.erGrottos !== 'none')
    return true;
  if (settings.erWallmasters !== 'none')
    return true;
  if (settings.erOverworld !== 'none')
    return true;
  return false;
}

export function mustStartWithMasterSword(settings: Settings) {
  /* Child start - doesn't matter */
  if (settings.startingAgeOot === 'child')
    return false;

  /* Master Sword not shuffled and no time travel otherwise - must start with it to not be stuck as adult forever */
  if (!settings.shuffleMasterSword && settings.timeTravelSword)
    return true;

  /* Fine */
  return false;
}

export function isTrueDungeon(dungeon: string){
  // list of every major dungeon entrance except upright STT
  const trueDungeons = ['OOT_DEKU_TREE',
                        'OOT_DODONGO_CAVERN',
                        'OOT_JABU_JABU',
                        'OOT_TEMPLE_FOREST',
                        'OOT_TEMPLE_FIRE',
                        'OOT_TEMPLE_WATER',
                        'OOT_TEMPLE_SHADOW',
                        'OOT_TEMPLE_SPIRIT',
                        'MM_TEMPLE_WOODFALL',
                        'MM_TEMPLE_SNOWHEAD',
                        'MM_TEMPLE_GREAT_BAY',
                        'MM_TEMPLE_STONE_TOWER_INVERTED'];
  return trueDungeons.includes(dungeon);
}

export function getDungeonRewardName(dungeon: string){
  switch (dungeon){
    case "OOT_DEKU_TREE":
      return "OOT_STONE_EMERALD";
    case "OOT_DODONGO_CAVERN":
      return "OOT_STONE_RUBY";
    case "OOT_JABU_JABU":
      return "OOT_STONE_SAPPHIRE";
    case "OOT_TEMPLE_FOREST":
      return "OOT_MEDALLION_FOREST";
    case "OOT_TEMPLE_FIRE":
      return "OOT_MEDALLION_FIRE";
    case "OOT_TEMPLE_WATER":
      return "OOT_MEDALLION_WATER";
    case "OOT_TEMPLE_SHADOW":
      return "OOT_MEDALLION_SHADOW";
    case "OOT_TEMPLE_SPIRIT":
      return "OOT_MEDALLION_SPIRIT";
    case "MM_TEMPLE_WOODFALL":
      return "MM_REMAINS_ODOLWA";
    case "MM_TEMPLE_SNOWHEAD":
      return "MM_REMAINS_GOHT";
    case "MM_TEMPLE_GREAT_BAY":
      return "MM_REMAINS_GYORG";
    case "MM_TEMPLE_STONE_TOWER_INVERTED":
      return "MM_REMAINS_TWINMOLD";
  }
  return "";
}

export function getDungeonBlueWarp(dungeon: string){
  switch (dungeon){
    case "OOT_DEKU_TREE":
      return 'OOT Deku Tree Boss';
    case "OOT_DODONGO_CAVERN":
      return 'OOT Dodongo Cavern Boss';
    case "OOT_JABU_JABU":
      return 'OOT Jabu-Jabu Boss';
    case "OOT_TEMPLE_FOREST":
      return 'OOT Forest Temple Boss';
    case "OOT_TEMPLE_FIRE":
      return 'OOT Fire Temple Boss';
    case "OOT_TEMPLE_WATER":
      return 'OOT Water Temple Boss';
    case "OOT_TEMPLE_SHADOW":
      return 'OOT Shadow Temple Boss';
    case "OOT_TEMPLE_SPIRIT":
      return 'OOT Spirit Temple Boss';
    case "MM_TEMPLE_WOODFALL":
      return 'MM Woodfall Temple Boss';
    case "MM_TEMPLE_SNOWHEAD":
      return 'MM Snowhead Temple Boss';
    case "MM_TEMPLE_GREAT_BAY":
      return 'MM Great Bay Temple Boss';
    case "MM_TEMPLE_STONE_TOWER_INVERTED":
      return 'MM Stone Tower Temple Inverted Boss';
  }
  return "";
}
