-----------------------------------------------------------------------------------------------
-- kompleteKontrolS61.lua
--
-- Native Instruments Komplete Kontrol S61 MK2 on a standalone MPC: the 8 knobs.
--
-- The S61's knobs, buttons and 4-D encoder use USB HID, which a script cannot read. On load this
-- script starts s61helper (in the same folder as this script), a separate program that turns them
-- into MIDI on a port called "S61 Controls". kompleteKontrolS61Controls.lua handles that port and
-- calls the functions here for the knobs and the page buttons.
--
-- The knobs have 4 pages, switched with the two page buttons:
--   page 1: Track: Preset, Volume, Pan, Monitor and Send 1-4 of the current track
--   page 2: Effects: the current track's four effects, two knobs each: preset, and on or off
--   page 3: Q-Link banks 1 and 2 (knobs 1-4 and 5-8)
--   page 4: Q-Link banks 3 and 4
-- While the MPC shows its Track Mixer they work the Mixer page: the 8 tracks in the group of 8 that
-- holds the current track (tracks 1-8, 9-16, ...). After the last tracks come two more groups: returns
-- 1-4 with the first 4 outputs, and the submixes. The knobs move one row at a time: Volume, Pan,
-- Monitor or Send 1-4. A page button goes back to the page that was there before. Plug-in goes to the
-- Effects page for the track selected there, and Mixer comes back.
-- On the Arrange page they do what ARRANGE in kompleteKontrolS61Controls.lua says.
-- On the clip page they move the same row for the 8 tracks shown, and in the Step Sequencer the
-- velocities of 8 steps. While the MPC shows the settings of an effect or an instrument and
-- kompleteKontrolS61Controls.lua has opened them, they move those, and the page buttons switch between
-- settings 1-8 and 9-16. With Shift held they move values in small steps. Their speed and the page that comes up
-- first are options (Setup, see kompleteKontrolS61Controls.lua).
--
-- The knobs have no end stops, so nothing jumps when the page or the track changes. Keys, wheels
-- and pedals are left alone and play MPC tracks as normal.
-----------------------------------------------------------------------------------------------

----------------------------------------- CONSTANTS -------------------------------------------

local knobsPerPage = 8;

-- Q-Link index for each knob on the two Q-Link pages, left to right. The MPC numbers its Q-Links in
-- rows from the bottom, and each bank is one column, so bank 1 from top to bottom is 12, 8, 4, 0.
local qlinkOrder = { 12, 8, 4, 0, 13, 9, 5, 1, 14, 10, 6, 2, 15, 11, 7, 3 };

-- What the MPC's screen shows when you switch to each page. The S61 has their names on the page.
local pageNames = {
    { "Page 1: Track", "Current track" },
    { "Page 2: Effects", "Current track" },
    { "Page 3: Q-Links", "Banks 1 and 2" },
    { "Page 4: Q-Links", "Banks 3 and 4" },
};

-- A slot is a knob on a page. The Q-Links have slots 0-15.
local trackPageFirstSlot = 16;             -- Preset, then the rows of the mixer in their order
local groupSize = 8;
local effectsFirstSlot = 24;
local mixerFirstSlot = 40;
local stepFirstSlot = 48;                  -- 16 steps
local arrangeFirstSlot = 64;
local effectsPage, mixerPage = 2, 6;       -- the Mixer page is not one of those that the page buttons switch
kompleteKontrolS61.arrangePage = 9;        -- nor is the Arrange page
-- The first slot of each page.
local firstSlots = { trackPageFirstSlot, effectsFirstSlot, 0, knobsPerPage, [mixerPage] = mixerFirstSlot,
    [kompleteKontrolS61.arrangePage] = arrangeFirstSlot };

-- What the knobs move on the Mixer page and in Clip Launch, one row at a time. On the Track page each has
-- a knob.
local mixerRows = {
    { name = "Volume", property = "Volume" }, { name = "Pan", property = "Pan" },
    { name = "Monitor" },                  -- no property: kompleteKontrolS61Controls.lua has it
    { name = "Send 1", property = "Send1" }, { name = "Send 2", property = "Send2" },
    { name = "Send 3", property = "Send3" }, { name = "Send 4", property = "Send4" },
};
local volumeRow, panRow, monitorRow, firstSendRow = 1, 2, 3, 4;
local withoutSends = { MIDI = true, CV = true, Send = true, Output = true };        -- "Send" is a return

local faderStep = 1 / 127;                 -- volume, pan, send and swing change per click
local fineSteps = 8;                       -- small steps in one normal step
local clicksPerItem = 6;                   -- clicks to the next track, preset, bar or Monitor state

-- Q-Link targets that move in whole units, with their whole range.
local qlinkRanges = {
    ["SEQUENCE TEMPO"] = { 20, 999 },
    ["GLOBAL TEMPO"] = { 20, 999 },
    ["SEQUENCE LENGTH"] = { 1, 12600 },
};

