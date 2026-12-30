#pragma once
#include <cstdint>

namespace em2dx::scene {
// Live compositor kernels. Registered pairs replace both stages. Keep depth,
// stencil, blending and sampler state for each fragment in submission order.
// Dispatch only on complete pixel instruction IDs, including declarations.
inline const char* fragment_entry(uint64_t id) {
    switch (id) {
    case 0xe948c28b67b14bf8ull: return "remoteBeam";
    case 0x5cf0c04b11a4ec25ull: return "postFxaaCopy";
    case 0xe5ad93df0c7441beull: return "postFxaa";
    case 0x9635a610940aba84ull: return "postGrade";
    case 0xc17be6fff9a5d396ull: return "postMinZ";
    case 0x15d0e665bd144f21ull: return "postOnlyZ";
    case 0x77bea8aec3351326ull: return "postColorZ";
    case 0x1b08646a66a3adc3ull: return "postBehind";
    case 0x23688c313b76abf3ull: return "postCopy";
    case 0xd980cb259cf5fb8dull: return "postOpaque";
    case 0x6460b298215bbb9bull: return "bloomCombine";
    case 0x678ef4dac25ae5c9ull: return "bloomBlur";
    case 0xab38fb6163fc0857ull: return "bloomExtract";
    case 0x52ecb887281b1529ull: return "toonDepth";
    case 0xd4e934f3f219753bull: return "toonMask";
    case 0x623ccdc90be33692ull: return "poolOpaque";
    case 0x30e40709c94f6c9bull: return "poolAlpha";
    case 0x80fa8ba0d0922891ull: return "poolAlphaTint";
    case 0x2bf9c4c5d09726f3ull: return "poolTint";
    case 0x80b88fda0cb46330ull: return "poolGuardian";
    case 0x7b9cdbde153eb7abull: return "poolRefract";
    case 0x2058b5ea4711f1d8ull: return "skyAurora";
    case 0x134a4aef288cc653ull: return "skyFog";
    case 0x04d8da64400cc3b0ull: return "skyFogPixel";
    case 0x57fe2d440bcff648ull: return "screenDistortion";
    case 0x61c1fba4bb3a0e7aull: return "envCull";
    case 0xd1fa994d87c8aa31ull: return "envProjected";
    case 0x4b9350028f3af299ull: return "envProjectedDepth";
    case 0x3246be979f44e326ull: return "envRedDepth";
    case 0x0ccb018785683694ull: return "envRed";
    case 0xb58085f3b6f1750eull: return "envUVDepth";
    case 0x2edd36e0e4f31a5dull: return "envUV";
    case 0x539a60356195f304ull: return "shellOuter";
    case 0xbb8727da306a1e3eull: return "shellInner";
    case 0x682bbf696c1c0cfcull: return "shellMasked";
    case 0xdf768ed5a473746aull: return "shellBase";
    case 0xd44a4b1226a2255cull: return "iconThreshold";
    case 0x5ae27291bd3ab2ecull: return "iconTransform";
    case 0x38d32caf024aad8aull: return "platformPrompt";
    case 0x598efa94c713aa56ull: return "projectorScreen";
    case 0xdd7e26f3d10e26caull: return "glassBaked";
    case 0x68f83723fd062cc1ull: return "glassPoint";
    case 0x616a9305b0aa892aull: return "glassSpot";
    case 0xe0d9c78d06dae03eull: return "glassDL";
    case 0xe26dd200a9b2d047ull: return "opaqueBlack";
    case 0x5806e2adeb7fed0full: return "simpleLit";
    case 0x3d7a25a549baa3c0ull: return "lightRay";
    case 0xa388708ffdb3573aull: return "maskedTint";
    case 0x92fa5d03534b0339ull: return "indirectMask";
    case 0x05643c249c0bbb55ull: return "indirectVertexMask";
    case 0x22244c27919ae8e6ull: return "depthColor";
    case 0x24a5b5cadc67347full: return "maskedDepth";
    case 0xf80c2f7f28c48defull: return "alphaWaveDepth";
    case 0x5166b30bb044dc30ull: return "alphaStencilEdge";
    case 0xd7aedfe34c3432cdull: return "simpleVertexColor";
    case 0x5f71ec4ddfaaad8aull: return "simpleBlendNoDepth";
    case 0x1343d7cda9240f57ull: return "paintTubeTransition";
    case 0x982eef90f7758d0aull: return "glintTransitionDepth";
    case 0xfdb42e279cc82f1full: return "hose";
    case 0x7e2db7f499734637ull: return "hoseAdd";
    case 0x79dda142bd495b06ull: return "sprite";
    case 0x79b7d406f4af840cull: return "glitter";
    case 0xc6090f6e06f08780ull: return "glitterSoft";
    case 0xb7fc60e4e5695b06ull: return "sprite";
    case 0x4d2642c59572b591ull: return "dual";
    case 0xc3c50283b5f9ea2aull: return "rgba";
    case 0xcfef9bbca4cea89full: return "tinted";
    case 0x4552ae20748fbabeull: return "refract";
    case 0x40f0487bfd7aedf3ull: return "projectedGradient";
    case 0xc51df18a0f8a9d94ull: return "gradient";
    case 0x45b12b690f35365dull: return "softSprite";
    case 0xab206f217c35365dull: return "softSprite";
    case 0xa8841eafff0d507bull: return "softRGBA";
    case 0x3c8f7a2e5260a5a5ull: return "sketch";
    case 0x3ebcfb3de0154a96ull: return "paintEdge";
    case 0x3db7ae03ddd4609aull: return "outline";
    case 0xb50c754797b0a46dull: return "distort";
    case 0x6ca9ed60f43702bdull: return "accumulate";
    case 0xd9c1a592152576f7ull: return "paintScreen";
    case 0x1b42a42311d81e07ull: return "thresholdSoft";
    case 0x3b2e0fe29df2620cull: return "brightSoft";
    case 0x49be20ab3def45a3ull: return "bright";
    case 0xa47fc508dc1ab675ull: return "propAlphaBloom";
    case 0xf8f856ca4601a85cull: return "propBloom";
    case 0x60854344957dd3c4ull: return "envBloom";
    case 0xfcf0c19cb80c07c5ull: return "vertexBloom";
    case 0x16abf2c54844ec25ull: return "opaqueTexture";
    case 0x436950487ad09b01ull: return "paletteSoft";
    case 0x972bf5ce878f2b7eull: return "palette";
    case 0x5c2b0d22d3488e4full: return "caustics";
    case 0x4e8ccf806ea68271ull: return "liquidAdd";
    case 0x2ad6f792be337038ull: return "liquidMask";
    case 0x162b131b7ef4e8eeull: return "beetleworxGlow";
    case 0xb19d8e722bd8d467ull: return "reflectedGlow";
    case 0x2ffa3b988c403033ull: return "actorGlow";
    case 0xb7b8d494eb92b841ull: return "actorGlowColorFirst";
    case 0xc307443f5676eab2ull: return "simpleLightFloor";
    case 0x7b6f992711265466ull: return "doubleScroll";
    case 0x3c7f3cafdac46aeeull: return "doubleScrollAdd";
    case 0x94895fede77006f1ull: return "doubleScrollSoft";
    case 0x68257c7a4c8cd7e4ull: return "doubleScrollDepth";
    case 0x7ec62dadda155105ull: return "doubleScrollCutout";
    case 0xfb3346f53ab5d91eull: return "tripleScroll";
    case 0xb64df925cdd70f67ull: return "tripleScrollSoft";
    case 0x546e232d8770f09full: return "tripleScrollDepth";
    case 0xac9e4736a9e0f047ull: return "tripleScrollCutout";
    case 0x95a8d7e82a2586ecull: return "singleScroll";
    case 0x5db8e2b2c43c570bull: return "diffuseMask";
    case 0x9a5b30290e46570bull: return "transformedDiffuseMask";
    case 0x53fd4c19398456e7ull: return "alphaGradientAdd";
    case 0xbc3681a1026a5ba5ull: return "centeredDiffuseMask";
    case 0x8f6a428cfcdc90eeull: return "dualMaskCutout";
    case 0xaa31bef68377c01bull: return "paletteScrollAdd";
    case 0x98c784f6fe64b591ull: return "compositeOpacity";
    case 0xc5f71ec87b911937ull: return "haloFade";
    case 0x62647adac248cf29ull: return "animatedMaskFade";
    case 0xd68cea597898c6e7ull: return "maskFade";
    case 0x789a10f8c64cfcf6ull: return "maskGold";
    case 0x8bd1db1e490288aeull: return "maskColorAdd";
    case 0x340bd7fa9b192da4ull: return "maskBoost";
    case 0x9d11e58092de33faull: return "texturedThreshold";
    case 0x7ba3e6aaaf79af2eull: return "cutoutDepth";
    case 0x9534ea1459deea65ull: return "cutoutColor";
    case 0xca656d933764645aull: return "thresholdMask";
    case 0x9bf0b9eb5ec264fcull: return "liquidWarp";
    case 0x4dbaafeb33868388ull: return "liquidWarpColor";
    case 0x25497e5e4f6e03cfull: return "dragonGlow";
    case 0x75a77b43ec101c26ull: return "flashRamp";
    case 0xf941ab1651cdc253ull: return "spriteThreshold";
    case 0xac6fedadc0f01309ull: return "tronGlow";
    case 0xcf4fc6e843f5416full: return "actorAlphaGlow";
    case 0xe4b956bac9de96fdull: return "flameSmoke";
    case 0x87a9c07e4ed25de1ull: return "paletteScroll";
    case 0x6011187133e58666ull: return "scrollSoftEdge";
    case 0x7d02d20346444f42ull: return "scrollThresholdDepth";
    case 0x5a750a415caaa80dull: return "scrollThresholdColor";
    case 0xed054d02db19ea2aull: return "scrollVertexTint";
    case 0x165c9d5c90e7d6cfull: return "envVertexAlpha";
    case 0xae379e162aada983ull: return "splatParticle";
    case 0xd6492a0893ed6802ull: return "haloTint";
    case 0x78bb837178b9856bull: return "splatDecal";
    case 0xdc6c5eea6f824932ull: return "splatDecalSimple";
    case 0xc4154568deb74fcfull: return "distortionMap";
    case 0x0832d7a5c5f6bb11ull: return "simpleDepth";
    default: return nullptr;
    }
}
struct StagePair { uint64_t pixel,vertex; const char* entry; };
inline constexpr StagePair stagePairs[]={
    {0xe948c28b67b14bf8ull,0x1954a6870280d81eull,"remoteVS"},
    {0x5cf0c04b11a4ec25ull,0x09dca870f8e2abebull,"postFxaaVS"},
    {0xe5ad93df0c7441beull,0x09dca870f8e2abebull,"postFxaaVS"},
    {0x9635a610940aba84ull,0x4657372ac1b22476ull,"bloomQuadVS"},
    {0xc17be6fff9a5d396ull,0xbc97ceedc2d241e4ull,"postMinVS"},
    {0x15d0e665bd144f21ull,0xab8fd19cbb1bf636ull,"inkScreenVS"},
    {0x77bea8aec3351326ull,0xab8fd19cbb1bf636ull,"inkScreenVS"},
    {0x1b08646a66a3adc3ull,0xab8fd19cbb1bf636ull,"inkScreenVS"},
    {0x23688c313b76abf3ull,0xab8fd19cbb1bf636ull,"inkScreenVS"},
    {0xd980cb259cf5fb8dull,0xab8fd19cbb1bf636ull,"inkScreenVS"},
    {0x6460b298215bbb9bull,0x4657372ac1b22476ull,"bloomQuadVS"},
    {0x678ef4dac25ae5c9ull,0xcc3a697a2ebf1943ull,"bloomBlurVS"},
    {0xab38fb6163fc0857ull,0x4657372ac1b22476ull,"bloomQuadVS"},
    {0x52ecb887281b1529ull,0x73a671e29e3c5b3eull,"toonDepthVS"},
    {0xd4e934f3f219753bull,0x60305c0ff383b1d4ull,"toonMaskVS"},
    {0x3ebcfb3de0154a96ull,0xc5bf75554f57b894ull,"toonEdgeVS"},
    {0xb50c754797b0a46dull,0x7c69ce4a0e132283ull,"toonDistortVS"},
    {0x3c8f7a2e5260a5a5ull,0xd6c2639fceb76601ull,"toonSketchVS"},
    {0x3db7ae03ddd4609aull,0xbb4ae1d21850bc38ull,"toonOutlineVS"},
    {0x6ca9ed60f43702bdull,0x73ea495665ada2e3ull,"inkThinBillboardVS"},
    {0x6ca9ed60f43702bdull,0xe10206aaa67b9f28ull,"inkThinVS"},
    {0x6ca9ed60f43702bdull,0x719718f5096ce737ull,"inkBillboardVS"},
    {0x6ca9ed60f43702bdull,0x9a78c010f33ece44ull,"inkVS"},
    {0xd9c1a592152576f7ull,0xab8fd19cbb1bf636ull,"inkScreenVS"},
    {0xfdb42e279cc82f1full,0x7a7f823f5b3cad3dull,"hoseVS"},
    {0xfdb42e279cc82f1full,0xab9d5d6c82c5b006ull,"hoseBillboardVS"},
    {0x7e2db7f499734637ull,0x7a7f823f5b3cad3dull,"hoseVS"},
    {0x7e2db7f499734637ull,0xab9d5d6c82c5b006ull,"hoseBillboardVS"},
    {0x623ccdc90be33692ull,0x96fc4b6b52438563ull,"poolVS"},
    {0x30e40709c94f6c9bull,0x96fc4b6b52438563ull,"poolVS"},
    {0x80fa8ba0d0922891ull,0x96fc4b6b52438563ull,"poolVS"},
    {0x2bf9c4c5d09726f3ull,0x96fc4b6b52438563ull,"poolVS"},
    {0x80b88fda0cb46330ull,0x372c26e3575ab54eull,"poolGuardianVS"},
    {0x7b9cdbde153eb7abull,0xf806eed4a71b5c00ull,"poolRefractVS"},
    {0x2058b5ea4711f1d8ull,0x91fefa8e13862682ull,"skyAuroraVS"},
    {0x134a4aef288cc653ull,0xfbece6d9dcce7f07ull,"skyFogVS"},
    {0x04d8da64400cc3b0ull,0x0d7f4389e1c57943ull,"skyFogPixelVS"},
    {0x57fe2d440bcff648ull,0x19538d026a92a14full,"distortionVS"},
    {0x598efa94c713aa56ull,0x51915fbe5dca9a35ull,"projectorVS"},
    {0xdd7e26f3d10e26caull,0xba726489f0c53864ull,"glassBakedVS"},
    {0x68f83723fd062cc1ull,0xab1ce4727bff9f01ull,"glassPointVS"},
    {0x616a9305b0aa892aull,0x2047b212c00b0d24ull,"glassSpotVS"},
    {0xe0d9c78d06dae03eull,0xbd543767d506d408ull,"glassVS"},
    {0x61c1fba4bb3a0e7aull,0x0425c83267a7bb6eull,"envRigidVS"},
    {0xd1fa994d87c8aa31ull,0x25423be7911da32eull,"envBillboardVS"},
    {0xd1fa994d87c8aa31ull,0x0425c83267a7bb6eull,"envRigidVS"},
    {0x4b9350028f3af299ull,0x82afc82c59a9ced8ull,"envBillboardDepthVS"},
    {0x4b9350028f3af299ull,0x9785cdc523826624ull,"envRigidDepthVS"},
    {0x3246be979f44e326ull,0x82afc82c59a9ced8ull,"envBillboardDepthVS"},
    {0x3246be979f44e326ull,0x9785cdc523826624ull,"envRigidDepthVS"},
    {0x0ccb018785683694ull,0x25423be7911da32eull,"envBillboardVS"},
    {0x0ccb018785683694ull,0x0425c83267a7bb6eull,"envRigidVS"},
    {0xb58085f3b6f1750eull,0x1542813739257fceull,"envUVBillboardDepthVS"},
    {0xb58085f3b6f1750eull,0xb98c50ee5284e614ull,"envUVRigidDepthVS"},
    {0x2edd36e0e4f31a5dull,0xbd2e31312e644809ull,"envUVBillboardVS"},
    {0x2edd36e0e4f31a5dull,0x20a8daa26b6d9cdeull,"envUVRigidVS"}
};
// Slot zero is reserved for position-only coverage. A registered
// pixel program must never run with an unrecognized vertex layout.
inline const char* ride_glass_fragment(uint64_t id, const char* fallback) {
    if (id==0xe0d9c78d06dae03eull) return "worldRideGlass";
    return fallback;
}
inline const char* lighting_fragment(uint64_t id,const char* entry,bool world) {
    if (world && id==0x623ccdc90be33692ull) return "worldPoolOpaque";
    if (world && id==0x30e40709c94f6c9bull) return "worldPoolAlpha";
    if (world && id==0x80fa8ba0d0922891ull) return "worldPoolAlphaTint";
    if (world && id==0x2bf9c4c5d09726f3ull) return "worldPoolTint";
    if (world && id==0x80b88fda0cb46330ull) return "worldPoolGuardian";
    if (world && id==0x7b9cdbde153eb7abull) return "worldPoolRefract";
    if (world && id==0xdd7e26f3d10e26caull) return "worldGlassBaked";
    if (world && id==0x68f83723fd062cc1ull) return "worldGlassPoint";
    if (world && id==0x616a9305b0aa892aull) return "worldGlassSpot";
    if (world && id==0xe0d9c78d06dae03eull) return "worldGlassDL";
    if (world && id==0x5166b30bb044dc30ull) return "worldAlphaStencilEdge";
    if (world && id==0xe948c28b67b14bf8ull) return "worldRemote";
    if (world && id==0xe5ad93df0c7441beull) return "worldFxaa";
    if (world && id==0x1343d7cda9240f57ull) return "worldTube";
    if (world && id==0x3ebcfb3de0154a96ull) return "worldPaintEdge";
    if (world && id==0x3db7ae03ddd4609aull) return "worldOutline";
    if (world && id==0x3c8f7a2e5260a5a5ull) return "worldSketch";
    return entry;
}
inline constexpr bool paired_pixel(uint64_t pixel) {
    for (const auto& pair:stagePairs) if (pair.pixel==pixel) return true;
    return false;
}
inline constexpr unsigned paired_slot(uint64_t pixel,uint64_t vertex) {
    unsigned slot=0;
    for (const auto& pair:stagePairs) {
        ++slot;
        if (pair.pixel==pixel && pair.vertex==vertex) return slot;
    }
    return 0;
}
inline constexpr uint64_t positionOnlyId=0x64b928dcaeaf2452ull;
// Gen3_StatEnv_Env_Alpha_DL is shared by the switch bowls, batteries,
// travel tube, shock shields and the pipe shells. Only the seven pipe NIFs
// in Rainbow Falls use this pair of material constants (PS c8 and c9).
inline constexpr bool pipe_glass_material(float power,float strength) {
    return power>138.224f && power<138.226f && strength>2.4582f && strength<2.4585f;
}
inline constexpr uint64_t pipe_glass_vertex(uint64_t pixel) {
    switch (pixel) {
    case 0x2147a0eec71ddab7ull: case 0x35a3e8114a918eaeull: return 0x45dbd68a0cb562caull;
    case 0x02548b9ddbec86ccull: case 0x86cefbe17d9d32eeull: return 0xf171ff75f959a010ull;
    case 0xc886509eddedede1ull: case 0xf21cc2eeae12fd67ull: return 0x19e5c46aebaff81eull;
    case 0xb853f3760c78a566ull: case 0x973335108d0df669ull: return 0x8b20886a86261138ull;
    default: return 0;
    }
}
inline constexpr bool pipe_glass_candidate(uint64_t pixel) {
    return pipe_glass_vertex(pixel)!=0;
}
// FTL_electricBall_01a and 01b. Both glass meshes carry 705 indices,
// 157 positions and specPower/specStrength at c8.x and c9.x.
inline bool electric_shell(unsigned tris,unsigned vertices,float power,float strength) {
    return tris==235 && vertices==157 && power==20.f && strength==.5f;
}
inline const char* ball_glass(uint64_t pixel,uint64_t vertex) {
    if (!vertex || pipe_glass_vertex(pixel)!=vertex) return nullptr;
    if (pixel==0x35a3e8114a918eaeull) return "worldBallFade";
    if (pixel==0x86cefbe17d9d32eeull) return "worldBallFade0";
    if (pixel==0xf21cc2eeae12fd67ull) return "worldBallFade1";
    if (pixel==0x973335108d0df669ull) return "worldBallFade2";
    return "worldBall";
}
inline const char* pipe_glass(uint64_t pixel,uint64_t vertex,unsigned tris,unsigned verts) {
    if (!vertex || pipe_glass_vertex(pixel)!=vertex) return nullptr;
    // Index count / 3 and maximum index + 1 from the glass NiDataStreams.
    constexpr unsigned shells[][2]={{112,75},{196,120},{336,196},{126,82},
        {144,145},{20,22},{16,18},{16,20},{32,30},{48,36},{48,40},{49,41},
        {64,50},{80,54},{80,60},{80,65},{128,96}};
    for (auto& m:shells) if (m[0]==tris && m[1]==verts) {
        if (pixel==0x35a3e8114a918eaeull) return "worldPipeFade";
        if (pixel==0x86cefbe17d9d32eeull) return "worldPipeFade0";
        if (pixel==0xf21cc2eeae12fd67ull) return "worldPipeFade1";
        if (pixel==0x973335108d0df669ull) return "worldPipeFade2";
        return "worldPipe";
    }
    return nullptr;
}
// Gen3_LiquidPool_Alpha also draws ordinary water. Match the five upper
// sheets and their ten splash/cover meshes, then verify the animated LUT.
inline const char* falls_fragment(uint64_t pixel,uint64_t vertex,unsigned tris,unsigned verts,bool world) {
    if (!world || pixel!=0x30e40709c94f6c9bull || vertex!=0x96fc4b6b52438563ull) return nullptr;
    constexpr unsigned meshes[][2]={{93,68},{82,61},{105,75},{90,60},{112,75},
        {30,24},{56,41},{20,18},{35,28},{40,30},{60,42},{44,32},{43,31}};
    for (auto& m:meshes) if (m[0]==tris && m[1]==verts) return "worldFalls";
    return nullptr;
}
inline const char* world_particle(uint64_t pixel,uint64_t vertex,unsigned tris,unsigned vertices) {
    // NiPS expanded quads only. Single cursor and input glyph quads use
    // the same shader family. Leave arbitrary strips and meshes alone.
    if (tris<4 || (tris&1) || vertices/2!=tris || (vertices&1)) return nullptr;
    if (pixel==0xb7fc60e4e5695b06ull && vertex==0xd425db43313b968eull) return "worldCloud";
    if (pixel==0xb7fc60e4e5695b06ull && vertex==0x45c3c99da5e6ce26ull) return "worldCloud";
    if (pixel==0xab206f217c35365dull && vertex==0x2b32f7916062cafeull) return "worldCloudSoft";
    if (pixel==0xab206f217c35365dull && vertex==0x1c03a80be4a6314aull) return "worldCloudSoft";
    if (pixel==0x8f6a428cfcdc90eeull && vertex==0x3d0337cb0c6d42acull) return "worldSpray";
    if (pixel==0x8f6a428cfcdc90eeull && vertex==0xd531ef8d269e7f53ull) return "worldSpray";
    if (pixel==0x79b7d406f4af840cull && vertex==0xc4e15316e062e617ull) return "worldGlitter";
    if (pixel==0xc6090f6e06f08780ull && vertex==0x6d686d6435812b7eull) return "worldGlitterSoft";
    return nullptr;
}
inline constexpr bool particle_candidate(uint64_t pixel) {
    return pixel==0xb7fc60e4e5695b06ull || pixel==0xab206f217c35365dull ||
           pixel==0x8f6a428cfcdc90eeull || pixel==0x79b7d406f4af840cull || pixel==0xc6090f6e06f08780ull;
}
// These programs retain their original VS. Match the full pair. The lava
// depth variant has a different pixel ID and never enters this path.
inline const char* world_surface(uint64_t pixel,uint64_t vertex) {
    if (pixel==0x2cb77da7907a5ca7ull && vertex==0x1cc3ff551c2b1399ull) return "moltenLake";
    if (pixel==0x28846b3bd3b69708ull && vertex==0xa4c3883403d105e2ull) return "foundryDeckSingle";
    if (pixel==0xacdf1b6c642ff9f0ull && vertex==0x97a9deb8c6230422ull) return "foundryArmorSingle";
    if (pixel==0x445c948f6faa2434ull && vertex==0x411b9872e729eddcull) return "foundryDeck";
    if (pixel==0x135dd9b9f04eb931ull && vertex==0xf550ef67adbd58f2ull) return "foundryArmor";
    if (pixel==0x5fac0aed87ff7f7eull && vertex==0x55b107f937eac9c9ull) return "worldLava";
    if (pixel==0xf9bf54942987bd6dull && vertex==0x169bb0004763e1edull) return "worldLens";
    return nullptr;
}
inline constexpr char fragment_source[]=R"(
sampler2D a:register(s0);
sampler2D b:register(s1);
sampler2D lookup:register(s2);
float4 k[37]:register(c0);
sampler2D map3:register(s3);
sampler2D map4:register(s4);
sampler2D glassShadow:register(s5);
float4 envMatrix(float4 p,int base) {
    return float4(dot(p,k[base]),dot(p,k[base+1]),dot(p,k[base+2]),dot(p,k[base+3]));
}
float4 envDirection(float3 n,float alpha,int base) {
    float4 d=float4(n,1);
    return float4(dot(d,k[base]),dot(d,k[base+1]),dot(d,k[base+2]),alpha);
}
float4 envUVs(float2 uv,int base) {
    float3 q=float3(uv,1);
    return float4(dot(q,k[base].xyz),dot(q,k[base+1].xyz),
                  dot(q,k[base+2].xyz),dot(q,k[base+3].xyz));
}
void postFxaaVS(float4 p:POSITION0,float2 uv:TEXCOORD0,out float4 pos:POSITION,
                out float2 src:TEXCOORD0,out float2 center:TEXCOORD1,out float4 bounds:TEXCOORD2) {
    pos=envMatrix(p,0);
    src=center=uv;
    bounds=float4(uv-k[4].xy,uv+k[4].xy);
}
float4 postFxaaCopy(float2 uv:TEXCOORD0):COLOR0 {
    return float4(tex2D(a,uv).rgb,1);
}
float4 fxFetch(float2 uv) {
    return tex2Dlod(a,float4(uv,0,0));
}
// Advance along an edge until the luminance departs from its midpoint.
// The final 12-texel extension changes distance only, retaining the last sign.
float3 fxEndpoint(float2 origin,float2 stepUV,float mid,float threshold,float3 channel,float2 margin) {
    float2 cursorUV=origin+stepUV;
    float delta=dot(fxFetch(margin.x>0?clamp(cursorUV,margin,1-margin):cursorUV).rgb,channel)-mid;
    [branch] if(abs(delta)<threshold) {
        cursorUV+=1.5*stepUV;
        delta=dot(fxFetch(margin.x>0?clamp(cursorUV,margin,1-margin):cursorUV).rgb,channel)-mid;
        [branch] if(abs(delta)<threshold) {
            cursorUV+=2*stepUV;
            delta=dot(fxFetch(margin.x>0?clamp(cursorUV,margin,1-margin):cursorUV).rgb,channel)-mid;
            [branch] if(abs(delta)<threshold) {
                cursorUV+=4*stepUV;
                delta=dot(fxFetch(margin.x>0?clamp(cursorUV,margin,1-margin):cursorUV).rgb,channel)-mid;
                if(abs(delta)<threshold) cursorUV+=12*stepUV;
            }
        }
    }
    return float3(cursorUV,delta);
}
float4 fxFilter(float2 uv,bool world) {
    float4 center=fxFetch(uv);
    float3 north=fxFetch(uv+float2(0,k[2].y)).rgb, south=fxFetch(uv+float2(0,k[0].y)).rgb;
    float3 west=fxFetch(uv+k[3].xy).rgb, east=fxFetch(uv+k[1].xy).rgb;
    float3 hi=max(max(north,west),max(east,max(south,center.rgb)));
    float3 span=hi-min(min(north,west),min(east,min(south,center.rgb)));
    bool skip=span.g<max(.0833,.166*hi.g);
    // A saturated paint border can have nearly identical green on both
    // sides. Only extend the search at strong edges skipped by Classic.
    [branch] if(skip && (!world || max(span.r,span.b)<.25)) return center;
    // Do not join opposite borders when the game supplies a wrap sampler.
    float2 margin=world && skip?.5*abs(k[6].zw):0;
    if (world && skip && any(min(uv,1-uv)<2.99*margin)) return center;
    float3 channel=(world && skip)?(span.r>=span.b?float3(1,0,0):float3(0,0,1)):float3(0,1,0);
    float contrast=dot(span,channel), m=dot(center.rgb,channel);
    float n=dot(north,channel), s=dot(south,channel), w=dot(west,channel), e=dot(east,channel);
    float2 texel=k[6].zw;
    float nw=dot(fxFetch(uv-texel).rgb,channel), se=dot(fxFetch(uv+texel).rgb,channel);
    float ne=dot(fxFetch(uv+k[4].xy).rgb,channel), sw=dot(fxFetch(uv+k[5].xy).rgb,channel);
    float vertical=abs((nw+ne)-2*n)+2*abs((w+e)-2*m)+abs((se+sw)-2*s);
    float horizontal=abs((se+ne)-2*e)+2*abs((s+n)-2*m)+abs((nw+sw)-2*w);
    bool alongX=horizontal>=vertical;
    float neg=alongX?n:w, pos=alongX?s:e;
    bool useNeg=abs(neg-m)>=abs(pos-m);
    float mid=.5*(m+(useNeg?neg:pos));
    float threshold=.25*max(abs(neg-m),abs(pos-m));
    float2 normalUV=(alongX?float2(0,texel.y):float2(texel.x,0))*(useNeg?-1:1);
    float2 stepUV=alongX?float2(texel.x,0):float2(0,texel.y);
    float2 origin=uv+.5*normalUV;
    float3 lo=fxEndpoint(origin,-stepUV,mid,threshold,channel,margin);
    float3 high=fxEndpoint(origin,stepUV,mid,threshold,channel,margin);
    float left=alongX?uv.x-lo.x:uv.y-lo.y;
    float right=alongX?high.x-uv.x:high.y-uv.y;
    float nearest=left<right?lo.z:high.z;
    float edge=((nearest<0)!=(m-mid<0))?.5-min(left,right)/(left+right):0;
    float mean=((nw+sw)+(se+ne)+2*((w+e)+(s+n)))*(1.0/12);
    float sub=saturate(abs(mean-m)/contrast);
    sub=sub*sub*(3-2*sub);
    return float4(fxFetch(uv+normalUV*max(edge,.75*(sub*sub))).rgb,world && skip?center.a:center.g);
}
float4 postFxaa(float2 uv:TEXCOORD1):COLOR0 { return fxFilter(uv,false); }
float4 worldFxaa(float2 uv:TEXCOORD1):COLOR0 { return fxFilter(uv,true); }
float4 postGrade(float2 uv:TEXCOORD0):COLOR0 {
    float3 scene=tex2Dlod(a,float4(uv,0,0)).rgb;
    float3 adjusted=((scene-.5)*k[3].x+k[2].x)+.5;
    float luma=dot(adjusted,float3(.299,.587,.114));
    float3 color=lerp(scene,lerp(luma.xxx,adjusted,k[4].x),k[1].x);
    return float4(exp2(log2(abs(color))*k[0].x),1);
}
struct DepthFootprint {
    float2 u:TEXCOORD0;
    float2 v:TEXCOORD1;
    float2 w:TEXCOORD2;
    float2 t:TEXCOORD3;
};
void postMinVS(float2 p:POSITION0,float2 uv:TEXCOORD0,
               out float4 pos:POSITION0,out DepthFootprint taps) {
    pos=float4(p*float2(2,-2)+float2(-1,1)+k[0].xy,0,1);
    taps.u=uv+k[1].xy;
    taps.v=uv+k[2].xy;
    taps.w=uv+k[3].xy;
    taps.t=uv+k[4].xy;
}
float4 postCopy(float2 uv:TEXCOORD0):COLOR0 {
    return tex2Dlod(a,float4(uv,0,0));
}
float4 postOpaque(float2 uv:TEXCOORD0):COLOR0 {
    return float4(postCopy(uv).rgb,1);
}
float4 postBehind(float2 uv:TEXCOORD0):COLOR0 {
    float4 front=postCopy(uv);
    return float4(front.a<=0?tex2Dlod(b,float4(uv,0,0)).rgb:front.rgb,1);
}
float4 postMinZ(DepthFootprint taps,out float depth:DEPTH):COLOR0 {
    float z=min(postCopy(taps.u).r,postCopy(taps.v).r);
    depth=min(min(z,postCopy(taps.w).r),postCopy(taps.t).r);
    return float4(depth.xxx,1);
}
float4 postOnlyZ(float2 uv:TEXCOORD0,out float depth:DEPTH):COLOR0 {
    depth=postCopy(uv).r;
    return 0;
}
float4 postColorZ(float2 uv:TEXCOORD0,out float depth:DEPTH):COLOR0 {
    depth=tex2Dlod(b,float4(uv,0,0)).r;
    return postCopy(uv);
}
)"
R"(// The horizontal and vertical blur share instructions. The preshader
// supplies the six offsets, with the center coordinate left untouched.
void bloomQuadVS(float4 p:POSITION0,float2 uv:TEXCOORD0,
                 out float4 pos:POSITION0,out float2 st:TEXCOORD0) {
    pos=envMatrix(p,0);
    st=uv;
}
struct BloomTaps {
    float2 first:TEXCOORD0;
    float2 second:TEXCOORD1;
    float2 third:TEXCOORD2;
    float2 center:TEXCOORD3;
    float2 fifth:TEXCOORD4;
    float2 sixth:TEXCOORD5;
    float2 last:TEXCOORD6;
};
void bloomBlurVS(float4 p:POSITION0,float2 uv:TEXCOORD0,
                 out float4 pos:POSITION0,out BloomTaps t) {
    pos=envMatrix(p,6);
    float2 origin=uv-k[0].xy;
    t.first=origin;
    t.second=origin+k[1].xy;
    t.third=origin+k[2].xy;
    t.center=uv;
    t.fifth=origin+k[3].xy;
    t.sixth=origin+k[4].xy;
    t.last=origin+k[5].xy;
}
float4 bloomBlur(BloomTaps t):COLOR0 {
    float4 sum=tex2D(a,t.second)*.1;
    sum+=tex2D(a,t.first)*.05;
    sum+=tex2D(a,t.third)*.2;
    sum+=tex2D(a,t.center)*.3;
    sum+=tex2D(a,t.fifth)*.2;
    sum+=tex2D(a,t.sixth)*.1;
    return sum+tex2D(a,t.last)*.05;
}
float4 bloomExtract(float2 uv:TEXCOORD0):COLOR0 {
    float3 scene=tex2D(a,uv).rgb;
    float y=dot(scene,float3(.30,.59,.11));
    float t=saturate((y-k[0].x+.1)*5);
    float3 light=tex2D(b,uv).rgb*k[1].x+scene*(t*t*(3-2*t));
    return float4(light+tex2D(lookup,uv).rgb*k[2].x,1);
}
float4 bloomCombine(float2 uv:TEXCOORD0):COLOR0 {
    return tex2D(b,uv)*k[0].x+tex2D(a,uv)*k[1].x;
}
)"
R"(// Sprites tilt their normal from the facing vector toward the corner.
// The independent pivot shifts position only. Depth fade uses the center.
void envSprite(float3 center,float tilt,float4 shape,float4 corner,float4 axis,int control,
               out float4 position,out float3 direction) {
    float3 up=lerp(normalize(axis.xyz),k[5].xyz,k[control].x);
    float3 face=lerp(k[3].xyz,normalize(k[0].xyz-center*k[control+1].x),k[4].x);
    float3 right=normalize(cross(up,face));
    float3 vertical=cross(face,right);
    float2 size=axis.w*float2(shape.w+shape.z,shape.w-shape.z);
    float3 dx=shape.x*size.x*right+shape.y*size.y*vertical;
    float3 dy=-shape.x*size.y*right+shape.y*size.x*vertical;
    float3 radial=corner.x*dx+corner.y*dy;
    direction=-lerp(face,normalize(radial),tilt);
    float2 pivot=axis.w*shape.xy*corner.zw;
    float3 offset=(pivot.x*shape.w+pivot.y*shape.z)*right+
                  (pivot.y*shape.w-pivot.x*shape.z)*vertical;
    position=float4((center+corner.x*dx)+corner.y*dy-offset,1);
}
)"
R"(// The original normal rows use a homogeneous 1, including translation.
float3 toonRows(float3 p,int base) {
    float4 v=float4(p,1);
    return float3(dot(v,k[base]),dot(v,k[base+1]),dot(v,k[base+2]));
}
// Never bind this pixel program alone. The game writes only UV.xy to
// TEXCOORD0 and position to TEXCOORD1. Reading the missing TEXCOORD0.z
// crashed dxilconv with the former pixel-only replacements.
void toonMaskVS(float3 p:POSITION0,out float4 pos:POSITION0,out float3 world:TEXCOORD0) {
    pos=envMatrix(float4(p,1),0);
    world=toonRows(p,4);
}
float toonCoverage(float3 world) {
    // FXC emits MUL Y then MAD X for this order. Preserve the archived
    // rounding at projected texel boundaries in both depth and stencil.
    float4 q=world.x*k[0]+world.y*k[1]+world.z*k[2]+k[3];
    float d=(1-tex2D(a,q.xy/q.w+.5).a)-k[4].x;
    float side=d<0?0:(saturate(d*k[5].x)>.4?1:0);
    return 1-abs(k[6].x-side);
}
float4 toonMask(float3 world:TEXCOORD0):COLOR0 {
    return float4(1,1,1,toonCoverage(world));
}
// JT depth precedes the color-disabled stencil draw. Preserve both the
// projected cutout and the depth texture that later passes sample.
void toonDepthVS(float3 p:POSITION0,out float4 pos:POSITION0,
                 out float3 world:TEXCOORD0,out float4 projected:TEXCOORD1) {
    pos=envMatrix(float4(p,1),0);
    world=toonRows(p,4);
    projected=pos;
}
float4 toonDepth(float3 world:TEXCOORD0,float4 projected:TEXCOORD1):COLOR0 {
    float depth=projected.z/projected.w;
    return float4(depth,depth,depth,toonCoverage(world));
}
float3 toonView(float3 world) {
    return float3(k[7].w,k[8].w,k[9].w)-world;
}
void toonEdgeVS(float3 p:POSITION0,float2 uv:TEXCOORD0,out float4 pos:POSITION0,
                out float2 tex:TEXCOORD0,out float3 world:TEXCOORD1,
                out float3 projected:TEXCOORD2,out float3 view:TEXCOORD3) {
    pos=envMatrix(float4(p,1),0);
    tex=uv;
    world=toonRows(p,10);
    projected=toonRows(p,4);
    view=toonView(world);
}
void toonDistortVS(float3 p:POSITION0,float2 uv:TEXCOORD0,out float4 pos:POSITION0,
                   out float3 world:TEXCOORD0,out float4 phase:TEXCOORD1,out float2 tex:TEXCOORD2) {
    pos=envMatrix(float4(p,1),0);
    world=toonRows(p,4);
    phase=float4(uv+k[7].xy,(uv+k[8].xy)*.5);
    tex=uv;
}
void toonSketchVS(float3 p:POSITION0,float3 n:NORMAL0,out float4 pos:POSITION0,
                  out float3 normal:TEXCOORD0,out float3 view:TEXCOORD1) {
    pos=envMatrix(float4(p,1),0);
    normal=toonRows(n,4);
    view=toonView(toonRows(p,10));
}
void toonOutlineVS(float3 p:POSITION0,float3 n:NORMAL0,float2 uv:TEXCOORD0,
                   out float4 pos:POSITION0,out float3 normal:TEXCOORD0,out float3 view:TEXCOORD1,
                   out float3 world:TEXCOORD2,out float2 tex:TEXCOORD3) {
    pos=envMatrix(float4(p,1),0);
    normal=toonRows(n,4);
    world=toonRows(p,10);
    view=toonView(world);
    tex=uv;
}
// The brush field has a separate projection, view and object transform.
void inkVS(float3 p:POSITION0,float2 uv:TEXCOORD0,float4 color:COLOR0,
           out float4 pos:POSITION0,out float3 field:TEXCOORD0) {
    pos=envMatrix(envMatrix(envMatrix(float4(p,1),4),8),0);
    field=float3(uv,color.a);
}
void inkBillboardVS(float3 center:POSITION0,float2 uv:TEXCOORD0,float4 color:COLOR0,
                    float4 shape:TEXCOORD1,float4 corner:TEXCOORD2,float4 axis:TEXCOORD3,
                    out float4 pos:POSITION0,out float3 field:TEXCOORD0) {
    float4 moved;
    float3 unused;
    envSprite(center,0,shape,corner,axis,18,moved,unused);
    pos=envMatrix(envMatrix(envMatrix(moved,10),14),6);
    field=float3(uv,color.a);
}
// Thinner shares the accumulation pixel code but binds one combined matrix.
void inkThinVS(float3 p:POSITION0,float2 uv:TEXCOORD0,float4 color:COLOR0,
               out float4 pos:POSITION0,out float3 field:TEXCOORD0) {
    pos=envMatrix(float4(p,1),0);
    field=float3(uv,color.a);
}
void inkThinBillboardVS(float3 center:POSITION0,float2 uv:TEXCOORD0,float4 color:COLOR0,
                        float4 shape:TEXCOORD1,float4 corner:TEXCOORD2,float4 axis:TEXCOORD3,
                        out float4 pos:POSITION0,out float3 field:TEXCOORD0) {
    float4 moved;
    float3 unused;
    envSprite(center,0,shape,corner,axis,10,moved,unused);
    pos=envMatrix(moved,6);
    field=float3(uv,color.a);
}
void inkScreenVS(float2 p:POSITION0,float2 uv:TEXCOORD0,
                 out float4 pos:POSITION0,out float2 coord:TEXCOORD0) {
    pos=float4(p*float2(2,-2)+float2(-1,1)+k[0].xy,0,1);
    coord=uv;
}
// The hose uses a fixed tangent along Y. Pack cross(Y,normal) into
// the spare UV and normal channels for the environment lookup.
void hoseBasis(float2 uv,float3 normal,float4 color,
               out float4 tex,out float4 n,out float4 tint) {
    tex=float4(uv,normal.z,0);
    n=float4(normal,-normal.x);
    tint=color*float4(2,2,2,1);
}
// Oswald's remote. Retain the independently animated UV transforms and
// vertex fades. Build secondary filaments from the two distortion fields.
void remoteVS(float3 pos:POSITION0,float2 uv:TEXCOORD0,float4 color:COLOR0,
    out float4 clip:POSITION,out float2 beam:TEXCOORD0,out float4 warp:TEXCOORD2,out float4 tint:TEXCOORD3) {
    clip=envMatrix(float4(pos,1),0);
    beam=envUVs(uv,4).xy;
    warp=envUVs(uv,6);
    tint=color;
}
float4 remoteBeam(float2 uv:TEXCOORD0,float4 field:TEXCOORD2,float4 tint:TEXCOORD3):COLOR0 {
    float2 u=(tex2D(b,field.xy).xy*2-1)*k[0].xy;
    float2 v=(tex2D(lookup,field.zw).xy*2-1)*k[1].xy;
    return tex2D(a,uv+u+v)*tint;
}
float4 worldRemote(float2 uv:TEXCOORD0,float4 field:TEXCOORD2,float4 tint:TEXCOORD3):COLOR0 {
    float2 flow=tex2D(b,field.xy).xy*2-1;
    float2 detail=tex2D(lookup,field.zw).xy*2-1;
    float2 u=flow*k[0].xy, v=detail*k[1].xy;
    float4 arc=tex2D(a,uv+u+v);
    float4 echo=tex2D(a,uv+u*.48-v*.84);
    float4 fork=tex2D(a,uv-u*.35+v*.65);
    float branches=saturate(dot(detail,flow)*.8+.38);
    float halo=dot(arc.rgb,float3(.2,.6,.2));
    // Two crossing ribbons accumulate additively. Reserve white for the
    // hottest overlaps, with a cooler corona and a wandering side branch.
    float core=smoothstep(.54,.98,halo)*saturate(arc.a*1.45);
    float fringe=.22*echo.a*echo.b+.36*fork.a*fork.b*branches;
    float3 plasma=halo*float3(.042,.31,.65)+core*float3(.58,.46,.31);
    plasma+=float3(.20,.43,1)*fringe;
    return float4(plasma*tint.rgb,saturate(arc.a+fringe*.55)*tint.a);
}
void hoseVS(float3 p:POSITION0,float3 normal:NORMAL0,float2 uv:TEXCOORD0,float4 color:COLOR0,
            out float4 pos:POSITION0,out float4 tex:TEXCOORD0,
            out float4 n:TEXCOORD1,out float4 tint:TEXCOORD2) {
    pos=envMatrix(float4(p,1),0);
    hoseBasis(uv,normal,color,tex,n,tint);
}
void hoseBillboardVS(float3 p:POSITION0,float3 normal:NORMAL0,float2 uv:TEXCOORD0,
                     float4 shape:TEXCOORD1,float4 corner:TEXCOORD2,float4 axis:TEXCOORD3,
                     float4 color:COLOR0,out float4 pos:POSITION0,out float4 tex:TEXCOORD0,
                     out float4 n:TEXCOORD1,out float4 tint:TEXCOORD2) {
    float4 moved;
    float3 dir;
    envSprite(p,normal.x,shape,corner,axis,10,moved,dir);
    pos=envMatrix(moved,6);
    hoseBasis(uv,dir,color,tex,n,tint);
}
void envRigidVS(float4 p:POSITION0,float2 uv:TEXCOORD0,float4 color:COLOR0,float3 normal:NORMAL0,
    out float4 pos:POSITION0,out float4 tex:TEXCOORD0,out float4 env:TEXCOORD1,out float2 original:TEXCOORD2) {
    pos=envMatrix(p,0);
    tex=pos;
    env=envDirection(normal,color.a,4);
    original=uv;
}
void envBillboardVS(float4 p:POSITION0,float2 uv:TEXCOORD0,float4 color:COLOR0,float3 normal:NORMAL0,
    float4 shape:TEXCOORD1,float4 corner:TEXCOORD2,float4 axis:TEXCOORD3,
    out float4 pos:POSITION0,out float4 tex:TEXCOORD0,out float4 env:TEXCOORD1,out float2 original:TEXCOORD2) {
    float4 moved;
    float3 dir;
    envSprite(p.xyz,normal.x,shape,corner,axis,13,moved,dir);
    pos=envMatrix(moved,6);
    tex=pos;
    env=envDirection(dir,color.a,10);
    original=uv;
}
void envBillboardDepthVS(float4 p:POSITION0,float2 uv:TEXCOORD0,float4 color:COLOR0,float3 normal:NORMAL0,
    float4 shape:TEXCOORD1,float4 corner:TEXCOORD2,float4 axis:TEXCOORD3,
    out float4 pos:POSITION0,out float4 tex:TEXCOORD0,out float4 env:TEXCOORD1,out float2 original:TEXCOORD2,
    out float4 projected:TEXCOORD3,out float4 eye:TEXCOORD4) {
    float4 moved;
    float3 dir;
    envSprite(p.xyz,normal.x,shape,corner,axis,17,moved,dir);
    pos=envMatrix(moved,10);
    tex=pos;
    env=envDirection(dir,color.a,14);
    original=uv;
    projected=pos;
    eye=envMatrix(float4(p.xyz,1),6);
}
void envRigidDepthVS(float4 p:POSITION0,float2 uv:TEXCOORD0,float4 color:COLOR0,float3 normal:NORMAL0,
    out float4 pos:POSITION0,out float4 tex:TEXCOORD0,out float4 env:TEXCOORD1,out float2 original:TEXCOORD2,
    out float4 projected:TEXCOORD3,out float4 eye:TEXCOORD4) {
    pos=envMatrix(p,4);
    tex=pos;
    env=envDirection(normal,color.a,8);
    original=uv;
    projected=pos;
    eye=envMatrix(float4(p.xyz,1),0);
}
void envUVBillboardDepthVS(float4 p:POSITION0,float2 uv:TEXCOORD0,float4 color:COLOR0,float3 normal:NORMAL0,
    float4 shape:TEXCOORD1,float4 corner:TEXCOORD2,float4 axis:TEXCOORD3,
    out float4 pos:POSITION0,out float4 tex:TEXCOORD0,out float4 env:TEXCOORD1,
    out float4 projected:TEXCOORD2,out float4 eye:TEXCOORD3) {
    float4 moved;
    float3 dir;
    envSprite(p.xyz,normal.x,shape,corner,axis,21,moved,dir);
    pos=envMatrix(moved,10);
    tex=envUVs(uv,17);
    env=envDirection(dir,color.a,14);
    projected=pos;
    eye=envMatrix(float4(p.xyz,1),6);
}
void envUVRigidDepthVS(float4 p:POSITION0,float2 uv:TEXCOORD0,float4 color:COLOR0,float3 normal:NORMAL0,
    out float4 pos:POSITION0,out float4 tex:TEXCOORD0,out float4 env:TEXCOORD1,
    out float4 projected:TEXCOORD2,out float4 eye:TEXCOORD3) {
    pos=envMatrix(float4(p.xyz,1),4);
    tex=envUVs(uv,11);
    env=envDirection(normal,color.a,8);
    projected=pos;
    eye=envMatrix(float4(p.xyz,1),0);
}
void envUVBillboardVS(float4 p:POSITION0,float2 uv:TEXCOORD0,float4 color:COLOR0,float3 normal:NORMAL0,
    float4 shape:TEXCOORD1,float4 corner:TEXCOORD2,float4 axis:TEXCOORD3,
    out float4 pos:POSITION0,out float4 tex:TEXCOORD0,out float4 env:TEXCOORD1) {
    float4 moved;
    float3 dir;
    envSprite(p.xyz,normal.x,shape,corner,axis,17,moved,dir);
    pos=envMatrix(moved,6);
    tex=envUVs(uv,13);
    env=envDirection(dir,color.a,10);
}
void envUVRigidVS(float4 p:POSITION0,float2 uv:TEXCOORD0,float4 color:COLOR0,float3 normal:NORMAL0,
    out float4 pos:POSITION0,out float4 tex:TEXCOORD0,out float4 env:TEXCOORD1) {
    pos=envMatrix(float4(p.xyz,1),0);
    tex=envUVs(uv,7);
    env=envDirection(normal,color.a,4);
}
)"
R"(// Pool vertices carry two wave weights, a ramp coordinate and shore opacity.
struct PoolVertex {
    float3 p:POSITION0; float2 uv:TEXCOORD0; float3 n:NORMAL0;
    float4 t:TANGENT0; float4 color:COLOR0;
};
struct PoolSurface {
    float2 uv:TEXCOORD0; float4 n:TEXCOORD1; float4 t:TEXCOORD2; float4 eye:TEXCOORD3;
};
float4 poolWave(PoolVertex v,int base,out PoolSurface s,out float4 color) {
    float x=cos(v.uv.x*k[base+3].x+k[base+1].x)*.5+.5;
    float y=sin(k[base].x-v.uv.y*k[base+3].y)*.5+.5;
    color=v.color;
    color.z=saturate(color.z-k[base+4].x*(y*color.y-x*color.x));
    float3 bin=normalize(cross(v.t.xyz,v.n)*v.t.w);
    s.uv=v.uv;
    s.n=float4(v.n,bin.x);
    s.t=float4(v.t.xyz,bin.y);
    s.eye=float4(k[base+5].xyz-v.p,bin.z);
    float3 p=v.p+(v.n*y)*(k[base+2].x*color.y);
    return float4(p-(v.n*x)*(k[base+2].x*color.x),1);
}
void poolVS(PoolVertex v,out float4 pos:POSITION0,out PoolSurface s,out float4 color:TEXCOORD4) {
    pos=envMatrix(poolWave(v,4,s,color),0);
}
void poolGuardianVS(PoolVertex v,out float4 pos:POSITION0,out PoolSurface s,
                    out float4 clip:TEXCOORD4,out float4 color:TEXCOORD5) {
    pos=envMatrix(poolWave(v,4,s,color),0);
    clip=pos;
}
void poolRefractVS(PoolVertex v,out float4 pos:POSITION0,out PoolSurface s,
                   out float4 clip:TEXCOORD4,out float4 color:TEXCOORD5,out float4 eye:TEXCOORD6) {
    float4 p=poolWave(v,8,s,color);
    pos=envMatrix(p,0);
    clip=pos;
    eye=envMatrix(p,4);
}
float3 poolNormal(PoolSurface s,int base,out float ramp) {
    float2 uv=s.uv+(tex2D(a,s.uv*k[base].xy+k[0].xy).ba-.5)*k[base+2].x;
    uv+=(tex2D(a,s.uv*k[base+1].xy+k[1].xy).ba-.5)*k[base+3].x;
    float2 q=lerp(s.uv,uv,k[base+8].x);
    float4 first=tex2D(map3,q*k[base+6].xy+k[4].xy);
    float3 second=tex2D(map3,(q*k[base+7].xy+.5)+k[5].xy).rgb;
    float phase=(sin(first.w*6.28318548+k[6].x)+1)*.5;
    float3 neutral=float3(.5,.5,1);
    float3 local=neutral+k[base+9].x*(lerp(first.xyz,second,phase)-neutral);
    float3 bin=normalize(float3(s.n.w,s.t.w,s.eye.w));
    float3 normal=bin*local.y+normalize(s.t.xyz)*local.x;
    ramp=.5*(tex2D(a,uv*k[base+4].xy+k[2].xy).r+tex2D(a,uv*k[base+5].xy+k[3].xy).g);
    return normalize(normal+normalize(s.n.xyz)*local.z);
}
float3 poolReflection(float3 normal,int base) {
    float3 dir=float3(dot(normal,k[base].xyz),dot(normal,k[base+1].xyz),dot(normal,k[base+2].xyz));
    return tex2D(lookup,(normalize(dir).xy+1)*float2(.5,-.5)).rgb;
}
float poolOpacity(float ramp,float4 color,int base) {
    float edge=color.z*k[base].x+k[base+1].x-color.a+1;
    return tex2D(b,float2(ramp,edge)).a;
}
float4 poolBase(PoolSurface s,float4 color,bool alpha,bool tint) {
    float u;
    float3 n=poolNormal(s,10,u);
    float4 water=tex2D(b,float2(u,color.z));
    if (!alpha && tint) water*=k[22];
    float opacity=alpha?poolOpacity(u,color,22):water.a;
    float rim=pow(abs(1-dot(n,normalize(s.eye.xyz))),k[21].x);
    float3 shine=poolReflection(n,7)*((opacity*k[20].x)*rim);
    if (tint) shine*=alpha?k[25].rgb:k[23].rgb;
    if (alpha && tint) water.rgb*=k[24].rgb;
    float4 result=float4(water.rgb+shine,alpha?opacity:1);
    return alpha && !tint?result*k[24]:result;
}
// Let the animated normals roll a double reflection over the pigment.
// The brightest curl tracks the moving ramp. Filter it as it recedes.
float3 wetLight(float3 body,float3 sky,float3 n,float3 eye,float ramp,float coverage) {
    float facing=saturate(abs(dot(n,eye)));
    float3 r=reflect(-eye,n);
    float f=1-facing;
    float aa=clamp(fwidth(ramp),.004,.26);
    float ribbon=1-smoothstep(.009,.033+aa,abs(ramp-.63));
    float fold=smoothstep(.31,.74,ramp);
    float peak=max(body.r,max(body.g,body.b));
    float3 dye=sqrt(saturate(body/max(.08,peak)));
    float3 deep=body*(.63+.32*fold+.11*dye);
    float3 bright=lerp(dye,float3(.82,.96,1),.55);
    float sun=saturate(dot(r,float3(-.38,.85,.36)));
    float pool=smoothstep(.77,.94,sun);
    float gleam=pool*(.18+.68*smoothstep(.967,.993,sun));
    float breakUp=smoothstep(.32,.70,ramp)*.68+.32;
    float lace=ribbon*.030/(.03+aa);
    float3 sheen=(sky*.41+bright*.15)*f*f*(.4+.6*f);
    return lerp(body,deep+sheen+bright*(.40*lace+gleam)*breakUp,saturate(coverage));
}
float4 worldPool(PoolSurface s,float4 c,bool alpha,bool tint) {
    float4 result=poolBase(s,c,alpha,tint);
    float u;
    float3 n=poolNormal(s,10,u);
    result.rgb=wetLight(result.rgb,poolReflection(n,7),n,normalize(s.eye.xyz),u,result.a);
    return result;
}
float4 worldPoolOpaque(PoolSurface s,float4 c:TEXCOORD4):COLOR0 {return worldPool(s,c,false,false);}
float4 worldPoolTint(PoolSurface s,float4 c:TEXCOORD4):COLOR0 {return worldPool(s,c,false,true);}
float4 worldPoolAlpha(PoolSurface s,float4 c:TEXCOORD4):COLOR0 {return worldPool(s,c,true,false);}
float4 worldPoolAlphaTint(PoolSurface s,float4 c:TEXCOORD4):COLOR0 {return worldPool(s,c,true,true);}
float4 poolOpaque(PoolSurface s,float4 c:TEXCOORD4):COLOR0 {return poolBase(s,c,false,false);}
float4 poolTint(PoolSurface s,float4 c:TEXCOORD4):COLOR0 {return poolBase(s,c,false,true);}
float4 poolAlpha(PoolSurface s,float4 c:TEXCOORD4):COLOR0 {return poolBase(s,c,true,false);}
// Preserve the level's exact edge mask and timing across all three sheets.
float4 worldFalls(PoolSurface s,float4 c:TEXCOORD4):COLOR0 {
    float u;
    float3 n=poolNormal(s,10,u);
    float opacity=poolOpacity(u,c,22);
    float3 dye=tex2D(b,float2(u,c.z)).rgb;
    float peak=max(.08,max(max(dye.r,dye.g),dye.b));
    float3 pigment=dye/peak;
    float2 wind=tex2D(a,s.uv*k[10].xy+k[0].xy).ba-.5;
    float2 flow=s.uv+wind*float2(.009,.015);
    // Integral tiling keeps the phase continuous when the scroll wraps.
    float f=tex2D(a,flow*float2(8,1)+k[2].xy).r;
    float g=tex2D(a,flow*float2(13,1.5)+k[3].xy).g;
    float strand=.48*f+.32*g+.20*u;
    float body=smoothstep(.22,.75,strand);
    float lens=1-saturate(abs(dot(n,normalize(s.eye.xyz))));
    float3 sky=poolReflection(n,7);
    float ridge=abs(strand-.57);
    float width=clamp(fwidth(strand),.014,.12);
    float filament=(1-smoothstep(.009,.024+width,ridge))*.028/(.014+width);
    float glint=saturate(filament)*smoothstep(.22,.72,g);
    float3 core=lerp(pigment,sqrt(saturate(pigment))+.14,.34*body);
    float3 rgb=core*(.25+.46*body+.11*peak);
    rgb+=opacity*(sky*(.06+.19*lens*lens)+(.35+.58*pigment)*glint);
    return float4(rgb,opacity)*k[24];
}
float4 poolAlphaTint(PoolSurface s,float4 c:TEXCOORD4):COLOR0 {return poolBase(s,c,true,true);}
float2 poolRay(PoolSurface s,float3 n,float amount) {
    float3 normal=lerp(normalize(s.n.xyz),n,amount);
    float3 eye=normalize(s.eye.xyz);
    float d=dot(eye,normal);
    float h=1-k[7].x*(1-d*d);
    float eta=h>=0?k[30].x:0;
    float3 ray=eta*eye-normal*(eta*d+sqrt(max(h,0)));
    return float2(dot(ray,k[14].xyz),dot(ray,k[15].xyz));
}
float4 poolGuardian(PoolSurface s,float4 clip:TEXCOORD4,float4 color:TEXCOORD5):COLOR0 {
    float u;
    float3 n=poolNormal(s,17,u);
    float mask=poolOpacity(u,color,32);
    float2 uv=clip.xy/clip.w*float2(k[12].x,-.5*k[29].z)+k[13].xy;
    float2 offset=poolRay(s,n,k[31].x)*k[11].x*mask;
    float3 scene=tex2Dlod(map4,float4(uv+offset,0,0)).rgb;
    float3 tint=lerp(1,tex2D(b,float2(u,color.z)).rgb,mask*k[34].x);
    float alpha=mask*mask>0?1:0;
    float rim=pow(abs(1-dot(n,normalize(s.eye.xyz))),k[28].x);
    float3 shine=poolReflection(n,14)*(rim*(alpha*k[27].x));
    return float4(scene*tint*k[35].rgb+shine*k[36].rgb,alpha);
}
float4 worldPoolGuardian(PoolSurface s,float4 clip:TEXCOORD4,float4 color:TEXCOORD5):COLOR0 {
    float4 outColor=poolGuardian(s,clip,color);
    float u;
    float3 n=poolNormal(s,17,u);
    float mask=saturate(poolOpacity(u,color,32));
    float3 view=normalize(s.eye.xyz);
    float3 reflected=poolReflection(n,14);
    float3 wet=wetLight(outColor.rgb,reflected,n,view,u,mask*.74);
    // The two normal layers already have independent animation clocks.
    // Let their intersections focus light under the refracted surface.
    float2 flow=s.uv*k[21].xy+k[2].xy;
    float2 drift=s.uv*k[22].xy+k[3].xy;
    float2 bend=float2(dot(n,normalize(s.t.xyz)),u-.5);
    float a0=tex2D(a,flow*1.73+bend*.22).g;
    float b0=tex2D(a,drift*2.16-bend*.33).r;
    float focus=a0-b0+.36*(u-.5);
    float w=clamp(fwidth(focus),.006,.28);
    float thread=(1-smoothstep(.008,.047+w,abs(focus)))*(.055/(.055+w));
    float pearl=smoothstep(.67,.89,a0*b0)*smoothstep(.34,.76,u);
    float3 halo=lerp(float3(.022,.12,.34),float3(.06,.64,1),smoothstep(.24,.78,u));
    float lip=4*mask*(1-mask);
    outColor.rgb=wet+halo*(mask*(.21+.82*thread)+lip*(.21+.35*a0))
        +mask*float3(.63,1,1)*(pearl+.28*thread*thread);
    return outColor;
}
void poolTap(float2 uv,float2 ndc,float eyeZ,inout float4 sum) {
    float4 coord=float4(uv,0,0);
    float4 z=float4(ndc,tex2Dlod(glassShadow,coord).r,1);
    [branch] if (eyeZ<dot(z,k[12])/dot(z,k[13]))
        sum+=float4(tex2Dlod(map4,coord).rgb,1);
}
float4 poolRefract(PoolSurface s,float4 clip:TEXCOORD4,float4 color:TEXCOORD5,float4 eye:TEXCOORD6):COLOR0 {
    float u;
    float3 n=poolNormal(s,17,u);
    float mask=poolOpacity(u,color,33)*k[36].w;
    float2 ndc=clip.xy/clip.w;
    float2 uv=ndc*float2(k[8].x,-.5*k[29].z)+k[9].xy;
    float2 stepUV=poolRay(s,n,k[32].x)*k[31].x*mask/3;
    float4 sum=float4(tex2Dlod(map4,float4(uv,0,0)).rgb,1);
    float2 tap=uv+stepUV;
    // Continue the second sweep at the X reached by the first.
    [loop] for (int x=0;x<2;++x) {
        poolTap(tap,ndc,eye.z,sum);
        tap.x+=stepUV.x*(x==0?1:.5);
    }
    [loop] for (int y=0;y<2;++y) {
        poolTap(tap,ndc,eye.z,sum);
        tap.y+=stepUV.y;
    }
    float3 tint=lerp(1,tex2D(b,float2(u,color.z)).rgb,mask*k[35].x);
    float rim=pow(abs(1-dot(n,normalize(s.eye.xyz))),k[28].x);
    float3 shine=poolReflection(n,14)*(rim*(mask*k[27].x));
    return float4(sum.rgb/sum.w*tint+shine,mask*mask>0?color.a:0);
}
float4 worldPoolRefract(PoolSurface s,float4 clip:TEXCOORD4,float4 color:TEXCOORD5,float4 eye:TEXCOORD6):COLOR0 {
    float4 outColor=poolRefract(s,clip,color,eye);
    float u;
    float3 n=poolNormal(s,17,u);
    outColor.rgb=wetLight(outColor.rgb,poolReflection(n,14),n,normalize(s.eye.xyz),u,outColor.a*.74);
    return outColor;
}
)"
R"(// Atmosphere passes consume constants after the effect preshader runs.
void skyAuroraVS(float3 p:POSITION0,float2 uv:TEXCOORD0,float4 tint:COLOR0,
                 out float4 pos:POSITION0,out float2 coord:TEXCOORD0,out float4 color:COLOR0) {
    pos=envMatrix(float4(p,1),0);
    coord=uv;
    color=tint;
}
float4 skyAurora(float2 uv:TEXCOORD0,float4 tint:COLOR0):COLOR0 {
    float3 base=tex2D(a,uv).rgb*k[2].rgb;
    float3 glow=tex2D(b,float2(uv.x-k[1].x,uv.y)).rgb;
    float mask=tex2D(a,float2((uv.x+k[0].x)*.5,uv.y)).r;
    float3 combined=saturate(glow*k[3].rgb+base);
    return float4(saturate(saturate(combined*mask)*tint.a),1);
}
void skyFogVS(float3 p:POSITION0,float2 uv:TEXCOORD0,float4 tint:COLOR0,
              out float4 pos:POSITION0,out float4 coords:TEXCOORD0,
              out float2 warp:TEXCOORD1,out float4 color:COLOR0) {
    pos=envMatrix(float4(p,1),0);
    coords=envUVs(uv,4);
    warp=float2(dot(float3(uv,1),k[8].xyz),dot(float3(uv,1),k[9].xyz));
    color=tint;
}
void skyFogPixelVS(float4 p:POSITION0,float2 uv:TEXCOORD0,float4 tint:COLOR0,
                   out float4 pos:POSITION0,out float2 coord:TEXCOORD0,out float4 color:COLOR0) {
    pos=envMatrix(p,0);
    coord=uv;
    color=tint;
}
float4 fogLayers(float2 uv,float2 detail,float4 tint,float3 rangeRGB,float3 low,
                 float weight,float2 density) {
    float coverage=tex2D(b,detail).a;
    float4 cloud=tex2D(a,uv);
    float3 lit=cloud.rgb*coverage*rangeRGB+low;
    float thin=cloud.a*saturate(tint.a*2);
    float thick=saturate((tint.a-.5)*2);
    thick=saturate(thick*coverage+thick);
    float opacity=saturate(thin*density.x+thick*density.y);
    return float4(lerp(tint.rgb,lit,weight),saturate((opacity-.5)*4));
}
float4 skyFog(float4 coords:TEXCOORD0,float2 warp:TEXCOORD1,float4 tint:COLOR0):COLOR0 {
    float2 detail=coords.zw+(tex2D(lookup,warp).ab-.5)*k[4].x;
    return fogLayers(coords.xy,detail,tint,k[5].rgb,k[1].rgb,k[0].w,float2(k[2].x,k[3].x));
}
float4 skyFogPixel(float2 uv:TEXCOORD0,float4 tint:COLOR0):COLOR0 {
    float4 coords=envUVs(uv,0);
    float2 warp=float2(dot(float3(uv,1),k[4].xyz),dot(float3(uv,1),k[5].xyz));
    return fogLayers(coords.xy,coords.zw+tex2D(lookup,warp).ba,tint,k[9].rgb,k[8].rgb,k[7].w,k[6].zw);
}
)"
R"(// Screen distortion is submitted just before Paint_ScreenRender.
// The second five taps start at the final X of the horizontal sweep.
void distortionVS(float2 position:POSITION0,float2 uv:TEXCOORD0,
                  out float4 pos:POSITION0,out float4 sampleUV:TEXCOORD0,out float4 projected:TEXCOORD1) {
    pos=float4(position*float2(2,-2)+float2(-1,1)+k[0].xy,0,1);
    sampleUV=float4(uv,k[2].xy);
    projected=pos;
}
void distortionTap(float2 uv,inout float4 total) {
    float4 coord=float4(uv,0,0);
    [branch] if (tex2Dlod(b,coord).b>0)
        total+=float4(tex2Dlod(lookup,coord).rgb,1);
}
float4 screenDistortion(float4 sampleUV:TEXCOORD0):COLOR0 {
    float4 velocity=tex2D(a,sampleUV.xy);
    [branch] if (velocity.a==0) return 0;
    float2 delta=(velocity.xy*2-1)*sampleUV.zw;
    float2 uv=sampleUV.xy;
    float4 total=0;
    [loop] for (int x=0;x<5;++x) {
        distortionTap(uv,total);
        uv.x+=3*delta.x;
    }
    [loop] for (int y=0;y<5;++y) {
        distortionTap(uv,total);
        uv.y+=3*delta.y;
    }
    // A fully masked footprint has no color. Avoid a zero denominator.
    return float4(total.rgb/max(1,total.a),velocity.a*3);
}
// Environment particles use two independently transformed masks. Keep
// saturation after each layer so a negative tint cannot undo an earlier clip.
float2 envSphere(float3 n) { return normalize(n).xy*float2(.5,-.5)+.5; }
float4 envCoords(float4 clip,int base) {
    float4 p=float4(clip.xy/clip.w,1,1);
    float3 q=float3(dot(p,k[base+4]),dot(p,k[base+5]),1);
    return float4(dot(q,k[base].xyz),dot(q,k[base+1].xyz),
                  dot(q,k[base+2].xyz),dot(q,k[base+3].xyz));
}
float3 envLayers(float3 rgb,float4 uv,sampler2D firstMap,sampler2D secondMap,int tint) {
    rgb=saturate(rgb+tex2D(firstMap,uv.xy).rgb*k[tint].rgb);
    return saturate(rgb+tex2D(secondMap,uv.zw).rgb*k[tint+1].rgb);
}
float envFade(float4 clip,float eyeZ,int sx,int sy) {
    float2 ndc=clip.xy/clip.w;
    float2 uv=ndc*float2(k[sx].x,-.5*k[sy].z)+k[sx+1].xy;
    float4 q=float4(ndc,tex2Dlod(a,float4(uv,0,0)).r,1);
    return saturate((dot(q,k[2])/dot(q,k[3])-eyeZ)*.501);
}
float4 envCull(float4 p:TEXCOORD0,float4 n:TEXCOORD1):COLOR0 {
    float4 t=tex2D(a,envSphere(n.xyz));
    float3 rgb=saturate(t.rgb*k[9].rgb+k[6].rgb);
    return float4(envLayers(rgb,envCoords(p,0),b,lookup,7),saturate(t.a*n.a));
}
float4 envProjected(float4 p:TEXCOORD0,float4 n:TEXCOORD1):COLOR0 {
    float4 t=tex2D(a,envSphere(n.xyz));
    float3 rgb=saturate(lerp(t.rgb,k[6].rgb,k[7].rgb));
    return float4(envLayers(rgb,envCoords(p,0),b,lookup,8),saturate(t.a*n.a));
}
float4 envRed(float4 p:TEXCOORD0,float4 n:TEXCOORD1):COLOR0 {
    float4 t=tex2D(a,envSphere(n.xyz));
    float3 rgb=saturate(t.r*k[9].rgb+k[8].rgb);
    return float4(envLayers(rgb,envCoords(p,0),b,lookup,6),saturate(t.a*n.a));
}
float4 envProjectedDepth(float4 p:TEXCOORD0,float4 n:TEXCOORD1,float4 clip:TEXCOORD3,float4 eye:TEXCOORD4):COLOR0 {
    float4 t=tex2D(b,envSphere(n.xyz));
    float3 rgb=saturate(lerp(t.rgb,k[13].rgb,k[14].rgb));
    return float4(envLayers(rgb,envCoords(p,4),lookup,map3,15),saturate(t.a*n.a)*envFade(clip,eye.z,10,12));
}
float4 envRedDepth(float4 p:TEXCOORD0,float4 n:TEXCOORD1,float4 clip:TEXCOORD3,float4 eye:TEXCOORD4):COLOR0 {
    float4 t=tex2D(b,envSphere(n.xyz));
    float3 rgb=saturate(t.r*k[4].rgb+k[16].rgb);
    return float4(envLayers(rgb,envCoords(p,7),lookup,map3,14),saturate(t.a*n.a)*envFade(clip,eye.z,5,13));
}
float4 envUV(float4 uv:TEXCOORD0,float4 n:TEXCOORD1):COLOR0 {
    float4 t=tex2D(a,envSphere(n.xyz));
    float3 rgb=saturate(lerp(t.rgb,k[0].rgb,k[1].rgb));
    return float4(envLayers(rgb,uv,b,lookup,2),saturate(t.a*n.a*k[1].a));
}
float4 envUVDepth(float4 uv:TEXCOORD0,float4 n:TEXCOORD1,float4 clip:TEXCOORD2,float4 eye:TEXCOORD3):COLOR0 {
    float4 t=tex2D(b,envSphere(n.xyz));
    float3 rgb=saturate(lerp(t.rgb,k[7].rgb,k[8].rgb));
    return float4(envLayers(rgb,uv,lookup,map3,9),saturate(t.a*n.a*k[8].a)*envFade(clip,eye.z,4,6));
}
// Carpet and grass share the same layered passes. The base uses s1
// for projected lighting. Upper layers use s1 for fibers and s2 for lighting.
float2 shellUV(float4 p,float sx,float sy,float2 bias) {
    return (p.xy/p.z)*float2(sx,-.5*sy)+bias;
}
float4 shellColor(float2 uv,float4 p,float4 tint,float occ,float coverage) {
    float3 ramp=(k[4].x-p.w)*k[0].rgb+k[5].rgb;
    return float4(tex2D(a,uv).rgb*tint.rgb*ramp*(1-.6*occ),coverage*p.w*tint.a);
}
float4 shellBase(float2 uv:TEXCOORD0,float4 p:TEXCOORD1,float4 tint:TEXCOORD3):COLOR0 {
    float4 screen=tex2D(b,shellUV(p,k[1].x,k[3].z,k[2].xy));
    return shellColor(uv,p,tint,screen.a,1);
}
float4 shellMasked(float2 uv:TEXCOORD0,float4 p:TEXCOORD1,float4 tint:TEXCOORD3):COLOR0 {
    float4 screen=tex2D(lookup,shellUV(p,k[1].x,k[3].z,k[2].xy));
    return shellColor(uv,p,tint,screen.a,tex2D(b,uv*k[6].x).r);
}
struct Fibers {
    float4 uv:TEXCOORD0;
    float4 projected:TEXCOORD1;
    float3 normal:TEXCOORD2;
    float4 tint:TEXCOORD3;
    float3 pos:TEXCOORD4;
    float4 direction:TEXCOORD5;
    float3 weights:TEXCOORD6;
};
float4 shellLit(Fibers f,float phase) {
    float4 p=f.projected;
    float4 screen=tex2D(lookup,shellUV(p,k[0].x,k[4].z,k[1].xy));
    float4 basis=float4(screen.rgb,1);
    float3 w=float3(dot(basis,k[5]),dot(basis,k[6]),dot(basis,k[7]))*f.weights;
    float3 n=normalize(f.normal);
    float3 light=k[9].rgb*saturate(dot(n,normalize(k[8].xyz-f.pos)))*w.x;
    light+=k[14].rgb*saturate(dot(n,normalize(f.direction.xyz)))*f.direction.w;
    light+=k[11].rgb*saturate(dot(n,normalize(k[10].xyz-f.pos)))*w.y;
    light+=k[13].rgb*saturate(dot(n,normalize(k[12].xyz-f.pos)))*w.z;
    float mask=tex2D(b,k[17].x*f.uv.xy).r;
    float strand=tex2D(b,f.uv.zw+(mask*2+phase)*.1).b;
    float3 base=tex2D(a,f.uv.xy).rgb;
    float3 sheen=base*k[18].rgb*strand*k[3].x*tex2D(b,f.uv.xy).g;
    float3 ramp=(k[15].x-p.w)*k[2].rgb+k[16].rgb;
    return float4(((light+f.tint.rgb)*base+sheen)*ramp*(1-.6*screen.a),mask*p.w*f.tint.a);
}
float4 shellOuter(Fibers f):COLOR0 {return shellLit(f,3);}
float4 shellInner(Fibers f):COLOR0 {return shellLit(f,2);}
struct Pane {
    float2 uv:TEXCOORD0;
    float4 objPos:TEXCOORD1;
    float4 normal:TEXCOORD2;
    float4 tangent:TEXCOORD3;
    float3 eye:TEXCOORD4;
    float4 projected:TEXCOORD5;
    float4 baked:TEXCOORD6;
    float4 centre:TEXCOORD7;
    float4 lamp:TEXCOORD8;
    float4 cones:TEXCOORD9;
};
float falloff(float d,float4 terms) {
    return saturate((terms.x-d*(terms.y+d*terms.z))*(1-smoothstep(0,5,d-terms.w)));
}
float coneWeight(float3 delta,float3 axis,float4 terms,float limit,float scale) {
    float t=saturate((dot(-axis,normalize(delta))-limit)*scale);
    return falloff(length(delta),terms)*t*t*(3-2*t);
}
void paneVertex(int rig,float3 p,float2 uv,float3 n,float4 t,float4 color,out float4 clip,out Pane o) {
    float4 v=float4(p,1);
    clip=float4(dot(v,k[0]),dot(v,k[1]),dot(v,k[2]),dot(v,k[3]));
    float3 world=float3(dot(v,k[4]),dot(v,k[5]),dot(v,k[6]));
    float3 bitan=normalize(cross(t.xyz,n)*t.w);
    o.uv=uv;
    o.objPos=float4(p,bitan.x);
    o.normal=float4(n,bitan.y);
    o.tangent=float4(t.xyz,bitan.z);
    o.eye=k[rig==0?4:rig==1?7:9].xyz-p;
    o.projected=clip;
    o.baked=color*float4(2,2,2,1);
    o.centre=k[rig==0?5:rig==1?10:8];
    o.cones=0;
    o.lamp=0;
    if (rig==0) return;
    int first=rig==1?8:rig==2?14:22;
    float3 lamp=k[first].xyz-world;
    o.lamp=float4(lamp,falloff(length(lamp),k[first+1]));
    if (rig==1) return;
    if (rig==2) {
        o.cones=float4(coneWeight(k[10].xyz-world,k[11].xyz,k[12],k[13].y,k[7].x),1,1,1);
        return;
    }
    o.cones=float4(coneWeight(k[10].xyz-world,k[11].xyz,k[12],k[13].y,k[7].x),
                   coneWeight(k[14].xyz-world,k[15].xyz,k[16],k[17].y,k[7].y),
                   coneWeight(k[18].xyz-world,k[19].xyz,k[20],k[21].y,k[7].z),0);
}
void glassBakedVS(float3 p:POSITION0,float2 uv:TEXCOORD0,float3 n:NORMAL0,float4 t:TANGENT0,
             float4 color:COLOR0,out float4 clip:POSITION0,out Pane o) {
    paneVertex(0,p,uv,n,t,color,clip,o);
}
void glassPointVS(float3 p:POSITION0,float2 uv:TEXCOORD0,float3 n:NORMAL0,float4 t:TANGENT0,
             float4 color:COLOR0,out float4 clip:POSITION0,out Pane o) {
    paneVertex(1,p,uv,n,t,color,clip,o);
}
void glassSpotVS(float3 p:POSITION0,float2 uv:TEXCOORD0,float3 n:NORMAL0,float4 t:TANGENT0,
             float4 color:COLOR0,out float4 clip:POSITION0,out Pane o) {
    paneVertex(2,p,uv,n,t,color,clip,o);
}
void glassVS(float3 p:POSITION0,float2 uv:TEXCOORD0,float3 n:NORMAL0,float4 t:TANGENT0,
             float4 color:COLOR0,out float4 clip:POSITION0,out Pane o) {
    paneVertex(3,p,uv,n,t,color,clip,o);
}
float paneHighlight(float3 n,float3 eye,float3 light,float power) {
    return pow(max(.001,saturate(dot(n,normalize(eye+light)))),power);
}
float2 paneUV(float4 clip) { return k[0].xy*(clip.xy/clip.w)+k[1].xy; }
)"
R"(// The opaque pool has a displacement vertex shader and three independent
// scrolls. Keep that motion, the vertex shoreline and the authored heat LUT.
// c37..41 are saved and restored for this single draw in the DX9 bridge.
float4 forge[5]:register(c37);
float3 forgeUnit(float3 v) {return v*rsqrt(max(.000001,dot(v,v)));}
float4 moltenLake(float2 uv:TEXCOORD0,float4 tint:TEXCOORD1):COLOR0 {
    float bank=saturate(tint.z);
    float2 drift=tex2D(b,uv*k[8].xy+k[0].xy).gb-.5;
    float2 st=uv+drift*k[9].x*(1-bank);
    float2 sa=st*k[4].xy+k[1].xy, sb=st*k[5].xy+k[2].xy, sc=st*k[6].xy+k[3].xy;
    float3 p=tex2D(a,sa).rgb, q=tex2D(a,sb).rgb, r=tex2D(a,sc).rgb;
    float mean=(p.r+q.r+r.r)/3;
    float3 ramp=(tex2D(lookup,float2(p.r,bank)).rgb+tex2D(lookup,float2(q.g,bank)).rgb+
                 tex2D(lookup,float2(r.b,bank)).rgb)/3;
    float3 cold=tex2D(lookup,float2(p.r,pow(max(.001,mean),k[7].x))).rgb;
    float3 palette=lerp(ramp,cold,bank*mean);
    // Follow the deformation of the molten surface. Broad rafts drift
    // independently of the finer flow curling through the exposed seams.
    float2 swirl=float2(q.g-r.r,r.b-p.g);
    // Domain warp in the same UVs as the displacing mesh. The heat field
    // loops on the same 60-second boundary as the host clock.
    float time=forge[3].w*.104719755;
    float2 u=uv*float2(15,20);
    float2 roll=sin(u.yx*.83+u*float2(.29,-.31)+float2(3,-4)*time);
    float2 warp=sin(u.yx*1.45+u*1.06+float2(5,-6)*time+1.58*roll);
    u+=.59*roll+.38*warp+.22*swirl+.14*drift+.106*sin(u*5.1+warp.yx*1.91-time*9);
    float2 cell=floor(u), part=frac(u);
    float first=10, next=10;
    [unroll] for(int j=-1;j<=1;j++) {
        [unroll] for(int i=-1;i<=1;i++) {
            float2 offset=float2(i,j);
            float3 seed=frac((cell+offset).xyx*float3(.1031,.11369,.13787));
            seed+=dot(seed,seed.yzx+19.19);
            float2 center=.14+.72*frac((seed.xx+seed.yz)*seed.zy);
            float2 delta=offset+center-part;
            float d=dot(delta,delta);
            next=min(next,max(d,first));
            first=min(first,d);
        }
    }
    float edge=max(0,next-first);
    float variation=.5+.23*sin(dot(u,float2(1.39,.83))+time*5+warp.x)
                      +.16*cos(dot(u,float2(-1.83,2.47))-time*8+warp.y)+.11*(p.g+r.g-1);
    float aa=clamp(fwidth(edge),.004,.22);
    // Some plates are submerged. Fade their rims into wider, twisting
    // streams instead of outlining every cell with a uniform yellow line.
    float churn=saturate(.54+.25*roll.y+.20*warp.x+.19*(q.r-r.g));
    float seam=(1-smoothstep(.006,.043+aa+.071*churn,edge))*(.15/(.15+aa));
    float river=1-smoothstep(.025,.35,abs(warp.y+.51*roll.x+.19*swirl.x));
    float pool=1-smoothstep(.06,.52,edge);
    float molten=saturate(.07+variation*.64+pool*.33+.32*river+.18*churn-.21*bank);
    float crust=smoothstep(.26,.72,edge+.77-variation-.59*churn+.13*bank-.32*river);
    float3 iron=lerp(float3(.20,.022,.032),float3(.59,.053,.011),saturate(variation+.39*mean));
    float3 lava=lerp(float3(.80,.059,.005),float3(1,.609,.037),molten*molten);
    float3 fire=lerp(lava,iron,.90*crust);
    float foam=4*bank*(1-bank);
    float sparks=(1-smoothstep(.003,.010+aa*.045,first))*smoothstep(.44,.72,variation);
    float split=seam*(.14+1.04*smoothstep(.18,.76,churn));
    fire+=float3(.88,.56,.19)*(split+.54*foam+sparks+.37*river*churn)*forge[4].x;
    return float4(lerp(fire,palette,.10),1);
}

