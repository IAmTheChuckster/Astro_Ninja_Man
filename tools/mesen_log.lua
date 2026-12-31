-- Reference log from Mesen: cycle count and RAM at every vblank interrupt,
-- plus pictures. Settings come from work/mesen/job.lua, written by tools/compare.py.
dofile("D:/GitHub/Astro_Ninja_Man/work/mesen/job.lua")
local log = io.open(JOB.log, "wb")
local n, at, pad = 0, 1, {}
local ram, u8, char, concat = emu.memType.nesInternalRam, emu.read, string.char, table.concat
local bit = { a = 1, b = 2, select = 4, start = 8, up = 16, down = 32, left = 64, right = 128 }
local last_pic = 0
emu.addEventCallback(function()
  local t = {}
  for i = 0, 2047 do t[i + 1] = char(u8(i, ram)) end
  local cyc = JOB.cycles and emu.getState()["cpu.cycleCount"] or 0
  log:write(string.pack("<I4", cyc), concat(t))
  while JOB.inputs[at] and JOB.inputs[at][1] <= n do
    local v = JOB.inputs[at][2]
    for k, m in pairs(bit) do pad[k] = v & m ~= 0 end
    at = at + 1
  end
  n = n + 1
  if n >= JOB.count then log:close(); emu.stop(0) end
end, emu.eventType.nmi)
-- On a real NES, sampled audio corrupts some controller reads and the game then
-- drops the input for a frame. The port has no such fault, so give the game the
-- clean value here, right after its two reads and before it compares them.
local live = 0
emu.addEventCallback(function()
  local v = 0
  for k, m in pairs({ a = 128, b = 64, select = 32, start = 16, up = 8, down = 4, left = 2, right = 1 }) do
    if pad[k] then v = v | m end
  end
  live = v
  emu.setInput(pad, 0)
end, emu.eventType.inputPolled)
emu.addMemoryCallback(function()
  emu.write(0x80, live, ram); emu.write(0x86, live, ram)
  emu.write(0x81, 0, ram); emu.write(0x88, 0, ram)
end, emu.callbackType.exec, 0xFA16)
emu.addEventCallback(function()
  -- the picture shown just before interrupt n+1 belongs to host picture n
  if JOB.every > 0 and n ~= last_pic and n % JOB.every == 0 then
    last_pic = n
    local b, t = emu.getScreenBuffer(), {}
    for i = 1, #b do t[i] = string.pack("<I4", b[i] & 0xffffff) end
    local f = io.open(string.format("%s/m%06d.rgb", JOB.pics, n), "wb")
    f:write(concat(t)); f:close()
  end
end, emu.eventType.endFrame)
