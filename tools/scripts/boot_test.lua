-- Run by boot_test.py inside PCSX-Redux: count vertical blanks, then write main RAM to
-- $XG_BOOT_RAM and quit. $XG_BOOT_FRAMES is the number of frames to run.
local frames = 0
local target = tonumber(os.getenv('XG_BOOT_FRAMES'))
local out = os.getenv('XG_BOOT_RAM')
-- kept in a global so the listener is not collected
XG_BOOT_LISTENER = PCSX.Events.createEventListener('GPU::Vsync', function()
    frames = frames + 1
    if frames == target then
        local f = Support.File.open(out, 'TRUNCATE')
        f:write(PCSX.getMemPtr(), 0x200000)
        f:close()
        PCSX.quit(0)
    end
end)
