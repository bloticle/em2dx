-- Installed once into the PC VM. Only local definitions are compiled.
-- The peer supplies a numeric index and bounded numeric data.
local ids, handlers = {}, {}
local ready = {}
local function bind(id, text, run)
    ids[text] = id
    handlers[id] = run
end
-- ACTIONS

local patterns = {}
local function dynamic(id, pattern, run)
    patterns[id] = pattern
    handlers[id] = run
end
dynamic(501,"^DBC_OnTowerFallReady%(([%d%.%-]+)%)$",function(v) DBC_OnTowerFallReady(v) end)
dynamic(502,"^MT_SetTarget%(MechTurret_name, 'ThinnerTarget(%d+)'%)$",function(v)
    MT_SetTarget(MechTurret_name,"ThinnerTarget"..tostring(v))
end)
dynamic(503,"^NewRide_GotoLowerSectionSync%(([%d%.%-]+)%)$",function(v) NewRide_GotoLowerSectionSync(v) end)
dynamic(504,"^AUT_v2_PlayerInZoneSync%(([%d%.%-]+)%)$",function(v) AUT_v2_PlayerInZoneSync(v) end)
dynamic(505,"^StartRotateToPosition%('TRT_BlotSpring', ([%d%.%-]+)%)$",function(v) StartRotateToPosition("TRT_BlotSpring",v) end)
dynamic(506,"^TRT_SetElectricRotation_Sync%(([%d%.%-]+)%)$",function(v) TRT_SetElectricRotation_Sync(v) end)
dynamic(507,"^TRT_RotateTrackSync%(([%d%.%-]+)%)$",function(v) TRT_RotateTrackSync(v) end)

-- Only the argument values used by the native training and costume code.
-- No peer-provided string is ever parsed by HKS.
bind(509,"OST_Layer1_BWXFodderTrainingSync('Hacked')",function() OST_Layer1_BWXFodderTrainingSync("Hacked") end)
bind(510,"OST_Layer1_BWXFodderTrainingSync('AtNode')",function() OST_Layer1_BWXFodderTrainingSync("AtNode") end)
local wardrobe={"mickey","oswald","Building_A_Building","Gremlin","Knight","Tron",
    "Mad_Doctor","Fire_Fighter","Sorcerers_Apprentice","Track_Runner","Touchdown_Mickey",
    "Steamboat_Willie","Brave_Little_Tailor"}
local function outfit(code, item, player)
    bind(code,"MSS_CostumeSync('"..item.."','"..player.."')",function() MSS_CostumeSync(item,player) end)
end
for i=1,13 do
    outfit(509+2*i,wardrobe[i],"mickey")
    outfit(510+2*i,wardrobe[i],"oswald")
end

ready[501]=function() return DBC_OnTowerFallReady ~= nil end
ready[502]=function() return MT_SetTarget ~= nil end
ready[503]=function() return NewRide_GotoLowerSectionSync ~= nil end
ready[504]=function() return AUT_v2_PlayerInZoneSync ~= nil end
ready[505]=function() return StartRotateToPosition ~= nil end
ready[506]=function() return TRT_SetElectricRotation_Sync ~= nil end
ready[507]=function() return TRT_RotateTrackSync ~= nil end
ready[509]=function() return OST_Layer1_BWXFodderTrainingSync ~= nil end
ready[510]=ready[509]
for i=511,536 do ready[i]=function() return MSS_CostumeSync ~= nil end end

function __EM2DXDispatch(id, value, owner, activator)
    local run = handlers[id]
    if not run or (ready[id] and not ready[id]()) then return false end
    return __EM2DXThread(function() run(value) end, owner, activator)
end

local function sync(text, owner, activator)
    if IsNetworkClient() then return end
    local id, value = ids[text], 0
    if not id then
        for index, pattern in pairs(patterns) do
            local first,last,arg = string.find(text,pattern)
            if first then
                id,value=index,tonumber(arg)
                break
            end
        end
    end
    if id and value then
        if IsNetworkConnected() then __EM2DXSend(id,value,owner,activator) end
        if not __EM2DXDispatch(id,value,owner,activator) then __EM2DXMissing() end
    else
        __EM2DXMissing()
    end
end
function SyncScriptHandleCall(text,owner,activator) sync(text,owner,activator) end
function SyncScriptCall(text) sync(text,nil,nil) end
