-- MAME autoboot script, run by tools/test_sound.py: replays inputs and logs what
-- the sound chip's channels do every frame.
dofile("job.lua")
local mem = manager.machine.devices[":maincpu"].spaces["program"]
local function st(i) return mem:read_u32(0x0c000800 + i * 4) end
local pads = io.open("pads.bin", "rb"):read("a")
for i = 1, #pads do mem:write_u8(0x0c800004 - 1 + i, pads:byte(i)) end
mem:write_u32(0x0c800000, 0x5245504c)
local item = {}
for k, v in pairs(manager.machine.devices[":ymz770"].items) do
	local ch, name = k:match("^.-/?(%d+)/(m_channels.*)$")
	for _, w in ipairs({ "is_playing", "phrase", "loop" }) do
		if k:find("m_channels", 1, true) and k:find(w, 1, true) then item[w] = item[w] or {}; item[w][#item[w] + 1] = { k, emu.item(v) } end
	end
end
for w, l in pairs(item) do for _, e in ipairs(l) do print(w, e[1], e[2].size, e[2].count) end end
local log = io.open("sound.txt", "w")
local n = 0
emu.register_frame_done(function()
	if st(0) ~= 0x414e4d47 then return end
	n = n + 1
	local t = { n, st(1), st(12), st(13) }
	local e = item.is_playing[1][2]
	for c = 0, 7 do
		t[#t + 1] = e:read(c) ~= 0 and item.phrase[1][2]:read(c) + (item.loop[1][2]:read(c) ~= 0 and 1000 or 0) or "-"
	end
	-- does the game's own driver have a song running? (its five track pointers)
	local ram, song = st(11) & 0x1fffffff, 0
	for i = 0, 4 do if mem:read_u8(ram + 0xd5 + 2 * i) ~= 0 then song = 1 end end
	t[#t + 1] = song
	log:write(table.concat(t, " "), "\n")
	if n >= JOB.count then log:close(); manager.machine:exit() end
end)