local timerMs = 40;                        -- while a value has to settle
local settleMs = 300;                      -- the MPC has applied a knob's last value after this

-- Loading this library starts s61helper once. It sits in the same folder as this script, so the
-- folder can have any name and live anywhere inside Devices. One launcher per MPC generation; the
-- MPC loads only the one built for it.
local helperLaunchers = {
    "libs61launch.so",                     -- Gen 1 MPCs (32-bit)
    "libs61launch64.so",                   -- Gen 2 MPCs (64-bit)
};

-- The folder this script runs from, or nil if Lua cannot tell.
local scriptSource = (function()
    -- Level 1 is the function passed to pcall, which lives in the script file.
    local ok, info = pcall(function() return debug.getinfo(1, "S"); end);
    if ok and info ~= nil then
        return info.source;
    end
    return nil;
end)();
local scriptFolder = nil;
if type(scriptSource) == "string" then
    scriptFolder = scriptSource:gsub("^@", ""):match("^(.*)/[^/]*$");
end

------------------------------------- SHARED VARIABLES ----------------------------------------

local loaded = false;
local takenOver = false;                   -- the helper has the knobs
local currentPage = 1;                     -- 1-4
local mixerShown = false;                  -- the Mixer page is there instead, because of the Track Mixer, or the
                                           -- number of the Arrange page: that one, because of Arrange
local view = nil;                          -- "clips" or "steps" while such a screen has the knobs
local stepPage = 0;                        -- 0 = steps 1-8, 1 = steps 9-16
local fine = false;                        -- Shift is held
local mixerRow = volumeRow;
local normalGroup = 1;                     -- the group of 8 normal tracks that was shown last
local masterGroup = nil;                   -- the group of masterGroups shown instead, or nil
local masterGroups = {};                   -- lists of up to 8 master track indexes, see findMasterGroups
local mastersFound = nil;                  -- how many master tracks there were then
local followed = {};                       -- slot, or track and row on the Mixer page -> the value a knob
                                           -- has reached (see reachedValue)
local settleFrom = nil;                    -- when a knob last moved a value, until it has settled
local timerRunning = false;
local clicksLeft = {};                     -- slot, or track and name for Monitor -> clicks not yet used (see itemsFrom)
local speed = 1;                           -- clicks that one click of a knob counts for
local partsLeft = {};                      -- knob -> the part of a click not used yet, at half speed

----------------------------------------- FUNCTIONS -------------------------------------------

local function resetState()
    takenOver = false;
    currentPage = 1;
    mixerShown = false;
    kompleteKontrolS61.settingsPage = nil;
    view = nil;
    stepPage = 0;
    fine = false;
    mixerRow = volumeRow;
    normalGroup = 1;
    masterGroup = nil;
    mastersFound = nil;
    kompleteKontrolS61.trackBefore = 0;
    kompleteKontrolS61.pageBefore = nil;
    followed = {};
    settleFrom = nil;
    timerRunning = false;
    clicksLeft = {};
end

local function show(primary, secondary)
    mpc.ui.ShowTUIFeedback(primary, secondary or "");
end

-- show, and on the S61's screens too. For what they do not show anyway.
local function announce(primary, secondary)
    show(primary, secondary);
    if kompleteKontrolS61Controls ~= nil and kompleteKontrolS61Controls.ShowMessage ~= nil then
        kompleteKontrolS61Controls.ShowMessage(primary, secondary);
    end
end

local function clamp(value, low, high)
    return math.max(low, math.min(high, value));
end

local function wholeNumber(value)
    return math.floor(value + 0.5);
end

-- Milliseconds since a reading of the timer's clock, which wraps at 32 bits.
local function msSince(time)
    return (kompleteKontrolS61.timer.Now() - time) & 0xFFFFFFFF;
end

-- The value a knob has reached, or the MPC's own when something else moved it since.
--
-- The MPC applies a value a moment after it is set and rounds many of them, so the script keeps
-- its own copy. HandleTimer reads what the MPC made of it once the knob rests; if that has
-- changed by the next turn, something else moved the value and the knob starts from there.
local function reachedValue(slot, get)
    local last = followed[slot];
    if last ~= nil and (last.settled == nil or last.settled == get()) then
        return last.value;
    end
    return get();
end

-- Move a value by a number of clicks. get and set read and write it; low and high are its ends.
local function moveValue(slot, clicks, stepSize, low, high, get, set)
    -- With another track selected, the knob can mean another value. On the Mixer page the slot tells.
    local owner = type(slot) == "number" and mpc.tracks.currentTrack.Index.value or nil;
    if followed[slot] ~= nil and followed[slot].owner ~= owner then
        followed[slot] = nil;
    end
    local value = clamp(reachedValue(slot, get) + clicks * stepSize, low, high);
    followed[slot] = { value = value, get = get, owner = owner };
    set(value);
    settleFrom = kompleteKontrolS61.timer.Now();
    if not timerRunning then
        timerRunning = true;
        kompleteKontrolS61.timer.Start(timerMs);
    end
