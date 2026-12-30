#pragma once
#include <cstdint>

namespace em2dx::net {
// Protocol order. Only short campaign markers from ApprenticeGlobalState.
// No player inventory, currency, rewards, script names or object addresses.
struct StoryKey {const char* name; int16_t low,high; bool entranceOnly=false;};
inline constexpr StoryKey storyKeys[]={
    {"EM2_EpisodeCheck",1,3}, {"RF_CriticalPath",0,32},
    {"MSN_CriticalPathStage",0,127}, {"MS_MeanStreetProgress",-1,127},
    {"DBC_BalconyDoor",0,4}, {"DBC_RemoteStandState",0,8},
    {"DBC_ThirdMachineState",0,8}, {"DBC_TrainState",0,8},
    {"RBF_AngelOrDevil",0,3}, {"RBF_GearBlockers",0,4},
    {"RF_BluePipeStatus",0,3}, {"RF_RedPipeStatus",0,3},
    {"RF_GreenPipeStatus",0,3}, {"RF_CenterPanelOpen",0,1},
    {"RF_ToonDoorsOpened",0,1}, {"RF_StreamDoorAutoOpen",0,1},
    {"FTL_Gulch_ProjectorExit",0,4,true}, {"FTL_FloatGraveyard_FireworksState02",0,8},
    {"FTL_PrescottMechTurretDoorReprogram",0,1}, {"FTL_PrescottMechTurretLoaderToon1",0,2},
    {"FTL_PrescottMechTurretLoaderToon2",0,2}, {"FTL_PrescottMechTurretLoaderToon3",0,2},
    {"NOS_BlotAlleyProgress",-1,127}, {"NOS_BogEasy_FirstVisitProgress",-1,127},
    {"NOS_BlotAlley_TedworthQuestProgress",-1,64}, {"NOS_BogEasy_LouisQuestProgress",-1,64},
    {"EM2_NOS_ScareQuestProgress",-1,64}, {"Autotopia_Core_Progression",-1,127},
    {"TRT_DestroyedDioramas",0,8}, {"TRT_DocProgress",-1,127},
    {"MSS_HiddenHeroesQuest",-1,64}, {"MSS_ObservatoryQuest",-1,64},
    // YSL
    {"YSL_FoundBrush",-1,1},
    {"YSL_WaterSecretFound",-1,15},
    // DBC
    {"DBC_CourtTowerFall",-1,15},
    {"DBC_CourtyardCombatFinished",-1,1},
    {"DBC_CourtyardEntered",-1,1},
    {"DBC_ElectricMachine2",-1,15},
    {"DBC_ElectricRoomPower",-1,63},
    {"DBC_InitialGlide",-1,15},
    {"DBC_ZoneS_TotalGremlinsFreed",-1,1},
    // EM2
    {"EM2_ProjectorsRestored",-1,1},
    {"EM2_MSTN_CinemaQuest",-1,63},
    {"EM2_MSTN_IceCreamQuest",-1,63},
    {"EM2_MSTN_PicQuest",-1,63},
    {"EM2_MSTN_PictureBookQuest",-1,63},
    {"EM2_MSTN_SethQuest",-1,63},
    {"EM2_MSTN_ToolBoxQuest",-1,63},
    // MSN
    {"MSN_ActivateMSNProjectors",-1,15},
    {"MSN_AirConditioner_LargePipe",-1,15},
    {"MSN_AirConditioner_SmallPipe",-1,15},
    {"MSN_BunnyQuest_Count",-1,127},
    {"MSN_BunnyTotal",-1,127},
    {"MSN_ConstructionWall",-1,15},
    {"MSN_GremlinParts",-1,127},
    {"MSN_GremlinPartsBin1",-1,15},
    {"MSN_GremlinPartsBin2",-1,15},
    {"MSN_GremlinPartsBin3",-1,15},
    {"MSN_GremlinPartsBin4",-1,15},
    {"MSN_GremlinPartsBin5",-1,15},
    {"MSN_GremlinStructure_FishHead",-1,15},
    {"MSN_GremlinStructure_Tower",-1,15},
    {"MSN_GremlinStructure_WindMill",-1,15},
    {"MSN_Markus_RescueGremlinsTracker",-1,15},
    {"MSN_MissingParts01",-1,15},
    {"MSN_MissingParts02",-1,15},
    {"MSN_MissingParts03",-1,15},
    {"MSN_MissingParts04",-1,15},
    {"MSN_MissingParts05",-1,15},
    {"MSN_OswaldTower",-1,15},
    {"MSN_ProectorState",-1,63},
    {"MSN_PTMachine01",-1,15},
    {"MSN_PTMachine02",-1,15},
    {"MSN_Quest_3Pigs_State",-1,63},
    // MSS
    {"MSS_BunnyQuest_Count",-1,127},
    {"MSS_CollectorQuest_Stage",-1,63},
    {"MSS_CollectorQuest_Total",-1,127},
    {"MSS_FireStationStatus",-1,15},
    {"MSS_FlowerBedOpen",-1,15},
    {"MSS_GenericBuildingB_Progress",-1,63},
    {"MSS_GenericBuildingC_Progress",-1,63},
    {"MSS_GremlinStructureA_Progress",-1,63},
    {"MSS_GremlinStructureB_Progress",-1,63},
    {"MSS_HiddenHeroesChoice",-1,127},
    {"MSS_HiddenMickeysCount",-1,127},
    {"MSS_HiddenMickeysFound",-1,15},
    {"MSS_HiddenOswaldsCount",-1,127},
    {"MSS_HiddenOswaldsFound",-1,15},
    {"MSS_HoraceQuest_Assistant",-1,63},
    {"MSS_HoraceQuest_Note",-1,63},
    {"MSS_InvestigationGhost",-1,15},
    {"MSS_InvestigationPirate",-1,15},
    {"MSS_ObservatoryHackBox",-1,15},
    {"MSS_ObservatoryItem_Alley",-1,15},
    {"MSS_ObservatoryItem_Auto",-1,15},
    {"MSS_ObservatoryItem_Falls",-1,15},
    {"MSS_ObservatoryItem_Float",-1,15},
    {"MSS_ObservatoryItem_Fort",-1,15},
    {"MSS_ObservatoryItem_Gulch",-1,15},
    {"MSS_ObservatoryItem_Lab",-1,15},
    {"MSS_ObservatoryItem_Ride",-1,15},
    {"MSS_ObservatoryLift",-1,15},
    {"MSS_ObservatoryQuest1",-1,63},
    {"MSS_PotatoBuildingA_Progress",-1,63},
    {"MSS_PotatoBuildingB_Progress",-1,63},
    {"MSS_RobotHeadHack",-1,15},
    {"MSS_RobotReprogram1",-1,15},
    {"MSS_RobotReprogram2",-1,15},
    {"MSS_RubeActivated",-1,1},
    {"MSS_TrainQuest_Success",-1,63},
    {"MSS_TrainRestored",-1,1},
    {"MSS_TrainStationDoor",-1,63},
    {"MSS_UtilidorOpen",-1,15},
    {"MSS_WaltsOpened",-1,1},
    {"MSS_WaterTowerDoor01",-1,15},
    {"MSS_WaterTowerDoor02",-1,15},
    // MST
    {"MST_BridgeRoomState",-1,63},
    {"MST_MachineDestroyed",-1,1},
    {"MST_South_TrainStationState",-1,63},
    {"MST_ToolsAcquired",-1,15},
    {"MST_UtilidorsState",-1,63},
    // OST
    {"OST_BunnyQuest_Count",-1,127},
    {"OST_BunnyQuest_QuestStarted",-1,127},
    {"OST_BunnyQuest_TotalBunniesCollected",-1,127},
    {"OST_Center_ElectricSwitch_OswaldDoor",-1,15},
    {"OST_Center_ElectricSwitch_TerminalDoor",-1,15},
    {"OST_Center_TrainStationState",-1,63},
    {"OST_Clarabelle_SpatterQuestState",-1,63},
    {"OST_ClarabellePassageOpen",-1,15},
    {"OST_DEC_Layer2_State",-1,63},
    {"OST_FiddlerPig_State",-1,63},
    {"OST_Greene_Item1",-1,15},
    {"OST_Greene_Item2",-1,15},
    {"OST_Greene_Item3",-1,15},
    {"OST_Greene_Item4",-1,15},
    {"OST_Greene_Item5",-1,15},
    {"OST_Layer1GearRoomState",-1,63},
    {"OST_Moody_QuestComplete",-1,1},
    {"OST_OsTown_TrainRestored",-1,1},
    {"OST_OswaldStatueState",-1,63},
    {"OST_Prescott_Q1_ItemPickup",-1,15},
    {"OST_PrescottGoofyState",-1,63},
    {"OST_Pump1Status",-1,15},
    {"OST_Pump2Status",-1,15},
    {"OST_Pump3Status",-1,15},
    {"OST_Pump4Status",-1,15},
    {"OST_PumpPlaced",-1,1},
    {"OST_PumpsPlacedCount",-1,127},
    {"OST_ThinnerPump1",-1,15},
    {"OST_ThinnerPump2",-1,15},
    {"OST_ThinnerPump3",-1,15},
    {"OST_TrainStationState",-1,63},
    {"OST_WaterTowerRestored",-1,1},
    // RF
    {"RF_BluePipe",-1,15},
    {"RF_GreenPipe",-1,15},
    {"RF_RedPipe",-1,15},
    {"RF_CompletedV1",-1,15},
    {"RF_FallsPipesConnected",-1,15},
    {"RF_FanChamberDestroyed",-1,1},
    {"RF_FanDestroyed",-1,1},
    {"RF_GremlinOmegaFreed",-1,1},
    {"RF_GremlinToonPainted",-1,1},
    {"RF_PipeRoomStatus",-1,63},
    {"RF_PipeTwoGlobal",-1,15},
    {"RF_ReverseAngel",-1,15},
    {"RF_ReverseDevil",-1,15},
    {"RF_ShockerCore",-1,15},
    {"RF_ShockerFalls",-1,15},
    // RBF
    {"RBF_EntrancePool",-1,15},
    // FTL_Gulch
    {"FTL_Gulch_Ball01State",-1,63},
    {"FTL_Gulch_Ball02State",-1,63},
    {"FTL_Gulch_Ball03State",-1,63},
    {"FTL_Gulch_BallLoadedCount",-1,127},
    {"FTL_Gulch_BallReceptacle",-1,15},
    {"FTL_Gulch_BunnyQuest_Count",-1,127},
    {"FTL_Gulch_DepositedBalls",-1,15},
    {"FTL_Gulch_GreeneSpatters",-1,127},
    {"FTL_Gulch_Lab_SpheresLoaded",-1,15},
    {"FTL_Gulch_TrainCart1State",-1,63},
    {"FTL_Gulch_TrainCart2State",-1,63},
    {"FTL_Gulch_TrainCart3State",-1,63},
    {"FTL_Gulch_TrainCart4State",-1,63},
    // FTL_Fort
    {"FTL_Fort_BunnyQuest_Count",-1,127},
    {"FTL_Fort_DumboRepaired",-1,1},
    {"FTL_Fort_ForestClearingState",-1,63},
    {"FTL_Fort_SpatterCombat",-1,15},
    {"FTL_Fort_SpatterState",-1,127},
    // FTL
    {"FTL_WaterTowerCollapsed",-1,15},
    // FTL_FloatGraveyard
    {"FTL_FloatGraveyard_AliceMachines",-1,15},
    {"FTL_FloatGraveyard_AliceMachineSwitchGlobal",-1,15},
    {"FTL_FloatGraveyard_AliceProjector",-1,15},
    {"FTL_FloatGraveyard_AliceReprogramGlobal",-1,15},
    {"FTL_FloatGraveyard_BasherAirlock",-1,15},
    {"FTL_FloatGraveyard_BasherGenerator",-1,15},
    {"FTL_FloatGraveyard_BasherGeneratorWall",-1,15},
    {"FTL_FloatGraveyard_BasherHallDoor",-1,15},
    {"FTL_FloatGraveyard_BirdBlocker1",-1,15},
    {"FTL_FloatGraveyard_BirdBlocker2",-1,15},
    {"FTL_FloatGraveyard_BunnyQuest_Count",-1,127},
    {"FTL_FloatGraveyard_ChimneyReprogram",-1,15},
    {"FTL_FloatGraveyard_ClownAirlock",-1,15},
    {"FTL_FloatGraveyard_ElectricCable01",-1,15},
    {"FTL_FloatGraveyard_ElectricCable02",-1,15},
    {"FTL_FloatGraveyard_ElectricFloat",-1,15},
    {"FTL_FloatGraveyard_ElectricReprogramGlobal",-1,15},
    {"FTL_FloatGraveyard_FireworksState01",-1,63},
    {"FTL_FloatGraveyard_GepettoFloat",-1,15},
    {"FTL_FloatGraveyard_JollyRogerState",-1,63},
    {"FTL_FloatGraveyard_KickingFeetCount",-1,127},
    {"FTL_FloatGraveyard_PipeDoorState",-1,63},
    {"FTL_FloatGraveyard_ProjectorHackCheck",-1,15},
    {"FTL_FloatGraveyard_RotatingAirlock",-1,15},
    {"FTL_FloatGraveyard_ShipAirlock",-1,15},
    {"FTL_FloatGraveyard_ShipFireworks",-1,15},
    {"FTL_FloatGraveyard_StromboliHack",-1,15},
    {"FTL_FloatGraveyard_TankerGenerator",-1,15},
    {"FTL_FloatGraveyard_ThinnerProjector",-1,15},
    {"FTL_FloatGraveyard_TurretState",-1,63},
    // NOS_BlotAlley
    {"NOS_BlotAlley_AdBoxesSolved",-1,1},
    {"NOS_BlotAlley_AirlockState",-1,63},
    {"NOS_BlotAlley_Bell1Rang",-1,1},
    {"NOS_BlotAlley_Bell2Rang",-1,1},
    {"NOS_BlotAlley_Bell3Rang",-1,1},
    {"NOS_BlotAlley_Bell5Rang",-1,1},
    {"NOS_BlotAlley_BunnyQuest_Count",-1,127},
    {"NOS_BlotAlley_ChainOpenDoorFromGremlin",-1,15},
    {"NOS_BlotAlley_FloorDropped",-1,15},
    {"NOS_BlotAlley_GeneratorRepaired",-1,1},
    {"NOS_BlotAlley_IanMood",-1,15},
    {"NOS_BlotAlley_NovaFreed",-1,1},
    {"NOS_BlotAlley_NumTeddyBearsCollected",-1,6},
    {"NOS_BlotAlley_OswaldPlatformPathClear",-1,15},
    {"NOS_BlotAlley_OswaldS1PathClear",-1,15},
    {"NOS_BlotAlley_PetetronicEndState",-1,63},
    {"NOS_BlotAlley_SpattersDetected",-1,127},
    {"NOS_BlotAlley_SpattersFriended",-1,127},
    {"NOS_BlotAlley_SpattersKilled",-1,127},
    {"NOS_BlotAlley_TeddyPiece1Collected",-1,1},
    {"NOS_BlotAlley_TeddyPiece2Collected",-1,1},
    {"NOS_BlotAlley_TeddyPiece3Collected",-1,1},
    {"NOS_BlotAlley_TeddyPiece4Collected",-1,1},
    {"NOS_BlotAlley_TeddyPiece5Collected",-1,1},
    {"NOS_BlotAlley_TeddyPiece6Collected",-1,1},
    // NOS_BogEasy
    {"NOS_BogEasy_BoatDocked",-1,15},
    {"NOS_BogEasy_BoulderNearTom",-1,15},
    {"NOS_BogEasy_CoffinPuzzleSolved",-1,1},
    {"NOS_BogEasy_CurrentActiveQuest_Variant",-1,63},
    {"NOS_BogEasy_DonaldCompletedWithProjector",-1,15},
    {"NOS_BogEasy_DonaldQuest_WhichCompleted",-1,63},
    {"NOS_BogEasy_DonaldQuest_WhichGear",-1,63},
    {"NOS_BogEasy_ForgeFixed",-1,1},
    {"NOS_BogEasy_GabrielHeadstonePainted",-1,1},
    {"NOS_BogEasy_Gravestone1Placed",-1,1},
    {"NOS_BogEasy_Gravestone2Placed",-1,1},
    {"NOS_BogEasy_Gravestone3Placed",-1,1},
    {"NOS_BogEasy_Gravestone4Placed",-1,1},
    {"NOS_BogEasy_GraveyardOpen",-1,15},
    {"NOS_BogEasy_HasArenaKey",-1,1},
    {"NOS_BogEasy_HasBuildingDeed",-1,1},
    {"NOS_BogEasy_JugbandState",-1,63},
    {"NOS_BogEasy_LouisQuest_InstrumentGot",-1,63},
    {"NOS_BogEasy_LouisQuest_PaintItemGot",-1,63},
    {"NOS_BogEasy_LouisQuest_Task1Tracker",-1,63},
    {"NOS_BogEasy_LouisQuest_Task2Tracker",-1,63},
    {"NOS_BogEasy_LouisQuest_Task3Tracker",-1,63},
    {"NOS_BogEasy_LouisQuest_ThinnerItemGot",-1,63},
    {"NOS_BogEasy_MagicShopQuest_BuildingProgress",-1,63},
    {"NOS_BogEasy_PictureQuest_AutotopiaPictureGot",-1,63},
    {"NOS_BogEasy_PictureQuest_FloatGraveyardPictureGot",-1,63},
    {"NOS_BogEasy_PictureQuest_GulchPictureGot",-1,63},
    {"NOS_BogEasy_RealGearGot",-1,15},
    {"NOS_BogEasy_TrainRestored",-1,1},
    {"NOS_BogEasy_TrainStationState",-1,63},
    {"NOS_BogEasy_TugboatQuest_HasRealPart",-1,63},
    {"NOS_BogEasy_VIPPassGot",-1,15},
    // TRT
    {"TRT_AbeDestroyed",-1,1},
    {"TRT_BeetleDoorPainted",-1,1},
    {"TRT_BlotDioramaState",-1,63},
    {"TRT_BlotPartsDestroyed",-1,1},
    {"TRT_BlotResolution",-1,15},
    {"TRT_BlotRevealed",-1,1},
    {"TRT_BlotworxResolved",-1,15},
    {"TRT_BunnyQuest_Count",-1,127},
    {"TRT_ClockDestroy",-1,15},
    {"TRT_ClockFaceBroken",-1,1},
    {"TRT_ClockFaceDone",-1,1},
    {"TRT_ClockFaceStage",-1,63},
    {"TRT_ClockLeftArmHacked",-1,1},
    {"TRT_ClockRestore",-1,15},
    {"TRT_ClockRightArmHacked",-1,1},
    {"TRT_DestroyedBlotHands",-1,15},
    {"TRT_DioramaDestroyedBlot",-1,15},
    {"TRT_DioramaDestroyedClock",-1,15},
    {"TRT_DioramaDestroyedDoc",-1,15},
    {"TRT_DocDestroy",-1,15},
    {"TRT_DocGlobePower",-1,15},
    {"TRT_DocGlobeState",-1,63},
    {"TRT_DocGlobeSupports",-1,15},
    {"TRT_DocRestore",-1,15},
    {"TRT_DocSpawnDoorOpen1",-1,1},
    {"TRT_DocSpawnDoorOpen2",-1,1},
    {"TRT_FreeClockGremlin",-1,15},
    {"TRT_ShockerDefeated",-1,1},
    {"TRT_TowerComplete",-1,1},
    // Autotopia
    {"Autotopia_BunnyQuest_Count",-1,127},
    {"Autotopia_CarTireTot",-1,127},
    {"Autotopia_Core_State",-1,63},
    {"Autotopia_CostumeCaveOpen",-1,15},
    {"Autotopia_Garage_Opened",-1,1},
    {"Autotopia_GildaQualified",-1,15},
    {"Autotopia_QuestTires01",-1,63},
    {"Autotopia_QuestTires02",-1,63},
    {"Autotopia_QuestTires03",-1,63},
    {"Autotopia_QuestTires04",-1,63},
    {"Autotopia_Siphon01",-1,15},
    {"Autotopia_Siphon02",-1,15},
    {"Autotopia_Siphon03",-1,15},
    // VTL_Oasis
    {"VTL_Oasis_BlackPearlObtained",-1,1},
    {"VTL_Oasis_BlackPearlPlaced",-1,1},
    {"VTL_Oasis_BlackPearlStolen",-1,15},
    {"VTL_Oasis_BlotlingRoundUp_State",-1,63},
    {"VTL_Oasis_BlotlingsQuest_State",-1,63},
    {"VTL_Oasis_CompassObtained",-1,1},
    {"VTL_Oasis_CraneDecision",-1,15},
    {"VTL_Oasis_CrowsNestFullyBuilt",-1,15},
    {"VTL_Oasis_CrowsNestLifted",-1,15},
    {"VTL_Oasis_CrowsNestState",-1,63},
    {"VTL_Oasis_DaisyQuest_Step",-1,63},
    {"VTL_Oasis_ExitDoorsReprogramGlobal",-1,15},
    {"VTL_Oasis_FakeHook_Complete",-1,1},
    {"VTL_Oasis_FakeHook_Count",-1,127},
    {"VTL_Oasis_FakeHook_Hat",-1,15},
    {"VTL_Oasis_FakeHook_Hook",-1,15},
    {"VTL_Oasis_FakeHook_Sword",-1,15},
    {"VTL_Oasis_GaveClothesToSmee",-1,15},
    {"VTL_Oasis_HooksMapObtained",-1,1},
    {"VTL_Oasis_HooksTreasureObtained",-1,1},
    {"VTL_Oasis_LeversFlipped",-1,15},
    {"VTL_Oasis_PracticalPig_PlanStep",-1,15},
    {"VTL_Oasis_ThreePigsQuest_Donated",-1,63},
    {"VTL_Oasis_ThreePigsQuest_OsTownPhone",-1,63},
    {"VTL_Oasis_ThreePigsQuest_RealWorldFiddle",-1,63},
    {"VTL_Oasis_ThreePigsQuest_StoreBoughtFiddle",-1,63},
    {"VTL_Oasis_TikiSamsTunnelOpen",-1,15},
    {"VTL_Oasis_TrainQuest_DebrisCleared",-1,63},
    {"VTL_Oasis_TrainRestored",-1,1},
    {"VTL_Oasis_TrainStationState",-1,63},
    // LMR
    {"LMR_GeneratorStatus01",-1,15},
    {"LMR_GeneratorStatus02",-1,15},
    {"LMR_GeneratorStatus03",-1,15},
    {"LMR_TheAttic_Generator01",-1,15},
    {"LMR_TheAttic_Generator02",-1,15},
    {"LMR_TheAttic_Generator03",-1,15},
    {"LMR_TheAttic_VaultState",-1,63},
    {"LMR_VaultThinned",-1,15},
};
inline constexpr unsigned storyCount=sizeof(storyKeys)/sizeof(*storyKeys);
inline constexpr const char* sceneFlags[]={
#include "scene_flags.inc"
};
inline constexpr unsigned sceneCount=sizeof(sceneFlags)/sizeof(*sceneFlags);
static_assert(sceneCount<=192);
// Two bits per entrance flag. Zero is absent, one through three
// represent native values -1, 0, 1. A missing flag never clears a save.
struct SceneFlags {
    uint32_t bits[12]{};
    bool record(unsigned i,int v) {
        if (i>=sceneCount || v<-1 || v>1) return false;
        const unsigned shift=(i%16)*2;
        bits[i/16]=(bits[i/16]&~(3u<<shift))|(unsigned(v+2)<<shift);
        return true;
    }
    int read(unsigned i) const {
        if (i>=192) return -2;
        return int((bits[i/16]>>((i%16)*2))&3)-2;
    }
    // Load scripts consume entrance flags before the first valid spawn.
    // A following guest must see the same initial values. Preserve missing
    // markers as missing rather than importing post-intro state for them.
    SceneFlags atEntrance(const SceneFlags& before) const {
        auto result=*this;
        for (unsigned i=0;i<sceneCount;++i)
            if (read(i)!=-2 && before.read(i)!=-2) result.record(i,before.read(i));
        return result;
    }
    bool valid(bool host) const {
        if (!host) for (auto w:bits) if (w) return false;
        for (unsigned i=sceneCount;i<192;i++) if (read(i)!=-2) return false;
        return true;
    }
    bool operator==(const SceneFlags&) const = default;
};
struct StoryMask {
    uint32_t word[(storyCount+31)/32]{};
    bool has(unsigned i) const {return (word[i/32]&(1u<<(i%32)))!=0;}
    void set(unsigned i) {word[i/32]|=1u<<(i%32);}
    explicit operator bool() const {
        for(auto n:word) if(n) return true;
        return false;
    }
    bool operator==(const StoryMask&) const = default;
};
// The native globals are shorts. Validate before narrowing at capture and
// sign-extend before writing back. The mask distinguishes zero from absent.
struct StoryState {
    StoryMask present{};
    uint32_t phaseStarted{};
    int8_t value[storyCount]{};
    uint8_t reserved{};
    SceneFlags scenes{};
    static bool allowed(unsigned i,int v) {
        return i<storyCount && v>=storyKeys[i].low && v<=storyKeys[i].high;
    }
    void record(unsigned i,int16_t v) {
        if (allowed(i,v)) {present.set(i);value[i]=int8_t(v);}
    }
    bool valid(bool fromHost) const {
        if (reserved || phaseStarted>1 || (!fromHost && (present || phaseStarted)) || !scenes.valid(fromHost)) return false;
        if constexpr (storyCount%32) {
            if (present.word[storyCount/32]>>(storyCount%32)) return false;
        }
        for (unsigned i=0;i<storyCount;i++)
            if (present.has(i) ? !allowed(i,value[i]) : value[i]!=0) return false;
        return true;
    }
    bool operator==(const StoryState&) const = default;
};
static_assert(storyCount==355 && sizeof(StoryState)==456);
}
