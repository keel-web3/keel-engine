-- OUT and FRAMES are written by the host in its owned scratch folder.
local frame, next_frame = 0, 1
local ffi = require('ffi')
Listener = PCSX.Events.createEventListener('GPU::Vsync', function()
  local tick = frame
  frame = frame + 1
  if tick ~= FRAMES[next_frame] then return end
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
  local file = Support.File.open(OUT .. '/frame-' .. tick .. '.ppm', 'TRUNCATE')
  file:write(string.format('P6\n%d %d\n255\n', w, h) .. table.concat(out))
  file:close()
  next_frame = next_frame + 1
  if next_frame > #FRAMES then PCSX.quit(0) end
end)
