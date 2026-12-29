--[[
Controller Overlay 1.5.0
Shows your controller on screen while you play, and hides it in menus, pauses and cutscenes.
PES 2021 and SP Football Life (sider 7.3.0 or newer)

created by Vznum

sider.ini:
    luajit.ext.enabled = 1
    match-stats.enabled = 1
    lua.module = "ControllerOverlay.lua"

In the game: F8 turns it on and off. For all the settings open the sider overlay (Space)
and switch modules (1) until you see Controller Overlay. Settings are kept in
content\controller-overlay\settings.ini
--]]

local m = { version = "1.5.0" }

-- EA FC: same spot as in that game, on the right and below the corner. No top left: the scoreboard is always there
local CORNERS = { "EA FC", "Top right", "Top center", "Bottom left", "Bottom right", "Bottom center" }
local SHOW = { "While playing", "Whole match", "Always" }

-- id: number of the setting inside controller_overlay.dll
local ITEMS = {
    { key = "enabled",    label = "Overlay",             list = { "Off", "On" }, default = 1 },
    { key = "show",       label = "Show",                list = SHOW,    default = 0 },
    { key = "skin",       label = "Skin",                skins = true,   default = "white" },
    { key = "position",   label = "Position",            list = CORNERS, default = 0, id = 0 },
    { key = "size",       label = "Size (%)",            min = 40, max = 250, step = 5, default = 100, id = 1 },
    { key = "opacity",    label = "Opacity (%)",         min = 20, max = 100, step = 5, default = 95, id = 2 },
    { key = "margin_x",   label = "Side margin (%)",     min = 0, max = 60, step = 0.5, default = 3, id = 3 },
    { key = "margin_y",   label = "Top/bottom margin (%)", min = 0, max = 60, step = 0.5, default = 5, id = 4 },
    { key = "hide_delay", label = "Hide after clock stops (s)", min = 1, max = 15, step = 0.5, default = 3 },
    { key = "toggle_key", label = "On/off key",          hidden = true,  default = 0x77, id = 5 },   -- 0x77 = F8, 0 = none
}
local SKINS = { "white", "black" }

local KEY = { prev = 0x39, next = 0x30, dec = 0xBD, inc = 0xBB, reset = 0x38 }

local val, sel = {}, 1
local folder, base, native
local status, dead = "waiting for the first frame", false
local swapchain
local log_offset, log_rest, next_log = 0, "", 0
local clock, clock_time = nil, -1e9
local preview = -1e9
local state, logged = nil, 0

-- ------------------------------------------------------------- settings

