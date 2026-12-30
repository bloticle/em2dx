#pragma once
#include <cstdint>
#include <string_view>
#include <cmath>
#include "boss_rolls.hpp"
#include "dragon_armor.hpp"
#include "ride_masks.hpp"

namespace em2dx::net {
// 0/0 means unavailable. An actor in a death/respawn sequence must
// finish that transition through the local game.
struct Health {
    uint16_t current{},maximum{};
    bool valid() const {return current<=maximum && maximum<=1024;}
    bool reconcile(Health local) const {
        return valid() && local.valid() && current && local.current &&
               current!=local.current && maximum==local.maximum;
    }
};
struct FightField { Fight fight; const char* name; };
inline constexpr FightField fields[]={
    {Fight::Dragon,"blotworxDragonStageNum"},
    {Fight::Dragon,"blotworxDragonCurrentSpatter"},
    {Fight::Dragon,"blotworxDragonRouteTaken"},
    {Fight::Dragon,"blotworxDragonArmorPaintedCounter"},
    {Fight::Dragon,"blotworxDragonElectroShockCounter"},
    {Fight::Prescott,"MechTurret_StageNum"},
    {Fight::Prescott,"MechTurret_CurrentFightState"},
    {Fight::Prescott,"MT_CurrentRoute"},
    {Fight::Prescott,"MT_Health"},
    {Fight::Prescott,"MT_NumLoadersDestroyed"},
    {Fight::Prescott,"MT_paintTank"},
    {Fight::Prescott,"MT_thinnerTank"},
    {Fight::Prescott,"Mech_CurrentPath"},
    {Fight::Prescott,"Mech_ThinnedArmour"},
    {Fight::Prescott,"Mech_HeadDamage"},
    {Fight::Ride,"tankLevel"},
    {Fight::Ride,"spiderBoss_State"},
    {Fight::Ride,"spiderBoss_IsFirstStage"},
    {Fight::Ride,"spiderBoss_BattleStage"},
    {Fight::Ride,"MasksPaintState"},
    {Fight::Ride,"MasksUpState"},
    {Fight::Prescott,"MechDead"},
    {Fight::Prescott,"HasCutscenePlayed1"},
    {Fight::Prescott,"BeenZapped2"},
    {Fight::Prescott,"BeenZapped5"},
    {Fight::Prescott,"BeenZapped6"}
};
constexpr unsigned fieldCount=sizeof(fields)/sizeof(fields[0]);
static_assert(fieldCount<=29);
enum MechField:unsigned {
    mechPath=12,thinned,damage,mechDead=21,cogIntro,zap2,zap5,zap6
};
struct MechExit {
    enum Result:uint32_t { None,Paint,Thinner };
    Result result{};
    uint32_t path{};
    bool valid() const {return result==None ? !path : result<=Thinner && path<=1;}
    bool operator==(const MechExit&) const = default;
};
struct MechParts {
    static constexpr unsigned count=8,faces=31,cogs=224;
    uint16_t known{},painted{};
    uint32_t difference(MechParts other) const {
        return known & other.known & (painted^other.painted);
    }
};
struct Encounter {
    Health players[2]{};
    Fight fight{};
    uint32_t present{};
    float values[fieldCount]{};
    RollPositions rolls{};
    RideMasks masks{}; // occupies the protocol 12 reserved word after the roll counters
    DragonArmor armor{};
    MechParts mech{};
    // Existing encounter telemetry supplies the native phase of a fight.
    // Only observe whether the script has left its startup phase.
    bool started() const {
        for (unsigned i=0;i<fieldCount;i++) {
            if (!(present&(1u<<i)) || fields[i].fight!=fight) continue;
            const std::string_view name=fields[i].name;
            if (name.ends_with("StageNum") || name.ends_with("BattleStage")) return values[i]>0;
        }
        return false;
    }
    bool validMasks() const {
        return masks.valid() && (!masks.known || (fight==Fight::Ride && (present&(1u<<17)) &&
            values[17]==float(masks.platform&1)));
    }
    // HasCutscenePlayed1 records the first powered cog, not victory.
    bool outsideMech() const {
        constexpr auto required=(7u<<mechPath)|(3u<<mechDead);
        auto path=values[mechPath],intro=values[cogIntro];
        return fight==Fight::Prescott && (present&required)==required &&
            (intro==0 || intro==1) && (path==0 || path==1);
    }
    bool activeMech() const {
        auto hits=values[damage];
        return outsideMech() && values[mechDead]==0 && (hits==0 || hits==1 || hits==2);
    }
    MechExit victory() const {
        if (!outsideMech() || values[mechDead]!=1) return {};
        const auto path=unsigned(values[mechPath]);
        const auto hits=values[damage];
        if (hits==-50) return {MechExit::Thinner,path};
        if ((hits==0 || hits==1 || hits==2) && values[cogIntro]==1 && power()==7)
            return {MechExit::Paint,path};
        return {};
    }
    int power() const {
        constexpr auto required=7u<<zap2;
        if ((present&required)!=required) return -1;
        int result=0;
        for (unsigned i=zap2;i<=zap6;++i) {
            if (values[i]==1) result|=1<<(i-zap2);
            else if (values[i]!=0) return -1;
        }
        return result;
    }
    bool validMech() const {
        if (!mech.known) return !mech.painted;
        if (!activeMech() || (mech.painted&~mech.known)) return false;
        return mech.known==MechParts::faces || (power()>=0 &&
            (mech.known==MechParts::cogs || mech.known==(MechParts::faces|MechParts::cogs)));
    }
    uint32_t armorMask() const {
        // Stage, route and armor counter must all be present in this sample.
        return fight==Fight::Dragon && (present&13)==13 ? DragonArmor::mask(values[0],values[2]) : 0;
    }
    uint32_t armorContext(const Encounter& local) const {
        if (!armorMask() || armorMask()!=local.armorMask() ||
            values[0]!=local.values[0] || values[2]!=local.values[2]) return 0;
        return unsigned(values[0])*4+unsigned(values[2]);
    }
    bool valid() const {
        if (fight>Fight::Ride || present>>fieldCount || !rolls.valid(fight) || !armor.valid(armorMask()) || !validMech() || !validMasks() ||
            !players[0].valid() || !players[1].valid()) return false;
        for (unsigned i=0;i<fieldCount;++i) {
            if (!(std::abs(values[i])<=100000.f)) return false;
            if ((present>>i&1) && fields[i].fight!=fight) return false;
        }
        return true;
    }
    uint32_t difference(const Encounter& local) const {
        if (fight==Fight::None || fight!=local.fight) return 0;
        uint32_t diff=present^local.present;
        for (unsigned i=0;i<fieldCount;i++) if ((present&local.present)>>i&1) {
            if (std::abs(values[i]-local.values[i])>.01f) diff|=1u<<i;
        }
        if (armorContext(local) && armor.difference(local.armor)) diff|=1u<<fieldCount;
        if (mech.difference(local.mech)) diff|=2u<<fieldCount;
        if (masks.known && local.masks.known && masks!=local.masks) diff|=4u<<fieldCount;
        return diff;
    }
};
}