float3 deckNormal(float4 pos,float4 n,float4 t,float3 map) {
    float3 bitangent=forgeUnit(float3(pos.w,n.w,t.w));
    return forgeUnit(forgeUnit(t.xyz)*map.x+bitangent*map.y+forgeUnit(n.xyz)*map.z);
}
float3 forgeWorld(float3 n) {
    return forgeUnit(float3(dot(n,k[0].xyz),dot(n,k[1].xyz),dot(n,k[2].xyz)));
}
float3 furnaceResponse(float3 local,float3 N,float3 albedo,float polish,bool armor) {
    float4 p=float4(local,1);
    float3 P=float3(dot(forge[0],p),dot(forge[1],p),dot(forge[2],p));
    float3 V=forgeUnit(forge[3].xyz-P);
    float radius=max(.001,length(P.xz));
    float2 radial=P.xz/radius;
    float outer=radius-14.8;
    float inner=6.6-radius;
    float lip=max(outer,inner);
    float2 side=outer>inner?radial:-radial;
    float3 L=forgeUnit(float3(side.x,-.65-.055*max(0,P.y),side.y));
    float3 R=reflect(-V,N);
    float view=saturate(dot(N,V));
    float rim=(1-view)*(1-view);
    float wrapped=saturate(.52+.56*dot(N,L)-.19*N.y);
    float t=forge[3].w;
    float flicker=1+.11*sin(dot(P.xz,float2(.78,.39))+t*5.235988)
                   +.08*sin(dot(P.zx,float2(.53,-.86))+t*8.48230);
    float glow=armor?rcp(1+.015*P.y*P.y):rcp(1+.49*lip*lip);
    float3 heat=float3(1,.243,.021)*glow*flicker;
    // Moving bands of reflected heat across bevels and vertical metal.
    float flow=sin(dot(P.xz,float2(1.09,-1.41))+t*1.570796);
    float curl=sin(dot(P.zx,float2(2.6,3.1))+flow*2.41-t*2.40855);
    float caustic=saturate(.5+.5*curl);
    heat*=.72+.51*caustic*caustic;
    float shine=exp2((saturate(dot(R,L))-1)*lerp(7,28,polish));
    float3 reflected=heat*((.21+.63*polish)*shine+.46*rim*wrapped);
    float3 diff=heat*((.14+albedo)*wrapped*(armor?.61:.94));
    // Low grazing light catches the raised trim of the grates. The top
    // face keeps its normal map and the game's gameplay warning colors.
    float3 rimHeat=heat*(armor?.13:.38)*saturate(.21-N.y)*(.46+.54*polish);
    float3 glint=heat*(armor?.11:.28)*caustic*saturate(.23+.77*dot(N.xz,side))*(.25+polish);
    float3 high=forgeUnit(float3(-.48,.81,-.32));
    float3 cool=float3(.11,.48,1)*saturate(.25+.75*dot(high,N));
    float broad=exp2((saturate(dot(R,high))-1)*18);
    return forge[4].x*(diff+reflected+rimHeat+glint)+cool*((armor?.28:.08)*rim+.22*polish*broad);
}
float2 deckUV(float4 clip) {
    return clip.xy/clip.w*float2(k[5].x,-.5*k[7].z)+k[6].xy;
}
float3 deckWeights(float3 mask,float3 weights) {
    return float3(dot(float4(mask,1),k[8]),dot(float4(mask,1),k[9]),dot(float4(mask,1),k[10]))*weights;
}
float2 deckEnvironment(float3 N) {
    return (1+float2(dot(N,k[3].xyz),dot(N,k[4].xyz)))*float2(.5,-.5);
}
float4 foundryDeck(float2 uv:TEXCOORD0,float4 obj:TEXCOORD1,float4 n:TEXCOORD2,float4 t:TEXCOORD3,
    float4 clip:TEXCOORD4,float3 fill:TEXCOORD5,float4 pointLight:TEXCOORD6,float3 weights:TEXCOORD7):COLOR0 {
    float4 mask=tex2D(map3,deckUV(clip));
    float3 spot=deckWeights(mask.rgb,weights);
    float3 m=deckNormal(obj,n,t,tex2D(b,uv).rgb*2-1);
    float3 N=forgeWorld(m);
    float3 light=fill+k[18].rgb*(pointLight.w*saturate(dot(m,forgeUnit(pointLight.xyz))));
    light+=k[13].rgb*(spot.x*saturate(dot(m,forgeUnit(k[12].xyz-obj.xyz))));
    light+=k[15].rgb*(spot.y*saturate(dot(m,forgeUnit(k[14].xyz-obj.xyz))));
    light+=k[17].rgb*(spot.z*saturate(dot(m,forgeUnit(k[16].xyz-obj.xyz))));
    float4 base=tex2D(a,uv);
    float3 env=tex2D(lookup,deckEnvironment(N)).rgb;
    float3 original=base.rgb*max(k[11].rgb,light)*lerp(1,k[19].x,base.a)+base.a*env;
    float3 bounce=furnaceResponse(obj.xyz,N,base.rgb,.32+.68*base.a,false);
    return float4((original+.92*bounce)*(1-.6*mask.w),1);
}
float4 foundryArmor(float4 obj:TEXCOORD0,float4 n:TEXCOORD1,float4 t:TEXCOORD2,float4 clip:TEXCOORD3,
    float4 uv:TEXCOORD4,float4 pointLight:TEXCOORD5,float3 weights:TEXCOORD6):COLOR0 {
    float3 mask=tex2D(map4,deckUV(clip)).rgb;
    float3 spot=deckWeights(mask,weights);
    // This input is already signed. The deck normal is stored in UNORM.
    float3 m=deckNormal(obj,n,t,tex2D(b,uv.zw).rgb);
    float3 N=forgeWorld(m);
    float3 light=k[17].rgb*(pointLight.w*saturate(dot(m,forgeUnit(pointLight.xyz))));
    light+=k[12].rgb*(spot.x*saturate(dot(m,forgeUnit(k[11].xyz-obj.xyz))));
    light+=k[14].rgb*(spot.y*saturate(dot(m,forgeUnit(k[13].xyz-obj.xyz))));
    light+=k[16].rgb*(spot.z*saturate(dot(m,forgeUnit(k[15].xyz-obj.xyz))));
    float3 base=tex2D(a,uv.zw).rgb, gloss=tex2D(lookup,uv.zw).rgb;
    float shade=max(.4,min(mask.r,min(mask.g,mask.b)));
    float3 env=tex2D(map3,deckEnvironment(N)).rgb*shade;
    float3 original=(light+env)*base*k[18].x+env*shade*gloss;
    float3 lit=original+furnaceResponse(obj.xyz,N,base,.28+.72*gloss.r,true);
    return float4(lerp(lit,k[19].rgb*base,k[19].a*uv.x),1);
}

