-- Waits for the replay's report in RAM, writes it and the last picture, and leaves. WANT and OUT come from want.lua.
local frames = 0
local found = nil
local after = 0
local function find()
  local mem = PCSX.getMemPtr()
  for at = 0, 0x1FFFE0, 32 do
    if mem[at] == 77 and mem[at + 1] == 79 and mem[at + 2] == 76 and mem[at + 3] == 84 and mem[at + 4] == bit.band(WANT, 255) and mem[at + 5] == bit.rshift(WANT, 8) then return at end
  end
  return nil
end
local function save()
  local ffi = require("ffi")
  local mem = PCSX.getMemPtr()
  local size = math.min(0x80000, 0x200000 - found)
  local sav = Support.File.open(OUT .. ".sav", "TRUNCATE")
  sav:write(ffi.string(mem + found, size))
  sav:close()
  local shot = PCSX.GPU.takeScreenShot()
  local data = tostring(shot.data)
  local w, h = shot.width, shot.height
  local out = {}
  if shot.bpp == 1 or tonumber(shot.bpp) == 0 then
    for i = 0, w * h - 1 do
      local a, b = data:byte(i * 2 + 1, i * 2 + 2)
      local v = a + b * 256
      out[#out + 1] = string.char(bit.lshift(bit.band(v, 31), 3), bit.lshift(bit.band(bit.rshift(v, 5), 31), 3), bit.lshift(bit.band(bit.rshift(v, 10), 31), 3))
    end
  else
    out[1] = data
  end
  local ppm = Support.File.open(OUT .. ".ppm", "TRUNCATE")
  ppm:write(string.format("P6\n%d %d\n255\n", w, h) .. table.concat(out))
  ppm:close()
  PCSX.quit(0)
end
Listener = PCSX.Events.createEventListener("GPU::Vsync", function()
  frames = frames + 1
  if found then
    after = after + 1
    if after == 3 then save() end
    return
  end
  if frames % 30 == 0 then found = find() end
  if frames > WANT * 5 + 1200 then
    print("no report after " .. frames .. " frames")
    PCSX.quit(1)
  end
end)
