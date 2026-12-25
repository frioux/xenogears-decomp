-- Run by boot_test.py inside PCSX-Redux: drive the game along a route by reading its state
-- from RAM, and write main RAM out at each stage. $XG_BOOT_CONFIG is a Lua file returning
-- {syms = {name = address}, out = directory, route = 'quick' | 'field' | 'visit',
--  visit = name, disc = 1 or 2, frames = n, shots = boolean, code = {binary = {address, hex of its first code}},
--  after = a Lua file for the end of the route, or ''}.
-- Everything reported is a line starting "XG ".
--
-- Buttons are the pad's. The US game swaps them when it reads them (ControllerRemapButtonState):
-- the pad's CROSS is the code's CTRL_BTN_CIRCLE and confirms, CIRCLE goes back, and SQUARE is
-- CTRL_BTN_TRIANGLE, the field menu button.
local ffi = require('ffi')
local cfg = dofile(os.getenv('XG_BOOT_CONFIG'))
local S = cfg.syms
local mem = PCSX.getMemPtr()
local pad = PCSX.SIO0.slots[1].pads[1]
local BUTTON = PCSX.CONSTS.PAD.BUTTON

PCSX.settings.spu.Speed = 20 -- emulated time is unchanged; this only unthrottles the run

local STATE_FIELD, STATE_BATTLE, STATE_WORLD_MAP, STATE_BATTLING, STATE_MOVIE = 1, 2, 3, 4, 6
local MENU_MAIN, MENU_LOAD_GAME = 0, 2
local NO_FIELD_REQUEST = 0xFF -- g_FieldRequestCode once the field's menu has returned
local TITLE_MAP = 490
-- where disc 2's route goes: a map of that disc in which the player walks under this value
local DISC2_MAP, DISC2_FLAG = 639, 281
local GAME_STATE_MAP_NUM = 0x231A -- offsetof(GameState, mapNum)

local function at(address) return mem + bit.band(address, 0x1fffff) end
local function u8(address) return at(address)[0] end
local function u16(address) return ffi.cast('uint16_t*', at(address))[0] end
local function u32(address) return ffi.cast('uint32_t*', at(address))[0] end
local function w8(address, value) at(address)[0] = value end
local function w32(address, value) ffi.cast('int32_t*', at(address))[0] = value end
local function w16(address, value) ffi.cast('uint16_t*', at(address))[0] = value end

local frames = 0
-- MainLoop clears g_CurGameState before entering a state, so the state that is running is
-- the last one that was asked for.
local running = 0

local function say(...) print('XG ' .. string.format(...)) end

local function mapNum() return u16(S.g_GameState + GAME_STATE_MAP_NUM) end
local function menuIndex() return u8(S.g_MenuOverlayIndex) end

local function dump(name)
    local f = Support.File.open(cfg.out .. '/' .. name .. '.ram', 'TRUNCATE')
    f:write(mem, 0x200000)
    f:close()
    if cfg.shots then
        local shot = PCSX.GPU.takeScreenShot()
        local file = string.format('%s/%s_%d_%d_%d.shot', cfg.out, name, shot.width, shot.height, tonumber(shot.bpp))
        f = Support.File.open(file, 'TRUNCATE')
        f:writeMoveSlice(shot.data)
        f:close()
    end
end

local function stage(name)
    dump(name)
    say('STAGE %s frame=%d map=%d', name, frames, mapNum())
end

-- The route runs as a coroutine that is resumed once per vertical blank.
local function sleep(n)
    for _ = 1, n do coroutine.yield() end
end

local function tap(button)
    pad.setOverride(BUTTON[button])
    sleep(6)
    pad.clearOverride(BUTTON[button])
    sleep(6)
end

local function fail(name, why)
    dump('failed')
    say('FAIL %s frame=%d running=%d map=%d %s', name, frames, running, mapNum(), why)
    PCSX.quit(1)
    coroutine.yield()
end

-- Wait until done() holds, tapping `button` (if any) every `every` frames meanwhile.
local function await(name, limit, done, button, every)
    local deadline, nextTap = frames + limit, frames
    while not done() do
        if frames >= deadline then fail(name, 'timed out after ' .. limit .. ' frames') end
        if button and frames >= nextTap then
            nextTap = frames + (every or 60)
            tap(button)
        else
            coroutine.yield()
        end
    end
end

-- whether a binary's code is at its load address, by its first few instructions
local function loaded(name)
    local address, hex = cfg.code[name][1], cfg.code[name][2]
    for i = 0, #hex / 2 - 1 do
        if u8(address + i) ~= tonumber(hex:sub(2 * i + 1, 2 * i + 2), 16) then return false end
    end
    return true
