-- MAME autoboot script, run by tools/test_power_on.py.
local cpu = manager.machine.devices[":maincpu"]
local mem = cpu.spaces["program"]
local vol
for k, v in pairs(manager.machine.devices[":ymz770"].items) do if k:match("m_vlma$") then vol = emu.item(v) end end
local n, release, ready = 0, nil, nil
-- the bus is 64 bits wide: register 0x24 is the low half of the word at 0x20
tap1 = mem:install_write_tap(0x18000020, 0x18000027, "irqctl", function(_, data, mask)
	if release == nil and mask & 1 == 1 and data & 1 == 0 then
		release = (cpu.state["SR"].value >> 28) & 1 -- SR.BL is set inside the handler
	end
end)
tap2 = mem:install_write_tap(0x10c00000, 0x10c00007, "setup", function() ready = n end)
emu.register_frame_done(function()
	n = n + 1
	if vol:read(0) == 0 and n < 1500 then return end
	print("RESULT", release or -1, n - (ready or n))
	manager.machine:exit()
end)
