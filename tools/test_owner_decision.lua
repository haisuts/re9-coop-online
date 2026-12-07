-- Offline test of the enemy ownership rule in re9coop_main.lua.
-- run: tools/luacheck/luacheck.exe --run tools/test_owner_decision.lua  (from the repo root)
local src = io.open("re9coop/lua/autorun/re9coop_main.lua"):read("a")
local hyst = src:match("local OWNER_HYSTERESIS = [%d%.]+")
local fn = src:match("local function owner_decision%(.-\nend\n")
assert(hyst and fn, "owner_decision not found")
local owner_decision = load(hyst .. "\n" .. fn .. "\nreturn owner_decision")()

local cases = {
    -- cur,   together, dead,  d_me, d_peer -> want
    { nil,   false,    false, 50,   1,      true,  "apart: the arbiter runs everything" },
    { false, false,    false, 50,   1,      true,  "apart: even ones the guest had" },
    { nil,   true,     false, 2,    10,     true,  "new, nearer the arbiter" },
    { nil,   true,     false, 10,   2,      false, "new, nearer the guest" },
    { nil,   true,     false, 5,    5,      true,  "new, tie goes to the arbiter" },
    { true,  true,     false, 6,    4,      true,  "2 m closer to the guest: stays (hysteresis 3 m)" },
    { true,  true,     false, 8,    4,      false, "4 m closer to the guest: moves" },
    { false, true,     false, 4,    6,      false, "2 m closer to the arbiter: stays" },
    { false, true,     false, 2,    8,      true,  "6 m closer to the arbiter: moves back" },
    { false, true,     true,  1,    40,     false, "dead: never moves" },
    { nil,   true,     true,  40,   1,      true,  "dead and unassigned: arbiter" },
}
-- bosses: cur, together, dead, d_me, d_peer, here, there -> want
local boss_cases = {
    { nil,   true,  false, 10, 2,  true,  true,  false, "boss, new, nearer the guest: guest" },
    { true,  true,  false, 15, 1,  true,  true,  true,  "boss, guest much nearer: stays with the arbiter" },
    { false, true,  false, 1,  15, true,  true,  false, "boss, arbiter much nearer: stays with the guest" },
    { true,  true,  false, 30, 1,  false, true,  false, "boss, arbiter's copy gone: guest" },
    { false, true,  false, 1,  30, true,  false, true,  "boss, guest's copy gone: arbiter" },
    { true,  true,  false, 15, 1,  false, false, true,  "boss, both gone: stays" },
    { false, false, false, 1,  1,  true,  true,  true,  "boss, apart: arbiter" },
    { true,  true,  false, 25, 3,  true,  true,  false, "boss, its owner left it, the guest at it: guest" },
    { false, true,  false, 3,  25, true,  true,  true,  "boss, the guest left it, the arbiter at it: arbiter" },
    { true,  true,  false, 15, 3,  true,  true,  true,  "boss, owner 15 m off: stays" },
}
-- the runner down: cur, d_me, d_peer, boss, me_down, peer_down -> want
local down_cases = {
    { true,  1,  10, false, true,  false, false, "arbiter down: to the guest standing" },
    { false, 10, 1,  false, false, true,  true,  "guest down: to the arbiter standing" },
    { true,  1,  10, true,  true,  false, false, "boss, arbiter down: to the guest" },
    { true,  1,  10, false, true,  true,  true,  "both down: stays" },
    { false, 1,  10, false, true,  false, false, "arbiter down, guest runs it: stays with the guest" },
}
-- the runner down but the other player's game hasn't got it: cur, here, there, me_down, peer_down -> want
local down_missing = {
    { true,  true, false, true,  false, true,  "arbiter down, the guest has no copy: stays" },
    { false, false, true, false, true,  false, "guest down, the arbiter has no copy: stays" },
}
local fails = 0
for i, c in ipairs(cases) do
    local got = owner_decision(c[1], c[2], c[3], c[4], c[5])
    if got ~= c[6] then
        fails = fails + 1
        print(("FAIL %d %s: got %s"):format(i, c[7], tostring(got)))
    end
