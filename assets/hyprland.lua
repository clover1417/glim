-- Runs inside Hyprland and only announces modifier keys and the shortcuts Glim asked for.
if glim then
    glim.clear()
else
    glim = {binds = {}}
    hl.layer_rule({name = "glim", match = {namespace = "^glim$"}, no_anim = true})
end
local sides = {Alt = 1, Control = 2, Shift = 4, Super = 8}
function glim.look()
    local held = 0
    for name, bit in pairs(sides) do
        if hl.is_key_down(name .. "_L") or hl.is_key_down(name .. "_R") then held = held + bit end
    end
    local at = hl.get_cursor_pos() or {x = 0, y = 0}
    return ("%d %d %d"):format(held, math.floor(at.x), math.floor(at.y))
end
function glim.drop(name)
    for _, bind in ipairs(glim.binds[name] or {}) do bind:remove() end
    glim.binds[name] = nil
end
function glim.clear()
    for name in pairs(glim.binds) do glim.drop(name) end
end
function glim.grab(name, keys, options)
    glim.drop(name)
    glim.binds[name] = {}
    for _, state in ipairs({"down", "up"}) do
        local bind = {release = state == "up"}
        for key, value in pairs(options or {}) do bind[key] = value end
        table.insert(glim.binds[name], hl.bind(keys, hl.dsp.event("glim " .. name .. " " .. state), bind))
    end
end
for name in pairs(sides) do
    for _, side in ipairs({"_L", "_R"}) do
        glim.grab(name .. side, name .. side,
            {non_consuming = true, transparent = true, ignore_mods = true, dont_inhibit = true})
    end
end
return glim.look()
