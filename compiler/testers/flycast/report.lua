-- Waits for the ROM's flag at 0x8C00F000, keeps its report in a file, and leaves a second file to say so.
local out = os.getenv("MOLTEN_OUT")
local done = false
flycast_callbacks = {
  vblank = function()
    if done or flycast.memory.read32(0x8C00F000) ~= 0x4D4F4C54 then return end
    done = true
    local from, size = flycast.memory.read32(0x8C00F004), flycast.memory.read32(0x8C00F008)
    local f = io.open(out .. ".sav", "wb")
    for i = 0, size - 1 do f:write(string.char(flycast.memory.read8(from + i))) end
    f:close()
    f = io.open(out .. ".done", "w")
    f:close()
  end
}