end
for i, c in ipairs(boss_cases) do
    local got = owner_decision(c[1], c[2], c[3], c[4], c[5], true, c[6], c[7])
    if got ~= c[8] then
        fails = fails + 1
        print(("FAIL boss %d %s: got %s"):format(i, c[9], tostring(got)))
    end
end
for i, c in ipairs(down_cases) do
    local got = owner_decision(c[1], true, false, c[2], c[3], c[4], true, true, c[5], c[6])
    if got ~= c[7] then
        fails = fails + 1
        print(("FAIL down %d %s: got %s"):format(i, c[8], tostring(got)))
    end
end
for i, c in ipairs(down_missing) do
    local got = owner_decision(c[1], true, false, 1, 10, true, c[2], c[3], c[4], c[5])
    if got ~= c[6] then
        fails = fails + 1
        print(("FAIL missing %d %s: got %s"):format(i, c[7], tostring(got)))
    end
end
local total = #cases + #boss_cases + #down_cases + #down_missing

local mfn = src:match("foes%.owner_decision_multi = function%(.-\nend\n")
assert(mfn, "owner_decision_multi not found")
local foes_tbl = load(hyst .. "\nlocal foes = {}\n" .. mfn .. "\nreturn foes")()
local odm = foes_tbl.owner_decision_multi

local multi_cases = {
    { nil, false, false, {
        { id = "HOST", dist = 12, here = true, down = false },
        { id = "P2",   dist = 8,  here = true, down = false },
        { id = "P3",   dist = 3,  here = true, down = false },
        { id = "P4",   dist = 15, here = true, down = false },
    }, "P3", "4P: unassigned picks nearest alive" },
    { "P2", false, false, {
        { id = "HOST", dist = 10, here = true, down = false },
        { id = "P2",   dist = 6,  here = true, down = false },
        { id = "P3",   dist = 4,  here = true, down = false },
        { id = "P4",   dist = 9,  here = true, down = false },
    }, "P2", "4P: 2m closer stays on P2 (hysteresis 3m)" },
    { "P2", false, false, {
        { id = "HOST", dist = 10, here = true, down = false },
        { id = "P2",   dist = 8,  here = true, down = false },
        { id = "P3",   dist = 4,  here = true, down = false },
        { id = "P4",   dist = 9,  here = true, down = false },
    }, "P3", "4P: 4m closer hands over to P3" },
    { "HOST", false, true, {
        { id = "HOST", dist = 2,  here = true, down = true },
        { id = "P2",   dist = 1,  here = true, down = true },
        { id = "P3",   dist = 14, here = true, down = false },
        { id = "P4",   dist = 9,  here = false, down = false },
    }, "P3", "4P boss: host & P2 down, P4 missing arena -> hands to standing P3" },
    { "P3", false, true, {
        { id = "HOST", dist = 18, here = true, down = false },
        { id = "P2",   dist = 5,  here = true, down = false },
        { id = "P3",   dist = 15, here = true, down = false },
    }, "P3", "4P boss: P3 15m away stays on P3" },
    { "P3", false, true, {
        { id = "HOST", dist = 18, here = true, down = false },
        { id = "P2",   dist = 5,  here = true, down = false },
        { id = "P3",   dist = 25, here = true, down = false },
    }, "P2", "4P boss: P3 25m away, P2 <8m takes over" },
}
for i, c in ipairs(multi_cases) do
    local got = odm(c[1], c[2], c[3], c[4])
    if got ~= c[5] then
        fails = fails + 1
        print(("FAIL multi %d %s: got %s want %s"):format(i, c[6], tostring(got), tostring(c[5])))
    end
end
total = total + #multi_cases
print(("%d/%d cases pass"):format(total - fails, total))
if fails > 0 then os.exit(1) end