end

local function inField() return running == STATE_FIELD end

local function fieldReady()
    return inField() and u32(S.g_FieldSceneLoaded) == 1
end

local function playerInControl()
    return fieldReady() and u32(S.g_FieldPlayerInputEnabled) == 1
end

-- Power on to the title screen, then from New Game to the first moments of a new game.
local function toTitle()
    await('movie', 3000, function() return running == STATE_MOVIE end)
    sleep(400)
    stage('movie')
    await('title', 3000, function() return fieldReady() and u32(S.g_GameSceneMapNum) == TITLE_MAP end, 'START')
    sleep(300)
    stage('title')
end

local function newGame()
    toTitle()
    await('title_menu', 3000, function() return menuIndex() == MENU_LOAD_GAME end, 'CROSS', 120)
    sleep(240)
    stage('title_menu')
    tap('UP') -- from Continue to New Game
    sleep(100)
    await('new_game', 1500, function() return inField() and mapNum() ~= TITLE_MAP end, 'CROSS', 200)
    sleep(600)
    stage('new_game')
end

local fieldMenu

-- Disc 2 starts no game (New Game asks for disc 1) and there is no save to load: from the
-- title, which is a field map, the field is told to change map as its debug warp does.
local function discTwoField()
    w16(S.g_FieldScriptMemory, DISC2_FLAG)
    w16(S.g_FieldScriptMemory + 2, 0) -- the map entry argument
    w32(S.g_GameSceneMapNum, DISC2_MAP)
    w32(S.g_FieldMapTransitionGate, 0)
    say('FORCED frame=%d the field was told to change to map %d, scenario flag %d', frames, DISC2_MAP, DISC2_FLAG)
    await('forced_field', 3000, function() return mapNum() == DISC2_MAP and playerInControl() end, 'CROSS', 60)
    sleep(300)
    stage('forced_field')
    fieldMenu()
end

-- The opening: narration, the scripted gear battle, and Fei's room in Lahan.
local function opening()
    await('battle', 20000, function() return running == STATE_BATTLE end, 'CROSS', 40)
    sleep(600)
    stage('battle')
    await('after_battle', 20000, inField, 'CROSS', 40)
    stage('after_battle')
    fieldMenu()
end

-- Open the field's menu and close it again.
function fieldMenu()
    -- Scripted scenes and dialogue, until the field takes the menu button. A press of CROSS
    -- in the room looks at the painting, so give each press time to show what it did.
    local deadline = frames + 20000
    -- On disc 2 no menu has been open, so the index says the main menu already: wait for its code.
    local function opened()
        if cfg.disc == 2 then return loaded('menu') end
        return menuIndex() == MENU_MAIN
    end
    while not opened() do
        if playerInControl() then
            sleep(30)
            tap('SQUARE')
            sleep(150)
        else
            tap('CROSS')
            for _ = 1, 400 do
                if playerInControl() then break end
                coroutine.yield()
            end
        end
        if frames >= deadline then fail('field_menu', 'the field menu never opened') end
    end
    sleep(150)
    stage('field_menu')
    await('menu_closed', 3000, function() return u32(S.g_FieldRequestCode) == NO_FIELD_REQUEST end, 'CIRCLE', 120)
    await('menu_closed', 1000, playerInControl)
    sleep(300)
    stage('menu_closed')
end

-- Forced visits, from Fei's room. The field is made to do what its script's "change game state" opcode does,
-- with the kernel menu (state 0) as the target; from there on the retail menus are driven.
local KERNEL_CHOICE = {world_map = 2, battling = 3, menu = 4}
local VISIT_STATE = {world_map = STATE_WORLD_MAP, battling = STATE_BATTLING}
-- the menu state's debug selector: its choices are MENU_OVERLAY_*, counted from the main menu
local MENU_SELECTOR = {member_change = 1, name_entry = 3, shop = 4, gear_shop = 5}

-- What the field script's "change game state" opcode does; FieldMain acts on it. With bit
-- 7 set the field first starts an encounter load (GameStartEncounterLoad), which makes battle
-- show its encounter picker.
local function fieldChangesState(state)
    await('field_ready', 3000, fieldReady)
    w32(S.g_FieldNextGameState, state)
    w32(S.g_FieldGameStateChangeRequest, 0)
    say('FORCED frame=%d the field was told to change to game state 0x%02x', frames, state)
end

