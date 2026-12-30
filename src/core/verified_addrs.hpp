#pragma once
#include <cstdint>

namespace em2dx::addrs {

// Verified against DEM2_unpacked.exe (image_base = 0x00400000).
// Always locate via pattern scan / base delta when ASLR is enabled.
constexpr uintptr_t kImageBase = 0x00400000;

// SaveGameManager::SaveGame_InitialModule::Serialize(Archive&, SaveFlags)
// Prologue: 56 8B F1 8B 46 04 85 C0 74 40
// Serializes StartNewGame (+0x01), NumPlaythroughs (+0x04), Started (+0x02)
constexpr uintptr_t kSaveGameInitialSerialize = 0x00974A20;

// animations.chf loader entry
// Prologue: 83 EC 14 56 57 33 F6 56 68 A0 54 2C 01
constexpr uintptr_t kAnimationsChfLoad = 0x00B6D160;
constexpr uintptr_t kChfQueue = 0x00B6D320;
constexpr uintptr_t kChfDecode = 0x00B6D440;
constexpr uintptr_t kChfCount = 0x0142866C;
constexpr uintptr_t kChfTable = 0x01428688;
constexpr uintptr_t kChfNextReady = 0x00B6D4A0;
constexpr uintptr_t kChfSample = 0x00B6DB40;

// SceneApp::IScriptSaveEndGame (registered as Lua "SaveEndGame" at 0x00F2B258)
constexpr uintptr_t kIScriptSaveEndGame = 0x00ECE310;

// CostumeManager global singleton pointer
constexpr uintptr_t kCostumeManagerPtr = 0x0143B8DC;

// Verified string xref anchors for remaining hook discovery:
constexpr uintptr_t kNiSkinInstanceStr = 0x011FDBC8;   // xrefs: 0x004A83A4, 0x004A87A5
constexpr uintptr_t kGetCurrentCostumeStr = 0x013080B4; // xref:  0x00F138F8
constexpr uintptr_t kCleanLoadLevelStr = 0x012A326C;    // xrefs: 0x00A3F4D0, 0x00EC7D45, 0x00F2B206, 0x00FD0406
constexpr uintptr_t kYensidsLabStartStr = 0x012FDAF4;   // xrefs: 0x00ED52BE, 0x00ED52C5, 0x00FF25C3
constexpr uintptr_t kCostumePakSuffixStr = 0x01307C10;  // xref:  0x00F1207E
constexpr uintptr_t kGetCostumeStr = 0x01319CC8;        // xrefs: 0x00FDD4FD, 0x00FE19ED
constexpr uintptr_t kConfigFilesIniStr = 0x013228F4;    // xref:  0x0101901C
constexpr uintptr_t kFrameRateStr = 0x01307954;         // xref:  0x00F0DC5D
constexpr uintptr_t kCostumeManagerCtor = 0x00F13CF0;   // fixed from 0x00F13CF1 (called from 0x00ED62F6, alloc 0x5C)
constexpr uintptr_t kNiAppInstancePtr = 0x01431EF0;     // NiApplication::ms_pkApplication
constexpr uintptr_t kWorldInstancePtr = 0x01415928;     // MouseTrap::World singleton ptr
constexpr uintptr_t kSceneAppGetFrameRate = 0x00EC6390; // fixed (+5 from int3 padding)
constexpr uintptr_t kSceneAppGetAvgFrameRate = 0x00EC63A0;
constexpr uintptr_t kSceneAppGetFrameComputeTime = 0x00EC63B0;

// Verified by re-igc-gremlin (docs/re_hooks_report.md):
constexpr uintptr_t kNiCalcBoneMatricesInner = 0x0042C010;  // __cdecl
constexpr uintptr_t kNiCalcBoneMatricesExec = 0x0042C0E0;   // __thiscall (ret 4)
constexpr uintptr_t kNiSkinInstanceUpdateBound = 0x004903E0;// __thiscall
constexpr uintptr_t kCreateDialogScriptObject = 0x00997650; // __cdecl (input+0x08 -> speakerName)
constexpr uintptr_t kNiAppMeasureTime = 0x00CE71D0;         // __thiscall (ret 4, m_fMinFramePeriod @ +0x84)
constexpr uintptr_t kNiAppSetMaxFrameRate = 0x00CE9250;     // __thiscall (ret 4, called with 30.0f @ 0x00ED3DF2)
constexpr uintptr_t kNiAppMainLoop = 0x00CE92E0;            // __thiscall

constexpr const char* kSigNiAppSetMaxFrameRate = "D9 05 ?? ?? ?? ?? D9 44 24 04 D8 D1 DF E0 DD D9";
constexpr const char* kSigCreateDialogScriptObject = "83 EC 34 55 56 57 8B 7C 24 44 8B 07 33 F6";
constexpr const char* kSigNiCalcBoneMatricesInner = "81 EC 08 01 00 00 53 56 8B B4 24 14 01 00 00 57";

// Verified in docs/costume_ngp_re.md (mask ASLR-relocated global addr at +2..+5):
constexpr uintptr_t kCostumeIsPieceUnlocked = 0x00F12760; // __thiscall (ret 8)
constexpr const char* kSigCostumeIsPieceUnlocked = "51 A1 ?? ?? ?? ?? 53 8D 54 24 04 52 8B 54 24 10";
constexpr uintptr_t kCostumeGetPackName = 0x00F12000;     // __thiscall (ret 8)
constexpr const char* kSigCostumeGetPackName = "51 8B 4C 24 0C 56 85 C9 75 13 8B 74 24 0C 51 8B";

// Hardcoded push imm32 bucket sizes inside CostumeManager::ctor (0x00F13CF0):
// costumeSet0: 68 C0 B2 05 00 (373,440 B) | costumeSet1: 68 C0 68 06 00 (420,032 B)
constexpr uintptr_t kCostumeSet0PushImm = 0x00F13DC6;
constexpr uintptr_t kCostumeSet1PushImm = 0x00F13DDC;
constexpr uint32_t kExpandedCostumeHeapBytes = 0x00400000u; // 4 MB per player

// Exact verified byte signatures for runtime safety:
constexpr const char* kSigSaveGameInitialSerialize = "56 8B F1 8B 46 04 85 C0 74 40";
constexpr const char* kSigAnimationsChfLoad = "83 EC 14 56 57 33 F6 56 68 A0 54 2C 01";
constexpr const char* kSigIScriptSaveEndGame = "83 EC 60 8B 44 24 64 56 57 8D 4C 24 10";

} // namespace em2dx::addrs
