-- MAME autoboot script, run by tools/test_game.py: replays inputs on the
-- CV1000 build and logs the NES RAM after every frame, plus screenshots.
dofile("job.lua")
local mem = manager.machine.devices[":maincpu"].spaces["program"]
local function st(i) return mem:read_u32(0x0c000800 + i * 4) end
local pads = io.open("pads.bin", "rb"):read("a")
for i = 1, #pads do mem:write_u8(0x0c800004 - 1 + i, pads:byte(i)) end
mem:write_u32(0x0c800000, 0x5245504c)
local log, stats = io.open("c.bin", "wb"), io.open("stats.txt", "w")
local last, field = 0, 0
emu.register_frame_done(function()
	field = field + 1
	if st(0) ~= 0x414e4d47 then
		if field > 400 then print("RESULT the game did not start"); manager.machine:exit() end
		return
	end
	local f = st(1)
	if f == last or f == 0 then return end
	if f ~= last + 1 then stats:write("gap ", last, " ", f, "\n") end
	last = f
	if f <= JOB.count then
		log:write(string.pack("<I4", f), mem:read_range(st(11) & 0x1fffffff, (st(11) & 0x1fffffff) + 0x7ff, 8))
		stats:write("f ", f, " ", st(8), " ", st(10), " ", st(2), "\n")
		if f % JOB.every == 0 then
			manager.machine.video:snapshot()
			stats:write("snap ", f, "\n")
		end
	else
		log:close(); stats:write("done\n"); stats:close()
		manager.machine:exit()
	end
end)