end

-- Move a value between 0 and 1. The MPC can drop the last of many quick changes, so HandleTimer
-- sends it once more.
local function moveFader(slot, clicks, get, set)
    moveValue(slot, clicks, fine and faderStep / fineSteps or faderStep, 0, 1, get, set);
    local last = followed[slot];
    last.resend = function() set(last.value); end;
end

local function moveProperty(slot, clicks, property)
    moveFader(slot, clicks,
        function() return property.value; end,
        function(value) property.value = value; end);
end

-- A Q-Link's position from 0 to 127. The MPC rounds it down, so take the middle of the step:
-- the first click then never moves the value the wrong way.
local function qlinkPosition(qlink)
    local position = qlink.GetPosition();
    if position > 0 and position < 127 then
        position = position + 0.5;
    end
    return position;
end

-- The Q-Link of a slot. The Step Sequencer numbers its steps straight through.
local function qlinkOf(slot)
    local order = kompleteKontrolS61.settingsPage ~= nil and slot < stepFirstSlot and kompleteKontrolS61.knobOrder;
    if order then
        return mpc.controlSurface.qlinks[order[slot + 1]];       -- nil: this knob has nothing to do
    end
    return mpc.controlSurface.qlinks[slot >= stepFirstSlot and slot - stepFirstSlot or qlinkOrder[slot + 1]];
end

local function turnQLink(slot, clicks)
    local qlink = qlinkOf(slot);
    if qlink == nil then
        return;
    end
    local range = qlinkRanges[string.upper(qlink.TargetName.value)];
    if fine then
        followed[slot] = nil;
        qlink.Twist(clicks, true);
    elseif range ~= nil then
        moveValue(slot, clicks, 1, range[1], range[2],
            function() return qlink.GetValue(); end,
            function(value) qlink.SetValue(wholeNumber(value)); end);
    else
        moveValue(slot, clicks, 1, 0, 127,
            function() return qlinkPosition(qlink); end,
            function(value) qlink.SetPosition(wholeNumber(value)); end);
    end
end

local function volumeText(track)
    -- The MPC gives no decibels for a track that sends MIDI or CV.
    if track.Type.value == "MIDI" or track.Type.value == "CV" then
        return tostring(wholeNumber(track.Volume.value * 127));
    end
    local db = track.VolumeDB.value;
    if db <= -100 then
        return "-INF dB";
    end
    return string.format(math.abs(db) < 0.005 and "0.00dB" or "%+.2fdB", db);
end

-- As in the MPC's mixer: three digits.
local function sendText(value)
    if value <= 0 then
        return "-INF dB";
    end
    local db = 20 * math.log(value, 10);
    return string.format(db > -9.995 and "%.2fdB" or "%.1fdB", math.abs(db) < 0.005 and 0 or db);
end

-- As in the MPC's mixer: -50 to +50.
local function panText(pan)
    local amount = wholeNumber((pan - 0.5) * 100);
    return amount == 0 and "C" or string.format("%+d", amount);
end

-- The setting of a track that a row stands for, or nil if tracks of its type have none. Monitor is a
-- list, not a setting like the others.
local function settingOf(track, row)
    local kind = track.Type.value;
    if row == monitorRow or row == panRow and kind == "CV" or row >= firstSendRow and withoutSends[kind] then
        return nil;
    end
    return track[mixerRows[row].property];
end

local function settingText(track, row)
    if row == volumeRow then
        return volumeText(track);
    end
    local value = settingOf(track, row).value;
    return row == panRow and panText(value) or sendText(value);
end

-- Move a row's setting of a track.
local function moveSetting(slot, clicks, track, row)
    local setting, name = settingOf(track, row), mixerRows[row].name;
    if setting == nil then
        announce(track.Name.value, row == panRow and "no pan" or "no sends");
        return;
    end
    if row == panRow then
        -- Center falls between two clicks, so both of them mean center.
        moveFader(slot, clicks,
            function() return setting.value; end,
            function(value) setting.value = math.abs(value - 0.5) < 0.004 and 0.5 or value; end);
    else
        moveProperty(slot, clicks, setting);
    end
    show(track.Name.value, name .. " " .. settingText(track, row));
end