-- A whole battle: the retail picker (game CROSS, the pad's CIRCLE, counts its first cell
-- down from scene 3 to scene 0), START, then confirm everything until the results screen.
local function forcedBattle()
    fieldChangesState(0x80 + STATE_BATTLE)
    await('battle_select', 3000, function() return loaded('battle_select') end)
    sleep(300)
    stage('battle_select')
    for _ = 1, 3 do
        tap('CIRCLE')
        sleep(30)
    end
    tap('START')
    -- both are read from the disc while the battle runs: give the read time to finish
    await('battle_start', 3000, function() return loaded('battle_start') end)
    sleep(60)
    stage('battle_start')
    await('battle_end', 30000, function() return loaded('battle_end') end, 'CROSS', 40)
    sleep(10)
    stage('battle_end')
end

local function visit(name)
    if name == 'battle' then return forcedBattle() end
    local overlay = MENU_SELECTOR[name]
    local choice = KERNEL_CHOICE[overlay and 'menu' or name]
    fieldChangesState(0)
    await('kernel_menu', 3000, function() return u32(S.g_KernelMenuIsRunning) == 1 end)
    sleep(120)
    stage('kernel_menu')
    await('kernel_choice', 600, function() return u32(S.g_KernelMenuCurChoice) == choice end, 'DOWN', 30)
    if overlay then
        -- the title menu left this clear, and the menu state then expects a loaded overlay
        w8(S.g_MenuDebugEnabled, 1)
        say('FORCED frame=%d g_MenuDebugEnabled = 1', frames)
    end
    running = 0
    tap('CROSS')
    if overlay then
        sleep(240)
        for _ = 1, overlay do
            tap('RIGHT')
            sleep(20)
        end
        tap('CROSS')
        await(name, 900, function() return menuIndex() == overlay end)
    else
        await(name, 1500, function() return running == VISIT_STATE[name] end)
    end
    sleep(600)
    stage(name)
    sleep(900)
    stage(name .. '_later')
end

local function route()
    if cfg.route == 'quick' then
        sleep(cfg.frames - 1)
        stage('boot')
    else
        if cfg.disc == 2 then
            toTitle()
            discTwoField()
        else
            newGame()
            opening()
        end
        if cfg.route == 'visit' then visit(cfg.visit) end
        if cfg.after ~= '' then
            -- the file returns a function of what a route is written with
            dofile(cfg.after){say = say, stage = stage, sleep = sleep, await = await, tap = tap, fail = fail,
                              pad = pad, BUTTON = BUTTON, u16 = u16, u32 = u32, w32 = w32,
                              w16 = w16,
                              mapNum = mapNum, playerInControl = playerInControl}
        end
    end
    say('DONE frame=%d', frames)
    PCSX.quit(0)
    coroutine.yield()
end

local driver = coroutine.create(route)

-- A CPU exception other than an interrupt or a system call, or the game's own error screen.
local function fault()
    local regs = PCSX.getRegisters()
    local cause = bit.band(bit.rshift(regs.CP0.r[13], 2), 31)
    local pc = regs.rawPC
    local crashed = cause ~= 0 and cause ~= 8
    local errored = pc >= S.GameHandleError and pc < S.GameHandleErrorEnd
    if not crashed and not errored then return false end
    local words = {}
    for i = 0, 31 do words[#words + 1] = string.format('%08x', regs.GPR.r[i]) end
    dump('fault')
    say('FAULT frame=%d cause=%d epc=%08x bad=%08x pc=%08x running=%d', frames, crashed and cause or -1,
        regs.CP0.r[14], regs.CP0.r[8], pc, running)
    say('REGS %s', table.concat(words, ' '))
    return true
end

local lastLine = ''
local function tick()
    frames = frames + 1
    -- the variables below are the game's only once its executable has started
    if frames > 600 then
        local requested = u32(S.g_CurGameState)
        if requested >= 1 and requested <= 6 then running = requested end
        local line = string.format('running=%d map=%d menu=%d', running, mapNum(), menuIndex())
        if line ~= lastLine then
            say('STATE frame=%d %s', frames, line)
            lastLine = line
        end
        if fault() then
            PCSX.quit(1)
            return
        end
    end
    if coroutine.status(driver) == 'suspended' then
        local ok, err = coroutine.resume(driver)
        if not ok then
            say('FAIL driver frame=%d %s', frames, tostring(err))
            PCSX.quit(1)
        end
    end
end

-- kept in a global so the listener is not collected
XG_BOOT_LISTENER = PCSX.Events.createEventListener('GPU::Vsync', tick)
