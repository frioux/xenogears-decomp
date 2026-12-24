-- Run by gte_redux.py inside PCSX-Redux: wait for the test program to raise its done flag,
-- write the results to $XG_GTE_OUT and quit.
local ffi = require('ffi')
local out = os.getenv('XG_GTE_OUT')
local results = tonumber(os.getenv('XG_GTE_RESULTS'))
local size = tonumber(os.getenv('XG_GTE_SIZE'))
local done = tonumber(os.getenv('XG_GTE_DONE'))
local magic = tonumber(os.getenv('XG_GTE_MAGIC'))
-- kept in a global so the listener is not collected
XG_GTE_LISTENER = PCSX.Events.createEventListener('GPU::Vsync', function()
    local ram = PCSX.getMemPtr()
    if ffi.cast('uint32_t*', ram + done)[0] == magic then
        local f = Support.File.open(out, 'TRUNCATE')
        f:write(ram + results, size)
        f:close()
        PCSX.quit(0)
    end
end)
