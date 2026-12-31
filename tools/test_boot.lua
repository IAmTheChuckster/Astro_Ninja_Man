-- MAME autoboot script: checks boot, frame rate, sprite and every input.
local BASE = 0x0c000800
local mem = manager.machine.devices[":maincpu"].spaces["program"]
local names = { "magic", "frames", "vblanks", "x", "y", "p1", "sys", "fpga" }
local function st()
	local t = {}
	for i, n in ipairs(names) do t[n] = mem:read_u32(BASE + (i - 1) * 4) end
	return t
end
local fails = 0
local function check(name, ok, detail)
	if not ok then fails = fails + 1 end
	print((ok and "PASS " or "FAIL ") .. name .. "  " .. (detail or ""))
end
local function field(port, mask)
	for _, f in pairs(manager.machine.ioport.ports[port].fields) do
		if f.mask == mask then return f end
	end
	error("no input " .. port .. " " .. mask)
end
local function frames(n) for _ = 1, n do coroutine.yield() end end

local inputs = {
	{ "up", ":PORT_D", 0x01, 0, -40 }, { "down", ":PORT_D", 0x02, 0, 40 },
	{ "left", ":PORT_D", 0x04, -40, 0 }, { "right", ":PORT_D", 0x08, 40, 0 },
	{ "button1", ":PORT_D", 0x10, 0, 0 }, { "button2", ":PORT_D", 0x20, 0, 0 },
	{ "button3", ":PORT_D", 0x40, 0, 0 }, { "button4", ":PORT_D", 0x80, 0, 0 },
	{ "coin1", ":PORT_C", 0x04, 0, 0 }, { "start1", ":PORT_C", 0x10, 0, 0 },
}

local function run()
	local waited = 0
	while st().frames < 5 and waited < 600 do frames(1); waited = waited + 1 end
	local s = st()
	check("boot", s.magic == 0x414e4d31, string.format("magic %08x after %d frames, fpga loaded %d", s.magic, waited, s.fpga))
	if s.magic ~= 0x414e4d31 then return end
	local a = st(); frames(120); local b = st()
	check("60 fps", math.abs(b.frames - a.frames - 120) <= 1 and b.frames - a.frames == b.vblanks - a.vblanks,
		(b.frames - a.frames) .. " drawn in 120 frames")
	manager.machine.video:snapshot()
	for _, i in ipairs(inputs) do
		local f = field(i[2], i[3])
		local p = st()
		f:set_value(1); frames(20)
		local h = st()
		f:set_value(0); frames(5)
		local q = st()
		local seen = (i[2] == ":PORT_D") and h.p1 or h.sys
		local dx, dy = q.x - p.x, q.y - p.y
		check(i[1], seen == i[3] and math.abs(dx - i[4]) <= 2 and math.abs(dy - i[5]) <= 2,
			string.format("bits %02x moved %d,%d", seen, dx, dy))
	end
	-- diagonal into the corner: checks two inputs at once and the screen edge
	local r, d = field(":PORT_D", 0x08), field(":PORT_D", 0x02)
	r:set_value(1); d:set_value(1); frames(150)
	local c = st()
	check("corner", c.x == 288 and c.y == 208 and c.p1 == 0x0a, c.x .. "," .. c.y)
	manager.machine.video:snapshot()
	r:set_value(0); d:set_value(0); frames(2)
end

local co = coroutine.create(function()
	run()
	print("RESULT " .. (fails == 0 and "ALL PASS" or fails .. " FAILED"))
	manager.machine:exit()
end)
emu.register_frame_done(function()
	if coroutine.status(co) == "dead" then return end
	local ok, err = coroutine.resume(co)
	if not ok then print("RESULT ERROR " .. tostring(err)); manager.machine:exit() end
end)