-- The master tracks in groups of 8: returns with the first outputs, as on the MPC, then submixes.
local function findMasterGroups()
    local masters = mpc.tracks.masterTracks;
    local count = masters.Count.value;
    if count == mastersFound then
        return;
    end
    mastersFound = count;
    kompleteKontrolS61.masterTags = {};
    for kind, letter in pairs({ Send = "R", Output = "O", Submix = "B" }) do
        local number = 0;
        for index = 0, count - 1 do
            if masters[index].Type.value == kind then
                number = number + 1;
                kompleteKontrolS61.masterTags[index] = letter .. number;
            end
        end
    end
    local first, second = {}, {};
    for _, kind in ipairs({ "Send", "Output", "Submix" }) do
        local group = kind == "Submix" and second or first;
        for index = 0, count - 1 do
            if masters[index].Type.value == kind and #group < groupSize then
                group[#group + 1] = index;
            end
        end
    end
    masterGroups = {};
    for _, group in ipairs({ first, second }) do
        if #group > 0 then
            masterGroups[#masterGroups + 1] = group;
        end
    end
end

-- The number of the group shown, the number of groups with normal tracks, and the number of normal
-- tracks. It is the group that holds the current track; an output that is in none leaves it as it was.
local function shownGroup()
    findMasterGroups();
    local index, count = mpc.tracks.currentTrack.Index.value, mpc.tracks.normalTracks.Count.value;
    local groups = math.max(1, (count + groupSize - 1) // groupSize);
    if index >= 0 and index < count then
        normalGroup, masterGroup = index // groupSize + 1, nil;
        kompleteKontrolS61.trackBefore = index;          -- the way back from the outputs
    else
        for number, group in ipairs(masterGroups) do
            for _, master in ipairs(group) do
                masterGroup = index == count + master and number or masterGroup;
            end
        end
    end
    normalGroup = math.min(normalGroup, groups);
    if masterGroup == nil or masterGroups[masterGroup] == nil or view ~= nil then           -- those have normal tracks only
        return normalGroup, groups, count;
    end
    return groups + masterGroup, groups, count;
end

-- A track by the index that currentTrack gives: the master tracks come after the normal ones.
local function trackAt(index)
    local count = mpc.tracks.normalTracks.Count.value;
    if index >= 0 and index < count then
        return mpc.tracks.normalTracks[index];
    elseif index >= count and index < count + mpc.tracks.masterTracks.Count.value then
        return mpc.tracks.masterTracks[index - count];
    end
    return nil;
end

-- Whole presets, bars or Monitor states from clicks. A knob turned the other way starts again.
local function itemsFrom(slot, clicks)
    local left = clicksLeft[slot] or 0;
    if left * clicks < 0 then
        left = 0;
    end
    left = left + clicks;
    local items = left > 0 and left // clicksPerItem or -(-left // clicksPerItem);
    clicksLeft[slot] = left - items * clicksPerItem;
    return items;
end

local function turnMonitor(track, index, clicks)
    local items = itemsFrom(index .. " " .. track.Name.value, clicks);
    if items ~= 0 or not kompleteKontrolS61Controls.HasMonitor(track) then
        kompleteKontrolS61Controls.StepMonitor(track, items);
    end
end

local function turnPreset(clicks)
    local current = mpc.tracks.currentTrack;
    local items = itemsFrom("preset " .. current.Index.value, clicks);
    if items == 0 then
        return;
    elseif current.Type.value ~= "Plugin" then
        announce(kompleteKontrolS61Controls.NoPresets());
        return;
    end
    for _ = 1, math.abs(items) do
        if items > 0 then current.NextPluginPreset() else current.PrevPluginPreset() end
    end
    local text = kompleteKontrolS61Controls ~= nil and kompleteKontrolS61Controls.PresetText ~= nil and
        kompleteKontrolS61Controls.PresetText() or current.PluginPresetName.value;
    if text ~= current.PluginPresetName.value then
        announce(current.Name.value, text);              -- the screens tell where the presets are
        return;
    end
    show(current.Name.value, text);
end

local function turnMixer(slot, clicks)
    local column = slot - mixerFirstSlot;
    local track, index = kompleteKontrolS61.GetStrip(column);
    if track == nil then
        announce("Mixer", kompleteKontrolS61.MastersShown() and "nothing here" or
            "no track " .. kompleteKontrolS61.GetTrackGroup() + column + 1);
        return;
    end
    if mixerRow == monitorRow then
        turnMonitor(track, index, clicks);
    else
        moveSetting(index .. " " .. mixerRow, clicks, track, mixerRow);
    end
end

local function turnTrackPage(slot, clicks)
    local row = slot - trackPageFirstSlot;               -- 0 = Preset
    local track = kompleteKontrolS61.CurrentTrack();
    if track ~= nil and track.Type.value == "Audio" and (row == 0 or row == monitorRow) and
        kompleteKontrolS61Controls ~= nil and kompleteKontrolS61Controls.TurnAudio ~= nil then
        -- An audio track has no preset, and its Monitor is another one: Input and Monitor of the MPC's Main page.
        local items = itemsFrom("audio " .. row .. " " .. mpc.tracks.currentTrack.Index.value, clicks);
        if items ~= 0 then
            kompleteKontrolS61Controls.TurnAudio(row == 0 and 1 or 2, items);
        end
    elseif row == 0 then
        turnPreset(clicks);
    elseif track == nil then
        return;
    elseif row == monitorRow then
        turnMonitor(track, mpc.tracks.currentTrack.Index.value, clicks);
    else
        moveSetting(mpc.tracks.currentTrack.Index.value .. " " .. row, clicks, track, row);
    end
end

-- Two knobs for each of the four effects. kompleteKontrolS61Controls.lua changes them.
local function turnEffects(slot, clicks)
    local items = itemsFrom("effects " .. mpc.tracks.currentTrack.Index.value .. " " .. slot, clicks);
    if items ~= 0 then
        local knob = slot - effectsFirstSlot;
        kompleteKontrolS61Controls.TurnEffect(knob // 2, knob % 2 == 0, items);
    end
end

-- The slot a knob (0-7) has now.
local function slotOf(knob)
    if kompleteKontrolS61.settingsPage ~= nil then
        return kompleteKontrolS61.settingsPage * knobsPerPage + knob;
    end
    if view == "steps" then
        return stepFirstSlot + stepPage * knobsPerPage + knob;
    end
    return firstSlots[view == "clips" and mixerPage or (kompleteKontrolS61.GetPage())] + knob;
end

-- Finish the values that knobs have moved, once no knob has moved one for a while.
local function settleValues()
    if settleFrom == nil or msSince(settleFrom) < settleMs then
        return;
    end
    settleFrom = nil;
    for _, last in pairs(followed) do
        if last.resend ~= nil then
            pcall(last.resend);                         -- fails if its track is gone
            last.resend = nil;
            settleFrom = kompleteKontrolS61.timer.Now();
        elseif last.settled == nil then
            local ok, value = pcall(last.get);
            last.settled = ok and value or false;       -- false: read the value again next time
        end
    end
end

-- Start s61helper. Returns a short message for the screen.
local function startHelper()
    if scriptFolder == nil then
        return "helper failed: script folder unknown";
    end
    local reasons = {};
    for _, name in ipairs(helperLaunchers) do
        local ok, library, err = pcall(package.loadlib, scriptFolder .. "/" .. name, "*");
        if ok and library then
            return "helper started";
        end
        reasons[#reasons + 1] = name .. ": " .. tostring(ok and err or library);
    end
    local message = "helper failed: " .. table.concat(reasons, "; ");
    print("kompleteKontrolS61: " .. message);
    return message;
end

local function askForControls(on)
    if kompleteKontrolS61Controls ~= nil and kompleteKontrolS61Controls.TakeControls ~= nil then
        kompleteKontrolS61Controls.TakeControls(on);
    end
end

------------------ Called from kompleteKontrolS61Controls ---------------

-- That script has loaded, so the helper can now be asked.
function kompleteKontrolS61.HelperConnected()
    if loaded then
        askForControls(true);
    end
end

function kompleteKontrolS61.SetTakenOver(on)
    takenOver = on;
    clicksLeft = {};
end

-- Take the notes of all keys away from the tracks, or let them through again (see fullLevel.send).
function kompleteKontrolS61.SwallowKeys(on)
    local script = kompleteKontrolS61.mappings.script;
    if on == (kompleteKontrolS61.unheard ~= nil) then return; end
    kompleteKontrolS61.unheard = on and 0 or nil;        -- notes taken away since the helper last told of a key
    for note = 0, 127 do
        if on then script.AddNoteToScript(0, note); else script.RemoveNoteToScript(0, note); end
    end
end

function kompleteKontrolS61.KeyHeard()
    kompleteKontrolS61.unheard = kompleteKontrolS61.unheard and 0;
end

function kompleteKontrolS61.SetSpeed(factor)
    speed = factor;
    partsLeft = {};
end

-- The page to begin with. Only for a script that has just loaded.
function kompleteKontrolS61.SetFirstPage(page)
    currentPage = page;
end

-- Show one of the pages that the page buttons switch, from any other.
function kompleteKontrolS61.GoToPage(page)
    kompleteKontrolS61.pageBefore = nil;
    currentPage, mixerShown = page, false;
    clicksLeft = {};
end

function kompleteKontrolS61.SetFine(on)
    fine = on;
end

-- What the knobs do instead of their page: "clips", "steps" or nil.
function kompleteKontrolS61.SetView(name)
    if view ~= name then
        view = name;
        stepPage = 0;
        clicksLeft = {};
    end
end

-- The knobs move the settings of a plugin that the MPC shows: 0 = the first 8 Q-Links, 1 = the others, nil =
-- they are back to their page.
kompleteKontrolS61.settingsPage = nil;
function kompleteKontrolS61.ShowSettings(page)
    if kompleteKontrolS61.settingsPage ~= page then
        kompleteKontrolS61.settingsPage = page;
        kompleteKontrolS61.ForgetQLinks();
    end
end

-- The Q-Links move something else now, so where the knobs had them counts no more.
function kompleteKontrolS61.ForgetQLinks()
    for slot = 0, 2 * knobsPerPage - 1 do
        followed[slot] = nil;
    end
    partsLeft = {};
    clicksLeft = {};
end

-- Show the Mixer page, or the page that was there before it.
function kompleteKontrolS61.ShowMixer(on)
    if kompleteKontrolS61.pageBefore ~= nil then
        currentPage, kompleteKontrolS61.pageBefore = kompleteKontrolS61.pageBefore, nil;
    end
    if mixerShown ~= on then
        mixerShown = on;
        clicksLeft = {};
    end
end

-- From the Mixer page to the Effects page. ShowMixer goes back, also to the page from before the Mixer page.
function kompleteKontrolS61.ShowEffects()
    kompleteKontrolS61.pageBefore = currentPage;
    currentPage = effectsPage;
    mixerShown = false;
    clicksLeft = {};
end

-- The same for the Arrange page.
function kompleteKontrolS61.ShowArrange(on)
    kompleteKontrolS61.ShowMixer(on and kompleteKontrolS61.arrangePage);
end

-- 0 = steps 1-8, 1 = steps 9-16.
function kompleteKontrolS61.GetStepPage()
    return stepPage;
end

kompleteKontrolS61.VolumeText = volumeText;

-- The MPC shows swing as 50 to 75.
function kompleteKontrolS61.SwingText(swing)
    return tostring(wholeNumber(50 + swing * 25));
end

-- The page, and how many the page buttons switch between. The Mixer page comes after those.
function kompleteKontrolS61.GetPage()
    return mixerShown == true and mixerPage or mixerShown or currentPage, #pageNames;
end

-- The number of the group of 8 shown, and how many there are.
function kompleteKontrolS61.GetGroup()
    local group, normalGroups = shownGroup();
    return group, normalGroups + (view ~= nil and 0 or #masterGroups);
end

-- Whether the group shown has returns, outputs or submixes.
function kompleteKontrolS61.MastersShown()
    local group, normalGroups = shownGroup();
    return group > normalGroups;
end

-- First track index of the group of 8 that holds the current track. With a master track selected it
-- is the last group that did.
function kompleteKontrolS61.GetTrackGroup()
    shownGroup();
    return (normalGroup - 1) * groupSize;
end

-- What a column (0-7) of the group shown stands for: the track, its index as currentTrack gives it, and
-- whether it is a master track. nil if there is none.
function kompleteKontrolS61.GetStrip(column)
    local group, normalGroups, count = shownGroup();
    if group <= normalGroups then
        local index = (group - 1) * groupSize + column;
        if index < count then
            return mpc.tracks.normalTracks[index], index, false;
        end
        return nil;
    end
    local master = masterGroups[group - normalGroups][column + 1];
    if master ~= nil then
        return mpc.tracks.masterTracks[master], count + master, true;
    end
    return nil;
end

-- What a master track is, by the index that currentTrack gives: R1-R4 = returns, O1 = the main output, B1 = submix 1.
function kompleteKontrolS61.MasterTag(index)
    return kompleteKontrolS61.masterTags[index - mpc.tracks.normalTracks.Count.value] or "";
end

-- The current track, normal or master, or nil.
function kompleteKontrolS61.CurrentTrack()
    return trackAt(mpc.tracks.currentTrack.Index.value);
end

-- Select a track by the index that currentTrack gives.
function kompleteKontrolS61.SelectTrack(index)
    if kompleteKontrolS61Controls ~= nil and kompleteKontrolS61Controls.IsLoadingEffects() then
        return;
    end
    local count = mpc.tracks.normalTracks.Count.value;
    if index < count then
        mpc.clipMatrix.SelectTrack(index);
    else
        mpc.masterClipMatrix.SelectTrack(index - count);
    end
end

-- Select the first track of the group of 8 before or after. The rest follows the current track.
function kompleteKontrolS61.StepTrackGroup(direction)
    local group, normalGroups, count = shownGroup();
    local target = group + direction;
    if target >= 1 and target <= normalGroups then
        kompleteKontrolS61.SelectTrack((target - 1) * groupSize);
    elseif target > normalGroups and view == nil and masterGroups[target - normalGroups] ~= nil then
        kompleteKontrolS61.SelectTrack(count + masterGroups[target - normalGroups][1]);
    end
end

-- Select the first output, which is the main one, or go back to the normal track that was selected last.
function kompleteKontrolS61.SwapMasters()
    local index = nil;
    local count = mpc.tracks.normalTracks.Count.value;
    if kompleteKontrolS61.MastersShown() then
        index = count > 0 and math.min(kompleteKontrolS61.trackBefore, count - 1) or nil;
    else
        local masters = mpc.tracks.masterTracks;
        for master = masters.Count.value - 1, 0, -1 do
            index = masters[master].Type.value == "Output" and count + master or index;
        end
    end
    if index ~= nil then
        kompleteKontrolS61.SelectTrack(index);
        announce(index < count and "Track " .. index + 1 or "Mixer", trackAt(index).Name.value);
    end
end

-- Select the track a number of places on, in the order in which the groups show them.
function kompleteKontrolS61.StepTrack(places)
    findMasterGroups();
    local order, now = {}, nil;
    local current, count = mpc.tracks.currentTrack.Index.value, mpc.tracks.normalTracks.Count.value;
    for index = 0, count - 1 do
        order[#order + 1] = index;
    end
    for _, group in ipairs(masterGroups) do
        for _, master in ipairs(group) do
            order[#order + 1] = count + master;
        end
    end
    for place, index in ipairs(order) do
        now = index == current and place or now;
    end
    local index = now ~= nil and order[clamp(now + places, 1, #order)] or select(2, kompleteKontrolS61.GetStrip(0));
    if index ~= nil and index ~= current then
        kompleteKontrolS61.SelectTrack(index);
        local name = trackAt(index).Name.value;
        if index < count then
            announce("Track " .. index + 1, name);
        else
            announce(name);
        end
    end
end

-- Whether the knobs move Monitor in Clip Launch.
function kompleteKontrolS61.MovesMonitorOfClips()
    return mixerRow == monitorRow and view == "clips";
end

-- The row that the knobs move on the Mixer page and in Clip Launch, 0-6.
function kompleteKontrolS61.GetRow()
    return mixerRow - 1;
end

-- Another row: a number of rows on, or Volume if that is nil.
function kompleteKontrolS61.StepRow(rows)
    mixerRow = rows == nil and volumeRow or clamp(mixerRow + rows, 1, #mixerRows);
    partsLeft = {};
    clicksLeft = {};
    announce("Knobs", mixerRows[mixerRow].name);
end

-- A send (0-3) of a track for the screens: 0-1000 and the value as text, or nothing if it has none.
function kompleteKontrolS61.SendText(track, send)
    local setting = settingOf(track, firstSendRow + send);
    return setting ~= nil and wholeNumber(setting.value * 1000) .. " " .. sendText(setting.value) or "";
end

-- The pan of a track for the screens: -50 to 50, or nothing if it has none.
function kompleteKontrolS61.PanText(track)
    local setting = settingOf(track, panRow);
    return setting ~= nil and wholeNumber((setting.value - 0.5) * 100) or "";
end

-- A page button went down: -1 = the page before, 1 = the page after.
function kompleteKontrolS61.PageStepped(direction)
    if kompleteKontrolS61.settingsPage ~= nil then
        kompleteKontrolS61.ShowSettings(clamp(kompleteKontrolS61.settingsPage + direction, 0, 1));
        return;
    end
    if view == "steps" then
        stepPage = clamp(stepPage + direction, 0, 1);
        return;
    end
    kompleteKontrolS61.pageBefore = nil;
    if mixerShown or view == "clips" then
        mixerShown, view = false, nil;                   -- back to the page before it
    else
        currentPage = clamp(currentPage + direction, 1, #pageNames);
    end
    clicksLeft = {};
    show(pageNames[currentPage][1], pageNames[currentPage][2]);
    if kompleteKontrolS61Controls ~= nil and kompleteKontrolS61Controls.ShowMessage ~= nil then
        kompleteKontrolS61Controls.ShowMessage("");      -- it would cover the names of the pages
    end
end

-- The clicks that count, at the speed set. A knob turned the other way starts again.
local function atSpeed(knob, clicks)
    local left = partsLeft[knob] or 0;
    if left * clicks < 0 then
        left = 0;
    end
    left = left + clicks * speed;
    local whole = left > 0 and math.floor(left) or math.ceil(left);
    partsLeft[knob] = left - whole;
    return math.tointeger(whole);
end

-- What a knob (0-7) moves now, as a text that changes when it moves something else: also when that is
-- the same setting of another track or pad.
function kompleteKontrolS61.GetTarget(knob)
    local slot = slotOf(knob);
    if slot >= arrangeFirstSlot then
        return "arrange " .. knob;
    elseif slot >= mixerFirstSlot and slot < stepFirstSlot then
        local _, index = kompleteKontrolS61.GetStrip(slot - mixerFirstSlot);
        return mixerRows[mixerRow].name .. " of " .. tostring(index);
    end
    local owner = " of " .. mpc.tracks.currentTrack.Index.value;
    if slot >= trackPageFirstSlot and slot < mixerFirstSlot then
        return "page " .. slot .. owner;
    end
    local qlink = qlinkOf(slot);
    local name = qlink ~= nil and qlink.TargetName.value or "";
    if slot >= stepFirstSlot then
        local current = mpc.tracks.currentTrack;
        owner = owner .. " pad " .. (current.Type.value == "Drum" and current.currentInstrument.Index.value or "");
    end
    return slot .. " " .. name .. (name ~= "CURRENT TRACK" and owner or "");
end

-- A knob (0-7) turned by a number of clicks. exact = true: move by just that many, at any speed.
function kompleteKontrolS61.KnobTurned(knob, clicks, exact)
    if not takenOver or mpc.tracks.normalTracks.Count.value == 0 then
        return;
    end
    if not exact then
        clicks = atSpeed(knob, clicks);
        if clicks == 0 then
            return;
        end
    end
    local slot = slotOf(knob);
    if slot >= arrangeFirstSlot then
        local items = itemsFrom(slot, clicks);
        if items ~= 0 then
            kompleteKontrolS61Controls.TurnArrange(knob, items);
        end
    elseif slot < trackPageFirstSlot or slot >= stepFirstSlot then
        turnQLink(slot, clicks);
    elseif slot >= mixerFirstSlot then
        turnMixer(slot, clicks);
    elseif slot < effectsFirstSlot then
        turnTrackPage(slot, clicks);
    else
        turnEffects(slot, clicks);
    end
end

-- What a knob (0-7) shows on the screens: name, value and bar. The bar is a number from 0 to 1
-- (followed by "center" if it starts there), or nil for none. For a Q-Link it is the Q-Link itself,
-- because its position is slow to read. other = true: the other 8 Q-Links of the page.
function kompleteKontrolS61.GetKnob(knob, other)
    local slot = slotOf(knob);
    if other then
        slot = slot ~ knobsPerPage;
    end
    if slot >= arrangeFirstSlot then
        return kompleteKontrolS61Controls.ArrangeKnob(knob);
    end
    if slot < trackPageFirstSlot or slot >= stepFirstSlot then
        local qlink = qlinkOf(slot);
        if qlink == nil then
            return "", "", nil;
        end
        return qlink.TargetName.value, qlink.ValueString.value, qlink;
    end
    local function setting(track, row)
        if track ~= nil and row == monitorRow then
            local state = kompleteKontrolS61Controls.MonitorText(track);
            return state ~= "" and "MONITOR" or "", state, nil;
        end
        local value = track ~= nil and settingOf(track, row) or nil;
        if value == nil then
            return "", "", nil;
        end
        return string.upper(mixerRows[row].name), settingText(track, row), value.value, row == panRow and "center" or nil;
    end
    if slot >= mixerFirstSlot then
        return setting(kompleteKontrolS61.GetStrip(slot - mixerFirstSlot), mixerRow);
    end

    local current = mpc.tracks.currentTrack;
    if current.Type.value == "Audio" and (slot == trackPageFirstSlot or slot == trackPageFirstSlot + monitorRow) and
        kompleteKontrolS61Controls ~= nil and kompleteKontrolS61Controls.AudioKnob ~= nil then
        local name, value = kompleteKontrolS61Controls.AudioKnob(slot == trackPageFirstSlot and 1 or 2);
        return name, value, nil;
    elseif slot >= effectsFirstSlot then
        return "", "", nil;                             -- the helper knows them
    elseif slot == trackPageFirstSlot then
        if current.Type.value ~= "Plugin" then
            return "", "", nil;
        end
        return "PRESET", string.format("%03d", current.PluginPresetIndex.value + 1), nil;
    end
    return setting(kompleteKontrolS61.CurrentTrack(), slot - trackPageFirstSlot);
end

--------------------------- REQUIRED FUNCTIONS -------------------------
---------------------------- Called from MPC ---------------------------

-- Only while SwallowKeys is on. Should the helper be gone, nobody plays these notes: let them through again.
function kompleteKontrolS61.HandleMIDINoteOn(channel, note, velocity)
    if kompleteKontrolS61.unheard == nil or velocity == 0 then return; end
    kompleteKontrolS61.unheard = kompleteKontrolS61.unheard + 1;
    if kompleteKontrolS61.unheard > 16 then kompleteKontrolS61.SwallowKeys(false); end
end

function kompleteKontrolS61.HandleMIDINoteOff(channel, note, velocity)
end

function kompleteKontrolS61.HandleMIDICC(channel, cc, value)
end

function kompleteKontrolS61.HandleMIDISysex(sysexChars)
end

function kompleteKontrolS61.HandleTimer()
    settleValues();
    if settleFrom == nil then
        timerRunning = false;
        kompleteKontrolS61.timer.Stop();
    end
end

function kompleteKontrolS61.OnLoad()
    resetState();
    show("Komplete Kontrol connected", startHelper());
    loaded = true;
    askForControls(true);
end

function kompleteKontrolS61.OnUnload()
    loaded = false;
    askForControls(false);
    kompleteKontrolS61.SwallowKeys(false);
    kompleteKontrolS61.timer.Stop();
    timerRunning = false;
end
