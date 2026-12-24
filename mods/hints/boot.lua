-- The end of the field route for mods/hints/test.py (boot_test.py --after): hold L2 in the map
-- the opening leaves the player in, then under another value of the scenario flag, then in the
-- next map along the way. test.py reads what the mod did from the RAM dump of each stage.
-- $XG_MOD_CONFIG returns {syms = {name = address}, other = {[map] = flag}, here = {[map] = flag},
-- dest = {[exit number] = map}}.
local cfg = dofile(os.getenv('XG_MOD_CONFIG'))
local S = cfg.syms

-- words of ModHintsState (mods/hints/src/field/main/hints.inc)
local ROUTE, TARGET, ARROWS = 3, 4, 11
local TARGET_POINT = 1
local SCENARIO_FLAG, NEXT_MAP_FLAGS = 0, 2 -- script variables, by byte address
local GATE_OPEN = 0

return function(h)
    local function state(word) return h.u32(S.g_ModHintsState + 4 * word) end
    local function setFlag(value) h.w16(S.g_FieldScriptMemory + SCENARIO_FLAG, value) end
    local function flag() return h.u16(S.g_FieldScriptMemory + SCENARIO_FLAG) end

    local function held(name, ...)
        local buttons = {...}
        for _, b in ipairs(buttons) do h.pad.setOverride(h.BUTTON[b]) end
        h.sleep(60)
        h.stage(name)
        for _, b in ipairs(buttons) do h.pad.clearOverride(h.BUTTON[b]) end
        h.sleep(10)
    end

    local map = h.mapNum()
    local natural = flag()
    held('mod_idle') -- no button: nothing may be drawn
    held('mod_first', 'L2')
    local route = state(ROUTE)

    local other = cfg.other[map]
    if not other then h.fail('mod_flag', 'no flag value with a place to point at in this map') end
    setFlag(other)
    held('mod_flag', 'L2')
    if cfg.here[map] then
        setFlag(cfg.here[map])
        held('mod_here', 'L2')
    else
        h.say('NOHERE map=%d', map)
    end
    setFlag(natural)
    held('mod_released')
    held('mod_both', 'L2', 'R2') -- the gear toggle's chord: nothing may be drawn
    h.sleep(120)

    -- on to the next map, as the field's debug warp does (FieldMain)
    local dest = cfg.dest[route]
    if not dest then h.fail('mod_next_map', 'the first lookup has no exit, route ' .. route) end
    h.w32(S.g_GameSceneMapNum, dest)
    h.w16(S.g_FieldScriptMemory + NEXT_MAP_FLAGS, 0)
    h.w32(S.g_FieldMapTransitionGate, GATE_OPEN)
    h.say('FORCED frame=0 the field was told to change to map %d', dest)
    h.await('mod_next_map', 3000, function()
        return h.mapNum() == dest and h.u32(S.g_FieldSceneLoaded) == 1 and h.playerInControl()
    end, 'CROSS', 60)
    h.sleep(120)
    local before = state(ARROWS)
    held('mod_next_map', 'L2')
    if state(TARGET) ~= TARGET_POINT or state(ARROWS) == before then
        setFlag(cfg.other[dest] or natural)
        held('mod_next_map_flag', 'L2')
    end
end