local function fix(item, v)
    if item.skins then
        for _, s in ipairs(SKINS) do if s == v then return v end end
        return item.default
    end
    v = tonumber(v)
    if not v then return item.default end
    if item.hidden then return math.min(math.max(math.floor(v), 0), 255) end
    if item.list then local a = item.from or 0; return math.min(math.max(math.floor(v), a), a + #item.list - 1) end
    return math.min(math.max(v, item.min), item.max)
end

local function load_settings()
    for _, i in ipairs(ITEMS) do val[i.key] = i.default end
    local f = io.open(base .. "settings.ini", "r")
    if not f then return end
    local read = {}
    for line in f:lines() do
        local k, v = line:match("^%s*([%w_]+)%s*=%s*(.-)%s*$")
        if k == "skins" then
            -- extra skins: folder names inside content\controller-overlay\skins
            for name in v:gmatch("[^,%s]+") do
                local known = false
                for _, s in ipairs(SKINS) do known = known or s == name end
                if not known then SKINS[#SKINS + 1] = name end
            end
        elseif k then read[k] = v end
    end
    f:close()
    for _, i in ipairs(ITEMS) do if read[i.key] then val[i.key] = fix(i, read[i.key]) end end
end

local function save_settings()
    local f = io.open(base .. "settings.ini", "w")
    if not f then return end
    f:write("; Controller Overlay settings - created by Vznum\n")
    f:write("; show: 0 while playing, 1 whole match, 2 always\n")
    f:write("; position: 0 EA FC (margins not used), 1 top right, 2 top center, 3 bottom left, 4 bottom right, 5 bottom center\n")
    f:write("; toggle_key: Windows key code (0x77 = F8, 0 = none)\n")
    f:write("; skins: folders inside skins\\ that can be chosen in the game\n")
    for _, i in ipairs(ITEMS) do
        f:write(i.key .. " = " .. (i.hidden and string.format("0x%02X", val[i.key]) or tostring(val[i.key])) .. "\n")
    end
    f:write("skins = " .. table.concat(SKINS, ", ") .. "\n")
    f:close()
end

local function push()
    if not native then return end
    for _, i in ipairs(ITEMS) do if i.id then native.co_set(i.id, val[i.key]) end end
    native.co_skin(val.skin)
end

-- ------------------------------------------------------------- start-up

local function stop(why)
    dead, status = true, why
    log("ERROR: " .. why)
end

local function start()
    if not ffi then return stop("set luajit.ext.enabled = 1 in sider.ini and restart the game") end
    local path = base .. "controller_overlay.dll"
    local f = io.open(path, "rb")
    if not f then return stop("controller_overlay.dll not found in content\\controller-overlay") end
    f:close()
    -- there is no pcall here: if one of these raises an error, sider logs it once and the module stays off
    dead, status = true, "controller_overlay.dll could not be loaded (see sider.log)"
    ffi.cdef[[
        unsigned co_abi(void);
        const char* co_status(void);
        const char* co_controller(void);
        double co_ms(void);
        void co_set(int id, float value);
        void co_skin(const char* name);
        unsigned co_key_presses(void);
        unsigned co_match(void* scoreboard);
        int co_frame(void* swapchain, int visible);
    ]]
    local lib = ffi.load(path)
    if lib.co_abi() ~= 2 then return stop("controller_overlay.dll is from another version") end
    native, dead, status = lib, false, "ok"
    push()
    log("version " .. m.version .. " ready")
end

-- sider writes the address of the game's swap chain to sider.log
local function find_swapchain(now)
    if now < next_log then return end
    next_log = now + (swapchain and 5000 or 500)
    local f = io.open(folder .. "sider.log", "r")
    if not f then return end
    if f:seek("end") < log_offset then log_offset, log_rest = 0, "" end
    f:seek("set", log_offset)
    local text = f:read("*a") or ""
    log_offset = f:seek()
    f:close()
    text = log_rest .. text
    log_rest = text:match("[^\n]*$"):sub(-200)
    for hex in text:gmatch("==> swap chain:%s*0?[xX]?(%x+)%s*\r?\n") do
        local n = 0
        for c in hex:gmatch("%x") do n = n * 16 + tonumber(c, 16) end
        if n > 65536 and n < 2 ^ 47 then swapchain = ffi.cast("void*", ffi.cast("uint64_t", n)) end
    end
end

-- ------------------------------------------------------------- when to show it

local function wanted(now)
    if val.enabled == 0 then return false, "off" end
    if now - preview < 300 then return true, "preview" end
    if val.show == 2 then return true, "always" end
    local s = match and match.stats and match.stats()
    if not s then clock = nil; return false, "no match" end

    -- The match clock only runs while the ball is being played: it stops in the pause menu, replays,
    -- celebrations, half-time and after the final whistle.
    local c = (s.clock_minutes or 0) * 60 + (s.clock_seconds or 0)
    if clock == nil then clock = c; clock_time = -1e9        -- the clock of a match that is still loading
    elseif c ~= clock then clock = c; clock_time = now end
    local still = now - clock_time

    local flags = s.ptr and native.co_match(s.ptr) or 0
    local paused = bit.band(flags, 2) ~= 0 and still > 400
    if paused then return false, "paused" end
    if val.show == 1 then return true, "match" end
    if s.period == 5 then return true, "penalties" end
    if still <= val.hide_delay * 1000 then return true, "playing" end
    return false, "clock stopped"
end

local function frame()
    if not native then
        if dead then return end
        start()
        if not native then return end
    end
    local now = native.co_ms()
    find_swapchain(now)
    if native.co_key_presses() % 2 == 1 then
        val.enabled = 1 - val.enabled
        save_settings()
    end
    local on, why = wanted(now)
    if why ~= state then
        state = why
        if logged < 60 then logged = logged + 1; log("state: " .. why) end
    end
    native.co_frame(swapchain, on and 1 or 0)
    status = swapchain and ffi.string(native.co_status()) or "waiting for graphics"
end

-- ------------------------------------------------------------- sider events

function m.display_frame(ctx)
    frame()
end

local function shown(i)
    local v = val[i.key]
    if i.skins then return v end
    if val.position == 0 and (i.key == "margin_x" or i.key == "margin_y") then return "set by EA FC" end
    if i.list then return i.list[v - (i.from or 0) + 1] end
    return string.format("%g", v)
end

function m.overlay_on(ctx)
    if native then preview = native.co_ms() end
    local t = { "Controller Overlay " .. m.version .. " - created by Vznum" }
    t[#t + 1] = "Controller: " .. (native and ffi.string(native.co_controller()) or "-") .. "   Status: " .. status
    t[#t + 1] = "9/0 choose   -/+ change   8 default" .. (val.toggle_key == 0x77 and "   F8 on/off" or "")
    t[#t + 1] = ""
    for n, i in ipairs(ITEMS) do
        if not i.hidden then t[#t + 1] = string.format("%s %s: %s", n == sel and ">>" or "    ", i.label, shown(i)) end
    end
    return table.concat(t, "\n")
end

function m.key_down(ctx, vkey)
    local count = 0
    for _, i in ipairs(ITEMS) do if not i.hidden then count = count + 1 end end
    local i = ITEMS[sel]
    if vkey == KEY.prev then sel = (sel - 2) % count + 1; return end
    if vkey == KEY.next then sel = sel % count + 1; return end
    if vkey == KEY.reset then val[i.key] = i.default
    elseif vkey == KEY.dec or vkey == KEY.inc then
        local d = vkey == KEY.inc and 1 or -1
        if i.skins then
            local at = 1
            for n, s in ipairs(SKINS) do if s == val.skin then at = n end end
            val.skin = SKINS[(at - 1 + d) % #SKINS + 1]
        elseif i.list then local a = i.from or 0; val[i.key] = (val[i.key] - a + d) % #i.list + a
        else val[i.key] = fix(i, val[i.key] + d * i.step) end
    else return end
    push()
    save_settings()
end

function m.init(ctx)
    folder = ctx.sider_dir or ""
    if folder ~= "" and not folder:match("[\\/]$") then folder = folder .. "\\" end
    base = folder .. "content\\controller-overlay\\"
    load_settings()
    -- the dll is loaded on the first frame, not here: sider starts its modules while Windows is still loading it
    ctx.register("display_frame", m.display_frame)
    ctx.register("overlay_on", m.overlay_on)
    ctx.register("key_down", m.key_down)
end

return m