// Single-spot passes pack the shadow and emission constants differently.
float4 foundryDeckSingle(float2 uv:TEXCOORD0,float4 obj:TEXCOORD1,float4 n:TEXCOORD2,float4 t:TEXCOORD3,
    float4 clip:TEXCOORD4,float3 fill:TEXCOORD5,float4 pointLight:TEXCOORD6,float weight:TEXCOORD7):COLOR0 {
    float4 mask=tex2D(map3,deckUV(clip));
    float spot=dot(float4(mask.rgb,1),k[8])*weight;
    float3 m=deckNormal(obj,n,t,tex2D(b,uv).rgb*2-1);
    float3 N=forgeWorld(m);
    float3 light=fill+k[12].rgb*(pointLight.w*saturate(dot(m,forgeUnit(pointLight.xyz))));
    light+=k[11].rgb*(spot*saturate(dot(m,forgeUnit(k[10].xyz-obj.xyz))));
    float4 base=tex2D(a,uv);
    float3 env=tex2D(lookup,deckEnvironment(N)).rgb;
    float3 original=base.rgb*max(k[9].rgb,light)*lerp(1,k[13].x,base.a)+base.a*env;
    float3 bounce=furnaceResponse(obj.xyz,N,base.rgb,.32+.68*base.a,false);
    return float4((original+.92*bounce)*(1-.6*mask.w),1);
}
float4 foundryArmorSingle(float4 obj:TEXCOORD0,float4 n:TEXCOORD1,float4 t:TEXCOORD2,float4 clip:TEXCOORD3,
    float4 uv:TEXCOORD4,float4 pointLight:TEXCOORD5,float weight:TEXCOORD6):COLOR0 {
    float3 mask=tex2D(map4,deckUV(clip)).rgb;
    float spot=dot(float4(mask,1),k[8])*weight;
    // This input is already signed. The deck normal is stored in UNORM.
    float3 m=deckNormal(obj,n,t,tex2D(b,uv.zw).rgb);
    float3 N=forgeWorld(m);
    float3 light=k[11].rgb*(pointLight.w*saturate(dot(m,forgeUnit(pointLight.xyz))));
    light+=k[10].rgb*(spot*saturate(dot(m,forgeUnit(k[9].xyz-obj.xyz))));
    float3 base=tex2D(a,uv.zw).rgb, gloss=tex2D(lookup,uv.zw).rgb;
    float shade=max(.4,min(mask.r,min(mask.g,mask.b)));
    float3 env=tex2D(map3,deckEnvironment(N)).rgb*shade;
    float3 original=(light+env)*base*k[12].x+env*shade*gloss;
    float3 lit=original+furnaceResponse(obj.xyz,N,base,.28+.72*gloss.r,true);
    return float4(lerp(lit,k[13].rgb*base,k[13].a*uv.x),1);
}
)"
R"(
// Retain the three scrolling media, palette and shoreline opacity. Heat
// follows the difference between adjacent layers, with a thin hot rind.
float4 worldLava(float2 uv:TEXCOORD0,float4 tint:TEXCOORD1):COLOR0 {
    float3 x=tex2D(a,uv*k[3].xy+k[0].xy).rgb;
    float3 y=tex2D(a,uv*k[4].xy+k[1].xy).rgb;
    float3 z=tex2D(a,uv*k[5].xy+k[2].xy).rgb;
    float heat=(x.r+y.r+z.r)/3;
    float opacity=tex2D(b,float2(heat,1+tint.z*k[7].x+k[8].x-tint.w)).a;
    float3 crust=(tex2D(b,float2(x.r,tint.z)).rgb+tex2D(b,float2(y.g,tint.z)).rgb
                 +tex2D(b,float2(z.b,tint.z)).rgb)/3;
    float3 melt=tex2D(b,float2(x.r,pow(saturate(heat+tint.z),k[6].x))).rgb;
    float3 pigment=lerp(crust,melt,heat*tint.z);
    float flow=heat+.14*(x.g-z.g)+.09*(y.b-z.r);
    float aa=clamp(fwidth(flow),.002,.18);
    float fissure=1-smoothstep(.005,.029+aa,abs(flow-.49));
    float hot=smoothstep(.34-aa,.65+aa,flow);
    float3 peaks=lerp(pigment,float3(1,.67,.16),.32*hot);
    float3 cooled=pigment*float3(.67,.37,.46);
    float3 color=lerp(cooled,peaks,.21+.79*hot);
    // Both the authored coverage ramp and the vertex blend reach the
    // shore. Break up the incandescent seam using the advected crust.
    float shore=saturate(4*opacity*(1-opacity)+.48*4*saturate(tint.z)*saturate(1-tint.z));
    float fold=x.g-y.r+.38*(z.b-.5);
    float w=clamp(fwidth(fold),.005,.22);
    float lace=(1-smoothstep(.012,.09+w,abs(fold)))*(.09/(.09+w));
    float coal=smoothstep(.34,.82,y.g+.31*(z.r-.5));
    float fire=fissure*(.038/(.038+aa));
    color*=1-.33*shore*(1-coal);
    color+=float3(.65,.53,.24)*fire+float3(.31,.093,.008)*hot;
    color+=shore*(float3(.79,.24,.022)*(.46+.65*coal)+float3(1,.76,.25)*lace);
    return float4(color,opacity);
}
// The lightweight refractive program packs the bitangent into the W
// lanes. Its scene, sphere and center use different slots from Pane.
float4 worldLens(float2 uv:TEXCOORD0,float4 obj:TEXCOORD1,float4 normal:TEXCOORD2,
                 float4 tangent:TEXCOORD3,float3 view:TEXCOORD4,float4 projected:TEXCOORD7,
                 float4 centre:TEXCOORD8,float3 baked:COLOR0):COLOR0 {
    float4 dye=tex2D(a,uv);
    float3 nm=2*tex2D(b,uv).rgb-1;
    float3 bitan=normalize(float3(obj.w,normal.w,tangent.w));
    float3 n=normalize(normalize(tangent.xyz)*nm.x+bitan*nm.y+normalize(normal.xyz)*nm.z);
    float3 v=normalize(view);
    float cosine=dot(v,n);
    float rim=pow(abs(1-cosine),k[16].x)*k[17].x;
    float lens=k[19].x+k[2].x*saturate(pow(abs(1-cosine),k[20].x));
    float4 ray=float4(.1*v-n*(.1*cosine+sqrt(.99+.01*cosine*cosine)),1);
    float2 p=paneUV(projected);
    float2 slope=float2(dot(ray,k[6]),-dot(ray,k[7]))/dot(ray,k[9]);
    float2 refracted=p+(p-paneUV(centre))*(k[18].x-1)+slope*lens*(k[5].x>0?.25:.5);
    float3 scene=tex2Dlod(map3,float4(refracted,0,0)).rgb*dye.rgb*k[21].x;
    float3 wn=normalize(float3(dot(n,k[10].xyz),dot(n,k[11].xyz),dot(n,k[12].xyz)));
    float2 axis=float2(dot(wn,k[13].xyz),dot(wn,k[14].xyz));
    float3 env=tex2D(lookup,(axis+1)*float2(.5,-.5)).rgb*dye.a;
    float edge=1-saturate(abs(cosine));
    float fresnel=.042+.958*pow(edge,5);
    float curvature=length(fwidth(n));
    float glint=pow(saturate(dot(env,float3(.24,.66,.10))),6);
    float3 body=lerp(dye.rgb*max(k[15].rgb,baked),scene,dye.a*saturate(1-.54*rim));
    float3 transmitted=body*lerp(1,float3(.69,.91,.98),edge*edge);
    return float4(transmitted*(1-.38*fresnel)+env*(.48+1.45*fresnel)
        +dye.a*(baked*glint*.56/(1+8*curvature)+float3(.26,.53,.63)*fresnel),1);
}
)"
R"(float4 paneColor(Pane i,int spots,int lampSlot,int rimSlot,bool world,bool dome=false) {
    float4 base=tex2D(a,i.uv);
    float4 spec=tex2D(lookup,i.uv);
    float3 local=tex2D(b,i.uv).xyz*2-1;
    float3 bitan=normalize(float3(i.objPos.w,i.normal.w,i.tangent.w));
    float3 n=normalize(normalize(i.tangent.xyz)*local.x+bitan*local.y+normalize(i.normal.xyz)*local.z);
    float3 eye=normalize(i.eye);
    float2 uv=paneUV(i.projected);
    float4 shadow=tex2D(glassShadow,uv);
    float4 channels=float4(shadow.rgb,1);
    float3 weights=i.cones.xyz*float3(dot(channels,k[18]),dot(channels,k[19]),dot(channels,k[20]));
    float power=spec.a*k[15].x;
    float3 light=i.baked.rgb;
    float3 gloss=saturate(light)*paneHighlight(n,eye,k[17].xyz,power);
    float3 dir;
    if (lampSlot>0) {
        dir=normalize(i.lamp.xyz);
        light+=k[lampSlot].rgb*i.lamp.w*saturate(dot(dir,n));
        gloss+=k[lampSlot].rgb*i.lamp.w*paneHighlight(n,eye,dir,power);
    }
    [unroll] for(int j=0;j<spots;j++) {
        dir=normalize(k[19+spots+j*2].xyz-i.objPos.xyz);
        float3 radiance=k[20+spots+j*2].rgb*weights[j];
        light+=radiance*saturate(dot(dir,n));
        gloss+=radiance*paneHighlight(n,eye,dir,power);
    }
    float3 wn=normalize(float3(dot(n,k[10].xyz),dot(n,k[11].xyz),dot(n,k[12].xyz)));
    float2 sphere=float2(dot(wn,k[13].xyz),dot(wn,k[14].xyz))*float2(.5,-.5)+.5;
    float3 environment=tex2D(map3,sphere).rgb*base.a;
    float facing=dot(eye,n);
    float rim=pow(abs(1-facing),k[rimSlot+0].x)*k[rimSlot+1].x;
    float3 highlight=spec.rgb*(gloss*k[16].x+environment*(1+rim*base.a));
    float bend=k[rimSlot+3].x+k[2].x*saturate(pow(abs(1-facing),k[rimSlot+4].x));
    if (k[5].x>0) bend*=.5;
    float4 ray=float4(.1*eye-n*(.1*facing+sqrt(.99+.01*facing*facing)),1);
    float2 offset=float2(dot(ray,k[6]),-dot(ray,k[7]))/dot(ray,k[9]);
    float2 refracted=uv+(uv-paneUV(i.centre))*(k[rimSlot+2].x-1)+.5*bend*offset;
    if (dome) {
        // The ride cockpit has a strong curvature. Keep the view of
        // the pilot stable near the centre and never sample across an edge.
        float edge=1-saturate(abs(facing));
        refracted=saturate(uv+clamp(refracted-uv,-.025,.025)*(.19+.72*edge));
    }
    float3 through=tex2Dlod(map4,float4(refracted,0,0)).rgb*base.rgb*k[rimSlot+5].x;
    float shade=1-.6*shadow.a;
    float3 surface=base.rgb*max(k[18+spots].rgb,light)*shade;
    if (world) {
        // The authored environment and local light directions wrap
        // around the glass. Preserve the clear center and dark gasket.
        float edge=1-saturate(abs(facing));
        float fresnel=.04+.96*pow(edge,5);
        if (dome) {
            // Keep the seal opaque. The moving light sources and the
            // normal map control the reflected streaks and edge tint.
            float seal=saturate(base.a*1.14);
            float3 film=through*lerp(1,float3(.57,.84,.96),edge*edge);
            float3 sky=environment*(.24+1.35*fresnel)*(.24+.76*spec.rgb);
            float3 lights=gloss*k[16].x*(.21+.68*spec.rgb);
            float3 lip=float3(.22,.54,.68)*fresnel*sqrt(saturate(light));
            return float4(lerp(surface,film*(1-.60*fresnel)+shade*(sky+lip),seal)
                         +shade*lights/(1+.45*lights),1);
        }
        float3 transmission=through*lerp(1,float3(.68,.92,.98),edge*edge);
        float3 backing=lerp(surface,transmission,saturate(base.a*(1-.54*rim)));
        float3 reflection=environment*spec.rgb*(.41+1.42*fresnel);
        float3 pointGlints=gloss*k[16].x*(.16+spec.rgb);
        float3 lip=base.a*fresnel*sqrt(saturate(light))*float3(.24,.52,.61);
        return float4(backing*(1-.36*fresnel*base.a)+shade*(reflection+pointGlints+lip),1);
    }
    return float4(lerp(surface,through,base.a*max(0,1-rim))+shade*highlight,1);
}
float4 glassBaked(Pane i):COLOR0 { return paneColor(i,0,0,19,false); }
float4 worldGlassBaked(Pane i):COLOR0 { return paneColor(i,0,0,19,true); }
float4 glassPoint(Pane i):COLOR0 { return paneColor(i,0,19,20,false); }
float4 worldGlassPoint(Pane i):COLOR0 { return paneColor(i,0,19,20,true); }
float4 glassSpot(Pane i):COLOR0 { return paneColor(i,1,22,23,false); }
float4 worldGlassSpot(Pane i):COLOR0 { return paneColor(i,1,22,23,true); }
float4 glassDL(Pane i):COLOR0 { return paneColor(i,3,28,29,false); }
float4 worldRideGlass(Pane i):COLOR0 { return paneColor(i,3,28,29,true,true); }
float4 worldGlassDL(Pane i):COLOR0 { return paneColor(i,3,28,29,true); }
)"
R"(// Rainbow Falls pipe shells are drawn *over* the moving liquid. Their s4
// contains coverage, not a scene-color copy. Transmit the liquid through
// source alpha and keep the original fade color outside the glass equation.
struct PipeShell {
    float2 uv:TEXCOORD0; float4 position:TEXCOORD1;
    float4 normal:TEXCOORD2; float4 tangent:TEXCOORD3;
    float3 eye:TEXCOORD4; float4 clip:TEXCOORD5; float4 lighting:TEXCOORD6;
};
float2 pipeView(float3 local) {
    float3 w=normalize(float3(dot(k[0].xyz,local),dot(k[1].xyz,local),dot(k[2].xyz,local)));
    return float2(dot(k[6].xyz,w),dot(k[7].xyz,w));
}
float4 worldBall(PipeShell i):COLOR0 {
    // Transmit the real nucleus through the original alpha pass. The
    // environment texture is a sphere map, not a copy of the frame.
    float4 tint=tex2D(a,i.uv);
    float3 local=tex2D(b,i.uv).rgb*2-1;
    float3 spec=tex2D(lookup,i.uv).rgb;
    float coverage=tex2D(map4,i.uv).a;
    float3 bitan=normalize(float3(i.position.w,i.normal.w,i.tangent.w));
    float3 N=normalize(i.normal.xyz+.11*(local.x*normalize(i.tangent.xyz)+local.y*bitan));
    float3 V=normalize(i.eye);
    float edge=1-saturate(abs(dot(N,V)));
    float f=.042+.958*pow(edge,4);
    float2 chart=pipeView(reflect(-V,N))*float2(.5,-.5)+.5;
    float3 env=max(0,tex2D(map3,chart).rgb+k[3].rgb);
    float2 uv=i.clip.xy/i.clip.w*float2(k[4].x,-.5*k[11].z)+k[5].xy;
    float light=1-.68*tex2D(glassShadow,uv).a;
    float3 envLight=env*(.34+.61*spec);
    float highlight=pow(saturate(dot(env,float3(.25,.62,.13))),6);
    float3 R=reflect(-V,N);
    float3 L=k[10].xyz*rsqrt(max(1e-6,dot(k[10].xyz,k[10].xyz)));
    float lobe=pow(saturate(dot(R,L)),k[8].x*3)*k[9].x;
    // Shape the key into a broad curved brush mark and a short, broken
    // catchlight. Work in view-space normals so they move with the key.
    float2 q=pipeView(N);
    float2 key=pipeView(L);
    float2 axis=key*rsqrt(max(.0001,dot(key,key)));
    float radial=dot(q,axis);
    float across=dot(q,float2(-axis.y,axis.x));
    float turn=radial+.64*across*across;
    float aa=min(.16,fwidth(turn));
    float stroke=(1-smoothstep(.018,.067+aa,abs(turn-.776)))*
                 (1-smoothstep(.11,.31,abs(across+.04)));
    float nick=(1-smoothstep(.012,.036+aa,abs(turn-.792)))*
               (1-smoothstep(.012,.058,abs(across-.296)));
    float strength=saturate(dot(key,key)*6)*saturate(k[9].x*2);
    float gleam=(stroke+.86*nick)*strength*(.052/(.052+aa));
    // A cool internal reflection opposite the key separates the curved
    // shell from the brass rails. Leave the nucleus unobscured.
    float internal=(1-smoothstep(.011,.065+aa,abs(edge-.57)))*
                   smoothstep(.28,.86,-radial)*(.048/(.048+aa));
    float3 rim=lerp(float3(.05,.43,.6),float3(.64,.97,1),edge*edge);
    float3 coating=lerp(tint.rgb*.27,rim,saturate(.14+edge));
    float3 glass=coating+light*(envLight*(.64+.48*f)+lobe*(.62+i.lighting.rgb)+
                 float3(1,.96,.79)*gleam*1.18)+float3(.14,.84,1)*internal;
    float density=.076+.16*edge+.62*f+light*(.83*lobe+.33*highlight+.94*gleam)+.58*internal;
    return float4(glass,coverage*saturate(density));
}
float4 worldBallFade(PipeShell i):COLOR0  { return worldBall(i)*k[25]; }
float4 worldBallFade0(PipeShell i):COLOR0 { return worldBall(i)*k[13]; }
float4 worldBallFade1(PipeShell i):COLOR0 { return worldBall(i)*k[16]; }
float4 worldBallFade2(PipeShell i):COLOR0 { return worldBall(i)*k[19]; }
float4 worldPipe(PipeShell i):COLOR0 {
    float4 grain=tex2D(a,i.uv);
    float3 map=tex2D(b,i.uv).xyz*2-1;
    float3 spec=tex2D(lookup,i.uv).rgb;
    float coverage=tex2D(map4,i.uv).a;
    float3 eye=normalize(i.eye);
    float3 geom=normalize(i.normal.xyz);
    float3 bitan=normalize(float3(i.position.w,i.normal.w,i.tangent.w));
    float3 perturb=normalize(i.tangent.xyz)*map.x+bitan*map.y;
    // Keep the silhouette and long highlights on the smooth mesh normal.
    // The pitted normal map distorts only the reflected surroundings.
    float3 n=normalize(geom+.26*perturb);
    float facing=saturate(abs(dot(geom,eye)));
    float graze=1-facing;
    float fresnel=graze*graze*(.4+.6*graze);
    float2 sphere=pipeView(reflect(-eye,n))*float2(.5,-.5)+.5;
    float3 environment=max(0,tex2D(map3,sphere).rgb+k[3].rgb);
    float2 uv=(i.clip.xy/i.clip.w)*float2(k[4].x,-.5*k[11].z)+k[5].xy;
    float shade=1-.6*tex2D(glassShadow,uv).a;
    // Two uneven reflected strips travel around the curved glass as the
    // camera moves. Filter their widths before they become subpixel.
    float2 v=pipeView(geom);
    float stripe=dot(v,float2(.94,.34));
    float width=min(.16,.65*fwidth(stripe));
    float band=1-smoothstep(.026,.073+width,abs(stripe-.43));
    float edge=1-smoothstep(.009,.032+width,abs(stripe+.68));
    float flash=(band+.56*edge)*(.044/(.044+width));
    float polish=saturate(.55+.45*spec.g-.22*abs(map.x));
    float3 body=grain.rgb*(.17+.16*saturate(i.lighting.rgb)) * float3(.66,.87,1);
    float3 reflected=environment*(.65+1.25*fresnel)*(.55+spec);
    float3 pale=float3(.72,.93,1);
    float3 color=body+reflected+pale*(.11+.88*fresnel)+flash*polish*float3(1,.98,.91);
    float density=saturate(.31+.23*grain.r+.94*fresnel+.82*flash*polish);
    return float4(color*shade,coverage*density);
}
float4 worldPipeFade(PipeShell i):COLOR0  { return worldPipe(i)*k[25]; }
float4 worldPipeFade0(PipeShell i):COLOR0 { return worldPipe(i)*k[13]; }
float4 worldPipeFade1(PipeShell i):COLOR0 { return worldPipe(i)*k[16]; }
float4 worldPipeFade2(PipeShell i):COLOR0 { return worldPipe(i)*k[19]; }
)"
R"(float4 opaqueBlack():COLOR0 { return float4(0,0,0,1); }
float4 positionOnlyVS(float3 position:POSITION0):POSITION0 {
    float4 v=float4(position,1);
    return float4(dot(v,k[0]),dot(v,k[1]),dot(v,k[2]),dot(v,k[3]));
}
void projectorVS(float3 position:POSITION0,float2 uv:TEXCOORD0,out float4 clip:POSITION0,
                 out float2 imageUV:TEXCOORD0) {
    clip=positionOnlyVS(position);
    imageUV=uv;
}
float4 projectorScreen(float2 uv:TEXCOORD0):COLOR0 {
    float2 at=uv+k[2].x*(tex2D(lookup,uv).ab*2-1);
    float3 title=tex2D(a,at).rgb*tex2D(b,at).g*(1-k[0].y);
    float3 image=tex2D(map3,at).rgb*tex2D(map4,at).g*k[1].x;
    return float4(lerp(title,image,k[0].x)*k[0].w,1);
}
float4 simpleLit(float2 uv:TEXCOORD0,float3 light:TEXCOORD1):COLOR0 {
    return float4(tex2D(a,uv).rgb*light,1);
}
float4 lightRay(float4 uv:TEXCOORD0,float2 third:TEXCOORD1,float4 c:COLOR0):COLOR0 {
    float4 sum=tex2D(a,uv.xy+k[0].xy)+tex2D(b,uv.zw+k[1].xy)+tex2D(lookup,third+k[2].xy);
    return float4(sum.rgb*c.rgb,sum.a)*c.a;
}
float4 maskedTint(float4 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {
    return float4(saturate(tex2D(a,uv.xy).rgb*k[0].rgb),
                  tex2D(b,uv.zw).r>=c.x?saturate(k[0].a*c.a):0);
}
float4 indirectVertexMask(half4 uv:TEXCOORD0,half4 c:COLOR0):COLOR0 {
    half4 ind=tex2D(b,uv.xy);
    float2 offset=(ind.xy-.5)*k[0].x;
    half2 maskUV=uv.zw+offset*2;
    half4 mask=tex2D(a,maskUV);
    return (float4(mask)*c)*k[1];
}
float4 indirectMask(float4 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {
    float2 offset=(tex2D(b,uv.xy).xy-0.5)*k[1].x;
    float4 tint=tex2D(a,uv.zw+offset*2)*c;
    return float4(tint.rgb*k[0].rgb,tint.a);
}
// Preserve the per-triangle UV derivative, blend order and all overlapping
// ribbon segments in the original accumulation target.
float4 accumulate(float3 uv:TEXCOORD0):COLOR0 {
    float amount=saturate((tex2D(a,uv.xy).r-(1-uv.z))/max(uv.z,.000001));
    float2 slope=float2(-ddx(uv.y),ddy(uv.y));
    return float4(.5+.5*k[1].x*slope,1,k[0].x*amount*amount*(3-2*amount));
}
float4 simpleVertexColor(half3 rgb:COLOR0):COLOR0 {
    return float4(rgb,1);
}
half4 simpleBlendNoDepth(half2 uv:TEXCOORD0,half4 tint:COLOR0):COLOR0 {
    half4 sample=tex2D(a,uv);
    half4 value=sample*tint;
    value.a*=k[0].w;
    return value;
}
// The two animated green masks drive color and a separate softened reveal.
half4 paintTubeTransition(half4 uv:TEXCOORD0,half4 tint:COLOR0):COLOR0 {
    half4 first=tex2D(a,uv.xy);
    half4 second=tex2D(b,uv.zw);
    half amount=first.g*second.g;
    half opacity=min(amount+half(k[2].x),1)*tint.a*k[5].w;
    half gain=k[6].w;
    half t=saturate((opacity*gain-half(k[4].x))*k[3].x);
    half3 delta=k[1].rgb;
    return half4((amount*delta+half3(k[0].rgb))*tint.rgb,(-2*t+3)*(t*t));
}
// The authored electric mesh and caustics move on independent transforms.
// Use them to displace the layers behind the visible surface. Keep the same
// two undisturbed samples for the original reveal and paint transitions.
float4 worldTube(float4 uv:TEXCOORD0,float4 tint:COLOR0):COLOR0 {
    float4 raw=paintTubeTransition(uv,tint);
    float a0=tex2D(a,uv.xy).g, b0=tex2D(b,uv.zw).g;
    float2 bend=float2(a0-b0,a0+b0-1);
    float sheet=tex2D(a,uv.xy*float2(1.36,.77)+bend*.065+float2(.17,.23)).g;
    float fold=tex2D(b,uv.zw*float2(.84,1.52)-bend.yx*.083).g;
    float depth=saturate(.41*a0+.28*b0+.31*sheet);
    float current=.46*sheet+.34*fold+.20*b0;
    float aa=min(.16,.55*fwidth(current));
    float crest=smoothstep(.51-aa,.86+aa,current);
    float filament=(1-smoothstep(.015,.068+aa,abs(current-.68)))*(.037/(.037+aa));
    float3 pigment=max(0,raw.rgb);
    float peak=max(.001,max(pigment.r,max(pigment.g,pigment.b)));
    float3 dye=pigment/peak;
    float energy=saturate(1.46*peak);
    // Pigment absorbs complementary wavelengths through the thicker folds.
    float3 transmit=dye*exp2(-1.45*(1-depth)*(1-dye));
    float3 scatter=sqrt(saturate(dye));
    float3 body=transmit*(.58+.38*depth)+scatter*(.09+.24*crest);
    float3 glint=lerp(scatter,1,.56)*(.41*filament+.26*crest*crest);
    return float4((body+glint)*energy,raw.a);
}
// Project the paint field onto the prop using the original homogeneous W.
// The alpha test is strict at the authored 0.50196 and the two paint states are complements.
half4 glintTransitionDepth(float3 uv:TEXCOORD0,float3 world:TEXCOORD1,float4 depth:TEXCOORD2):COLOR0 {
    float3 p=world.x*k[0].xyw+world.y*k[1].xyw+world.z*k[2].xyw+k[3].xyw;
    half4 paint=tex2D(b,p.xy/p.z+.5);
    half visible=1-paint.w;
    float edge=visible-k[4].x;
    float amount=edge>=0 ? .4-saturate(edge*k[5].x) : .4;
    half signMask=amount>=0 ? 0 : -1;
    half factor=1-abs(signMask+half(k[6].x));
    half4 texel=tex2D(a,uv.xy);
    return half4((depth.z/depth.w).xxx,.50196-texel.g*uv.z>=0 ? 0 : factor);
}
float4 paintScreen(float2 uv:TEXCOORD0):COLOR0 {
    float2 dx=float2(k[0].x,0),dy=float2(0,k[1].x);
    float3 field=tex2D(a,uv).rgb;
    float2 slope=float2(tex2D(a,uv-dx).b-tex2D(a,uv+dx).b,
                        tex2D(a,uv+dy).b-tex2D(a,uv-dy).b);
    float3 n=normalize(float3(field.rg*4-2+clamp(5*slope,-.8,.8),1));
    float2 q=tex2D(lookup,n.xy*float2(.5,-.5)+.5).xy;
    float4 c=tex2D(b,float2(q.x,1-q.y));
    return float4(c.rgb,c.a*saturate(20*field.b));
}
float4 depthColor(float4 clip:TEXCOORD0):COLOR0 {
    return float4((clip.z/clip.w).xxx,1);
}
// All four wave vertex programs export their animated clip ZW at TEXCOORD5.
half4 alphaWaveDepth(float2 uv:TEXCOORD0,float4 clip:TEXCOORD5):COLOR0 {
    half4 mask=tex2D(a,uv);
    return half4((clip.z/clip.w).xxx,mask.g);
}
// Preserve the green-channel cutoff and the projected paint edge separately.
half4 alphaStencilEdge(float3 uv:TEXCOORD0,float3 world:TEXCOORD1):COLOR0 {
    half4 mask=tex2D(a,uv.xy);
    bool covered=mask.g*uv.z>.50196;
    float4 q=world.x*k[0]+world.y*k[1]+world.z*k[2]+k[3];
    half4 paint=tex2D(b,q.xy/q.w+.5);
    half inverse=1-paint.a;
    float d=inverse-k[4].x;
    half t=d<0?1:saturate(abs(saturate(d*k[5].x)-.4)*3.77358484);
    return half4(k[6].rgb+t*k[7].rgb,covered?1-t:0);
}
float4 worldAlphaStencilEdge(float3 uv:TEXCOORD0,float3 world:TEXCOORD1):COLOR0 {
    float4 ink=alphaStencilEdge(uv,world);
    float2 g=float2(ddx(ink.a),ddy(ink.a));
    float key=saturate(.5+dot(g,float2(-.31,-.39))*rsqrt(.00001+dot(g,g)));
    float wet=smoothstep(.48,.88,ink.a);
    ink.rgb=ink.rgb*(.68+.45*ink.a)+float3(.64,.91,1)*wet*(.13+.59*key);
    return ink;
}
float4 maskedDepth(float3 uv:TEXCOORD0,float4 clip:TEXCOORD1):COLOR0 {
    return float4((clip.z/clip.w).xxx,tex2D(a,uv.xy).g*uv.z);
}
float4 paint(float4 uv,float4 normal,float4 color,bool additive) {
    float4 map=tex2D(a,uv.xy);
    float3 n=lerp(float3(0,0,1),map.xyz*2-1,k[3].x);
    float3 basis=normalize(normalize(float3(uv.zw,normal.w))*n.y+
                           float3(0,n.x,0)+normalize(normal.xyz)*n.z);
    float3 eye=normalize(float3(dot(k[0].xyz,basis),dot(k[1].xyz,basis),dot(k[2].xyz,basis)));
    float alpha=map.a*color.a;
    float t=saturate((alpha-k[4].x)*k[5].x);
    return tex2D(b,eye.xy*float2(.5,-.5)+.5)*float4(color.rgb,additive?alpha:t*t*(3-2*t));
}
float4 hose(float4 uv:TEXCOORD0,float4 n:TEXCOORD1,float4 c:TEXCOORD2):COLOR0 {return paint(uv,n,c,false);}
float4 hoseAdd(float4 uv:TEXCOORD0,float4 n:TEXCOORD1,float4 c:TEXCOORD2):COLOR0 {return paint(uv,n,c,true);}
// The two icon passes use different coverage channels. The mask stays in
// atlas coordinates even when the foreground image scales around its center.
float4 iconThreshold(float4 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {
    float3 icon=tex2D(a,uv.xy).rgb;
    return float4(icon*c.rgb,tex2D(b,uv.zw).r>=k[0].x ? icon.r*c.a : 0);
}
float4 iconTransform(float4 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {
    float2 imageUV=(uv.xy-.5)*k[0].xy+k[1].xy+.5;
    return float4(tex2D(a,imageUV).rgb,tex2D(b,uv.zw).a)*c;
}
float4 platformPrompt(float2 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {
    float4 icon=tex2D(a,uv)*c;
    icon.a*=k[0].w;
    return icon;
}
float4 sprite(float2 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {return float4(c.rgb,c.a*tex2D(a,uv).r);}
float4 rgba(float2 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {return c*tex2D(a,uv);}
float4 tinted(float2 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {return c*tex2D(a,uv)*k[0];}
float4 dual(float4 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {
    c.a*=tex2D(a,uv.xy).r*tex2D(b,uv.zw).r;
    return c*k[0]*k[1];
}
float4 refract(float4 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {
    return c*tex2D(a,uv.xy+(tex2D(b,uv.zw).xy-.5)*k[0].xy);
}
float4 gradient(float2 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {
    float v=tex2D(a,uv).r;
    return float4(k[0].rgb+v*k[1].rgb,v*c.a);
}
float4 projectedGradient(float2 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {
    float3 p=float3(uv,1);
    float v=tex2D(a,float2(dot(p,k[0].xyz),dot(p,k[1].xyz))).r;
    return float4(k[2].rgb+v*k[3].rgb,v*c.a);
}
float softness(sampler2D depth,float4 p,float z) {
    float2 xy=p.xy/p.w;
    float2 uv=xy*float2(k[4].x,-.5*k[6].z)+k[5].xy;
    float4 q=float4(xy,tex2Dlod(depth,float4(uv,0,0)).r,1);
    return saturate((dot(q,k[2])/dot(q,k[3])-z)*.501);
}
float4 softSprite(float2 uv:TEXCOORD0,float4 c:COLOR0,float4 p:TEXCOORD1,float3 v:TEXCOORD2):COLOR0 {
    return float4(c.rgb,tex2D(b,uv).r*c.a*softness(a,p,v.z));
}
// The gradient selects lifetime color with vertex red. ONE/ONE blending
// reads the green sprite mask in RGB, independently of output opacity.
float4 glitter(float red:COLOR0,float2 uv:TEXCOORD0):COLOR0 {
    return float4(tex2D(b,float2(red,0)).rgb,red)*tex2D(a,uv).g;
}
float4 glitterSoft(float red:COLOR0,float2 uv:TEXCOORD0,float4 p:TEXCOORD1,float3 v:TEXCOORD2):COLOR0 {
    return float4(tex2D(lookup,float2(red,0)).rgb,red*softness(a,p,v.z))*tex2D(b,uv).g;
}
// Reconstruct a view-facing relief from the sprite's density field. Work
// in screen axes so highlights don't spin with the individual particles.
// Normalize by UV footprint and suppress detail below a few pixels.
float3 plumeNormal(float d,float2 uv) {
    float2 span=float2(length(ddx(uv)),length(ddy(uv)));
    float2 slope=float2(ddx(d),ddy(d))/max(span,.004);
    float detail=1-smoothstep(.045,.16,max(span.x,span.y));
    return normalize(float3(-clamp(slope,-15,15)*(.12*detail),1));
}
float3 plumeLight(float3 tint,float d,float2 uv) {
    float3 n=plumeNormal(d,uv);
    float facing=dot(n,float3(-.44,-.82,.36));
    float scatter=saturate(.48+.52*facing);
    float thick=saturate(d*d);
    float rim=(1-n.z)*scatter;
    float power=max(tint.r,max(tint.g,tint.b));
    float3 light=tint*(.56+.69*scatter-.25*thick);
    return light+(power*.49+tint*.42)*rim+power*.08*scatter*(1-thick);
}
float4 worldCloud(float2 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {
    float d=tex2D(a,uv).r;
    return float4(plumeLight(c.rgb,d,uv),c.a*d);
}
float4 worldCloudSoft(float2 uv:TEXCOORD0,float4 c:COLOR0,float4 p:TEXCOORD1,float3 v:TEXCOORD2):COLOR0 {
    float d=tex2D(b,uv).r;
    return float4(plumeLight(c.rgb,d,uv),d*c.a*softness(a,p,v.z));
}
)"
R"(float4 worldSpray(float4 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {
    float d=tex2D(b,uv.zw).r;
    float3 dye=saturate(tex2D(a,uv.xy).rgb*k[0].rgb);
    // The sheet is a 2x2 atlas. Resolve the slope across several screen
    // pixels on large drops, never more than one mask texel per side.
    float2 dx=ddx(uv.zw),dy=ddy(uv.zw);
    float2 footprint=max(float2(length(dx),length(dy)),.0001);
    float2 span=min(footprint*1.5,.0078);
    dx*=span.x/footprint.x;
    dy*=span.y/footprint.y;
    float2 delta=float2(tex2D(b,uv.zw+dx).r-tex2D(b,uv.zw-dx).r,
                        tex2D(b,uv.zw+dy).r-tex2D(b,uv.zw-dy).r);
    float detail=1-smoothstep(.035,.12,max(footprint.x,footprint.y));
    float3 n=normalize(float3(-delta*(.038*detail)/span,1));
    float key=saturate(dot(n,float3(-.39,-.78,.49)));
    float glint=pow(saturate(dot(n,float3(-.31,-.55,.775))),20);
    float facing=1-n.z;
    // Keep coverage inside the original lifetime threshold on both passes.
    // The white swatch represents aerated liquid. Let the scene show
    // through the film while retaining more pigment in colored sprays.
    float peak=max(dye.r,max(dye.g,dye.b));
    float clear=smoothstep(.45,.95,min(dye.r,min(dye.g,dye.b)));
    float width=clamp(fwidth(d),.012,.13);
    float inside=d-c.r;
    float cover=smoothstep(0,width,inside);
    float depth=saturate(inside/max(.18,1-c.r));
    float lip=1-smoothstep(0,.044+width,inside);
    float rim=facing*(.16+.70*key)+lip*.32*key;
    float3 film=dye*(.53+.29*key+.10*depth);
    film*=lerp(float3(1,1,1),float3(.69,.88,1),clear);
    // Leave headroom in the specular lobe for overlapping spray.
    film+=peak*(1-film)*(.78+.12*clear)*saturate(.86*glint+rim);
    float density=lerp(.64+.30*depth,.24+.34*depth,clear);
    float opacity=cover*saturate(density+.33*glint+.42*rim);
    return float4(film,saturate(c.a)*opacity);
}
float4 sparkCore(float3 tint,float mask,float red,float fade) {
    float peak=max(tint.r,max(tint.g,tint.b));
    float core=smoothstep(.28,.96,mask);
    float3 heat=tint*(.60+.56*core)+peak*.47*core*core;
    return float4(heat*fade,red*fade)*mask;
}
float4 worldGlitter(float red:COLOR0,float2 uv:TEXCOORD0):COLOR0 {
    return sparkCore(tex2D(b,float2(red,0)).rgb,tex2D(a,uv).g,red,1);
}
float4 worldGlitterSoft(float red:COLOR0,float2 uv:TEXCOORD0,float4 p:TEXCOORD1,float3 v:TEXCOORD2):COLOR0 {
    return sparkCore(tex2D(lookup,float2(red,0)).rgb,tex2D(b,uv).g,red,softness(a,p,v.z));
}
// Execute single-fragment layers in place. No cross-process transfer
// of a full-resolution surface for each transparent draw.
float4 thresholdSoft(float2 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {
    float4 t=tex2D(a,uv);
    float f=saturate((tex2D(b,uv).r*c.x-c.y)/(c.z-c.y));
    return float4(t.rgb,2*saturate(t.a*c.a)*saturate(f*f*(3-2*f)));
}
float4 bright(float2 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {
    return float4(4*c.rgb,c.a*tex2D(a,uv).r);
}
float4 brightSoft(float2 uv:TEXCOORD0,float4 c:COLOR0,float4 p:TEXCOORD1,float3 v:TEXCOORD2):COLOR0 {
    return float4(4*c.rgb,tex2D(b,uv).r*c.a*softness(a,p,v.z));
}
float4 propAlphaBloom(float3 uv:TEXCOORD0):COLOR0 {
    float2 t=tex2D(a,uv.xy).rg;
    return float4(t.r*k[0].rgb*k[0].a,t.g*uv.z*k[1].x);
}
float4 propBloom(float2 uv:TEXCOORD0):COLOR0 {
    return float4(tex2D(a,uv).r*k[0].rgb*k[0].a,1);
}
float4 envBloom(float3 uv:TEXCOORD0):COLOR0 {
    float3 glow=tex2D(b,uv.xy*k[0].x+k[2].xy).rgb;
    return float4(tex2D(a,uv.xy).g*uv.z*glow*k[1].rgb,1);
}
float4 vertexBloom(float3 uv:TEXCOORD0):COLOR0 {
    float3 glow=tex2D(lookup,uv.xy+k[0].xy).rgb;
    return float4(tex2D(b,uv.xy).g*uv.z*glow*tex2D(a,uv.xy).rgb,1);
}
float4 opaqueTexture(float2 uv:TEXCOORD0):COLOR0 {
    return float4(tex2D(a,uv).rgb,1);
}
float4 paletteSoft(float4 uv:TEXCOORD0,float4 c:COLOR0,float4 p:TEXCOORD1,float3 v:TEXCOORD2):COLOR0 {
    return tex2D(b,uv.xy)*c*float4(tex2D(lookup,uv.zw).rgb,softness(a,p,v.z));
}
float4 palette(float4 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {
    return tex2D(a,uv.xy)*c*float4(tex2D(b,uv.zw).rgb,1);
}
float4 caustics(float2 uv:TEXCOORD0,float4 coords:TEXCOORD1,float4 c:TEXCOORD2):COLOR0 {
    float3 mask=tex2D(b,uv).rgb;
    float2 offset=mask.xy-.5;
    return c*lerp(tex2D(a,coords.xy+offset*k[0].xy).x,tex2D(a,coords.zw+offset*k[1].xy).y,mask.z);
}
float liquidAlpha(float4 uv) {
    return tex2D(a,uv.zw+(tex2D(b,uv.xy).xy-.5)*(2*k[0].x)).a*k[1].a;
}
float4 liquidAdd(float4 uv:TEXCOORD0):COLOR0 {return float4(k[2].rgb,liquidAlpha(uv));}
float4 liquidMask(float4 uv:TEXCOORD0):COLOR0 {return float4(k[3].rgb,liquidAlpha(uv)*k[2].a);}
// Vertex red and green independently weight the two glow colors. Keep
// the material fade on alpha so the bloom pass follows the character.
half4 beetleworxGlow(half2 uv:TEXCOORD0,half4 color:TEXCOORD1):COLOR0 {
    half4 base=tex2D(a,uv);
    half alpha=base.a*color.a*half(k[1].x);
    half3 first=base.rgb*half3(k[0].rgb)*color.r;
    half3 second=base.rgb*half3(k[2].rgb)*color.g;
    return half4(first+second,alpha);
}
// The vertex shader packs the normal across two varyings and supplies
// the signed bitangent. Keep the environment projection in full precision.
half4 reflectedGlow(half4 uvN:TEXCOORD1,half4 nT:TEXCOORD2,half3 bitangent:TEXCOORD3):COLOR0 {
    half3 N=normalize(half3(uvN.zw,nT.x));
    half3 T=normalize(nT.yzw);
    half3 B=normalize(bitangent);
    half3 encoded=tex2D(a,uvN.xy).xyz;
    half3 bump=encoded*2-1;
    half3 local=normalize(bump.x*T+B*bump.y+bump.z*N);
    half3 transformed=half3(dot(local,k[0].xyz),dot(local,k[1].xyz),dot(local,k[2].xyz));
    half3 world=normalize(transformed);
    float2 axis=float2(dot(world,k[3].xyz),dot(world,k[4].xyz));
    half2 uv=(axis+1)*half2(.5,-.5);
    half3 env=tex2D(b,uv).rgb;
    half mask=tex2D(lookup,uvN.xy).g;
    return half4((env+half3(k[5].rgb))*mask,1);
}
half4 actorGlowColorFirst(half gain:TEXCOORD0,half2 uv:TEXCOORD1):COLOR0 {
    half4 tint=k[0],mask=tex2D(a,uv);
    return half4(mask.rgb*tint.rgb*gain*tint.a,1);
}
float4 actorGlow(float2 uv:TEXCOORD0,float gain:TEXCOORD1):COLOR0 {
    return float4(tex2D(a,uv).rgb*k[0].rgb*gain*k[0].a,1);
}
)"
R"(// Static environment scrolling layers use offsets after the effect preshader.
half4 simpleLightFloor(half2 uv:TEXCOORD0,half3 light:TEXCOORD1):COLOR0 {
    half4 base=tex2D(a,uv);
    return half4(base.rgb*max(half3(k[0].rgb),light),1);
}
half4 doubleScrollAdd(half2 uv:TEXCOORD0,half4 color:TEXCOORD1):COLOR0 {
    float3 p=uv.xyx*half3(1,1,0)+half3(0,0,1);
    half2 first=half2(dot(p,k[0].xyz),dot(p,k[1].xyz));
    half2 second=half2(dot(p,k[2].xyz),dot(p,k[3].xyz));
    half4 x=tex2D(a,first+k[4].xy);
    half4 y=tex2D(b,second+k[5].xy);
    return (x+y)*color*.5;
}
// The soft variants use full precision UVs. The cutout variants interpolate
// at partial precision, then add their resolved offsets at full precision.
half4 scrollPair(float2 st0,float2 st1) {
    half4 x=tex2D(a,st0);
    half4 y=tex2D(b,st1);
    return x+y;
}
half4 scrollTrio(float2 st0,float2 st1,float2 st2) {
    half4 z=tex2D(lookup,st2);
    return scrollPair(st0,st1)+z;
}
half4 scrollCutoutLayers(half2 uv,bool third) {
    float2 st0=half2(k[0].xy)+uv;
    float2 st1=half2(k[1].xy)+uv;
    float2 st2=half2(k[2].xy)+uv;
    if (third) return scrollTrio(st0,st1,st2);
    return scrollPair(st0,st1);
}
// Average sampled RGB before applying the light floor. Vertex alpha
// modulates the sum before the threshold test in both color and depth.
half4 scrollModulate(half4 sum,half gain,half mean) {
    float4 weights=half4(0,0,0,1)*gain+half4(mean,mean,mean,0);
    return sum*weights;
}
half4 softScroll(half4 sum,half4 color,half mean,half scale,half3 minimum,half cutoff) {
    half4 value=scrollModulate(sum,color.w,mean);
    value.a=saturate((value.a*mean-cutoff)*scale);
    value.a=smoothstep(0,1,value.a);
    value.rgb*=max(minimum,color.rgb);
    return value;
}
half4 cutScroll(half4 sum,half4 color,half mean,half3 minimum,float cutoff) {
    half4 value=scrollModulate(sum,color.w,mean);
    value.a=value.a*mean>=cutoff?1:0;
    value.rgb*=max(minimum,color.rgb);
    return value;
}
half4 depthScroll(half sum,half gain,half mean,float cutoff,half4 clipPos) {
    half alpha=sum*gain*mean>=cutoff?1:0;
    half depth=clipPos.z/clipPos.w;
    return half4(depth,depth,depth,alpha);
}
half4 doubleScrollSoft(float2 uv:TEXCOORD0,half4 color:TEXCOORD1):COLOR0 {
    half4 sum=scrollPair(k[0].xy+uv,k[1].xy+uv);
    return softScroll(sum,color,.5,k[2].x,k[3].rgb,k[4].x);
}
half4 doubleScrollDepth(half2 uv:TEXCOORD0,half4 color:TEXCOORD1,half4 clipPos:TEXCOORD2):COLOR0 {
    return depthScroll(scrollCutoutLayers(uv,false).a,color.w,.5,k[2].x,clipPos);
}
half4 doubleScrollCutout(half2 uv:TEXCOORD0,half4 color:TEXCOORD1):COLOR0 {
    return cutScroll(scrollCutoutLayers(uv,false),color,.5,k[2].rgb,k[3].x);
}
half4 tripleScroll(float2 uv:TEXCOORD0,half4 color:COLOR0):COLOR0 {
    half4 x=tex2D(a,k[0].xy+uv);
    half4 y=tex2D(a,k[1].xy+uv);
    half4 z=tex2D(a,k[2].xy+uv);
    return (x+y+z)*color.w*(1.0/3.0);
}
half4 tripleScrollSoft(float2 uv:TEXCOORD0,half4 color:TEXCOORD1):COLOR0 {
    half4 sum=scrollTrio(k[0].xy+uv,k[1].xy+uv,k[2].xy+uv);
    return softScroll(sum,color,1.0/3.0,k[3].x,k[4].rgb,k[5].x);
}
half4 tripleScrollDepth(half2 uv:TEXCOORD0,half4 color:TEXCOORD1,half4 clipPos:TEXCOORD2):COLOR0 {
    return depthScroll(scrollCutoutLayers(uv,true).a,color.w,1.0/3.0,k[3].x,clipPos);
}
half4 tripleScrollCutout(half2 uv:TEXCOORD0,half4 color:TEXCOORD1):COLOR0 {
    return cutScroll(scrollCutoutLayers(uv,true),color,1.0/3.0,k[3].rgb,k[4].x);
}
half4 singleScroll(half2 uv:TEXCOORD0,half4 color:COLOR0):COLOR0 {
    float2 st0=half2(k[0].xy)+uv;
    half4 x=tex2D(a,st0);
    return x*color.w;
}
)"
R"(float4 doubleScroll(float2 uv:TEXCOORD0,float4 color:TEXCOORD1):COLOR0 {
    return (tex2D(a,uv+k[0].xy)+tex2D(a,uv+k[1].xy))*(color.w*.5);
}
float4 diffuseMask(float2 uv:TEXCOORD0,float4 color:COLOR0):COLOR0 {
    return float4(tex2D(a,uv).rgb,tex2D(b,uv).a)*color*k[0];
}
// The mesh and billboard vertex programs supply independent UVs.
// The diffuse texture moves while the alpha mask stays on the base UV.
float4 transformedDiffuseMask(half4 uv:TEXCOORD0,half4 color:COLOR0):COLOR0 {
    half4 diffuse=tex2D(a,uv.zw);
    half4 mask=tex2D(b,uv.xy);
    return float4(diffuse.rgb*color.rgb*k[0].rgb,mask.a*color.a*k[0].a);
}
// Vertex red selects a color on the first gradient row and scales opacity.
// Green from the diffuse texture masks all four channels.
half4 alphaGradientAdd(half2 uv:TEXCOORD0,half red:COLOR0):COLOR0 {
    half4 gradient=tex2D(b,red*half2(1,0));
    half4 mask=tex2D(a,uv);
    return half4(gradient.rgb,red)*mask.g;
}
// Gen3_FX_DiffuseMask_Clamp transforms only the diffuse lookup. The mask
// remains anchored to the original UV and uses the game's sampler state.
float4 centeredDiffuseMask(float2 uv:TEXCOORD0,float4 color:COLOR0):COLOR0 {
    half2 scale=k[1].xy;
    float2 diffuse=(uv-.5)*scale+k[2].xy+.5;
    half4 t=tex2D(a,diffuse);
    return float4(float3(t.rgb)*color.rgb*k[0].rgb,tex2D(b,uv).a*color.a*k[0].a);
}
float4 dualMaskCutout(float4 uv:TEXCOORD0,float4 c:COLOR0):COLOR0 {
    return float4(saturate(tex2D(a,uv.xy).rgb*k[0].rgb),tex2D(b,uv.zw).r>=c.x?saturate(c.a):0);
}
half4 scrollSoftEdge(float2 uv:TEXCOORD0,half4 c:COLOR0):COLOR0 {
    half4 image=tex2D(a,k[0].xy+uv);
    half edge=image.a*c.a-half(k[3].x);
    half opacity=saturate(edge*half(k[1].x));
    half4 color;
    color.a=(-2*opacity+3)*(opacity*opacity);
    color.rgb=image.rgb*max(half3(k[2].rgb),c.rgb);
    return color;
}
// The two threshold passes shift both c-register bindings. Keep the cutoff
// comparison at full precision and include equality for depth and color.
half4 scrollThresholdDepth(float2 uv:TEXCOORD0,half4 c:COLOR0,float4 clip:TEXCOORD2):COLOR0 {
    half4 image=tex2D(a,k[1].xy+uv);
    half4 depth;
    depth.a=float(image.a)*c.a>=k[0].x?1:0;
    depth.rgb=(clip.z/clip.w).xxx;
    return depth;
}
half4 scrollThresholdColor(float2 uv:TEXCOORD0,half4 c:COLOR0):COLOR0 {
    half4 image=tex2D(a,k[2].xy+uv);
    half4 color;
    color.a=float(image.a)*c.a>=k[1].x?1:0;
    color.rgb=image.rgb*max(half3(k[0].rgb),c.rgb);
    return color;
}
half4 scrollVertexTint(half2 uv:TEXCOORD0,half4 c:COLOR0):COLOR0 {
    half4 image=tex2D(a,uv);
    return image*c;
}
half4 envVertexAlpha(half3 reflection:TEXCOORD1,half4 c:TEXCOORD2):COLOR0 {
    half invLen=rsqrt(dot(reflection,reflection));
    float2 p=float2(reflection.xy)*invLen+1;
    half2 uv=half2(p.x*.5,1-half(p.y)*.5);
    half4 image=tex2D(a,uv);
    half4 tint=k[0];
    return half4(saturate(image.rgb*tint.rgb+c.rgb),image.a*tint.a*c.a);
}
// Keep the archive vertex stages, sampler state and independent UV channels.
// The additive palette scales alpha as well as RGB before vertex opacity.
half4 paletteScrollAdd(half3 uv:TEXCOORD0):COLOR0 {
    half2 pair=tex2D(a,uv.xy).rg;
    half phase=k[0].x;
    half4 pixel=tex2D(b,half2(lerp(pair.x,pair.y,phase),phase));
    pixel*=half(k[1].x);
    return half4(pixel.rgb,pixel.a*uv.z);
}
float4 compositeOpacity(half2 uv:TEXCOORD0,half4 tint:COLOR0):COLOR0 {
    float gate=tex2D(b,uv).r;
    half opacity=tex2D(a,uv).r;
    half4 color=half4(k[0])*tint;
    return float4(color.rgb,(opacity*color.a)*gate)*k[1];
}
half4 haloFade(half2 uv:TEXCOORD0,half4 tint:COLOR0,float4 clip:TEXCOORD1,float3 eye:TEXCOORD2):COLOR0 {
    half4 pixel=tex2D(b,uv);
    half3 base=saturate(half3(k[7].rgb)*tint.rgb);
    float3 edge=pixel.rgb-.5;
    half alpha=saturate(pixel.a*half(k[7].a)*tint.a);
    return half4(mad(half3(saturate(edge+edge)),1-base,base),alpha*softness(a,clip,eye.z));
}
// The projected mask and untransformed mask use different depth and color constants.
half4 animatedMaskFade(half2 uv:TEXCOORD0,half4 tint:COLOR0,float4 clip:TEXCOORD1,float3 eye:TEXCOORD2):COLOR0 {
    half3 q=half3(uv,1);
    half2 tc=half2(dot(q,k[7].xyz),dot(q,k[8].xyz));
    half m=tex2D(b,tc).r;
    return half4(mad(m,half3(k[4].rgb),half3(k[10].rgb)),m*tint.a*envFade(clip,eye.z,5,9));
}
half4 maskFade(half2 uv:TEXCOORD0,half4 tint:COLOR0,float4 clip:TEXCOORD1,float3 eye:TEXCOORD2):COLOR0 {
    half m=tex2D(b,uv).r;
    return half4(mad(m,half3(k[4].rgb),half3(k[8].rgb)),m*tint.a*envFade(clip,eye.z,5,7));
}
half4 maskGold(half2 uv:TEXCOORD0):COLOR0 {
    half3 q=half3(uv,1);
    half m=tex2D(a,half2(dot(q,k[0].xyz),dot(q,k[1].xyz))).r;
    half n=tex2D(b,half2(dot(q,k[2].xyz),dot(q,k[3].xyz))).r;
    half alpha=m*n*half(.65);
    return half4(1,.995,.726,alpha);
}
half4 maskColorAdd(float2 uv:TEXCOORD0):COLOR0 {
    float3 q=float3(uv,1);
    half m=tex2D(a,half2(dot(q,k[0].xyz),dot(q,k[1].xyz))).r;
    half n=tex2D(b,half2(dot(q,k[2].xyz),dot(q,k[3].xyz))).r;
    half weight=m*n;
    return half4(mad(weight,half3(k[6].rgb),half3(k[4].rgb)),weight*half(k[5].w));
}
float4 maskBoost(half4 uv:TEXCOORD0):COLOR0 {
    half4 x=tex2D(a,uv.xy),y=tex2D(b,uv.zw);
    float4 layer=float4(x)+float4(y)-.5;
    // The original alpha dot product repeats the same lane twice.
    return float4(mad(layer.rgb*2,k[1].rgb,k[0].rgb),layer.a*2*k[0].a);
}
half4 texturedThreshold(half2 uv:TEXCOORD0,half4 tint:COLOR0):COLOR0 {
    half4 pixel=tex2D(a,uv);
    half w=saturate((pixel.a*tint.a-half(k[0].x))*half(k[1].x));
    return half4(pixel.rgb*tint.rgb,mad(w,half(-2),half(3))*(w*w));
}
half4 cutoutDepth(half2 uv:TEXCOORD0,half4 tint:COLOR0,half4 clip:TEXCOORD1):COLOR0 {
    half alpha=tex2D(a,uv).a;
    half coverage=float(alpha)*tint.a>=k[0].x?1:0;
    return half4((clip.z/clip.w).xxx,coverage);
}
half4 cutoutColor(half2 uv:TEXCOORD0,half4 tint:COLOR0):COLOR0 {
    half4 pixel=tex2D(a,uv);
    return half4(pixel.rgb*tint.rgb,float(pixel.a)*tint.a>=k[0].x?1:0);
}
half4 thresholdMask(float4 uv:TEXCOORD0,half4 tint:COLOR0):COLOR0 {
    half3 layer=tex2D(a,uv.xy).rgb;
    layer*=saturate(half3(k[0].rgb)*tint.rgb);
    half gate=tex2D(b,uv.zw).r;
    return half4(saturate(layer+layer),gate>k[1].x?saturate(half(k[2].x)*tint.a):0);
}
float4 liquidWarp(float2 uv:TEXCOORD0,float4 tint:COLOR0):COLOR0 {
    float3 q=float3(uv,1);
    half2 field=half2(dot(q,k[2].xyz),dot(q,k[3].xyz));
    half2 offset=tex2D(b,field).rg;
    half2 base=half2(dot(q,k[0].xyz),dot(q,k[1].xyz));
    half4 pixel=tex2D(a,mad(offset,half(k[4].x),base));
    return pixel*tint;
}
half4 liquidWarpColor(half4 uv:TEXCOORD0,half2 ramp:TEXCOORD1):COLOR0 {
    half2 bend=tex2D(b,uv.zw).ab;
    bend-=.5;
    half4 pixel=tex2D(a,mad(bend,half(k[1].x),uv.xy));
    return pixel*half4(tex2D(lookup,ramp))*half4(k[0]);
}
half4 dragonGlow(half gain:TEXCOORD1):COLOR0 {
    half4 color=k[0];
    return half4(color.rgb*gain*color.a,1);
}
half4 flashRamp(half4 uv:TEXCOORD0):COLOR0 {
    half intensity=tex2D(b,half(k[0].x)*uv.zw).r;
    half3 color=tex2D(lookup,half2(0,intensity)).rgb;
    return half4(color*half(tex2D(a,uv.xy).g),1);
}
half4 spriteThreshold(half4 uv:TEXCOORD0,half4 tint:COLOR0):COLOR0 {
    half3 color=tex2D(b,uv.zw).rgb;
    half4 pixel=tex2D(a,uv.xy);
    half weight=saturate((pixel.a*tint.a-half(k[0].x))*half(k[1].x));
    return half4(color*pixel.rgb*tint.rgb,(mad(weight,half(-2),half(3)))*(weight*weight));
}
half4 tronGlow(half2 uv:TEXCOORD0):COLOR0 {
    half3 emission=half(tex2D(b,uv).r)*half3(k[0].rgb);
    return half4(emission*half3(tex2D(a,uv).rgb),1);
}
half4 actorAlphaGlow(half2 uv:TEXCOORD0,half4 gain:TEXCOORD1):COLOR0 {
    half4 pixel=tex2D(a,uv),tint=k[0];
    pixel.rgb*=tint.rgb;
    pixel.a*=gain.w;
    pixel.a*=half(k[1].x);
    pixel.rgb*=gain.x;
    return half4(pixel.rgb*tint.a,pixel.a);
}
half4 flameSmoke(half4 uv:TEXCOORD0,half4 tint:COLOR0):COLOR0 {
    half4 other=tex2D(b,uv.zw);
    half3 base=saturate(other.rgb*half3(k[1].rgb)*tint.r);
    float3 flame=lerp(base,k[1].rgb,tint.r);
    half3 smoke=saturate(tint.b*half3(k[2].rgb)+half3(k[0].rgb));
    half4 pixel=tex2D(a,uv.xy);
    return half4(saturate(pixel.rgb*smoke+flame),
                 saturate(other.a*pixel.a*tint.g+pixel.a*tint.a));
}
float4 paletteScroll(float3 uv:TEXCOORD0):COLOR0 {
    float2 lut=tex2D(a,uv.xy).rg;
    float4 pixel=tex2D(b,float2(lerp(lut.r,lut.g,k[0].x),k[0].x));
    pixel.a*=uv.z;
    return pixel;
}
float4 haloTint(float2 uv:TEXCOORD0,float4 tint:COLOR0):COLOR0 {
    float4 pixel=tex2D(a,uv);
    float3 base=saturate(k[0].rgb*tint.rgb);
    return float4(base+saturate(2*pixel.rgb-1)*(1-base),saturate(pixel.a*k[0].a*tint.a));
}
float4 distortionMap(float2 uv:TEXCOORD0):COLOR0 {
    float2 xy=tex2D(a,uv).ra;
    float2 d=abs(xy*2-1);
    return float4(xy,1,max(d.x,d.y)*k[0].x);
}
// Particle splats store the third basis axis in three interpolator W lanes.
// Preserve negative V for the ramp lookup and the texture's own address mode.
half4 splatParticle(float2 uv:TEXCOORD0,half4 n:TEXCOORD1,half4 t:TEXCOORD2,
                    half4 v:TEXCOORD3,half4 c:COLOR0):COLOR0 {
    half3 axis=normalize(half3(n.w,t.w,v.w));
    half4 image=tex2D(a,uv);
    half3 flat=half3(.5,.5,1);
    half3 bump=lerp(flat,image.xyz,half(k[6].x))*2-1;
    half3 N=normalize(bump.x*normalize(t.xyz)+bump.y*axis+bump.z*normalize(n.xyz));
    half3 r=normalize(half3(dot(N,half3(k[0].xyz)),dot(N,half3(k[1].xyz)),dot(N,half3(k[2].xyz))));
    float2 coord=1+float2(dot(r,k[3].xyz),dot(r,k[4].xyz));
    half2 lookupUV=coord*float2(.5,-.5);
    half4 color=tex2D(b,lookupUV);
    half edge=image.a*c.a-half(k[5].x);
    half opacity=saturate(edge*half(k[7].x));
    return half4(color.rgb*c.rgb,(-2*opacity+3)*(opacity*opacity));
}
// This variant binds the preshader color difference at c2.
half4 splatDecalSimple(half2 uv:TEXCOORD0):COLOR0 {
    half4 mask=tex2D(a,uv);
    half3 gain=k[2].rgb;
    return half4(mad(mask.rgb,gain,half3(k[1].rgb)),mask.a-half(k[0].x));
}
// Keep splats in submission order on the scene target. c10 already
// contains the color difference computed by the material preshader.
float4 splatDecal(float2 uv:TEXCOORD0,float4 n:TEXCOORD1,float4 t:TEXCOORD2,float4 v:TEXCOORD3):COLOR0 {
    float3 axis=normalize(float3(n.w,t.w,v.w));
    float3 bump=2*tex2D(b,uv).xyz-1;
    float3 N=normalize(bump.x*normalize(t.xyz)+bump.y*axis+bump.z*normalize(n.xyz));
    float3 r=normalize(float3(dot(N,k[0].xyz),dot(N,k[1].xyz),dot(N,k[2].xyz)));
    float2 coord=(1+float2(dot(r,k[3].xyz),dot(r,k[4].xyz)))*float2(.5,-.5);
    float4 paint=tex2D(a,uv);
    float3 color=(paint.rgb+tex2D(lookup,coord).rgb)*k[10].rgb+k[7].rgb;
    float ndh=dot(N,normalize(normalize(v.xyz)+k[5].xyz));
    float shine=exp2(k[9].x*(ndh>=.001?log2(saturate(ndh)):-9.96578407));
    return float4(color+shine*k[8].xyz,max(0,paint.a-k[6].x));
}
float4 simpleDepth(float2 uv:TEXCOORD0,float4 c:COLOR0,float4 q:TEXCOORD1):COLOR0 {
    return float4((q.z/q.w).xxx,tex2D(a,uv).a*c.a);
}
float4 softRGBA(float2 uv:TEXCOORD0,float4 c:COLOR0,float4 p:TEXCOORD1,float3 v:TEXCOORD2):COLOR0 {
    c.a*=softness(b,p,v.z);
    return c*tex2D(a,uv);
}
float rim(float3 n,float3 v,float exponent,float gain) {
    return saturate(pow(abs(1-dot(normalize(n),normalize(v))),exponent))*gain;
}
float4 sketch(float3 n:TEXCOORD0,float3 v:TEXCOORD1):COLOR0 {
    return float4(1,1,1,rim(n,v,k[0].x,k[1].x));
}
float distanceToPaint(float3 world,int start,int threshold) {
    float4 q=world.x*k[start]+world.y*k[start+1]+world.z*k[start+2]+k[start+3];
    return 1-tex2D(a,q.xy/q.w+.5).a-k[threshold].x;
}
float4 paintEdge(float3 world:TEXCOORD1):COLOR0 {
    float d=distanceToPaint(world,0,4);
    float t=d<0?1:saturate(abs(saturate(d*k[5].x)-.4)*3.77358484);
    return float4(k[6].rgb+t*k[7].rgb,1-t);
}
float4 outline(float3 n:TEXCOORD0,float3 v:TEXCOORD1,float3 world:TEXCOORD2):COLOR0 {
    float d=distanceToPaint(world,0,4);
    float side=abs(k[6].x-(d>=0 && saturate(d*k[5].x)>.4?1:0));
    return float4(1,1,1,side*rim(n,v,k[7].x,k[8].x));
}
// The projected cutout and stencil retain their authored threshold.
// Resolve a wet front around it using the footprint of the moving mask.
float4 worldPaintEdge(float3 world:TEXCOORD1):COLOR0 {
    float d=distanceToPaint(world,0,4);
    float phase=saturate(d*k[5].x);
    float x=abs(phase-.4);
    float width=clamp(fwidth(phase)*.55,.014,.085);
    float rim=1-smoothstep(.06-width,.06+width,x);
    float skirt=1-smoothstep(.025,.265,x);
    float3 pigment=k[6].rgb+saturate(x/.265)*k[7].rgb;
    // A raised meniscus has a bright leading lip, a colored body and
    // a thin shadow on the receding side. Follow the authored mask.
    float2 slope=float2(ddx(phase),ddy(phase));
    float key=saturate(.5+dot(slope,float2(-.29,-.40))*rsqrt(dot(slope,slope)+.00001));
    float wet=1-smoothstep(.006,.025+width,abs(phase-.442));
    float skirtShade=1-smoothstep(.015,.084+width,abs(phase-.313));
    float3 dye=saturate(pigment);
    float3 coat=dye*(1-.43*skirtShade)+sqrt(dye)*rim*(.15+.36*key);
    float3 flash=lerp(float3(.44,.77,1),1,key);
    return float4(coat+flash*wet*(.27+.55*key),d<0?0:skirt);
}
// Keep graphite marks at a fixed stroke width on the drawing plane.
float4 pencil(float3 n,float3 v,float edge,float gain,float2 page,float reveal) {
    float3 N=normalize(n);
    float turn=1-saturate(abs(dot(N,normalize(v))));
    float shade=saturate(.45-dot(N,float3(-.34,.58,.27)));
    float grain=frac(52.982*frac(dot(floor(page),float2(.06711,.005837))));
    float2 p=page+float2(1.7*sin(page.y*.046),.8*sin(page.x*.076));
    float2 strokes=float2(p.x+.57*p.y,p.y-.82*p.x)/float2(8,11);
    // Break long ruled lines into uneven pencil strokes. Grain only
    // modulates the lead pressure, never the outer visibility mask.
    float2 stroke=abs(frac(strokes)-.5);
    float2 pressure=.78+.22*sin(strokes.yx*1.24+floor(strokes)*4.35);
    float2 hatch=(1-smoothstep(.019,.13,stroke))*pressure;
    float lead=saturate(hatch.x*shade+.73*hatch.y*shade*shade);
    float w=min(.18,fwidth(turn));
    float contour=smoothstep(.71-w,.90,turn);
    float inside=smoothstep(.48-w,.60+w,turn)*(1-contour);
    float graphite=saturate(lead*.76+inside*.71+reveal*.95);
    float3 paper=float3(1,.946,.808)*(.925+.075*grain);
    float3 graphiteColor=float3(.127,.106,.148)+.069*grain;
    float3 pigment=lerp(paper,graphiteColor,graphite);
    // gain is the authored effectAlpha, including transitions to zero.
    // Lay the paper under the original rim without erasing its silhouette.
    float fill=saturate(gain)*(.14+.42*lead+.20*inside+.16*reveal);
    float alpha=saturate(edge+max(0,fill-edge)*(1-contour));
    return float4(pigment,alpha);
}
float4 worldOutline(float3 n:TEXCOORD0,float3 v:TEXCOORD1,float3 world:TEXCOORD2,float2 page:VPOS):COLOR0 {
    float d=distanceToPaint(world,0,4);
    float phase=saturate(d*k[5].x);
    float width=clamp(fwidth(phase)*.6,.008,.13);
    float side=abs(k[6].x-(d>=0?smoothstep(.4-width,.4+width,phase):0));
    float edge=rim(n,v,k[7].x,k[8].x);
    float lip=saturate((.055+width-abs(phase-.4))/(.055+width));
    float4 paper=pencil(n,v,edge,k[8].x,page,lip);
    paper.a*=side;
    return paper;
}
float4 worldSketch(float3 n:TEXCOORD0,float3 v:TEXCOORD1,float2 page:VPOS):COLOR0 {
    return pencil(n,v,rim(n,v,k[0].x,k[1].x),k[1].x,page,0);
}
float4 distort(float3 world:TEXCOORD0,float4 uv:TEXCOORD1):COLOR0 {
    float d=distanceToPaint(world,8,0);
    float side=abs(k[2].x-(d>=0 && saturate(d*k[1].x)>.4?1:0));
    return float4(.5*(tex2D(b,uv.xy).ra+tex2D(b,uv.zw).ra),1,2*side*k[6].x*k[7].x);
}
)";
}
