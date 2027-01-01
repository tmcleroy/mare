-- SPDX-License-Identifier: GPL-3.0-only
-- Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
-- The scene player (make_scene.py's ELF, SCENE in the environment) in MAME's Dreamcast: put in memory, started, and the
-- frame buffer written to OUT as the player would have sent it
local space, started, done, frame, stride
local function load()
    local f = assert(io.open(os.getenv('SCENE'), 'rb'))
    local d = f:read('a')
    f:close()
    local count = string.unpack('<I2', d, 45)
    for i = 0, count - 1 do
        local _, offset, address, _, size = string.unpack('<I4I4I4I4I4', d, 53 + 32 * i)
        address = address & 0x1FFFFFFF
        for a = 0, (size + 3) // 4 * 4 - 4, 4 do
            space:write_u32(address + a, (string.unpack('<I4', d, offset + a + 1)))
        end
        if address == 0x0C020000 then
            frame, stride = string.unpack('<I4I4', d, offset + 21)
        end
    end
    space:write_u32(0x0C01F000, 0)
    space:write_u32(0x0C01FFF0, 0x474F474F)
end
emu.register_frame_done(function()
    if not started then
        started = true
        space = manager.machine.devices[':maincpu'].spaces['program']
        load()
    elseif not done and space:read_u32(0x0C01F000) == 0x444F4E45 then
        done = true
        local out = assert(io.open(os.getenv('OUT'), 'w'))
        if not frame then -- (loops.c: ten times)
            for i = 1, 10 do
                out:write(string.format('L %08X\n', space:read_u32(0x0C01F000 + i * 4)))
            end
            out:close()
            manager.machine:exit()
            return
        end
        out:write(string.format('\nTIME %08X\nFRAME\n', space:read_u32(0x0C01F004)))
        for y = 0, 479 do
            local row = {}
            for x = 0, 1276, 4 do
                row[#row + 1] = string.format('%08X', space:read_u32(0x05000000 + ((frame + y * stride + x) & 0x7FFFFC)))
            end
            out:write(table.concat(row), '\n')
        end
        out:write('END\n')
        out:close()
        manager.machine:exit()
    end
end)
