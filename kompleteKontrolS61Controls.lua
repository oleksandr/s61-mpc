-----------------------------------------------------------------------------------------------
-- kompleteKontrolS61Controls.lua
--
-- The Komplete Kontrol S61 MK2's buttons, lights, 4-D encoder, touch strip and screens. The keyboard sends these
-- over USB HID, which a script cannot read, so s61helper turns them into MIDI on a port called
-- "S61 Controls" (see helper/s61helper.c):
--   note N       control flag N went on (note on) or off (note off)
--   CC 100       the encoder turned: 1-63 = counts one way, 65-127 = counts the other way
--   CC 101-108   the same for knobs 1-8
--   CC 109       127 = the helper has the controls, 0 = it does not
--   CC 110       the note of a key that was just pressed (the MPC gets the key itself directly)
--   CC 111       a finger on the touch strip: 1 (left) to 127 (right), 0 = it let go
--   CC 112       an answer of the helper for the lists and settings of effects, instruments, keygroups and kits (see helper/effects.h)
--   CC 70-89     the options that the helper saved
-- and sets the lights from CCs sent back on the same port (CC = light 0-68). The screens are drawn
-- by the helper from short texts that this script sends as sysex (see helper/screens.h).
--
-- The encoder works either a page of the S61 or the MPC. On the S61 it moves the white frame, and the
-- lights around it are white, bright where tilting it does something. Without a frame they are red, and
-- turn and push act as the MPC's data wheel and a tilt moves the cursor. A finger resting on it shows
-- which and what it does. With Shift held it always works the MPC. Most buttons act as the matching MPC
-- button, so Shift combinations work as on the MPC. Scene, Pattern, Mixer, Instance and MIDI each open a screen; pressed again, they go back.
-- Fixed Velocity presses the MPC's Full Level, for the pads, and has the keys play at 127 (with Shift 64).
--
-- Browser opens the S61's list for the current track, on any page and whatever the MPC shows: the drum kits,
-- keygroups or instruments. Pressed again, or twice on a track that has no such list, it opens the MPC's
-- Browser, and from there it goes back.
--
-- With Shift (hold just that for half a second and the screens list these):
--   Play                    plays from the start
--   Rec                     Overdub (an option swaps the two)
--   Metro                   count-in on or off
--   Page                    the 8 tracks before or after. After the last ones come the returns with the
--                           first outputs, and the submixes
--   Mixer                   on the Mixer page: the outputs and returns, and back to the tracks
--   Scene, Pattern, Mixer, Instance, MIDI   a second screen each
--   Arp                     the Arpeggiator window
--   Auto                    automation off (without Shift it swaps Read and Write)
--   M, S                    no track muted, no track soloed
--   Preset                  10 presets on or back
--   Key Mode                Add Track: F1-F6 pick what to add
-- The lights follow the MPC: Rec blinks while it overdubs, Tempo on the beat.
--
-- A line on each page of the screens tells what the last button did and what the MPC is doing: its
-- screen when that is not Main, REC or OVERDUB, WRITE while it writes automation, and TC OFF while
-- Timing Correct is off.
--
-- Bars and beats follow the sequence's time signature. Scripts can only work it out while the Q-Links
-- are in Project mode. In the others the last one stays, 4/4 at first.
--
-- Setup opens and closes a page with Monitor, Record arm and Automation of the current track and with
-- options: what buttons and the touch strip do, how fast the knobs are, what the lights show. There
-- the encoder picks and changes them and does not reach the MPC, and F1-F7 pick a tab. Shift + Setup
-- is the MPC's Menu. The helper keeps the options, because a script cannot write files.
--
-- F1-F8, under the screens' button row:
--   select a track; with Shift: record arm (an option); with M or S held: mute or solo that track.
--   Where there is no track yet: Add Track.
--   Clip Launch: launch the track's clip in the outlined row; with Shift: end the clip and play the
--   track's arrangement
--   Step Sequencer: switch steps 1-8 or 9-16 on and off
--   a popup: its buttons
--   a list of effects, instruments, keygroups or kits: its tabs
--   all settings of an effect or an instrument: F1-F7 its pages, F8 closes it
-- Plug-in shows all settings of the effect that the Effects page marks, and anywhere else those of a plugin track's
-- instrument. The knobs move 8 of them, and Page goes on to the next 8 and the next page. The encoder turns from
-- setting to setting, a push switches one that has words for values, left goes back, and right goes to the next effect
-- or the next plugin track. Plug-in again goes back, too. On other tracks it is the MPC's Track Edit.
-- In Clip Launch the encoder picks the row and its push launches it; up and down pick what the knobs
-- move: Volume, Pan, Monitor or Send 1-4, left and right the track; Shift + push stops all clips. On the
-- Mixer page, which comes up with the MPC's Track Mixer, it picks the track; up and down pick what the
-- knobs move, push goes back to Volume, left and right go to the 8 tracks before or after. Plug-in opens the
-- Effects page for the track marked there, be it a return, a submix or an output, and Mixer goes back. While the MPC
-- shows its Main page or Track Mixer, it also works the Track page and the Effects page. On the Track
-- page left and right move between the fields: the track (push asks whether to remove it), its type
-- (turning opens the list of types) and its preset, keygroup or kit (push opens the list); up and down go to
-- the 8 tracks before or after. On the Effects page it picks one of the track's four effects; push opens
-- the list of effects, and left and right go to another track. In the Step Sequencer it picks the pad,
-- and left and right the bar. In the MPC's Timing Correct window left and right move between the fields,
-- turning changes one, and push switches it or presses Do It.
--
-- The lights above the keys show what the MPC's pads show, on the keys that play the same notes: the
-- scale dim, with its root in red, and the notes that sound on the current track in green. That takes
-- the Chromatic layout in Pad Perform. On a drum track they show the pads' own colors. Key Mode
-- switches them on and off.
--
-- The touch strip (options too):
--   on a drum track   roll: Note Repeat while a finger is on it, from 1/8 on the left to 1/64 on the
--                     right (triplets if Timing Correct is set to a triplet)
--   on other tracks   a big fader for the knob touched last. It starts from the knob's value, so
--                     nothing jumps. Once that knob moves something else, touch a knob again.
--   with Shift        the position in the sequence, or in its loop while Loop is on
-- Its lights show what it does. With no finger on it they show the position while the sequence
-- plays, and while Shift is held.
-----------------------------------------------------------------------------------------------

----------------------------------------- CONSTANTS -------------------------------------------

local helperPortIndex = 0;                 -- Port ordering must match ordering in .ini file
local channel = 0;
local encoderCC = 100;
local firstKnobCC = 101;
local lastKnobCC = 108;
local takenOverCC = 109;
local keyCC = 110;
local stripCC = 111;
local effectsCC = 112;
local firstInstrumentsAnswer = 64;         -- the smaller ones are for the effects
local firstOptionCC = 70;
local lastOptionCC = 89;
local optionsSentCC = 90;                  -- after the options: how many there were
local helperId = "\x7DS61";                -- starts every sysex message for the helper

-- Flag numbers (what the keyboard sends) and light numbers (see helper/s61helper.c).
local shiftNote = 15;
local pushNote = 43;
local encoderTouchNote = 42;
local encoderLights = { [44] = 10, [45] = 11, [46] = 12, [47] = 13 };      -- around the encoder
local cursorLeftNote, cursorUpNote, cursorDownNote, cursorRightNote = 44, 45, 46, 47;
local cursorNotes = { [44] = "cursorLeft", [45] = "cursorUp", [46] = "cursorDown", [47] = "cursorRight" };

-- Buttons that act as an MPC button, held while the S61 button is held: { MPC button, light, the MPC's
-- screen or window that lights it }.
local mpcButtons = {
    [shiftNote] = { "shift", 14 },
    [11] = { "padPerform", 15, "Pad Perform" },    -- Scale
    [14] = { "undo", 18 },                 -- Undo (Shift + Undo = Redo, as on the MPC)
    [9]  = { "tc", 19 },                   -- Quantize: Timing Correct
    [18] = { "tapTempo", 26 },             -- Tempo
    [12] = { "play", 29 },
    [17] = { "record", 30 },
    [16] = { "stop", 31 },
    [34] = { "browser", 35, "Browser" },
    [33] = { "programEdit", 36, "Track Edit" },    -- Plug-in
    [28] = { "main", 23, "Main Mode" },    -- Track
    [29] = { "erase", 34 },                -- Clear
    [58] = { "fullLevel", 41 },            -- Fixed Velocity: the pads and the keys, see fullLevel.send
};
-- The ones that open a screen. Like modeButtons they close the Setup page.
local screenButtons = { [11] = true, [28] = true, [33] = true, [34] = true };
local fullLevelNote = 58;
local playNote = 12;
local recordNote = 17;
local undoNote, quantizeNote, tempoNote = 14, 9, 18;

-- Buttons that open a screen and go back when pressed again: { light, the option that names the screen, the
-- one for the screen with Shift }.
local modeButtons = {
    [26] = { 17, "scene", "shiftScene" }, [27] = { 21, "pattern", "shiftPattern" },
    [36] = { 38, "instance", "shiftInstance" }, [37] = { 39, "midi", "shiftMidi" },
    [32] = { 37 },                         -- Mixer: always the Track Mixer, with Shift the Pad Mixer
};

-- Buttons that switch something on and off, or step through something.
local loopNote, loopLight = 13, 24;
local metroNote, metroLight = 19, 25;
local arpNote, arpLight = 10, 16;
local autoNote, autoLight = 8, 20;
local muteNote, muteLight = 24, 0;
local soloNote, soloLight = 25, 1;
local presetNotes = { [20] = 1, [22] = -1 };           -- Preset up and down
local presetLights = { [20] = 22, [22] = 27 };
local presetJump = 10;                                 -- with Shift
local pageNotes = { [23] = -1, [21] = 1 };             -- Page left and right
local pageLeftLight, pageRightLight = 32, 33;

-- F1-F8, left to right, and the light of F1.
local trackNotes = { [4] = 0, [5] = 1, [6] = 2, [7] = 3, [0] = 4, [1] = 5, [2] = 6, [3] = 7 };
local firstTrackLight = 2;
local tracksPerGroup = 8;

-- A finger on a knob: 55 = knob 1, 48 = knob 8.
local lastTouchNote = 55;
local firstTouchNote = 48;

local keyModeNote, keyModeLight = 30, 28;

-- Every other flag does nothing: Octave - and + (56, 57) change the keyboard itself.
local firstNote = 0;
local lastNote = 63;

-- Light values. Most lights are one color. Mute, Solo, F1-F8 and
-- the ones around the encoder take a color * 4 + brightness.
local off = 0;
local dim = 4;
local bright = 7;
local white = 17;
local muteColor = 3 * 4 + 3;               -- orange
local soloColor = 11 * 4 + 3;              -- blue
local green = 7;
local blue = 11;
local yellow = 5;
local red = 1;

-- What colors 1-16 look like, as red, green, blue.
local buttonColors = {
    { 255, 0, 0 }, { 255, 60, 0 }, { 255, 120, 0 }, { 255, 180, 0 }, { 255, 255, 0 }, { 128, 255, 0 },
    { 0, 255, 0 }, { 0, 255, 128 }, { 0, 255, 255 }, { 0, 160, 255 }, { 0, 0, 255 }, { 96, 0, 255 },
    { 150, 0, 255 }, { 200, 0, 255 }, { 255, 0, 255 }, { 255, 0, 128 },
};

local timerMs = 50;                        -- how often the lights and screens follow the MPC
local blinkTicks = 10;                     -- on for half of them

-- The screens' slots: must match helper/screens.h. Where a slot stands for several, this is the first.
local slots = {
    page = 0, trackName = 1, trackColor = 9, trackFlags = 17, trackLevel = 25, trackVolume = 33,
    trackPan = 41, knobName = 49, knobValue = 57, knobBar = 65, focus = 73, otherName = 74,
    otherValue = 82, firstTrack = 90, number = 91, name = 92, color = 93, type = 94, preset = 95,
    position = 96, playing = 97, tempo = 98, division = 99, swing = 100, progress = 101, loop = 102,
    knobPage = 104, presetNumber = 105, presetList = 106, firstRow = 117, row = 118, button = 119, clip = 128, step = 176,
    stepNow = 192, stepPage = 193, pad = 194, parameter = 195, popup = 196, correct = 197,
    strength = 198, monitor = 199, tab = 207, title = 208, titleColor = 209, option = 210,
    optionValue = 215, optionRow = 220, choice = 221, choiceNow = 233, choicePick = 234, hint = 235,
    meters = 237, status = 238, message = 239, legend = 240, knobRow = 276, send = 277,
    effectOn = 342, effectSlot = 346, effectsOn = 347, encoder = 370, encoderTouch = 371, encoderJob = 372,
    field = 376, window = 377, pointer = 379, target = 380, rollView = 381, rollHead = 382, rollPlace = 383,
    rollMark = 384, rollClip = 385, rollInfo = 386, rollItem = 387, shape = 411,
    songSource = 412, songView = 420, songHead = 421, songLoop = 422, songPunch = 423, songAway = 424,
    sequenceCard = 433, sequenceOther = 441, sequenceStep = 449, sequenceSay = 465, sequenceProgress = 469, sequenceAway = 470, pages = 482, strip = 483,
    ways = 484, instrument = 486, version = 487,
};

local knobPages = { "track", "effects", "qlinks", "qlinks", [6] = "mixer", [9] = "arrange" };
knobPages.names = "|TRACK|EFFECTS|Q-LINKS 1-8|Q-LINKS 9-16";                -- of the first four, for the screens
local messagesPerTick = 4;                 -- the MPC drops messages when a long burst comes at once

local playheadColor = "{00ff00}";          -- of the MPC's step buttons

local clipRows = 6;
local clipColumns = 8;
local pulsesPerQuarter = 960;

-- A window of our own, only on the S61. The MPC's Add Track window opens from its Main page alone.
local addTrackWindow = "S61 Add Track";

local keyOff = 1;                          -- a dark key: texts from scripts cannot hold a 0 byte

------------------------------------- SHARED VARIABLES ----------------------------------------

local pulsesPerBeat = pulsesPerQuarter;    -- these two follow the time signature, see followSignature
local pulsesPerBar = 4 * pulsesPerBeat;
local held = {};                           -- note -> true while that S61 button is down
local pressing = {};                       -- note -> the MPC button that it holds down
local addingTrack = false;                 -- the Add Track window is open
local addTrackWait = 0;                    -- ticks until its buttons work: a double press must not add a track
local pushHeld = false;
local fullLevel = { swallowCC = 113 };     -- full, half -> whether this button switched it on: two switches on
                                           -- the MPC. Scripts cannot read them, so its own button goes unseen.
local modeBefore = nil;                    -- the screen that a mode button goes back to
local modeOpened = nil;                    -- the screen that a mode button opened last
local sentLights = {};                     -- light -> the value it was last set to
local usedHeld = {};                       -- M's or S's note -> true once F1-F8 has used it while held

local texts = {};                          -- slot -> the text the screens should show
local sentTexts = {};                      -- slot -> the text last sent
local newTexts = {};                       -- slot -> true: changed since display.sendTexts looked at it
local function setText(slot, text)
    if texts[slot] ~= text then
        texts[slot], newTexts[slot] = text, true;
    end
end
local readPopup;                           -- function, see below
local slow = {};                           -- values that take a function call to read

-- What the MPC's audio engine is asked for. Each answer waits for the next block of audio, 3 ms, and the MPC draws nothing
-- meanwhile. So what each tick needs is asked for once and kept, and a tick has room for few questions. Between ticks,
-- where a button wants to know, it is asked for again. All other values are free, the colors of the pads as well.
local engine = { tick = 0, inTick = false, kept = {}, readAt = {}, told = {}, run = {}, reads = {
    pulse = function()
        return mpc.sequencer.PlayheadPosition(), kompleteKontrolS61Controls.timer.Now();
    end,
    speed = function() return mpc.sequencer.GetBPM(); end,
    tempo = function() return mpc.project.BPM.value; end,
    length = function() return mpc.sequencer.GetEndOrLoop(); end,
    loopStart = function() return mpc.sequencer.GetLoopStart(); end,
    record = function() return mpc.sequencer.RecordState.value; end,
    overdub = function() return mpc.sequencer.OverdubState.value; end,
    bank = function() return mpc.controlSurface.pads.CurrentBank.value; end,
} };

-- The value, no older than so many ticks: 1 = from this tick.
function engine.get(name, ticks)
    local at = engine.readAt[name];
    if not engine.inTick or at == nil or engine.tick - at >= (engine.told[name] or ticks) then
        engine.kept[name], engine.readAt[name] = engine.reads[name](), engine.tick;
    end
    return engine.kept[name];
end

-- The MPC tells when one of these changes. They are still asked for every 5 seconds or so, not all in the same tick, in
-- case a change was missed.
function engine.startHearing()
    local places = {
        record = { mpc.sequencer.RecordState, 97 }, overdub = { mpc.sequencer.OverdubState, 101 },
        tempo = { mpc.project.BPM, 103 }, bank = { mpc.controlSurface.pads.CurrentBank, 107 },
    };
    for name, place in pairs(places) do
        local listens = pcall(function()
            place[1]:listen(function(value)
                engine.kept[name], engine.readAt[name] = value, engine.tick;
                engine.readAt.speed = name ~= "tempo" and engine.readAt.speed or nil;
            end, engine.listener);
        end);
        engine.told[name] = listens and place[2] or nil;
    end
end
engine.listener = "kompleteKontrolS61Controls";

function engine.stopHearing()
    for _, property in ipairs({ mpc.sequencer.RecordState, mpc.sequencer.OverdubState, mpc.project.BPM,
        mpc.controlSurface.pads.CurrentBank }) do
        pcall(function() property:stopListening(engine.listener); end);
    end
    engine.told = {};
end

-- The playhead, when that was, and whether it is calculated. While the MPC plays on evenly, every other tick goes on from
-- the last answer. Near the end of a bar or of the loop it asks, as the playhead can jump there.
function engine.playhead()
    local run, playing = engine.run, mpc.sequencer.Playing.value;
    if engine.inTick and run.tick == engine.tick then
        return run.pulse, run.ms, run.guessed;
    end
    local perMs = playing and engine.get("speed", 20) * pulsesPerQuarter / 60000 or 0;
    -- slow.pulse is another one where a button of the S61 has just moved it.
    if engine.inTick and playing and run.steady and run.readTick == engine.tick - 1 and slow.pulse == run.readPulse then
        local now, length = kompleteKontrolS61Controls.timer.Now(), engine.kept.length;
        local passed = (now - run.readMs) & 0xFFFFFFFF;
        local pulse = math.floor(run.readPulse + passed * perMs + 0.5);
        local soon = pulse + 30 * perMs;
        if passed < 150 and soon // pulsesPerBar == run.readPulse // pulsesPerBar and length ~= nil and
            (soon < length or run.readPulse >= length) then
            run.tick, run.pulse, run.ms, run.guessed = engine.tick, pulse, now, true;
            return pulse, now, true;
        end
    end
    local pulse, ms = engine.reads.pulse();
    local moved = run.readPulse ~= nil and pulse - run.readPulse or 0;
    run.steady = playing and moved > 0 and engine.tick - run.readTick <= 2 and
        math.abs(moved - ((ms - run.readMs) & 0xFFFFFFFF) * perMs) <= 60 * perMs;
    run.tick, run.pulse, run.ms, run.guessed = engine.tick, pulse, ms, false;
    run.readTick, run.readPulse, run.readMs = engine.tick, pulse, ms;
    return pulse, ms, false;
end

-- Without the S61 nobody sees what a tick does. Once all is put back after it was unplugged, one tick in 10 is enough to
-- keep up with the MPC.
function engine.startRest()
    engine.restFrom = engine.tick + 100;
end
function engine.rests(connected)
    return not connected and engine.tick > (engine.restFrom or 0) and engine.tick % 10 ~= 0;
end

-- Whether Rec or Overdub is primed or on, or with state 2, only on.
function engine.records(ticks, state)
    local record, overdub = engine.get("record", ticks), engine.get("overdub", ticks);
    return state == nil and (record ~= 0 or overdub ~= 0) or record == 2 or overdub == 2;
end
local slowTurn = 0;
local blinkTick = 0;
local barKnobs = {};                       -- knob -> its Q-Link, while its position has to be read
local shownQLinks = {};                    -- knob -> what its bar was last read for
local presetsFor = nil;                    -- the track, the number and the name of the preset the list is about
local presetList = { names = {}, sure = {}, track = nil, at = 0 }; -- number -> name, and whether that was read for presetsFor
local lastTouch = 0;                       -- when a control last moved
local idle = false;
local touched = {};                        -- knob -> true while a finger is on it
local focus = nil;                         -- the knob that the screens mark
local lastKnob = nil;                      -- the knob touched last, also after the finger has gone
local lastTarget = nil;                    -- what it moved then
local message = { text = "", ticks = 0 };  -- what the screens tell for a moment
local legendWait = nil;                    -- ticks until Shift, held alone, shows what it does. 0 = it is shown
local asked = nil;                         -- the screen a button asked the MPC for, until it is there
local shownBar = nil;                      -- the bar that the Step Sequencer shows, once known
local stepChecked = nil;                   -- the step that findShownBar looked at last
local stepsMissed = 0;
local clipRow = 0;                         -- 0-5: the row that F1-F8 launch
local rowsBefore = 0;                      -- clip rows above the first one shown
local popupButtons = {};                   -- F1-F8 of the popup: caption
local popupPresses = {};                   -- and what to do
local popupFor = nil;
local lastMode = nil;

-- What the user has set, as the number of the choice, and the Setup page itself: see SETUP below.
local options = {};
local masterTypes = { Send = true, Submix = true, Output = true };                  -- "Send" is a return
local setup = {};
local encoder = {};                        -- what the encoder works, see ENCODER below
local effects = {};                        -- the Effects page and its list, see EFFECTS below
local instruments = {};                    -- the lists of instruments, keygroups and kits, see INSTRUMENTS below
local grammar = {};                        -- the tempo by encoder and the audio track's knobs, see GRAMMAR below
local panel = { note = 33 };               -- all settings of an effect or an instrument, see SETTINGS below. note: Plug-in
local mirror = {};                         -- the copy of the MPC's plugin page, see PLUGIN PAGE below
local mixer = { note = 32 };               -- the ways on from the Mixer page, see MIXER below
local clips = {};                          -- the clip page and recording into its slots, see CLIPS below
local notes = {};                          -- the Notes page, see NOTES below
local arrange = {};                        -- the Arrange page, see ARRANGE below
local tools = {};                          -- the lists of clip and project tools, see TOOLS below
local sequences = {};                      -- the Sequences page and the Song page, see SEQUENCES below

local strip = nil;                         -- what the finger on the touch strip does, see startStrip
local sentStrip = nil;                     -- the strip's lights last sent

----------------------------------------- FUNCTIONS -------------------------------------------

-- Tell something on the S61's screens, for two seconds.
local messageTicks = 40;
function kompleteKontrolS61Controls.ShowMessage(primary, secondary)
    message.text = secondary == nil and primary or primary .. ": " .. secondary;
    message.ticks = messageTicks;
end

local function show(primary, secondary)
    mpc.ui.ShowTUIFeedback(primary, secondary or "");
    kompleteKontrolS61Controls.ShowMessage(primary, secondary);
end

local function setLight(light, value)
    if sentLights[light] ~= value then
        sentLights[light] = value;
        kompleteKontrolS61Controls.midiOut.SendMIDICC(channel, light, value, helperPortIndex);
    end
end

local function lightFor(on)
    return on and bright or dim + options.buttonLevel - 1;
end

-- The window that is open on the MPC, or ours, or "No Popup".
local function currentPopup()
    local popup = effects.mpcPopup();
    return popup == "No Popup" and addingTrack and addTrackWindow or popup;
end

-- Some buttons do nothing on the MPC while its Shift is held, so let go of that first. The timer
-- presses it again, but not at once: two quick presses would lock it.
local shiftWaitTicks = 5;
local shiftWait = 0;
local shiftByTimer = false;                -- the timer pressed it last
local function withoutShift(job)
    if pressing[shiftNote] ~= nil then
        mpc.controlSurface.shift.Release();
        pressing[shiftNote] = nil;
    end
    job();
end

local function holdShiftAgain()
    shiftWait = math.max(0, shiftWait - 1);
    if held[shiftNote] and pressing[shiftNote] == nil and shiftWait == 0 then
        pressing[shiftNote] = "shift";
        mpc.controlSurface.shift.Hold();
        shiftWait = shiftWaitTicks;
        shiftByTimer = true;
    end
end

-- The current track as a normal track, its index, or nil when a master track is selected.
local function currentNormalTrack()
    local index = mpc.tracks.currentTrack.Index.value;
    if index >= 0 and index < mpc.tracks.normalTracks.Count.value then
        return mpc.tracks.normalTracks[index], index;
    end
    return nil;
end

local function colorDistance(color, r, g, b)
    return (color[1] - r) ^ 2 + (color[2] - g) ^ 2 + (color[3] - b) ^ 2;
end

-- The button color (1-17) closest to an MPC color, which can be darker than any button color.
local nearestColors = {};
local function buttonColor(argb)
    local rgb = argb & 0xFFFFFF;
    if nearestColors[rgb] == nil then
        local r, g, b = rgb >> 16, rgb >> 8 & 255, rgb & 255;
        local high, low = math.max(r, g, b), math.min(r, g, b);
        local best = white;
        if high - low > high / 4 then
            local function full(c) return (c - low) * 255 / (high - low); end
            for i, color in ipairs(buttonColors) do
                if best == white or colorDistance(color, full(r), full(g), full(b)) <
                        colorDistance(buttonColors[best], full(r), full(g), full(b)) then
                    best = i;
                end
            end
        end
        nearestColors[rgb] = best;
    end
    return nearestColors[rgb];
end

local function colorLight(color, on)
    return color * 4 + (on and 3 or options.buttonLevel - 1);
end

local function keyLight(color)
    return color * 4 + options.keyLevel - 1;
end

-- First normal track of the 8 shown.
local function firstTrack()
    return kompleteKontrolS61 ~= nil and kompleteKontrolS61.GetTrackGroup() or 0;
end

-- The lists that the encoder works: of effects, instruments, keygroups, kits and track types, and the question
-- whether to remove a track.
local isList = { fxlist = true, plugins = true, keygroups = true, kits = true, types = true, remove = true, tracks = true, tools = true };

-- "clips", "steps", "popup", "settings", "plugin", "screen", "setup", "notes", "sequences", "song", one of isList or nil:
-- what F1-F8 do instead of selecting tracks.
local function buttonView()
    if tools.atStart then
        return "tools";
    elseif mirror.shown() then
        return "plugin";
    elseif panel.isOpen() then
        return panel.sound.inserts.open and "fxlist" or "settings";
    elseif currentPopup() ~= "No Popup" and not sequences.isBusy() then
        return "popup";
    elseif setup.open then
        return "setup";
    elseif effects.open then
        return "fxlist";
    elseif instruments.open then
        return instruments.open;
    elseif tools.open then
        return "tools";
    elseif notes.open then
        return "notes";
    elseif sequences.open ~= nil then
        return sequences.open;
    end
    local mode = mpc.engineMode.CurrentMode.value;
    return clips.shown and "clips" or mode == "Step Sequencer" and "steps" or mirror.screen.shows(mode) and "screen" or nil;
end

------------------------------------------ ENCODER --------------------------------------------

-- In a function of its own, because Lua allows 200 local names in each.
(function()

-- It works any page of the S61 that has something for it, whatever the MPC shows. Only these two screens
-- are nothing but a list for the data wheel.
encoder.lists = { ["Browser"] = true, ["Sounds"] = true };

-- What it does in each place, for the screens and lights: turned, pushed, tilted up or down, and tilted
-- left or right.
local jobs = {
    mpc = { "Data wheel", "Enter", "Cursor", "Cursor" },
    adding = { "", "Close", "Close", "Close" },
    setup = { "Option", "Change", "Option", "Tab" },
    fxlist = { "Line", "Load", "Lines", "Presets" },
    plugins = { "Line", "Load", "Lines", "Presets" },
    keygroups = { "Line", "Load", "Lines", "Folders" },
    kits = { "Line", "Load", "Lines", "Folders" },
    types = { "Type", "Change", "Type", "Cancel" },
    remove = { "Pick", "Choose", "Pick", "Cancel" },
    tracks = { "Line", "Select", "Lines", "Cancel / name" },
    tools = { "Line", "Do it", "Lines", "Back" },
    clips = { "Row", "Launch row", "Knob row", "Track" },
    steps = { "Pad", "MPC enter", "MPC cursor", "Bar" },
    mixer = { "Track", "Volume row", "Knob row", "8 tracks" },
    qlinks = { "Track", "Track list", "8 tracks", "" },
    touch = { "Data wheel", "Touch", "Finger", "Finger" },
    effects = { "Slot", "Open list", "", "Track" },
    noEffects = { "", "", "", "Track" },
    clipsShift = { "Data wheel", "Stop clips", "Cursor", "Cursor" },
};
-- The same for each field of the Track page and of the Timing Correct window: how many fields a track has
-- depends on its type.
local fieldJobs = {
    track = {
        { "Track", "Track list", "8 tracks", "Field" }, { "Type", "Type list", "8 tracks", "Field" },
        { "Preset", "Instruments", "8 tracks", "Field" },
        only = { "Track", "Name", "8 tracks", "" },
        plugins = { "", "Instruments", "8 tracks", "Field" }, keygroups = { "", "Keygroups", "8 tracks", "Field" },
        kits = { "", "Kits", "8 tracks", "Field" },
    },
    correct = {
        { "Division", "Do it", "", "Field" }, { "Triplet", "Switch", "", "Field" }, { "On or off", "Switch", "", "Field" },
        { "Swing", "Do it", "", "Field" }, { "Strength", "Do it", "", "Field" },
    },
};
local field = { track = 1, correct = 1 };  -- the one that the frame is on
local restTicks = 5;                       -- a finger rests this long before the screens tell
local rested = 0;

-- The page of the S61 that it works while Shift is up, or nil for the MPC.
function encoder.home()
    local view = buttonView();
    if addingTrack then
        return "adding";
    elseif view ~= nil then
        if view == "plugin" or view == "screen" then
            return mirror.touching and "touch" or nil;
        elseif view == "popup" then
            return currentPopup() == "TC" and kompleteKontrolS61 ~= nil and mpc.tracks.normalTracks.Count.value > 0 and "correct" or nil;
        end
        return view;
    elseif kompleteKontrolS61 == nil or mpc.tracks.normalTracks.Count.value == 0 then
        return nil;
    end
    local page, mode = knobPages[(kompleteKontrolS61.GetPage())], mpc.engineMode.CurrentMode.value;
    if page == "arrange" then
        return mode == "Arrange" and page or nil;
    end
    return (page ~= "effects" or effects.connected) and not encoder.lists[mode] and page or nil;
end

-- The same now.
function encoder.place()
    return not held[shiftNote] and (grammar.place() or encoder.home()) or nil;
end

local function fieldCount(place)
    if place == "correct" then
        return #fieldJobs.correct;
    end
    return not instruments.canChange() and 1 or instruments.possible() ~= nil and 3 or 2;
end

-- The field of a page that the frame is on, from 1.
function encoder.field(place)
    return math.min(field[place], fieldCount(place));
end

function encoder.stepField(place, count)
    field[place] = math.max(1, math.min(encoder.field(place) + count, fieldCount(place)));
end

local function jobsNow(place)
    if grammar.jobs[place] ~= nil then
        return grammar.jobs[place]();
    elseif place == "settings" then
        local turned, pushed, sideways, upright = panel.jobs();
        return { turned, pushed, upright or "", sideways };
    elseif place == "tools" then
        return tools.jobs() or jobs.tools;
    elseif place == "arrange" then
        return arrange.jobs();
    elseif place == "sequences" or place == "song" then
        return sequences.jobs();
    elseif place == "effects" and not effects.possible() then
        return jobs.noEffects;
    elseif place == "correct" then
        return fieldJobs.correct[encoder.field(place)];
    elseif place == "notes" then
        return notes.page() == "notes" and notes.jobs() or jobs.remove;
    elseif place == "track" then
        local now, kind = encoder.field(place), instruments.possible();
        if now == 1 and not instruments.canChange() then
            return fieldJobs.track.only;
        elseif now == 3 and (kind ~= "plugins" or not instruments.hasPresets()) then
            return fieldJobs.track[kind];
        end
        return fieldJobs.track[now];
    elseif place == nil and buttonView() == "clips" then
        return jobs.clipsShift;
    end
    return jobs[place or "mpc"];
end

function encoder.updateTexts()
    local place = encoder.place();
    rested = held[encoderTouchNote] and math.min(rested + 1, restTicks) or 0;
    setText(slots.encoder, place ~= nil and (grammar.jobs[place] ~= nil and "t" or "1") or "");
    local home = encoder.home();
    if home ~= "correct" then
        field.correct = 1;                                             -- the window opens on its first one
    end
    if kompleteKontrolS61 ~= nil and knobPages[(kompleteKontrolS61.GetPage())] ~= "track" then
        field.track = 1;
    end
    setText(slots.field, tostring(encoder.field(currentPopup() == "TC" and "correct" or "track") - 1));
    local covered = focus ~= nil and focus >= 4;                       -- a knob whose value it would hide
    setText(slots.encoderTouch, rested == restTicks and not covered and "1" or "");
    for i, job in ipairs(jobsNow(place)) do
        setText(slots.encoderJob + i - 1, job);
    end
end

function encoder.updateLights()
    local place = encoder.place();
    local now = jobsNow(place);
    for note, light in pairs(encoderLights) do
        local works = now[(note == cursorUpNote or note == cursorDownNote) and 3 or 4] ~= "";
        if place == "track" or place == "correct" then
            local at = encoder.field(place);
            works = works and (note ~= cursorLeftNote or at > 1) and (note ~= cursorRightNote or at < fieldCount(place));
        elseif place == "types" or place == "remove" then
            works = note ~= cursorRightNote;
        elseif place == "tools" then
            works = note ~= cursorRightNote or tools.goesIn();
        end
        setLight(light, (place ~= nil and white or red) * 4 + (works and 3 or 0));
    end
end

-- Another track: places on, or groups of 8.
function encoder.stepTrack(places, groups)
    usedHeld[muteNote], usedHeld[soloNote] = true, true;               -- letting go must not mute the new track
    if groups then
        kompleteKontrolS61.StepTrackGroup(places);
    else
        kompleteKontrolS61.StepTrack(places);
    end
end

end)();

local function stepText(step)
    local qlink = mpc.controlSurface.qlinks[step];
    return qlink ~= nil and string.match(qlink.ValueString.value, "^(%d+)%%") or "";
end

local function clipAt(column, row)
    return kompleteKontrolS61Controls.clipMatrixAperture.clipProperties[column][row];
end

-- The Step Sequencer shows one bar. Scripts cannot read which one, but the MPC lights the playhead's
-- step in green while it is the bar that plays. The light can come a little later than the position.
local function findShownBar()
    if slow.step == nil or slow.step == stepChecked then
        return;
    end
    stepChecked = slow.step;
    if mpc.controlSurface.stepSequencer.LightRGBColour(slow.step + 1) == playheadColor then
        shownBar = slow.bar;
        stepsMissed = 0;
    elseif slow.bar == shownBar then
        stepsMissed = stepsMissed + 1;
        if stepsMissed == 3 then
            shownBar = nil;
        end
    end
end

-- The step (0-15) under the playhead, or nil if another bar is playing.
local function playheadStep()
    return slow.bar == shownBar and slow.step or nil;
end

-- Whether a press of this button adds a track: it stands for the first empty place.
local function addsTrack(position, currentView)
    return currentView ~= "clips" and not kompleteKontrolS61.MastersShown() and not held[shiftNote] and not held[muteNote] and
        not held[soloNote] and firstTrack() + position == mpc.tracks.normalTracks.Count.value;
end

local function buttonLight(position, currentView, currentIndex)
    if currentView == "popup" then
        return popupPresses[position + 1] ~= nil and colorLight(white, false) or off;
    elseif currentView == "settings" then
        local lit = panel.keyLit(position);
        return lit ~= nil and colorLight(white, lit) or off;
    elseif currentView == "setup" then
        return setup.tabs[position + 1] ~= nil and colorLight(white, position + 1 == setup.tab) or off;
    elseif currentView == "fxlist" then
        return colorLight(white, position == effects.group);
    elseif currentView == "tools" and tools.isTyping() then
        return tools.keyLight(position) and colorLight(white, false) or off;
    elseif isList[currentView] then
        return position < (instruments.tabs[currentView] or 0) and colorLight(white, position == instruments.tab) or off;
    elseif currentView == "plugin" or currentView == "screen" then
        return mirror.keyLight(position + 1);
    elseif currentView == "notes" and not held[shiftNote] and not held[muteNote] and not held[soloNote] then
        return notes.light(position);
    elseif currentView ~= nil and currentView == sequences.open and not held[shiftNote] and not held[muteNote] and not held[soloNote] then
        return sequences.light(position);
    elseif currentView == "clips" then
        return clips.light(position);
    elseif currentView == "steps" then
        local step = kompleteKontrolS61.GetStepPage() * 8 + position;
        if step == playheadStep() then
            return colorLight(green, true);
        end
        return stepText(step) ~= "" and colorLight(blue, true) or colorLight(white, false);
    end
    local track, index = kompleteKontrolS61.GetStrip(position);
    if track == nil then
        return addsTrack(position, currentView) and colorLight(white, false) or off;
    end
    return colorLight(buttonColor(track.Colour.value), index == currentIndex);
end

local function updateTrackLights()
    local normal = currentNormalTrack();
    local current = kompleteKontrolS61 ~= nil and kompleteKontrolS61.CurrentTrack() or nil;
    setLight(muteLight, current == nil and off or current.Mute.value and muteColor or colorLight(white, false));
    setLight(soloLight, normal == nil and off or normal.Solo.value and soloColor or colorLight(white, false));

    if kompleteKontrolS61 ~= nil then
        local currentView, currentIndex = buttonView(), mpc.tracks.currentTrack.Index.value;
        for i = 0, tracksPerGroup - 1 do
            setLight(firstTrackLight + i, buttonLight(i, currentView, currentIndex));
        end
    end
end

--------------------------------------- KEY LIGHTS --------------------------------------------

-- In a function of its own, because Lua allows 200 local names in each.
local keyLights = {};
(function()

-- What the MPC colors its pads on a track that plays notes, in Pad Perform.
local padRoot, padScale, padSounding, padEcho = 0xFF0000, 0xFFFF00, 0x00FF00, 0x005522;
                                           -- echo: the note sounds in another octave
local padCount = 128;
local padsPerBank = 16;
local noteCount = 128;
local firstDrumNote = 36;                  -- pad A01
local firstPadNote = 24;                   -- pad A01 in the Chromatic layout, until a key tells
local keyWaitTicks = 4;                    -- a pressed key's pad lights within this time
local keyRefreshTicks = 20;                -- the key lights are sent again, so that a lost message heals
-- On these screens the pads show something else.
local padsBusy = {
    ["Step Sequencer"] = true, ["Track Mute"] = true, ["Pad Mute"] = true, ["Browser"] = true,
    ["MIDI Learn"] = true, ["Next Sequence"] = true, ["Song"] = true,
};

-- The scales of the MPC's Pad Perform: which of the 12 semitones from the root are in each, as its pads show them.
local scales = {
    ["Chromatic"] = "xxxxxxxxxxxx", ["Major"] = "x.x.xx.x.x.x", ["Natural Minor"] = "x.xx.x.xx.x.",
    ["Harmonic Minor"] = "x.xx.x.xx..x", ["Pentatonic Major"] = "x.x.x..x.x..", ["Pentatonic Minor"] = "x..x.x.x..x.",
    ["Dorian"] = "x.xx.x.x.xx.", ["Phrygian"] = "xx.x.x.xx.x.", ["Lydian"] = "x.x.x.xx.x.x", ["Mixolydian"] = "x.x.xx.x.xx.",
    ["Aeolian"] = "x.xx.x.xx.x.", ["Locrian"] = "xx.x.xx.x.x.", ["Blues"] = "x..x.xxx..x.", ["Flamenco"] = "xx..xx.xx..x",
    ["Gypsy"] = "x.xx..xxx.x.", ["Hungarian Gypsy"] = "x.xx..xxx..x", ["Persian"] = "xx..xxx.x..x",
    ["Major Bebop"] = "x.x.xx.xxx.x", ["Whole Tone"] = "x.x.x.x.x.x.",
};
local letters = { C = 0, D = 2, E = 4, F = 5, G = 7, A = 9, B = 11 };
local scaleTypes = { ["Plugin"] = true, ["Keygroup"] = true, ["MIDI"] = true, ["CV"] = true };
local askTicks = 100;                      -- the helper looks for news of the project's scale this often
keyLights.firstAnswer = 10;                -- of the helper: the project's scale is in the first file, and the one
                                           -- that Pad Perform shows in the second
local scaleFiles = { "/tmp/s61fx/scale.lua", "/tmp/s61fx/scalenow.lua" };

local scale = nil;                         -- the MPC's: { root = 0-11, name = "C Major", has = one of scales }, or nil
local untilAsked = 0;                      -- ticks
local askAnyway = true;                    -- we know nothing yet
local pads = {};                           -- pad 0-127 -> its color now
local layouts = {};                        -- track index -> how its pads map to notes, see findLayout
local drumLights = {};                     -- track index -> the color of each note, or false
local firstNotes = {};                     -- track index -> the note of pad A01, once a key told
local lastFirstNote = firstPadNote;        -- for tracks where no key has told yet
local pressedKey = nil;                    -- a key whose pad is to be found
local likelyFirstNote = nil;               -- what the last key told while the sequence played
local yours = {};                          -- note -> the ticks its pad has to light up after you played it, or true: it has
local sentKeys = nil;                      -- the key lights last sent
local keysAge = 0;                         -- ticks since then

-- Semitones from pad A01 to a pad in the Chromatic layout. Pad banks either follow on from each other
-- or each start on the root, an octave above the bank before.
local function padSemitones(pad, byBank)
    return byBank and pad // padsPerBank * 12 + pad % padsPerBank or pad;
end

-- Read the pads. Returns the first and last pad that is lit, or nil if none is. The dark ones before
-- and after them have no note.
local function readPads()
    local virtual = mpc.controlSurface.pads.virtual;
    local first, last = nil, nil;
    for pad = 0, padCount - 1 do
        local color = virtual[pad].Colour.value & 0xFFFFFF;
        pads[pad] = color;
        if color ~= 0 then
            first = first or pad;
            last = pad;
        end
    end
    return first, last;
end

local function isSounding(color)
    return color == padSounding or color == padEcho;
end

-- Whether the pads fit a layout: { byBank, [0-11] = the color of that semitone above the root }.
local function fitsLayout(layout, first, last)
    for pad = first, last do
        if not isSounding(pads[pad]) and pads[pad] ~= layout[padSemitones(pad, layout.byBank) % 12] then
            return false;
        end
    end
    return true;
end

-- The Chromatic layout that the pads show, or nil if they show another one. A sounding note hides its
-- pads' colors in all octaves, so while one sounds there may be no answer yet.
local function findLayout(first, last)
    for _, byBank in ipairs({ true, false }) do
        local layout = { byBank = byBank };
        for pad = first, last do
            local semitone = padSemitones(pad, byBank) % 12;
            if not isSounding(pads[pad]) then
                layout[semitone] = layout[semitone] or pads[pad];
            end
        end
        local complete = layout[0] == padRoot;
        for semitone = 1, 11 do
            complete = complete and (layout[semitone] == padScale or layout[semitone] == 0);
        end
        if complete and fitsLayout(layout, first, last) then
            return layout;
        end
    end
    return nil;
end

-- The pads do not tell their octave or root note. A key played on the S61 does: its pad lights up.
-- While the sequence plays, that pad could be one of its notes, so then two keys have to agree.
local function followPressedKey(track, layout)
    if pressedKey == nil or pressedKey.track ~= track then
        pressedKey = nil;
        return;
    end
    local firstNote, found, several = firstNotes[track] or lastFirstNote, nil, false;
    for pad = 0, padCount - 1 do
        if pads[pad] == padSounding then
            local semitones = padSemitones(pad, layout.byBank);
            if firstNote + semitones == pressedKey.note then
                firstNotes[track], lastFirstNote = firstNote, firstNote;
                pressedKey, likelyFirstNote = nil, nil;
                return;
            end
            if not pressedKey.before[pad] then
                several = several or found ~= nil and found ~= semitones;
                found = semitones;
            end
        end
    end
    pressedKey.ticks = pressedKey.ticks + 1;
    if found ~= nil and not several then
        firstNote = pressedKey.note - found;
        if not mpc.sequencer.Playing.value or firstNote == likelyFirstNote then
            firstNotes[track], lastFirstNote = firstNote, firstNote;
        end
        likelyFirstNote = firstNote;
        pressedKey = nil;
    elseif pressedKey.ticks >= keyWaitTicks then
        pressedKey = nil;
    end
end

local function findKey(note)
    local before = {};
    for pad = 0, padCount - 1 do
        before[pad] = pads[pad] == padSounding;
    end
    pressedKey = { note = note, before = before, ticks = 0, track = mpc.tracks.currentTrack.Index.value };
end

function keyLights.keyPressed(note)
    yours[note] = keyWaitTicks;
    findKey(note);
end

local noKeys = string.rep(string.char(keyOff), noteCount);
local blueKeys = 124;                      -- 124-127, by brightness: the helper makes them blue, and
                                           -- violet while they are held
local playedKey = 123;                     -- the helper makes it green, and violet while it is held
local violetKey = 13 * 4 + 3;
local padKeys = 72;                        -- 72-122, by color and brightness: the helper makes them bright
                                           -- while they are held

local function drumColors()
    local colors = {};
    for note = 0, noteCount - 1 do
        local color = pads[note - firstDrumNote] or 0;
        colors[note + 1] = color ~= 0 and buttonColor(color);
    end
    return colors;
end

local function drumKeys(colors)
    local lights = {};
    for i, color in ipairs(colors) do
        lights[i] = color and padKeys + (color - 1) * 3 + options.keyLevel - 1 or keyOff;
    end
    return lights;
end

local function darkKeys()
    local lights = {};
    for i = 1, noteCount do
        lights[i] = keyOff;
    end
    return lights;
end

local function scaleKeys(track, layout, showSounding)
    local lights = {};
    local firstNote = firstNotes[track] or lastFirstNote;
    for note = 0, noteCount - 1 do
        local color = options.keys == setup.keysScale and layout[(note - firstNote) % 12] or nil;
        lights[note + 1] = color == padRoot and keyLight(red) or color == padScale and keyLight(yellow) or keyOff;
    end
    -- Until a key has told the octave of the pads, the notes that the track has are the better answer.
    if showSounding and (firstNotes[track] ~= nil or keyLights.sounding() == nil) then
        for pad = 0, padCount - 1 do
            local note = firstNote + padSemitones(pad, layout.byBank);
            if pads[pad] == padSounding and note >= 0 and note < noteCount then
                lights[note + 1] = colorLight(green, true);
            end
        end
    end
    return lights;
end

-- The scale without the help of the pads, which tell it only in the Chromatic layout.
local function plainScaleKeys()
    if scale == nil or options.keys ~= setup.keysScale or not scaleTypes[mpc.tracks.currentTrack.Type.value] then
        return nil;
    end
    local lights = {};
    for note = 0, noteCount - 1 do
        local semitone = (note - scale.root) % 12;
        lights[note + 1] = semitone == 0 and keyLight(red) or scale.has:sub(semitone + 1, semitone + 1) == "x" and keyLight(yellow) or keyOff;
    end
    return lights;
end

-- The helper reads the scale from the file of the open project, and off the MPC's screen while Pad Perform is open.
function keyLights.askForScale()
    untilAsked = untilAsked - 1;
    if untilAsked <= 0 then
        untilAsked = askTicks;
        kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. "\7k" .. (askAnyway and "A" or "@"), helperPortIndex);
        askAnyway = false;
    end
end

-- The MPC has loaded or saved a project, or the helper is new. Without a scale here, it tells the one it told before.
function keyLights.askSoon()
    untilAsked, askAnyway = 0, askAnyway or scale == nil;
end

function keyLights.scaleAnswered(answer)
    local ok, told = pcall(dofile, scaleFiles[answer - keyLights.firstAnswer + 1]);
    if not ok or type(told) ~= "table" then
        return;
    end
    local letter, sign = string.match(told[1] or "", "^([A-G])([b#]?)$");
    local has = scales[told[2] or ""];
    scale = letter ~= nil and has ~= nil and { root = (letters[letter] + (sign == "b" and -1 or sign == "#" and 1 or 0)) % 12,
        name = told[1] .. " " .. told[2], has = has } or nil;
    layouts, firstNotes, pressedKey, likelyFirstNote = {}, {}, nil, nil;
    lastFirstNote = firstPadNote + (scale ~= nil and scale.root or 0);
    sentKeys = nil;
end

-- The key lights for the current track, one for each note, or nil if nothing tells them.
local function currentKeys()
    local track = mpc.tracks.currentTrack.Index.value;
    local drum = mpc.tracks.currentTrack.Type.value == "Drum";
    local busy = padsBusy[mpc.engineMode.CurrentMode.value];
    if drum then
        -- In Track Edit the pads of some drum tracks only mark the one that is selected.
        if not busy and mpc.engineMode.CurrentMode.value ~= "Track Edit" then
            readPads();
            drumLights[track] = drumColors();
        end
        return drumLights[track] ~= nil and drumKeys(drumLights[track]) or nil;
    end
    if not busy then
        local first, last = readPads();
        if first == nil then
            layouts[track] = nil;
        elseif layouts[track] == nil or not fitsLayout(layouts[track], first, last) then
            layouts[track] = findLayout(first, last);
        end
        if layouts[track] ~= nil then
            followPressedKey(track, layouts[track]);
        end
    else
        pressedKey = nil;
    end
    return layouts[track] ~= nil and scaleKeys(track, layouts[track], not busy) or plainScaleKeys();
end

-- The drum pads that are held: pad 1-128 -> true. Their colors do not tell, so ask in turn for the pad that was hit last and
-- whether one of these is still down. While you play the pads, ask for both in each tick, or quick hits on one pad get lost.
local drumPads = { held = {}, last = nil, tick = 0, turn = 0, eager = 0 };
local eagerTicks = 60;
local function heldDrumPads()
    if engine.tick - drumPads.tick > 2 then              -- another track was selected meanwhile
        drumPads.held, drumPads.last, drumPads.eager = {}, nil, 0;
    end
    drumPads.tick, drumPads.turn, drumPads.eager = engine.tick, drumPads.turn + 1, math.max(0, drumPads.eager - 1);
    local known = drumPads.last;
    if known == nil or drumPads.eager > 0 or drumPads.turn % 2 == 0 then
        drumPads.last = mpc.controlSurface.pads.LastHitPad();
        if known ~= nil and drumPads.last ~= known then
            drumPads.held[drumPads.last], drumPads.eager = true, eagerTicks;
            return drumPads.held;
        end
    end
    if known ~= nil and (drumPads.eager > 0 or drumPads.turn % 2 == 1) then
        local pads = { known };                          -- it can have been hit again
        for pad in pairs(drumPads.held) do
            if pad ~= known then
                table.insert(pads, pad);
            end
        end
        table.sort(pads);
        local pad = pads[(drumPads.eager > 0 and drumPads.turn or drumPads.turn // 2) % #pads + 1];
        local isHeld = pad >= 1 and pad <= padCount and mpc.controlSurface.pads.IsPressedVirtual(pad);
        drumPads.held[pad] = isHeld or nil;
        drumPads.eager = isHeld and eagerTicks or drumPads.eager;
    end
    return drumPads.held;
end

-- The pads that are held on other tracks: pad 1-16 of the bank -> true. A held pad glows, but so does one whose note plays.
-- Each tick asks for one that is not known yet, or for the next of them.
local glowing, glowTurn = {}, 0;                         -- pad -> whether it is held, or "new"
local function heldPads()
    local list, new = {}, nil;
    for pad = 1, padsPerBank do
        if mpc.controlSurface.pads[pad - 1].Colour.value & 0xFFFFFF == padSounding then
            glowing[pad] = glowing[pad] == nil and "new" or glowing[pad];
            new = new or glowing[pad] == "new" and pad or nil;
            table.insert(list, pad);
        else
            glowing[pad] = nil;
        end
    end
    if #list > 0 then
        glowTurn = glowTurn + 1;
        local pad = new or list[glowTurn % #list + 1];
        glowing[pad] = mpc.controlSurface.pads.IsPressed(pad);
    end
    return glowing;
end

-- The notes of the pads that are held, as far as the pads tell their notes.
local function padHits()
    local hits, track = {}, mpc.tracks.currentTrack.Index.value;
    local drum = mpc.tracks.currentTrack.Type.value == "Drum";
    local layout, firstNote = not drum and layouts[track] or nil, firstNotes[track];
    if padsBusy[mpc.engineMode.CurrentMode.value] or not drum and (layout == nil or firstNote == nil) then
        return hits;
    end
    local function hit(note)
        if note >= 0 and note < noteCount then
            hits[note] = true;
        end
    end
    if drum then
        for pad in pairs(heldDrumPads()) do
            hit(firstDrumNote + pad - 1);
        end
        return hits;
    end
    for pad, isHeld in pairs(heldPads()) do
        if isHeld == true then
            hit(firstNote + padSemitones(engine.get("bank", 2) * padsPerBank + pad - 1, layout.byBank));
        end
    end
    return hits;
end

-- Whether a note that the pads show is one you play: its key told so just before. It stays yours until its pad is dark.
local function isYours(note, sounds)
    local mine = yours[note];
    if mine == nil then
        return false;
    elseif sounds then
        yours[note] = true;
    elseif mine == true or mine <= 1 then
        yours[note] = nil;
    else
        yours[note] = mine - 1;
    end
    return true;
end

-- All keys are blue. The notes of the track are green, and yours violet. The keys of drum pads keep the pads' colors.
local function blueLights(sounding)
    local shown, lights = currentKeys(), {};
    local isDrum = mpc.tracks.currentTrack.Type.value == "Drum";
    local colors = isDrum and drumLights[mpc.tracks.currentTrack.Index.value] or {};
    local padLights = drumKeys(colors);
    for note = 0, noteCount - 1 do
        local padSounds = not isDrum and shown ~= nil and shown[note + 1] == colorLight(green, true);
        local mine = isYours(note, padSounds);
        local played = sounding ~= nil and sounding[note] or padSounds and not mine;
        local color = colors[note + 1];
        lights[note + 1] = color and (played and colorLight(color, true) or padLights[note + 1]) or
            played and playedKey or blueKeys + options.keyLevel - 1;
    end
    for note in pairs(padHits()) do
        lights[note + 1] = colors[note + 1] and colorLight(colors[note + 1], true) or violetKey;
    end
    return string.char(table.unpack(lights));
end

local function keysToShow()
    if options.keys == setup.keysOff then
        return noKeys;
    elseif options.keys == setup.keysBlue then
        return blueLights(keyLights.sounding());
    end
    local lights, sounding = currentKeys(), keyLights.sounding();
    local colors = nil;
    if mpc.tracks.currentTrack.Type.value == "Drum" then
        local hits = padHits();
        for note in pairs(sounding or {}) do
            hits[note] = true;
        end
        sounding, colors = hits, drumLights[mpc.tracks.currentTrack.Index.value];
    end
    if sounding ~= nil and next(sounding) ~= nil then
        lights = lights or darkKeys();
        for note in pairs(sounding) do
            local color = mpc.tracks.currentTrack.Type.value ~= "Drum" and green or colors and colors[note + 1] or white;
            lights[note + 1] = colorLight(color, true);
        end
    end
    return lights ~= nil and string.char(table.unpack(lights)) or noKeys;
end

-- Send the key lights when they change, and now and then in between. Returns true if it did.
function keyLights.update()
    local keys = keysToShow();
    keysAge = keysAge + 1;
    if keys == sentKeys and keysAge < keyRefreshTicks then
        return false;
    end
    sentKeys = keys;
    keysAge = 0;
    kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. "\4" .. keys, helperPortIndex);
    return true;
end

function keyLights.toggle()
    if options.keys ~= setup.keysOff then
        setup.set("keys", setup.keysOff);
    else
        setup.set("keys", options.keysBefore);
    end
    if options.keys == setup.keysOff then
        show("Key lights off");
    elseif options.keys == setup.keysScale and scaleTypes[mpc.tracks.currentTrack.Type.value] then
        show("Key lights on", scale ~= nil and scale.name or "Scale: Pad Perform Chromatic");
    else
        show("Key lights on");
    end
end

function keyLights.sendAgain()
    sentKeys = nil;
end

-- For a new project: nothing is known about its tracks.
function keyLights.reset()
    layouts = {};
    firstNotes = {};
    lastFirstNote = firstPadNote;
    pressedKey = nil;
    likelyFirstNote = nil;
    drumLights = {};
    yours = {};
    keyLights.forgetPlaying();
    keyLights.sendAgain();
    scale = nil;
    keyLights.askSoon();
end

-- A note of the track starts on its own, so its pad lights up now: that tells the octave of the pads as a key does.
function keyLights.noteStarts(note)
    if pressedKey == nil and firstNotes[mpc.tracks.currentTrack.Index.value] == nil then
        findKey(note);
    end
end

end)();

---------------------------------------- TOUCH STRIP -------------------------------------------

-- In a function of its own, because Lua allows 200 local names in each.
local touchStrip = {};
(function()

-- The touch strip sends 1-127 from left to right.
local stripSteps = 127;
local stripLightCount = 25;
local stripMs = 25;                        -- the shortest time between two moves of a value
local stripRefreshTicks = 20;              -- its lights are sent again, so that a lost message heals
local rollSpeeds = { "1/8", "1/16", "1/32", "1/64" };
local rollOverlap = 3;                     -- steps past the edge that change the speed
local noteRepeat = 1;                      -- the arpeggiator's action
-- Timing Correct settings that a script can read but not set, so a roll could not put them back.
local fixedDivisions = { ["4/4 T"] = true, ["1/2"] = true, ["1/2T"] = true };
local stripAge = 0;                        -- ticks since its lights were sent

-- Whether the arpeggiator is on, as the user left it: a roll borrows it.
function touchStrip.arpeggiatorOn()
    if strip ~= nil and strip.before ~= nil then
        return strip.before.enabled;
    end
    return mpc.sequencer.arpeggiator.GetEnabled();
end

function touchStrip.setArpeggiatorOn(on)
    if strip ~= nil and strip.before ~= nil then
        strip.before.enabled = on;
    else
        mpc.sequencer.arpeggiator.SetEnabled(on);
    end
end

local function rollZone(value)
    return math.max(0, math.min(stripSteps - 1, value - 1)) * #rollSpeeds // stripSteps + 1;
end

local function setRollSpeed()
    local zone = rollZone(strip.value);
    if strip.zone ~= nil and zone ~= strip.zone then
        -- Near an edge the speed stays, so that a finger there does not make it jump.
        zone = rollZone(strip.value + (zone > strip.zone and -rollOverlap or rollOverlap));
    end
    if zone ~= strip.zone then
        strip.zone = zone;
        strip.division = rollSpeeds[zone] .. (strip.triplet and "T" or "");
        mpc.sequencer.quantiser.SetTimeDivision(strip.division);
        slow.division = strip.division;
        show("Note Repeat", strip.division);
    end
end

-- Note Repeat runs at the speed of Timing Correct. Both go back to what they were in endRoll.
local function startRoll()
    local arpeggiator = mpc.sequencer.arpeggiator;
    local division = mpc.sequencer.quantiser.GetTimeDivision();
    if fixedDivisions[division] then
        show("Note Repeat", "set TC to 1/4 or less");
        return false;
    end
    strip.triplet = string.find(division, "T$") ~= nil;
    strip.before = {
        division = division, enabled = arpeggiator.GetEnabled(), action = arpeggiator.GetAction(),
        latch = arpeggiator.GetLatch(),
    };
    setRollSpeed();
    if strip.before.latch then
        arpeggiator.SetLatch(false);
    end
    if strip.before.action ~= noteRepeat then
        arpeggiator.SetAction(noteRepeat);
    end
    if not strip.before.enabled then
        arpeggiator.SetEnabled(true);
    end
    return true;
end

local function endRoll()
    local arpeggiator, quantiser, before = mpc.sequencer.arpeggiator, mpc.sequencer.quantiser, strip.before;
    if not before.enabled then
        arpeggiator.SetEnabled(false);
    end
    if before.action ~= noteRepeat then
        arpeggiator.SetAction(before.action);
    end
    if before.latch then
        arpeggiator.SetLatch(true);
    end
    if quantiser.GetTimeDivision() == strip.division then       -- else it was changed meanwhile
        quantiser.SetTimeDivision(before.division);
        slow.division = before.division;
    end
end

-- Jump to the beat under the finger, or to the bar in a sequence with more beats than steps.
local function movePosition()
    local grid = strip.length > stripSteps * pulsesPerBeat and pulsesPerBar or pulsesPerBeat;
    local pulse = strip.first + math.min((strip.value - 1) * strip.length // (stripSteps - 1), strip.length - 1) // grid * grid;
    if pulse == strip.pulse then
        return;
    end
    if mpc.sequencer.RecordState.value == 2 or mpc.sequencer.OverdubState.value == 2 then
        show("Playhead", "not while recording");
        return;
    end
    strip.pulse = pulse;
    mpc.sequencer.JumpToPulse(pulse);
    slowTurn = 3;                                        -- read the position in the next tick
    local bar, beat = "Bar " .. pulse // pulsesPerBar + 1, "Beat " .. pulse % pulsesPerBar // pulsesPerBeat + 1;
    mpc.ui.ShowTUIFeedback("Playhead", bar .. " " .. beat);
    kompleteKontrolS61Controls.ShowMessage(bar .. " " .. beat);
end

-- Whether the knob touched last still moves what it did then: another page or track can change that.
local function knobIsSame()
    return lastKnob ~= nil and kompleteKontrolS61.GetTarget(lastKnob) == lastTarget and not panel.hidesKnobs(lastKnob);
end

-- Bring what the strip moves to the finger. A finger moves faster than the MPC should be called, so
-- unless this is the end, wait a little between two moves: HandleTimer calls again.
function touchStrip.move(now)
    if strip.job == "fader" and not knobIsSame() then
        strip.job = nil;
    end
    local time = kompleteKontrolS61Controls.timer.Now();
    if strip.value == strip.done or not now and (time - strip.time) & 0xFFFFFFFF < stripMs then
        return;
    end
    strip.time = time;
    if strip.job == "fader" then
        -- The fader has one step more than the way from one end of the strip to the other.
        local extra = strip.value == 1 and -1 or strip.value == stripSteps and 1 or 0;
        kompleteKontrolS61.KnobTurned(lastKnob, strip.value - strip.done + extra, true);
    elseif strip.job == "roll" then
        setRollSpeed();
    elseif strip.job == "position" then
        movePosition();
    end
    strip.done = strip.value;
end

-- A finger came to the strip. What it does then stays until it lets go.
local function startStrip(value)
    if mpc.tracks.normalTracks.Count.value == 0 then
        return;
    end
    strip = { value = value, done = value, time = kompleteKontrolS61Controls.timer.Now() };
    local job = mpc.tracks.currentTrack.Type.value == "Drum" and options.drumStrip or options.otherStrip;
    if held[shiftNote] then
        strip.job = "position";
        strip.first, strip.length = 0, math.max(1, mpc.sequencer.GetEndOrLoop());
        local loopStart = mpc.sequencer.Loop.value and mpc.sequencer.GetLoopStart() or 0;
        if loopStart < strip.length then
            strip.first, strip.length = loopStart, strip.length - loopStart;
        end
        movePosition();
    elseif job == setup.stripRoll then
        strip.job = startRoll() and "roll" or nil;
    elseif job == setup.stripFader and knobIsSame() then
        strip.job = "fader";
    elseif job == setup.stripFader then
        show("Touch strip", "touch a knob first");
    end
end

function touchStrip.finish()
    if strip == nil then
        return;
    end
    touchStrip.move(true);
    if strip.before ~= nil then
        endRoll();
    end
    strip = nil;
end

function touchStrip.touched(value)
    if value == 0 then
        touchStrip.finish();
    elseif strip == nil then
        startStrip(value);
    else
        strip.value = value;
        touchStrip.move(false);
    end
end

-- The light (1-25) at a place from 0 to 1.
local function stripLightAt(place)
    return math.max(1, math.min(stripLightCount, math.floor(place * stripLightCount) + 1));
end

local function showFader(lights)
    -- The bar on the screen: 0-1000, after a "b" if it starts in the middle, or nothing.
    local center, value = string.match(tostring(texts[slots.knobBar + lastKnob] or ""), "^(b?)(%d+)$");
    if value == nil then
        lights[stripLightAt((strip.value - 1) / stripSteps)] = colorLight(white, true);
        return;
    end
    local color = colorLight(buttonColor(mpc.tracks.currentTrack.Colour.value), true);
    local first, last = 1, math.ceil(value * stripLightCount / 1000);
    if center == "b" then
        local middle, at = stripLightAt(0.5), stripLightAt(value / 1000);
        first, last = math.min(middle, at), math.max(middle, at);
    end
    for light = first, last do
        lights[light] = color;
    end
end

-- The strip's lights, one byte each.
local function stripLights()
    local lights = {};
    for light = 1, stripLightCount do
        lights[light] = keyOff;
    end
    local job = strip ~= nil and strip.job or nil;
    if job == "roll" then
        for light = 1, stripLightCount do
            local zone = rollZone((light - 1) * stripSteps // stripLightCount + 1);
            -- One dark light between two speeds.
            if light == 1 or zone == rollZone((light - 2) * stripSteps // stripLightCount + 1) then
                lights[light] = colorLight(yellow, zone == strip.zone);
            end
        end
    elseif job == "fader" then
        showFader(lights);
    elseif job == "position" or held[shiftNote] or mpc.sequencer.Playing.value then
        if job == "position" or held[shiftNote] then
            for light = 1, stripLightCount do
                lights[light] = colorLight(white, false);
            end
        end
        local place = strip ~= nil and strip.pulse ~= nil and (strip.pulse - strip.first) / strip.length or (slow.progress or 0) / 1000;
        lights[stripLightAt(place)] = colorLight(green, true);
    end
    return string.char(table.unpack(lights));
end

-- Send the strip's lights when they change, and now and then in between. Returns true if it did.
function touchStrip.updateLights()
    local lights = stripLights();
    stripAge = stripAge + 1;
    if lights == sentStrip and stripAge < stripRefreshTicks then
        return false;
    end
    sentStrip = lights;
    stripAge = 0;
    kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. "\5" .. lights, helperPortIndex);
    return true;
end

end)();

----------------------------------------- LIGHTS -----------------------------------------------

-- Rec and Overdub (0 = off, 1 = primed, 2 = on) and the Arpeggiator.
local function readRecording()
    blinkTick = (blinkTick + 1) % blinkTicks;
    if blinkTick % 5 == 3 then
        slow.arp = touchStrip.arpeggiatorOn();
    elseif blinkTick % 2 == 0 then
        slow.recording = engine.get("record", 2);
    else
        slow.overdubbing = engine.get("overdub", 2);
    end
end

-- Set every light from the state of the MPC and the buttons held.
local function updateLights()
    local mode, popup = mpc.engineMode.CurrentMode.value, mpc.engineMode.CurrentPopup.value;
    local playing = mpc.sequencer.Playing.value;
    local lit = {
        [playNote] = playing,
        [fullLevelNote] = fullLevel.full or fullLevel.half,
        [recordNote] = (slow.recording or 0) > 0 or (slow.overdubbing or 0) > 0 and blinkTick < blinkTicks // 2,
        [undoNote] = mpc.commandManager.CanUndo(),
        [quantizeNote] = mpc.sequencer.quantiser.Enabled.value,
        [tempoNote] = playing and slow.onBeat,
        [panel.note] = mixer.inEffects(),
        [instruments.browserNote] = instruments.tabs[instruments.open] ~= nil,
    };
    for note, button in pairs(mpcButtons) do
        setLight(button[2], lightFor(held[note] or lit[note] or button[3] ~= nil and (button[3] == mode or button[3] == popup)));
    end
    for _, button in pairs(modeButtons) do
        setLight(button[1], lightFor(clips.shows(setup.screenOf(button, false)) or clips.shows(setup.screenOf(button, true))));
    end
    if held[shiftNote] and mixer.isOpen() then
        setLight(modeButtons[mixer.note][1], lightFor(kompleteKontrolS61.MastersShown()));
    end
    encoder.updateLights();
    setLight(setup.light, lightFor(setup.open));

    setLight(loopLight, lightFor(mpc.sequencer.Loop.value));
    setLight(metroLight, lightFor(mpc.sequencer.MetronomeEnabled.value));
    setLight(arpLight, lightFor(slow.arp));
    setLight(keyModeLight, lightFor(options.keys ~= setup.keysOff));
    local presets = mpc.tracks.currentTrack.Type.value == "Plugin";
    for note, light in pairs(presetLights) do
        setLight(light, presets and lightFor(held[note]) or off);
    end

    local automation = mpc.project.GlobalAutomationFilterType.value;
    setLight(autoLight, automation == "Write" and bright or automation == "Read" and lightFor(false) or off);

    if kompleteKontrolS61 ~= nil then
        local page, pages = kompleteKontrolS61.GetPage();
        local currentView = buttonView();
        if currentView == "setup" then
            page, pages = setup.tab, #setup.tabs;
        elseif currentView == "settings" then
            page = panel.hasPage(-1) and 2 or 1;
            pages = panel.hasPage(1) and page + 1 or page;
        elseif held[shiftNote] and currentView ~= nil and currentView == sequences.open then
            page, pages = sequences.pages();
        elseif held[shiftNote] then
            page, pages = kompleteKontrolS61.GetGroup();
        elseif currentView == "clips" then
            page, pages = 2, 3;                          -- both go back to the knob page that was there before
        elseif currentView == "steps" then
            page, pages = kompleteKontrolS61.GetStepPage() + 1, 2;
        elseif currentView == "plugin" then
            page, pages = mirror.pages();
        elseif currentView == "screen" then
            page, pages = 2, 3;                          -- both go on, to other Q-Links or the S61's pages
        end
        setLight(pageLeftLight, page > 1 and lightFor(false) or off);
        setLight(pageRightLight, page ~= pages and lightFor(false) or off);   -- the Mixer page comes after them
    end

    updateTrackLights();
end

----------------------------------------- SCREENS ---------------------------------------------

local function hexColor(argb)
    return string.format("%06x", argb & 0xFFFFFF);
end

-- In a function of its own, because Lua allows 200 local names in each.
local display = {};
(function()

local lastSlot = 487;                      -- the helper fills in 309-341, 348-369, 378, 425-432 and 471-481 itself
local longestText = 47;                    -- characters
local longestMessage = 240;                -- bytes
local refreshPerTick = 3;                  -- texts sent again, so that a lost message heals
local callsPerTick = 2;                    -- function calls into the MPC take about 3 ms each
-- The MPC counts a quarter note as 96 or as 960 ticks: Display Resolution in its Preferences. No script function tells
-- which, so the helper looks it up in the file with the MPC's settings: when the MPC starts, stops or changes its screen,
-- and once more a moment after its Preferences were closed, as it can write the file late.
local pulsesPerTick = 10;                  -- in the texts of the Q-Links, whatever the MPC's screen shows
display.pulsesPerTick = pulsesPerTick;     -- on the screens
display.resolution = 86;                   -- the helper's answer for 96, and one more for 960
display.resolutionFor = nil;               -- what the MPC did when we asked
local readIn = nil;
local preferencesTicks = 100;
local function askResolution()
    local isOpen = mpc.engineMode.CurrentPopup.value == "Preferences";
    local now = tostring(mpc.sequencer.Playing.value) .. mpc.engineMode.CurrentMode.value .. tostring(isOpen);
    readIn = isOpen and preferencesTicks or readIn ~= nil and readIn > 0 and readIn - 1 or nil;
    if now ~= display.resolutionFor or readIn == 0 then
        display.resolutionFor = now;
        kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. "\7H@@", helperPortIndex);
    end
end

-- Ticks as the MPC shows them: 00 to 95, or 000 to 959.
function display.ticksText(pulses)
    return string.format(display.pulsesPerTick == 1 and "%03d" or "%02d", pulses // display.pulsesPerTick);
end

-- The MPC's pages with level meters. The helper reads them off the MPC's screen.
local meterPages = { ["Track Mixer"] = "mixer", ["Main Mode"] = "main" };

-- Popups whose names on the MPC's screen differ from the names it gives scripts.
local popupTitles = {
    ["TC"] = "TIMING CORRECT", ["Click/Metro"] = "METRONOME", ["New Track"] = "ADD TRACK",
    ["S61 Add Track"] = "ADD TRACK", ["MPC Dialogue"] = "MESSAGE", ["MPC Question"] = "MESSAGE", ["MPC Selection Popup"] = "SELECT",
};
-- F1-F6 of popups that do not name their buttons to scripts, and F8 where the MPC has no button to close one.
-- In all others F4 closes the popup.
local popupKeys = {
    ["TC"] = { nil, nil, "ALL TRACKS", "CLOSE", "DO IT" },
    ["Save"] = { "NEW FOLDER", nil, nil, nil, "CANCEL", "SAVE" },
    ["MPC 2 Import"] = { [3] = "CANCEL", [4] = "DO IT" },    -- "MPC Dialogue" to scripts, see readPopup
    ["Progress"] = {},                     -- saving or loading: leave it alone
    ["Q-Links"] = { "Q-LINK EDIT", "SCREEN", "TRACK", "PROJECT", "PAD SCENE", "Q-LINKS STATUS", [8] = "CLOSE" },
    ["Project"] = { "DELETE", "SAVE", "RENAME", "EDIT", "PURGE", "AUDITION", [8] = "CLOSE" },
    ["Clip Settings"] = { [3] = "-", [4] = "+", [6] = "CLOSE" },
    ["Insert Clip Row"] = { "CLOSE", [5] = "REPLACE", [6] = "INSERT" },
    ["Track Settings"] = { "DELETE TRACK", "RESET STRIP", "-", "+", [6] = "CLOSE" },
    ["Track Select"] = { [2] = "TRACKS", [3] = "SUBMIXES", [4] = "RETURNS", [5] = "OUTPUTS", [8] = "CLOSE" },
    ["Undo History"] = { [2] = "UNDO", [3] = "REDO", [5] = "CLOSE" },
    ["New Track"] = { [3] = "CANCEL", [4] = "OK" },
    ["Pad Perform"] = { "CHROMATIC", "NOTES", "CHORDS", "PROGRESSIONS", "OCTAVE -", "OCTAVE +", [8] = "CLOSE" },
    ["Macro Scenes"] = { "RESET ALL", [6] = "CLOSE" },
    ["Euclidean Event Generator"] = { [4] = "RESET", [5] = "CLOSE" },
    ["Resource Info"] = { [3] = "PURGE", [4] = "OK" },
    ["Midi Monitor"] = { [2] = "IN", [3] = "OUT", [4] = "CLEAR", [6] = "CLOSE" },
    ["Bounce To Audio Selector"] = { [2] = "CLOSE", [6] = "BOUNCE" },
    ["Step Sequence Step Edit"] = { "EVENTS", [6] = "CLOSE" },
    ["Copy Pad"] = { [3] = "CLOSE", [4] = "APPLY", [5] = "DO IT" },
    ["Tune To BPM"] = { [2] = "TO PROJECT", [4] = "MATCH", [5] = "CLOSE" },
    ["Insert Effects List"] = { [5] = "CLOSE" },
    ["Sample Record Finish"] = { "SAVE", nil, "PLAY", "DISCARD", "KEEP", "EDIT" },
    ["Sample Edit Select Function"] = { [2] = "FUNCTION", [4] = "CANCEL", [5] = "DO IT" },
};
for keys, popups in pairs({
    [{ [4] = "CANCEL", [5] = "DO IT" }] = { "Erase", "Sequence Edit Transpose", "Sequence Edit Copy Bars", "Sequence Edit Copy Track",
        "Sequence Edit Delete Bars", "Sequence Edit Insert Blank Bars", "Sequence Edit Time Signature", "Copy Clip To Arrangment" },
    [{ [4] = "CANCEL", [5] = "REPLACE", [6] = "MERGE" }] = { "Sequence Edit Copy Events", "Sequence Edit Copy Sequence", "Copy Arrangement To Clip" },
    [{ [4] = "CLOSE", [5] = "DO IT" }] = { "Copy To Song", "Convert To Sequence", "Insert Event", "Sample Assign" },
    [{ [3] = "CLOSE", [4] = "DO IT" }] = { "Flatten Pad", "Merge Programs", "Merge Tracks" },
    [{ [3] = "CLOSE", [4] = "EXPORT" }] = { "Audio Clip Export", "MIDI Clip Export", "All Clips Export", "Ableton Live Set Export" },
    [{ [5] = "CANCEL", [6] = "EXPORT" }] = { "Audio Mixdown Export", "Save Drum Pads as Stems" },
    [{ [3] = "CANCEL", [4] = "REPLACE" }] = { "Replace/Rename Program", "Replace/Rename Sample" },
    [{ "TYPE", "MANUFACTURER", [4] = "CLOSE", [5] = "SELECT" }] = { "New Plugin", "Fx Select" },
}) do
    for _, popup in ipairs(popups) do
        popupKeys[popup] = keys;
    end
end
local closeKey = 4;
-- The MPC does these at once, some of them without an Undo. So the first press asks, and a second one does it.
display.asksFirst = { ["DELETE TRACK"] = true, ["RESET STRIP"] = true, ["DELETE"] = true, ["PURGE"] = true, ["RESET ALL"] = true, ["DISCARD"] = true };
display.sureTicks = 80;                    -- how long it asks
local ownPages = { ["TC"] = true, ["Tempo"] = true, [addTrackWindow] = true };

local trackTypes = { "Audio", "Drum", "Plugin", "Keygroup", "MIDI", "CV" };
local addTrackCloseKey = 8;

-- What the MPC's screens are called there, where that differs from the name scripts get.
local modeTitles = { ["Clip Matrix"] = "CLIP LAUNCH", ["Fx Mode"] = "XYFX" };

-- What Shift + F1-F8 do to a track, by the number of the option's choice.
local shiftCaptions = { "ARM", "MONITOR", "MUTE", "SOLO" };

local refreshSlot = 0;
local refreshKnob = 0;
local slowRead = 0;                        -- the one of slowReads that was read last

-- A text in the bytes the helper takes: letters of Latin-1 above 160 as byte 2 and the letter minus
-- 128, everything else that is not ASCII as a question mark. The MPC's texts are UTF-8.
local function encodeText(text)
    text = tostring(text);
    if #text <= longestText and not string.find(text, "[^ -~]") then
        return text;
    end
    local bytes = {};
    for letter in string.gmatch(text, "[%z\1-\127\194-\244][\128-\191]*") do
        local first, second = string.byte(letter, 1, 2);
        if #letter == 1 then
            letter = (first < 32 and first ~= 1 and first ~= 3 or first > 126) and " " or letter; -- 1: a name as a picture, 3: gray
        elseif #letter == 2 and first >= 194 and first <= 195 and (first == 195 or second > 160) then
            letter = "\2" .. string.char(((first & 3) << 6 | second & 63) - 128);
        else
            letter = "?";
        end
        bytes[#bytes + 1] = letter;
        if #bytes == longestText then
            break;
        end
    end
    return table.concat(bytes);
end

-- Step to another pad or track, and the page is empty until the MPC and the helper have told what is there. The screens
-- keep what they show until then, so that they change once and do not blink. Not when another page comes, and not for long.
local heldSlots = {};
for first, count in pairs({ [slots.knobName] = 24, [slots.otherName] = 16, [slots.button] = 8, [slots.pad] = 1, [slots.tab] = 1,
        [slots.title] = 1, [slots.option] = 10, [slots.choice] = 14, [slots.hint] = 2, [slots.window] = 1, [slots.shape] = 1 }) do
    for slot = first, first + count - 1 do
        heldSlots[slot] = true;
    end
end
local holdTicks = 12;
local whole, holding = nil, 0;             -- the page that was last there with all it has, and how long it has been kept since
local heldPlace = nil;
display.sinceProgress = 0;                 -- ticks since the MPC showed "Progress": the Q-Links have no names yet

function display.follow(page)
    local isPanel = page == "settings" or page == "sound" or page == "matrix";
    if not isPanel or panel.isReading == nil then
        whole, holding = nil, 0;
        return;
    end
    local track, title, list = mpc.tracks.currentTrack.Index.value, panel.shownPage();
    local place = track .. " " .. mpc.tracks.currentTrack.currentInstrument.Index.value;
    if display.sinceProgress == 0 and not panel.isReading() then
        display.wasHeld = whole ~= nil and holding > 0;
        whole, holding = { page = page, title = title, list = list, track = track }, 0;
    elseif whole ~= nil and (whole.page ~= page or whole.list ~= list or title ~= nil and whole.title ~= title and whole.track == track) then
        whole, holding = nil, 0;
    elseif whole ~= nil then
        holding = place == heldPlace and holding + 1 or 1;
        whole = holding <= holdTicks and whole or nil;
    end
    heldPlace = place;
end

function display.isHeld(slot)
    return whole ~= nil and holding > 0 and (slot == nil or heldSlots[slot] == true);
end

-- All of them, to a helper that just started and has none.
function display.sendTextsAgain()
    sentTexts = {};
    for slot in pairs(texts) do
        newTexts[slot] = true;
    end
end

-- Send the texts that changed, and a few others again.
function display.sendTexts(messagesLeft)
    local parts, length, messages = {}, 0, 0;
    local function flush()
        if #parts > 0 then
            kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. "\3" .. table.concat(parts), helperPortIndex);
            parts, length, messages = {}, 0, messages + 1;
        end
    end
    local function add(slot)
        local text = encodeText(texts[slot]);
        local part = string.char(32 + slot // 64, 32 + slot % 64, 32 + #text) .. text;
        if length + #part > longestMessage then
            flush();
        end
        parts[#parts + 1] = part;
        length = length + #part;
        sentTexts[slot] = texts[slot];
    end
    local changed = {};
    for slot in pairs(newTexts) do
        if texts[slot] == nil or texts[slot] == sentTexts[slot] then
            newTexts[slot] = nil;
        elseif not display.isHeld(slot) then
            changed[#changed + 1] = slot;
        end
    end
    table.sort(changed);
    for _, slot in ipairs(changed) do
        if messages >= messagesLeft then
            flush();
            return;
        end
        newTexts[slot] = nil;
        add(slot);
    end
    for _ = 1, refreshPerTick do
        refreshSlot = (refreshSlot + 1) % (lastSlot + 1);
        if texts[refreshSlot] ~= nil and not display.isHeld(refreshSlot) then
            add(refreshSlot);
        end
    end
    flush();
end

-- The text of a Q-Link, or nil when the Q-Links are in another mode.
local qlinkCount = 16;
local qlinkPlaces = {};                    -- name -> where it was last
local function qlinkText(name)
    for i = 0, qlinkCount - 1 do
        local place = ((qlinkPlaces[name] or 0) + i) % qlinkCount;
        local qlink = mpc.controlSurface.qlinks[place];
        if qlink ~= nil and qlink.TargetName.value == name then
            qlinkPlaces[name] = place;
            return qlink.ValueString.value;
        end
    end
    return nil;
end

-- The length of a bar, from two Q-Links of the Project mode: the end of the loop or sequence is known in
-- pulses, and they tell which bar that is. Found twice, a moment apart, because the text can be older than
-- the length.
local shortestBeat = 120;                                 -- the MPC has 4, 8, 16 and 32 under the line
local beatLengths = { pulsesPerQuarter, 480, 240, shortestBeat };
local likelyBar = nil;
local function followSignature(looping, length)
    local text = qlinkText(looping and "SEQUENCE LOOP END" or "SEQUENCE LENGTH") or
        qlinkText(looping and "LOOP END" or "BARS");      -- in Arrange
    local bars = tonumber(string.match(text or "", "%d+")) or 0;
    local found = bars > 0 and length >= bars * shortestBeat and length % (bars * shortestBeat) == 0 and length // bars or nil;
    if found == nil or found == pulsesPerBar then
        likelyBar = nil;
        return;
    elseif found ~= likelyBar then
        likelyBar = found;
        slow.lengthAgain = true;
        return;
    end
    likelyBar = nil;
    pulsesPerBar = found;
    for _, beat in ipairs(beatLengths) do                 -- a first guess, see followBeat
        if pulsesPerBar % beat == 0 then
            pulsesPerBeat = beat;
            break;
        end
    end
    shownBar = nil;
end

-- The length of a beat: 3/4 and 6/8 have the same bar. The Playhead Q-Link counts the MPC's beats.
local beatSlack = 100;                     -- pulses, because the text comes a little later than the position.
                                           -- Less for the shortest beats, or their neighbors fit too
local likelyBeat = nil;                    -- found once. After a jump the text is old for a moment
local function followBeat(pulse)
    local bar, beat, tick = string.match(qlinkText("PLAYHEAD") or "", "(%d+) *: *(%d+) *: *(%d+)");
    if bar == nil or tonumber(beat) < 2 then
        return;
    end
    local function fits(length)
        local expected = (bar - 1) * pulsesPerBar + (beat - 1) * length + tick * pulsesPerTick;
        return pulsesPerBar % length == 0 and math.abs(expected - pulse) <= math.min(beatSlack, length * 2 // 5);
    end
    local found = fits(pulsesPerBeat) and pulsesPerBeat or nil;
    for _, length in ipairs(beatLengths) do
        found = found or fits(length) and length or nil;
    end
    if found ~= nil and found == likelyBeat then
        pulsesPerBeat = found;
    end
    likelyBeat = found;
end

-- Values that take a function call. While playing, the position is read every time and the others now
-- and then.
local function readPosition()
    local pulse, _, guessed = engine.playhead();
    pulse = math.max(0, pulse);
    slow.bar = pulse // pulsesPerBar + 1;
    if not guessed then
        followBeat(pulse);
    end
    slow.onBeat = pulse % pulsesPerQuarter < pulsesPerQuarter / 4 and pulse ~= slow.pulse;     -- it stands still in a count-in
    slow.pulse = pulse;
    slow.position = string.format("%d %d %s", slow.bar, pulse % pulsesPerBar // pulsesPerBeat + 1,
        display.ticksText(pulse % pulsesPerBeat));
    if slow.stepLength ~= nil and slow.stepLength > 0 then
        slow.step = pulse % pulsesPerBar // slow.stepLength % 16;
    end
    if buttonView() == "steps" then
        findShownBar();
    end
    local first = slow.first or 0;
    slow.progress = slow.length ~= nil and slow.length > first and
        math.max(0, math.min(1000, (pulse - first) * 1000 // (slow.length - first))) or 0;
end
local function readLength()
    local looping = mpc.sequencer.Loop.value;
    slow.first = looping and engine.get("loopStart", 1) or 0;
    slow.length = engine.get("length", 1);
    followSignature(looping, slow.length);
end
local slowReads = {
    function() slow.division = mpc.sequencer.quantiser.GetTimeDivision(); end,
    function() slow.swing = mpc.sequencer.quantiser.GetSwing(); end,
    readLength,
    function() setup.readMonitor(); end,
    readLength,
    function() slow.stepLength = mpc.sequencer.GetTCPeriod(); end,
    function() slow.strength = mpc.sequencer.quantiser.GetStrength(); end,
    function()                             -- one bar again, in case its value moved without its text
        refreshKnob = (refreshKnob + 1) % 8;
        shownQLinks[refreshKnob] = nil;
    end,
    function() readPopup(popupFor or "No Popup"); end,
    function() arrange.readSlow(); end,
    function() setup.readMonitor(); end,
};

-- Read one of the five preset names around the current one, the near ones first. The list keeps the names from before,
-- so that it moves along with the preset. They are read again afterwards, as the instrument can be another one.
local presetSteps = { 0, 1, -1, 2, -2 };
local function readPresetName(onlyNew)
    if presetsFor == nil then
        return false;
    end
    for _, known in ipairs(onlyNew and { presetList.names } or { presetList.names, presetList.sure }) do
        for _, step in ipairs(presetSteps) do
            local index = presetList.at + step;
            if index >= 0 and known[index] == nil then
                local name = mpc.tracks.currentTrack.GetPluginPresetNamePreview(index) or "";
                if presetList.names[index] ~= nil and presetList.names[index] ~= name then
                    if presetList.names[index] ~= "" then
                        instruments.wasChanged();
                    end
                    presetList.names, presetList.sure = {}, {};
                end
                presetList.names[index], presetList.sure[index] = name, true;
                return true;
            end
        end
    end
    return false;
end

local function readBar()
    local knob, qlink = next(barKnobs);
    if knob == nil then
        return false;
    end
    barKnobs[knob] = nil;
    setText(slots.knobBar + knob, tostring(math.floor(qlink.GetPosition() * 1000 / 127 + 0.5)));
    return true;
end

function display.readSlowValues()
    askResolution();
    keyLights.askForScale();
    local playing = mpc.sequencer.Playing.value;
    local calls = 0;
    slowTurn = slowTurn + 1;
    if playing or slowTurn % 4 == 0 then
        readPosition();
        calls = 1;
    end
    if slowTurn % 4 == 2 and slow.lengthAgain then
        slow.lengthAgain = nil;
        readLength();
        calls = calls + 1;
    elseif slowTurn % 4 == 2 then          -- bars that move all the time must not hold these up
        slowRead = slowRead % #slowReads + 1;
        slowReads[slowRead]();
        calls = calls + 1;
    end
    while calls < callsPerTick and (readBar() or setup.readMonitor(true) or readPresetName()) do
        calls = calls + 1;
    end
    if calls == 0 then
        slowRead = slowRead % #slowReads + 1;
        slowReads[slowRead]();
    end
end

local function isIdle()
    -- The clock wraps at 32 bits. A difference in the upper half means the touch is newer.
    local ms = (kompleteKontrolS61Controls.timer.Now() - lastTouch) & 0xFFFFFFFF;
    local idleMs = setup.idleMs();
    if not idle and ms > idleMs and ms < 0x80000000 then
        idle = true;
        addingTrack = false;
    end
    return idle;
end

-- A finger on the MPC's screen. Every touch from here goes through this table, so that display.wakeMpc knows of it.
display.finger = { movedAt = nil };

function display.finger.down(x, y)
    display.finger.isDown = true;
    mpc.tui.MouseDown(x, y);
end

function display.finger.drag(x, y)
    mpc.tui.MouseDrag(x, y);
end

function display.finger.up(x, y)
    mpc.tui.MouseUp(x, y);
    display.finger.isDown = false;
end

-- An MPC whose screen has dimmed draws nothing, and what is read or copied from it stays old. Its buttons do not wake it
-- when a script presses them. A finger that leaves without having touched does, in one to two seconds, and does nothing
-- else. It has to leave far from where the last one did. MouseDrag is no use: it touches what is there, and stays down.
function display.wakeMpc()
    local finger, now = display.finger, kompleteKontrolS61Controls.timer.Now();
    if finger.isDown or finger.movedAt ~= nil and (now - finger.movedAt) & 0xFFFFFFFF < 5000 then
        return;
    end
    finger.movedAt, finger.right = now, not finger.right;
    mpc.tui.MouseUp(finger.right and 1270 or 1, 1);
end

-- The Q-Links in Screen mode. Some things have no call for scripts, only a Q-Link in that mode, and none sets the mode
-- either. But the MPC has a window with all modes, where a finger can pick one. The mode stays when it closes.
local modesWindow = "Q-Links";
local screenModeX, screenModeY = 500, 668;
local drawnTicks, tapEvery, liftAfter, tapsMax = 4, 12, 2, 4;     -- the MPC misses a tap now and then
local windowTicks = 40;                                  -- for the window to come or go
local covered;                                           -- another window came over ours: what is under ours then, or nil
local lifts;                                             -- where F2-F5 have a finger on a mode: { x, y, ticks }, or nil
local switch;                                            -- { ready, after, under, step, ticks }: "opens", "taps" or "closes", or nil

local function toMode(x, y)
    return function()
        if switch == nil and lifts == nil and not display.finger.isDown then
            display.finger.down(x, y);
            lifts = { x = x, y = y, ticks = liftAfter };
        end
    end;
end
display.modeKeys = { ["SCREEN"] = toMode(screenModeX, screenModeY), ["TRACK"] = toMode(230, 492), ["PROJECT"] = toMode(230, 404), ["PAD SCENE"] = toMode(230, 580) };

function display.isSwitching()
    return switch ~= nil;
end

-- The window that is under ours, or "No Popup".
function display.underSwitch()
    return switch ~= nil and switch.under or "No Popup";
end

-- ready: whether the Q-Link that is needed is there. after: what to do then, or once the MPC does not get there. Not
-- called if somebody opens or closes a window meanwhile. under: the MPC's window that may be open and stays, or nil.
function display.toScreenMode(ready, after, under)
    if switch ~= nil then
        switch.after = after or switch.after;
    elseif mpc.engineMode.CurrentPopup.value ~= (under or "No Popup") then
        kompleteKontrolS61Controls.ShowMessage("First close the MPC's window");
    else
        switch = { ready = ready, after = after, under = under or "No Popup", step = "opens", ticks = 0 };
        mpc.engineMode.RequestModeChange(modesWindow);
    end
end

local function goToStep(step)
    switch.step, switch.ticks = step, 0;
end

function display.followSwitch()
    local popup, now = mpc.engineMode.CurrentPopup.value, switch;
    if lifts ~= nil then
        lifts.ticks = lifts.ticks - 1;
        if lifts.ticks <= 0 or popup ~= modesWindow then
            display.finger.up(lifts.x, lifts.y);
            lifts = nil;
        end
    end
    if covered ~= nil and (popup == modesWindow or popup == covered or popup == "No Popup") then
        covered = nil;
        if popup == modesWindow then
            mpc.ui.popups.CloseCurrentPopup();
        end
    end
    if now == nil then
        return;
    end
    now.ticks = now.ticks + 1;
    if now.lifts and (now.ticks > liftAfter or popup ~= modesWindow) then
        display.finger.up(screenModeX, screenModeY);
        now.lifts = false;
    end
    if popup ~= modesWindow and popup ~= now.under or now.step == "taps" and popup ~= modesWindow or now.ticks > windowTicks then
        switch = nil;                                    -- someone else opened a window or closed this one
        covered = popup ~= modesWindow and popup ~= now.under and popup ~= "No Popup" and now.under or nil;
        if popup == modesWindow then
            mpc.ui.popups.CloseCurrentPopup();
        elseif covered == nil then
            kompleteKontrolS61Controls.ShowMessage("Set the MPC's Q-Links to Screen");
        end
    elseif now.step == "opens" then
        now.drawn = popup == modesWindow and (now.drawn or 0) + 1 or 0;
        if now.drawn >= drawnTicks then
            now.taps = 0;
            goToStep("taps");
            now.ticks = tapEvery;
        end
    elseif now.step == "taps" then
        now.good = now.ready();
        if now.good and not now.lifts or now.ticks >= tapEvery and now.taps >= tapsMax then
            mpc.ui.popups.CloseCurrentPopup();
            goToStep("closes");
        elseif now.ticks >= tapEvery then
            now.taps, now.lifts, now.ticks = now.taps + 1, true, 0;
            display.finger.down(screenModeX, screenModeY);
        end
    elseif popup == now.under then
        switch = nil;
        kompleteKontrolS61Controls.ShowMessage(now.good and "The Q-Links are on Screen now" or "Set the MPC's Q-Links to Screen");
        if now.after ~= nil then
            now.after();
        end
    end
end

function display.resetSwitch()
    if switch ~= nil and switch.lifts then
        display.finger.up(screenModeX, screenModeY);
    elseif lifts ~= nil then
        display.finger.up(lifts.x, lifts.y);
    end
    switch, covered, lifts = nil, nil, nil;
end

function display.wake()
    lastTouch = kompleteKontrolS61Controls.timer.Now();
    idle = false;
end

local function updateKnobs(currentPage)
    local isPanel = currentPage == "settings" or currentPage == "sound";
    for knob = 0, 7 do
        local name, value, bar, from = panel.knob(knob);
        if string.find(name, "^STEP %d") then
            bar = (tonumber(string.match(value, "^(%d+)%%")) or 0) / 100;
        end
        name = isPanel and panel.nameOf(name) or name;
        setText(slots.knobName + knob, (string.match(name, "^[^\n]*")));
        setText(slots.knobValue + knob, value);
        if type(bar) == "number" then
            shownQLinks[knob] = nil;
            barKnobs[knob] = nil;
            setText(slots.knobBar + knob, (from == "center" and "b" or "") .. math.floor(bar * 1000 + 0.5));
        elseif bar == nil or name == "" then
            shownQLinks[knob] = nil;
            barKnobs[knob] = nil;
            setText(slots.knobBar + knob, "");
        elseif shownQLinks[knob] ~= name .. value then
            shownQLinks[knob] = name .. value;
            barKnobs[knob] = bar;
        end
        if currentPage == "qlinks" or isPanel or currentPage == "plugin" then
            if isPanel then
                name, value = panel.knob(knob, true);
            else
                name, value = kompleteKontrolS61.GetKnob(knob, true);
            end
            setText(slots.otherName + knob, isPanel and panel.nameOf(name) or name);
            setText(slots.otherValue + knob, value);
        end
    end
    setText(slots.focus, strip ~= nil and strip.job == "fader" and lastKnob or focus or "");
    setText(slots.knobPage, isPanel and panel.bank() + 1 or currentPage == "plugin" and mirror.half() or
        currentPage == "qlinks" and kompleteKontrolS61.GetPage() - 2 or 1);
end

-- Returns the 8 tracks shown.
local function updateTracks()
    local strips = {};
    local tracks = mpc.tracks.normalTracks;
    local currentIndex = mpc.tracks.currentTrack.Index.value;
    local soloed = false;
    for index = 0, tracks.Count.value - 1 do
        soloed = soloed or tracks[index].Solo.value;
    end
    setText(slots.firstTrack, kompleteKontrolS61.MastersShown() and 0 or firstTrack() + 1);
    for i = 0, tracksPerGroup - 1 do
        local track, index, isMaster = kompleteKontrolS61.GetStrip(i);
        strips[i] = track;
        if track ~= nil then
            setText(slots.trackName + i, track.Name.value == "" and " " or track.Name.value);
            setText(slots.trackColor + i, hexColor(track.Colour.value));
            setText(slots.trackFlags + i, (isMaster and kompleteKontrolS61.MasterTag(index) or "") ..
                (index == currentIndex and "c" or "") .. (track.Mute.value and "m" or "") ..
                (isMaster and "" or track.Solo.value and "s" or soloed and "q" or "") .. (track.RecArm.value and "a" or ""));
            setText(slots.trackLevel + i, math.floor(track.Volume.value * 1000 + 0.5));
            setText(slots.trackVolume + i, kompleteKontrolS61.VolumeText(track));
            setText(slots.trackPan + i, kompleteKontrolS61.PanText(track));
            setText(slots.monitor + i, kompleteKontrolS61Controls.MonitorText(track));
        else
            setText(slots.trackName + i, "");
        end
    end
    return strips;
end

-- What only the Mixer page shows.
local function updateMixer(strips)
    setText(slots.knobRow, kompleteKontrolS61.GetRow());
    for i = 0, tracksPerGroup - 1 do
        local track = strips[i];
        for send = 0, 3 do
            setText(slots.send + send * tracksPerGroup + i, track ~= nil and kompleteKontrolS61.SendText(track, send) or "");
        end
    end
end

-- The preset so many places after the current one. Past the last preset the MPC repeats its name.
function presetList.name(step)
    local name = presetsFor ~= nil and presetList.names[presetList.at + step] or "";
    if step == 0 and name == "" and presetsFor ~= nil then
        return mpc.tracks.currentTrack.PluginPresetName.value;     -- it came from a file, not from the plugin's list
    end
    return step > 0 and name == presetList.names[presetList.at + step - 1] and "" or name;
end

local function updatePresets()
    for _ = 1, #presetSteps do
        if not readPresetName(true) then
            break;
        end
    end
    for row, step in ipairs({ -2, -1, 0, 1, 2 }) do
        setText(slots.presetList + row - 1, presetList.name(step));
    end
end

local function updateClips()
    clips.keepRow();
    setText(slots.firstRow, rowsBefore);
    setText(slots.row, clipRow);
    for row = 0, clipRows - 1 do
        for column = 0, clipColumns - 1 do
            setText(slots.clip + row * clipColumns + column, clips.cell(column, row));
        end
    end
    setText(slots.target, clips.targetText());
end

local function updateSteps()
    for step = 0, 15 do
        setText(slots.step + step, stepText(step));
    end
    setText(slots.stepNow, playheadStep() or "");
    setText(slots.stepPage, kompleteKontrolS61.GetStepPage() + 1);
    local current = mpc.tracks.currentTrack;
    local pad = current.Type.value == "Drum" and current.currentInstrument.Index.value or -1;
    setText(slots.pad, pad >= 0 and string.format("%s%02d", string.char(65 + pad // 16 % 8), pad % 16 + 1) or "");
    local parameter = string.match(mpc.controlSurface.qlinks[0].TargetName.value, "\n(.+)$") or "";
    setText(slots.parameter, string.sub(parameter, 1, 1) .. string.lower(string.sub(parameter, 2)));
end

-- What F1-F8 do in the popup that is open. Read when it opens, and now and then after that: the
-- next message can have the same name.
readPopup = function(popup)
    popupButtons, popupPresses = {}, {};
    if popup == "No Popup" then
        return;
    elseif popup == addTrackWindow then
        for i, trackType in ipairs(trackTypes) do
            popupButtons[i] = string.upper(trackType);
            popupPresses[i] = function()
                if addTrackWait > 0 or effects.loading then
                    return;
                end
                addingTrack = false;
                -- The MPC selects the new track. When there is no room it says so and raises an error.
                if pcall(mpc.tracks.CreateTrack, trackType) then
                    show(mpc.tracks.currentTrack.Name.value, trackType == "Drum" and "added. Browser: kits" or "added");
                    if knobPages[(kompleteKontrolS61.GetPage())] == "qlinks" then
                        kompleteKontrolS61.GoToPage(1);
                    end
                    instruments.opensIn = (trackType == "Plugin" or trackType == "Keygroup") and instruments.opensAfter or nil;
                end
            end;
        end
        popupButtons[addTrackCloseKey] = "CLOSE";
        popupPresses[addTrackCloseKey] = function() addingTrack = false; end;
        return;
    end
    local buttons = mpc.ui.popups.GetButtons();
    if #buttons > 0 then
        for i = 1, math.min(8, #buttons) do
            local name = buttons[i];
            popupButtons[i] = string.upper(name);
            popupPresses[i] = function() mpc.ui.popups.PushButton(name); end;
        end
        return;
    end
    -- The only one of these before there is a track: what to take over from a project of MPC 2.
    local isImport = popup == "MPC Dialogue" and (tools.opening() ~= nil or mpc.tracks.normalTracks.Count.value == 0);
    local keys = isImport and popupKeys["MPC 2 Import"] or popupKeys[popup];
    if keys == nil then
        popupButtons[closeKey] = "CLOSE";
        popupPresses[closeKey] = function() mpc.ui.popups.CloseCurrentPopup(); end;
        return;
    end
    for i = 1, 8 do
        local caption = keys[i];
        if caption ~= nil then
            local sure = display.sure ~= nil and display.sure.popup == popup and display.sure.key == i;
            popupButtons[i] = sure and "SURE?" or caption;
            popupPresses[i] = popup == "Q-Links" and display.modeKeys[caption] or i > 6 and function() mpc.ui.popups.CloseCurrentPopup(); end or function()
                if display.asksFirst[caption] and not sure then
                    display.sure = { popup = popup, key = i, ticks = display.sureTicks };
                else
                    display.sure = nil;
                    if popup == "Sample Record Finish" then
                        mirror.screen.tapKey(i);         -- fKey4 would press PAD HOLD of the Sampler, too
                    else
                        mpc.controlSurface["fKey" .. i].Press();
                    end
                end
                readPopup(popup);
            end;
        end
    end
end;

local function updatePopup(popup)
    if display.sure ~= nil then
        display.sure.ticks = display.sure.ticks - 1;
        if display.sure.ticks <= 0 or display.sure.popup ~= popup then
            display.sure = nil;
            readPopup(popup);
        end
    end
    setText(slots.popup, popupTitles[popup] or string.upper(popup));
    for i = 1, 8 do
        setText(slots.button + i - 1, popupButtons[i] or "");
    end
    setText(slots.correct, popup == "TC" and (mpc.sequencer.quantiser.Enabled.value and "1" or "0") or "");
    setText(slots.strength, math.floor((slow.strength or 100) + 0.5));
end

-- Follow the MPC's screens: Clip Launch, the Step Sequencer and the Track Mixer change what the
-- knobs do.
function display.followMode()
    local mode = mpc.engineMode.CurrentMode.value;
    if mode ~= lastMode then
        local ours = mode == clips.placing;              -- only for the Q-Links
        clips.followMode(mode);
        if mode == "Arrange" and not ours and not clips.shown and not panel.isOpen() then
            kompleteKontrolS61.ShowArrange(true);
        end
        sequences.followMode(mode);
        shownBar = nil;
        stepChecked = nil;
        lastMode = mode;
        addingTrack = false;
        modeOpened = mode == modeOpened and mode or nil;
    end
    mirror.screen.follow(mode);
    clips.followPage(mode);
    if mode == "Arrange" and not clips.shown then        -- they share the MPC's window on the clips
        arrange.follow(arrange.lastMode ~= mode);
    end
    arrange.lastMode = mode;
    if effects.mpcPopup() ~= "No Popup" then
        addingTrack = false;
    end
    local popup = currentPopup();
    if popup ~= popupFor then
        popupFor = popup;
        display.sure = nil;
        readPopup(popup);
    end
end

-- The buttons that lead on from this page, or why there are none. See S_WAYS in helper/screens.h.
local ways = {
    Drum = { "BROWSER|Kits", "PLUG-IN|Pads" }, Keygroup = { "BROWSER|Keygroups", "PLUG-IN|Sound" },
    Plugin = { "BROWSER|Presets", "PLUG-IN|Settings" }, MIDI = { "|No sound", "|on the MPC" }, CV = { "|No sound", "|on the MPC" },
    Send = { "PLUG-IN|Effects" }, Submix = { "PLUG-IN|Effects" }, Output = { "PLUG-IN|Effects" },
    qlinks = { "SHIFT + PLUG-IN|Q-Link mode" }, none = {}, alone = { "|No presets" },
};
local function updateWays(currentPage)
    local trackType, now = mpc.tracks.currentTrack.Type.value, ways.none;
    if currentPage == "qlinks" then
        now = ways.qlinks;
    elseif currentPage == "track" then
        now = not effects.connected and ways.alone or ways[trackType] or ways.none;
    elseif currentPage == "effects" and effects.connected and effects.possible() then
        local which, isUsed = effects.marked();
        now = { "PLUG-IN|" .. (isUsed == false and "Nothing yet" or "Settings of effect " .. which + 1) };
    end
    local isKnobPage = currentPage == "track" or currentPage == "effects" or currentPage == "qlinks";
    setText(slots.strip, isKnobPage and kompleteKontrolS61.GetPage() .. knobPages.names or "");
    setText(slots.ways, now[1] or "");
    setText(slots.ways + 1, now[2] or "");
end

-- What the MPC is doing. See S_STATUS in helper/screens.h.
local function statusText(currentPage)
    local recording, overdubbing = slow.recording or 0, slow.overdubbing or 0;
    local take = overdubbing == 2 and "O" or recording == 2 and "R" or overdubbing == 1 and "o" or recording == 1 and "r" or "-";
    local mode = mpc.engineMode.CurrentMode.value;
    local onPage = mode == "Main Mode" or clips.placed or currentPage == "clips" or currentPage == "steps" or currentPage == "arrange" or
        currentPage == sequences.open and sequences.isThere();
    local tellsItself = currentPage == "clips" or currentPage == "sequences" or currentPage == "song";
    return take .. (mpc.project.GlobalAutomationFilterType.value == "Write" and "w" or "-") ..
        (mpc.sequencer.quantiser.Enabled.value and "-" or "t") .. (clips.takesTake() and not tellsItself and "c" or "-") .. (onPage and "" or modeTitles[mode] or string.upper(mode));
end

-- What Shift does, as far as we know: 4 columns of 9 for the screens, in the order of the panel.
-- What a button opens, alone and with Shift: "|Arrange|Clip Launch".
local function bothOf(button)
    return "|" .. setup.nameOf(setup.screenOf(button, false)):gsub("^Grid View$", "Notes") .. "|" .. setup.titleOf(button):gsub("^Grid View$", "Notes");
end
local function updateLegend(view)
    for i = 0, 7 do
        local track, index, isMaster = kompleteKontrolS61.GetStrip(i);
        local job = view == "clips" and "ARRANGE" or shiftCaptions[options.shiftKeys];
        local caption = "";
        if view == "steps" then
            caption = "STEP " .. kompleteKontrolS61.GetStepPage() * 8 + i + 1;
        elseif isMaster then
            caption = setup.forMasters(options.shiftKeys) and job or "";
        elseif track ~= nil and arrange.isAway(index) then
            caption = "ARRANGE " .. index + 1;
        elseif track ~= nil and (view == "clips" or options.shiftKeys ~= setup.shiftMonitor or setup.hasMonitor(track)) then
            caption = job .. " " .. index + 1;
        end
        setText(slots.button + i, caption);
    end
    local columns = {
        { "SCALE|Grid View", "ARP|Arpeggiator", "UNDO|Redo", "QUANTIZE|TC on or off", "AUTO|Automation off", "METRO|Count-in",
            "PLAY|From the start", "REC|" .. (options.rec == setup.recOverdubs and "Record" or "Overdub"), "STOP|Go to the start" },
        { "M|Unmute all tracks", "S|Unsolo all tracks", "PRESET|Steps of 10", view ~= nil and view == sequences.open and "PAGE|Other 8 sequences" or "PAGE|Steps of 8 tracks",
            "SCENE" .. bothOf(modeButtons[26]), "PATTERN" .. bothOf(modeButtons[27]), "TRACK|Main|Track View",
            "KEY MODE|Key lights|Add a track" },
        { "BROWSER|Save the project", "CLEAR|" .. (view == "clips" and "Clip tools" or view == "sequences" and "Sequence tools" or view == "song" and "Song tools" or
            view == nil and knobPages[(kompleteKontrolS61.GetPage())] == "arrange" and "Arrange tools" or "Project tools"), "PLUG-IN|Q-Links",
            "MIXER|" .. (mixer.isOpen() and mixer.wayText() or setup.titleOf(modeButtons[32])),
            "INSTANCE" .. bothOf(modeButtons[36]), "MIDI" .. bothOf(modeButtons[37]), "SETUP|MPC Menu" },
        { "KNOBS|Small steps", "STRIP|Song position", "FIXED VEL|Half Level",
            encoder.home() ~= nil and "ENCODER|MPC data wheel" or "", view == "clips" and "PUSH|Stop all clips" or
            knobPages[(kompleteKontrolS61.GetPage())] == "arrange" and "LOOP|Set the loop" or "", "UNDO|Hold, turn: history", "TRACK|Hold: all tracks", "QUANTIZE|Hold, turn: swing",
            "GRAY|Without Shift" },
    };
    for column = 1, 4 do
        for row = 1, 9 do
            setText(slots.legend + (column - 1) * 9 + row - 1, columns[column][row] or "");
        end
    end
end

-- While the MPC saves, loads or exports. Its app froze in an export while we read its values, so this reads none.
function display.updateProgress()
    tools.progress = tools.progress + 1;
    if tools.opening() ~= nil then
        tools.updateOpening();
    elseif tools.progress > 10 then                       -- a short one shows the page from before
        setText(slots.page, "popup");
        setText(slots.popup, "PROGRESS");
        for i = 0, 7 do
            setText(slots.button + i, "");
        end
    end
    setText(slots.message, message.ticks > 0 and message.text or "");
    display.sendTexts(messagesPerTick);
end

-- Before there is any track: the list of projects, the one that is being opened, or what the MPC asks about it.
function display.updateStart()
    local popup = currentPopup();
    if popup ~= popupFor then
        popupFor = popup;
        readPopup(popup);
    end
    if tools.isAsked() then
        encoder.updateTexts();
        setText(slots.page, "popup");
        setText(slots.window, popup);
        setText(slots.message, message.ticks > 0 and message.text or "");
        setText(slots.name, tools.opening() or "Project");
        updatePopup(popup);
        display.sendTexts(messagesPerTick);
        return;
    elseif not tools.open then
        tools.updateOpening();
        display.sendTexts(messagesPerTick);
        return;
    end
    setText(slots.page, "tools");
    setText(slots.status, "----");
    setText(slots.message, message.ticks > 0 and message.text or "");
    setText(slots.color, "");
    encoder.updateTexts();
    tools.update();
    display.sendTexts(messagesPerTick);
end

function display.update()
    local current = mpc.tracks.currentTrack;
    local _, currentIndex = currentNormalTrack();
    local popup = currentPopup();
    local plugin = current.Type.value == "Plugin" and current.PluginPresetName.value ~= "";
    local presets = plugin and current.Index.value .. " " .. current.PluginPresetIndex.value .. current.PluginPresetName.value or nil;
    if presets ~= presetsFor then
        if presetsFor == nil or presets == nil or presetList.track ~= current.Index.value then
            presetList.names = {};
        end
        presetsFor, presetList.sure = presets, {};
        presetList.track, presetList.at = current.Index.value, plugin and current.PluginPresetIndex.value or 0;
    end

    local view = buttonView();
    local currentPage = isIdle() and "idle" or view == "settings" and panel.page() or view or knobPages[(kompleteKontrolS61.GetPage())];
    if legendWait ~= nil and currentPage ~= "idle" and view ~= "popup" and view ~= "settings" and view ~= "setup" and view ~= "screen" and not isList[view] then
        updateLegend(view);                              -- before it is shown, so that it is there at once
        currentPage = legendWait == 0 and "legend" or currentPage;
    end
    currentPage = currentPage == "screen" and "plugin" or currentPage;             -- the same page for the helper
    setText(slots.pages, currentPage == "plugin" and view == "screen" and mirror.screen.numbers[mpc.engineMode.CurrentMode.value] or "");
    setText(slots.page, currentPage);
    display.follow(currentPage);
    setText(slots.status, statusText(currentPage));
    setText(slots.message, message.ticks > 0 and message.text or "");
    updateWays(currentPage);
    -- The helper copies the MPC's window off its screen, except those with a page of their own here.
    setText(slots.window, currentPage == "sound" and panel.sound.window() or currentPage == "plugin" and mirror.title() or currentPage == "popup" and not ownPages[popup] and popup or "");
    encoder.updateTexts();
    if currentPage == "arrange" then
        arrange.update();
    end
    setText(slots.meters, sequences.source() or currentPage == "arrange" and arrange.readable and "arrange" or meterPages[mpc.engineMode.CurrentMode.value] or "");
    setText(slots.number, currentIndex ~= nil and currentIndex + 1 or "");
    setText(slots.name, current.Name.value);
    setText(slots.color, hexColor(current.Colour.value));
    setText(slots.type, current.Type.value == "Send" and "Return" or current.Type.value);
    setText(slots.preset, plugin and current.PluginPresetName.value or "");
    setText(slots.instrument, instruments.shownName());
    setText(slots.presetNumber, plugin and current.PluginPresetIndex.value + 1 or "");
    setText(slots.position, slow.position or "1 1 " .. display.ticksText(0));
    setText(slots.playing, mpc.sequencer.Playing.value and "1" or "0");
    setText(slots.tempo, string.format("%.2f", (engine.get("tempo", 5))));
    setText(slots.division, slow.division or "");
    setText(slots.swing, kompleteKontrolS61.SwingText(slow.swing or 0));
    setText(slots.progress, slow.progress or 0);
    setText(slots.loop, mpc.sequencer.Loop.value and "1" or "0");
    local strips = updateTracks();
    if currentPage == "notes" then
        currentPage = notes.page();
        setText(slots.page, currentPage);
        notes.update();
        return;
    elseif currentPage == sequences.open then
        sequences.update();
        return;
    elseif currentPage ~= "idle" then
        updateKnobs(currentPage);
    end
    if currentPage == "mixer" then
        updateMixer(strips);
    elseif currentPage == "track" then
        updatePresets();
        grammar.followAudio();
    elseif currentPage == "effects" or currentPage == "fxlist" then
        effects.update();
    elseif currentPage == "clips" then
        updateClips();
    elseif currentPage == "steps" then
        updateSteps();
    elseif currentPage == "popup" then
        updatePopup(popup);
    elseif currentPage == "settings" or currentPage == "matrix" or currentPage == "sound" then
        panel.update();
    elseif currentPage == "plugin" then
        mirror.update();
    elseif currentPage == "types" or currentPage == "remove" or currentPage == "tracks" then
        instruments.update();
    elseif currentPage == "tools" then
        tools.update();
    elseif currentPage == "setup" then
        setup.update();
    end
end

end)();

------------------------------------------ SETUP ----------------------------------------------

-- The Setup page: a tab holds up to 5 options, an option up to 12 choices. In a function of its
-- own, because Lua allows 200 local names in each.
(function()

setup.version = "0.9.3";                                 -- the same as in helper/version.h
setup.note, setup.light = 35, 40;

-- Numbers of choices that the rest of the script asks for.
setup.shiftMonitor = 2;
setup.stripRoll, setup.stripFader = 1, 2;
setup.keysScale, setup.keysNotes, setup.keysOff, setup.keysBlue = 1, 2, 3, 4;
setup.mixerFollows = 1;
setup.recOverdubs = 2;

setup.shiftJobs = { { "RecArm", "Record arm" }, { "Monitor" }, { "Mute" }, { "Solo" } };
-- Whether returns, outputs and submixes have it, too.
function setup.forMasters(job)
    return setup.shiftJobs[job][1] == "RecArm" or setup.shiftJobs[job][1] == "Mute";
end
local speeds = { 0.5, 1, 2 };
local idleMinutes = { 1, 3, 10, math.huge };

-- The screens for Scene, Pattern and Instance: { the MPC's name for scripts, its name on screen }.
-- Saved by number, so the order stays. The first three are what the buttons do at first.
local screens = {
    { "Arrange" }, { "Grid View" }, { "Next Sequence", "Sequences" }, { "MIDI Learn" }, { "Clip Matrix", "Clip Launch" },
    { "Step Sequencer" }, { "List Edit" }, { "Track View" }, { "Track Mute" }, { "Pad Mixer" }, { "Sample Edit" },
    { "Sounds" },
};
-- The ones for the same buttons with Shift.
local moreScreens = {
    { "Arrange" }, { "Grid View" }, { "Song" }, { "List Edit" }, { "Sampler" }, { "Looper" }, { "Track View" },
    { "Track Mute" }, { "Pad Mute" }, { "Sample Edit" }, { "Next Sequence" }, { "XYFX" },
};
-- MIDI has lists of its own, with what it does at first in front. They are saved from midiFrom on: smaller numbers
-- are from a version that had the lists above for it, too, and opened MIDI Learn, and List Edit with Shift.
local midiScreens = {
    { "Sampler" }, { "Sample Edit" }, { "Arrange" }, { "Grid View" }, { "Next Sequence", "Sequences" }, { "MIDI Learn" },
    { "Clip Matrix", "Clip Launch" }, { "Step Sequencer" }, { "List Edit" }, { "Track Mute" }, { "Pad Mixer" }, { "Sounds" },
};
local moreMidiScreens = {
    { "Sample Edit" }, { "Sampler" }, { "Arrange" }, { "Grid View" }, { "Song" }, { "List Edit" }, { "Looper" },
    { "Track View" }, { "Track Mute" }, { "Pad Mute" }, { "Next Sequence" }, { "XYFX" },
};
setup.midiFrom, setup.oldMidi = 12, 4;
setup.before = { midi = screens, shiftMidi = moreScreens };
local function namesOf(list)
    local names = {};
    for i, screen in ipairs(list) do
        names[i] = screen[2] or screen[1];
    end
    return names;
end
local screenNames, moreScreenNames = namesOf(screens), namesOf(moreScreens);
-- Two pairs of screens: with one of them on the button, the same choice for Shift opens the other.
setup.partners = { shiftScene = { "scene", "Arrange", "Clip Matrix" }, shiftPattern = { "pattern", "Grid View", "Step Sequencer" } };
setup.sceneNames, setup.patternNames = namesOf(moreScreens), namesOf(moreScreens);
setup.sceneNames[1], setup.patternNames[2] = "Arrange/Clips", "Grid/Steps";

local levels = { "Low", "Medium", "High" };
local stripJobs = { "Roll", "Fader", "Off" };
local stripHints = { "Roll: Note Repeat, from 1/8 to 1/64.", "Fader: moves the knob touched last." };
local monitorStates = { "Off", "In", "Auto", "Merge" };          -- the MPC numbers them from 0
local automationTypes = { "Read", "Write", "Off" };

local function indexOf(list, value)
    for i, entry in ipairs(list) do
        if entry == value then
            return i;
        end
    end
    return nil;
end

-- An audio track monitors its audio input, but scripts reach only the MIDI monitor, which does nothing
-- there (3.11).
function setup.hasMonitor(track)
    return track.Type.value ~= "Audio" and not masterTypes[track.Type.value];
end

local function setMonitor(name, state)
    mpc.tracks.SetTrackMonitorState(name, state - 1);
    setup.monitors[name] = state;
end

-- An option with a key is one of `options`. The others belong to the current track: get returns the
-- number of the choice and set takes one.
setup.tabs = {
    { title = "Track",
        { name = "Monitor", choices = monitorStates,
            hints = { "In: only what you play. Merge: the track, too.", "Auto: what you play while the track is armed." },
            missing = function(track) return not setup.hasMonitor(track); end,
            get = function(track)
                return setup.hasMonitor(track) and mpc.tracks.GetTrackMonitorState(track.Name.value) + 1 or nil;
            end,
            set = function(track, choice) setMonitor(track.Name.value, choice); end },
        { name = "Record arm", choices = { "Off", "On" },
            hints = { "Armed tracks record when the MPC does." },
            get = function(track) return track.RecArm.value and 2 or 1; end,
            set = function(track, choice) track.RecArm.value = choice == 2; end },
        { name = "Automation", choices = automationTypes,
            hints = { "Read plays the track's automation back.", "Write records it." },
            get = function(track)
                return indexOf(automationTypes, mpc.tracks.GetAutomationFilterType(track.Name.value));
            end,
            set = function(track, choice)
                mpc.tracks.SetAutomationFilterType(track.Name.value, automationTypes[choice]);
            end },
        { name = "Record to", choices = { "Arrangement", "Clip" },
            hints = { "Arrangement: Rec records into the song.", "Clip: into the row outlined on the clip page." },
            get = function() return mpc.clipMatrix.GetSelectedClipRow() > 0 and 2 or 1; end,
            set = function(_, choice) clips.recordTo(choice == 2); end },
    },
    { title = "Buttons",
        { name = "Rec", key = "rec", choices = { "Record", "Overdub" },
            hints = { "Record replaces what is there, Overdub", "adds to it. Shift + Rec is the other one." } },
        { name = "Scene", key = "scene", choices = screenNames },
        { name = "Pattern", key = "pattern", choices = screenNames, start = 2 },
        { name = "Instance", key = "instance", choices = screenNames, start = 3 },
        { name = "MIDI", key = "midi", choices = namesOf(midiScreens), screens = midiScreens },
    },
    { title = "Buttons with Shift",
        { name = "Shift + F1-F8", key = "shiftKeys", choices = { "Record arm", "Monitor", "Mute", "Solo" },
            hints = { "What Shift + F1-F8 does to a track.", "Monitor: Off, In, Auto, Merge." } },
        { name = "Shift + Scene", key = "shiftScene", choices = setup.sceneNames, screens = moreScreens },
        { name = "Shift + Pattern", key = "shiftPattern", choices = setup.patternNames, screens = moreScreens, start = 2 },
        { name = "Shift + Instance", key = "shiftInstance", choices = moreScreenNames, screens = moreScreens, start = 3 },
        { name = "Shift + MIDI", key = "shiftMidi", choices = namesOf(moreMidiScreens), screens = moreMidiScreens },
    },
    { title = "Knobs",
        { name = "Speed", key = "speed", choices = { "Slow", "Normal", "Fast" }, start = 2,
            hints = { "How far a turn moves a value.", "Shift + turn still makes small steps." } },
        { name = "First page", key = "firstPage", choices = { "Track", "Effects", "Q-Links 1-8", "Q-Links 9-16" },
            hints = { "The page that is there after a restart." } },
    },
    { title = "Touch strip",
        { name = "Drum tracks", key = "drumStrip", choices = stripJobs, hints = stripHints },
        { name = "Other tracks", key = "otherStrip", choices = stripJobs, hints = stripHints, start = 2 },
    },
    { title = "Lights",
        { name = "Keys show", key = "keys", choices = { "Scale", "Notes only", "Off", "Blue" },     -- saved by number: new ones go last
            hints = { "The scale, green notes that sound, drum pads.", "Blue: your notes violet, the track's green." } },
        { name = "Key brightness", key = "keyLevel", choices = levels,
            hints = { "For the scale, the colors of pads, and blue." } },
        { name = "Button brightness", key = "buttonLevel", choices = { "Low", "Medium" },
            hints = { "For buttons that are not switched on." } },
    },
    { title = "Screens",
        { name = "Idle screen after", key = "idle", choices = { "1 min", "3 min", "10 min", "Never" }, start = 2,
            hints = { "Shows a large tempo and position when", "nobody has touched the keyboard for this long." } },
        { name = "In the Track Mixer", key = "mixerPage", choices = { "Mixer page", "Knob page" },
            hints = { "What the screens and knobs show while the", "MPC shows its Track Mixer." } },
        { name = "The MPC, for clips", key = "clipScreen", choices = { "Track Mixer", "Clip Launch" },
            hints = { "Track Mixer: the clip page and the Track", "page have level meters." } },
        { name = "Projects at start", key = "startList", choices = { "On", "Off" },
            hints = { "Lists your projects while the MPC asks for", "one after it was switched on." } },
    },
};

-- The order in which the helper keeps them. New ones go at the end.
local saved = {
    "shiftKeys", "scene", "pattern", "instance", "midi", "speed", "firstPage", "drumStrip", "otherStrip", "keys",
    "keyLevel", "buttonLevel", "idle", "mixerPage", "keysBefore", "rec", "shiftScene", "shiftPattern", "shiftInstance",
    "shiftMidi",
};
local byKey = {};
for _, tab in ipairs(setup.tabs) do
    for _, option in ipairs(tab) do
        if option.key ~= nil then
            byKey[option.key] = option;
        end
    end
end

-- The helper has room for 20, so clipScreen shares the place of mixerPage: 0 or 1, and 2 more for its second choice.
clips.mixerPages = 2;
setup.pagesFrom = 5;                                     -- firstPage is saved from here on: 0-4 were the pages of an older version,
setup.oldPages = { [0] = 0, 3, 0, 0, 1 };                -- Q-Links 1 (where all began), Q-Links 2, Track, Perform and Effects
setup.startPlaces = 2 * clips.mixerPages;                -- and startList does the same: 4 more for its second choice

byKey.keysBefore = { choices = { "Scale + notes", "Notes only" } };    -- what the keys showed before Off

local saveTicks = 20;                                    -- the options are sent again, in case one message is lost
local savesLeft, ticksToSave = 0, 0;
local changed = {};                                      -- options changed here that are not saved yet
local loaded = false;                                    -- before that, saving would replace them with defaults
local received, requests = 0, 0;
local monitorTurn = 0;
local monitorsFrom = nil;                                -- the first track of those that setup.monitors has
local shown, shownFor, showTurn = {}, nil, 0;            -- option of the current track -> its choice

function setup.reset()
    setup.open = false;
    setup.tab = 1;
    setup.rows = {};                                     -- tab -> the option marked
    setup.pick = nil;                                    -- the choice marked while choosing
    setup.pickFor = nil;                                 -- the current track then
    setup.monitors = {};                                 -- track name -> number of its Monitor state
    savesLeft = 0;
    changed = {};
    loaded = false;
    received, requests = 0, 0;
    shown, shownFor = {}, nil;
    for key, option in pairs(byKey) do
        options[key] = option.start or 1;
    end
end
setup.reset();

-- The screen that a mode button opens, with or without Shift.
function setup.screenOf(button, shift)
    local key = button[shift and 3 or 2];
    if key == nil then
        return shift and "Pad Mixer" or "Track Mixer";
    end
    local screen = (byKey[key].screens or screens)[options[key]][1];
    local pair = setup.partners[key];
    if pair ~= nil and screen == pair[2] and screens[options[pair[1]]][1] == screen then
        return pair[3];
    end
    return screen;
end

-- What a screen is called on the MPC, and the one that a mode button opens with Shift.
function setup.nameOf(mode)
    return mode == "Clip Matrix" and "Clip Launch" or mode == "Next Sequence" and "Sequences" or mode;
end
function setup.titleOf(button)
    return setup.nameOf(setup.screenOf(button, true));
end

function setup.speed()
    return speeds[options.speed];
end

function setup.idleMs()
    return idleMinutes[options.idle] * 60000;
end

-- Make a new value of an option count at once. Most are read whenever they are needed.
local function apply(key)
    if key == "speed" and kompleteKontrolS61 ~= nil then
        kompleteKontrolS61.SetSpeed(setup.speed());
    elseif key == "keys" or key == "keyLevel" then
        keyLights.sendAgain();
    elseif key == "mixerPage" then
        lastMode = nil;
    elseif key == "clipScreen" and kompleteKontrolS61 ~= nil then
        clips.follow();
    end
end

local function save()
    local bytes = {};
    for i, key in ipairs(saved) do
        bytes[i] = 32 + options[key] - 1 + (key == "firstPage" and setup.pagesFrom or setup.before[key] ~= nil and setup.midiFrom or key == "mixerPage" and clips.mixerPages * (options.clipScreen - 1) + setup.startPlaces * (options.startList - 1) or 0);
    end
    kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. "\6" .. string.char(table.unpack(bytes)), helperPortIndex);
end

function setup.saveAgain()
    if savesLeft > 0 and loaded then
        ticksToSave = ticksToSave - 1;
        if ticksToSave <= 0 then
            savesLeft = savesLeft - 1;
            ticksToSave = saveTicks;
            save();
            if savesLeft == 0 then
                changed = {};
            end
        end
    end
end

function setup.set(key, choice)
    if key == "keys" and options.keys ~= setup.keysOff then
        options.keysBefore = options.keys;
        changed.keysBefore = true;
    end
    options[key] = choice;
    changed[key] = true;
    apply(key);
    savesLeft, ticksToSave = 3, 0;
end

-- An option from the helper, sent when this script asks for the controls. number: its place in `saved`.
function setup.load(number, value)
    local key = saved[number];
    received = received + 1;
    if key == nil then
        return;
    end
    if key == "buttonLevel" then
        value = math.min(value, #byKey[key].choices - 1);        -- there was a third level once
    end
    if key == "firstPage" then
        value = setup.oldPages[value] or value - setup.pagesFrom;
    end
    if setup.before[key] ~= nil then
        local screen = value ~= setup.oldMidi - 1 and setup.before[key][value + 1] or nil;
        value = value - setup.midiFrom;
        for i, new in ipairs(byKey[key].screens) do
            value = screen ~= nil and new[1] == screen[1] and i - 1 or value;
        end
        value = math.max(0, value);
    end
    if key == "mixerPage" and value < 2 * setup.startPlaces then
        options.startList = changed.startList and options.startList or value // setup.startPlaces + 1;
        value = value % setup.startPlaces;
        options.clipScreen = changed.clipScreen and options.clipScreen or value // clips.mixerPages + 1;
        value = value % clips.mixerPages;
    end
    if byKey[key].choices[value + 1] ~= nil and not changed[key] then
        options[key] = value + 1;
        apply(key);
    end
    if key == "firstPage" and kompleteKontrolS61 ~= nil then
        kompleteKontrolS61.SetFirstPage(options.firstPage);
    end
end

function setup.isLoaded()
    return loaded;
end

-- The helper has sent all options. If one was lost, ask again.
function setup.allSent(count)
    if received == count then
        loaded = true;
        requests = 0;
    elseif requests < 3 then
        requests = requests + 1;
        kompleteKontrolS61Controls.TakeControls(true);
    end
    received = 0;
end

-- Read Monitor of one track shown on the Mixer or Track page or moved in Clip Launch, a different one
-- each time.
-- onlyNew: of one that was not read yet; returns false if there is none.
function setup.readMonitor(onlyNew)
    local page = buttonView() == nil and knobPages[(kompleteKontrolS61.GetPage())] or "";
    local shown = page == "mixer" or page == "track" or kompleteKontrolS61.MovesMonitorOfClips();
    if not shown or kompleteKontrolS61.MastersShown() then
        setup.monitors = {};                             -- the MPC can change them until they are shown again
        return false;
    end
    local first = firstTrack();
    if first ~= monitorsFrom then
        setup.monitors, monitorsFrom = {}, first;
    end
    local count = math.min(tracksPerGroup, mpc.tracks.normalTracks.Count.value - first);
    for _ = 1, count do
        monitorTurn = (monitorTurn + 1) % count;
        local track = mpc.tracks.normalTracks[first + monitorTurn];
        local name = track.Name.value;
        if (page ~= "track" or first + monitorTurn == mpc.tracks.currentTrack.Index.value) and
            setup.hasMonitor(track) and (not onlyNew or setup.monitors[name] == nil) then
            setup.monitors[name] = mpc.tracks.GetTrackMonitorState(name) + 1;
            return true;
        end
    end
    return false;
end

-- Off, In, Auto, Merge, Off...
function setup.stepMonitor(track)
    if not setup.hasMonitor(track) then
        kompleteKontrolS61Controls.StepMonitor(track, 0);
        return;
    end
    local name = track.Name.value;
    local state = (mpc.tracks.GetTrackMonitorState(name) + 1) % #monitorStates + 1;
    setMonitor(name, state);
    show(name, "Monitor " .. monitorStates[state]);
end

-- Monitor of a track for the screens, or "" if it is not known or cannot be set from here.
function kompleteKontrolS61Controls.MonitorText(track)
    return setup.hasMonitor(track) and string.upper(monitorStates[setup.monitors[track.Name.value]] or "") or "";
end

function kompleteKontrolS61Controls.HasMonitor(track)
    return setup.hasMonitor(track);
end

-- A knob turned: a number of states on, no further than the first or last one.
function kompleteKontrolS61Controls.StepMonitor(track, places)
    local name = track.Name.value;
    if masterTypes[track.Type.value] then
        show(name, "no monitor");
    elseif not setup.hasMonitor(track) then
        show(name, "Monitor is on the Track page");      -- an audio track: see GRAMMAR
    else
        local now = mpc.tracks.GetTrackMonitorState(name) + 1;
        local state = math.max(1, math.min(#monitorStates, now + places));
        if state ~= now then
            setMonitor(name, state);
        end
        setup.monitors[name] = state;                    -- the MPC may have changed it since
        show(name, "Monitor " .. monitorStates[state]);
    end
end

local function markedOption()
    return setup.tabs[setup.tab][setup.rows[setup.tab] or 1];
end

-- The number of an option's choice now, or nil if it needs a normal track and none is selected.
local function choiceOf(option)
    if option.key ~= nil then
        return options[option.key];
    end
    local track = currentNormalTrack();
    return track ~= nil and option.get(track) or nil;
end

-- Tells the current track from another one that takes its place in the list.
local function trackId(track, index)
    return track ~= nil and index .. " " .. track.Name.value or nil;
end

local function limit(value, last)
    return math.max(1, math.min(last, value));
end

function setup.showTab(tab)
    if setup.tabs[tab] ~= nil then
        setup.tab = tab;
        setup.pick = nil;
    end
end

-- The encoder turned.
function setup.turn(count)
    if setup.pick ~= nil then
        setup.pick = limit(setup.pick + count, #markedOption().choices);
    else
        setup.rows[setup.tab] = limit((setup.rows[setup.tab] or 1) + count, #setup.tabs[setup.tab]);
    end
end

-- The encoder pushed: start choosing, or keep the choice that is marked.
function setup.push()
    local option = markedOption();
    local track, index = currentNormalTrack();
    if option.key == nil and track == nil then
        show(option.name, "select a normal track");
    elseif option.missing ~= nil and option.missing(track) then
        show(option.name, "only on the MPC");
    elseif setup.pick == nil then
        setup.pick = limit(choiceOf(option) or 1, #option.choices);
        setup.pickFor = trackId(track, index);
    elseif option.key ~= nil then
        setup.set(option.key, setup.pick);
        setup.pick = nil;
    else
        if trackId(track, index) == setup.pickFor then
            option.set(track, setup.pick);
            shown = {};
        end
        setup.pick = nil;
    end
end

-- The encoder pushed to a side: left cancels a choice.
function setup.step(note)
    if note == cursorUpNote or note == cursorDownNote then
        local step = setup.pick ~= nil and #markedOption().choices > 4 and 3 or 1;     -- choices in rows of 3
        setup.turn(note == cursorUpNote and -step or step);
    elseif setup.pick == nil then
        setup.showTab(setup.tab + (note == cursorLeftNote and -1 or 1));
    elseif note == cursorLeftNote then
        setup.pick = nil;
    end
end

-- The Setup button. With Shift it is the MPC's Menu, for which the MPC must not see Shift: together
-- they open the Browser.
function setup.pressed()
    if held[shiftNote] then
        setup.open = false;
        withoutShift(mpc.controlSurface.menu.Press);
    elseif kompleteKontrolS61 == nil or mpc.tracks.normalTracks.Count.value == 0 then
        show("Setup", "add a track first");              -- the screens stand still
    elseif effects.mpcPopup() ~= "No Popup" then
        show("Setup", "close the MPC's window first");
    else
        setup.open = not setup.open;
        setup.pick = nil;
    end
end

-- choiceOf for the screen, without asking the MPC again each time.
local function shownChoice(option)
    if shown[option] == nil then
        shown[option] = choiceOf(option);
    end
    return shown[option];
end

function setup.update()
    local tab, option = setup.tabs[setup.tab], markedOption();
    local track, index = currentNormalTrack();
    local id = trackId(track, index);
    if option.key == nil and setup.pick ~= nil and id ~= setup.pickFor then
        setup.pick = nil;                                -- another track was selected meanwhile
    end
    if id ~= shownFor then
        shown, shownFor = {}, id;
    end
    showTurn = (showTurn + 1) % 10;
    shown[tab[showTurn + 1] or 0] = nil;                 -- read one again: the MPC may have changed it
    setText(slots.version, setup.version);
    setText(slots.tab, setup.tab - 1);
    if setup.tab == 1 and track ~= nil then
        setText(slots.title, (index + 1) .. "  " .. track.Name.value);
        setText(slots.titleColor, hexColor(track.Colour.value));
    else
        setText(slots.title, setup.tab == 1 and "Select a normal track" or tab.title);
        setText(slots.titleColor, "");
    end
    for i = 1, 5 do
        setText(slots.option + i - 1, tab[i] ~= nil and tab[i].name or "");
        local missing = tab[i] ~= nil and tab[i].missing ~= nil and track ~= nil and tab[i].missing(track);
        setText(slots.optionValue + i - 1, missing and "On the MPC" or
            tab[i] ~= nil and tab[i].choices[shownChoice(tab[i])] or "");
    end
    setText(slots.optionRow, (setup.rows[setup.tab] or 1) - 1);
    for i = 1, 12 do
        setText(slots.choice + i - 1, string.upper(option.choices[i] or ""));
    end
    local now = shownChoice(option);
    setText(slots.choiceNow, now ~= nil and now - 1 or "");
    setText(slots.choicePick, setup.pick ~= nil and setup.pick - 1 or "");
    for i = 1, 2 do
        setText(slots.hint + i - 1, option.hints ~= nil and option.hints[i] or "");
    end
end

end)();

------------------------------------------ EFFECTS --------------------------------------------

-- Page 4 of the knobs. A script cannot see which effects a track has. It can save them to a file, though,
-- and load them from one. The helper reads that file, knows every effect, preset and rack, and writes the
-- file with a change (see helper/effects.h). In a function of its own, because Lua allows 200 local
-- names in each.
(function()

local savedFile, changedFile = "/tmp/s61fx/now.xfx", "/tmp/s61fx/next.xfx";
local effectSlots = 4;
local rowsPerPush = 6;                                   -- the encoder pushed up or down in the list
local withoutEffects = { MIDI = true, CV = true };       -- track types
local noSlot = 9;                                        -- none is marked
local trackTicks = 6;                                    -- a new track's effects are read after this rest
local knobTicks = 8;                                     -- a preset is loaded once its knob has rested this long
local answerTicks = 60;                                  -- a step that takes longer has failed
local maxMisses = 2;                                     -- then wait for a touch: each read shows a window on the MPC
local quietTicks = 10;
local stateTicks = 4;                                    -- how often one of the on and off states is read
local recentMs = 1000;
-- Answers of the helper.
local load, save, closed, changed, failed, opened, unread, shown, group = 1, 2, 3, 4, 5, 6, 7, 16, 32;

local busy, quiet;                                       -- the MPC saves or loads for us, or just did
local track;                                             -- whose effects the page shows
-- What is being done, one at a time, or nil. kind: "read", "knobs" (load the presets that the knobs were
-- turned to) or "choice" (load what was chosen in the list). step: "file" (let the MPC save the effects),
-- "saved", "asked" (the helper is at work), "answered", "load", "loaded". Another track, a window of the MPC or no
-- answer drops all of it.
local job;
local owed;                                              -- ticks to wait for the answer to a job that was dropped, or
                                                         -- nil. Nothing starts before: it would pass for its own
local readIn, knobIn;                                    -- ticks until a read, or until a knob has rested, or nil
local misses;                                            -- reads in a row that failed
local slot;                                              -- 0-3: the one marked
local used;                                              -- 1, 2, 4 and 8 for the slots with an effect, or nil
local on, allOn, stateTurn;                              -- on[0-3]
local placeBefore;                                       -- the MPC's screen and window at the last tick

function effects.reset()
    effects.open = false;                                -- the list is there
    effects.group = nil;                                 -- the type of effects it shows, 0-7
    effects.connected = false;                           -- the helper has the S61's controls
    effects.stale = false;                               -- something may have changed them: read them again
    effects.loading = false;                             -- the MPC loads effects into the current track
    busy, quiet = false, 0;
    owed = job ~= nil and job.step == "asked" and answerTicks or nil;
    track, job, readIn, knobIn, misses = nil, nil, nil, nil, 0;
    slot, used = 0, nil;
    on, allOn, stateTurn = {}, true, 0;
    placeBefore = nil;
end

-- The MPC's window, without the one that it shows for a moment while it saves or loads for us.
function effects.mpcPopup()
    local popup = mpc.engineMode.CurrentPopup.value;
    local passes = popup == "Progress" and quiet > 0 or popup == "Insert Effect Parameter Edit" and panel.isClosing();
    if popup == "Q-Links" and display.isSwitching() then
        return display.underSwitch();
    end
    return passes and "No Popup" or popup;
end

local function tell(command, a, b)
    a, b = math.max(-32, math.min(63, a or 0)), math.max(-32, math.min(63, b or 0));
    kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. "\7" .. command .. string.char(64 + a, 64 + b),
        helperPortIndex);
end

local function hasEffects()
    return not withoutEffects[mpc.tracks.currentTrack.Type.value];
end
effects.possible = hasEffects;

local function isPage()
    local mode = mpc.engineMode.CurrentMode.value;
    return effects.connected and kompleteKontrolS61 ~= nil and knobPages[(kompleteKontrolS61.GetPage())] == "effects" and
        not panel.sound.inserts.isActive() and not clips.shown and mode ~= "Step Sequencer" and mpc.tracks.normalTracks.Count.value > 0;
end

local function isChoosing()
    return job ~= nil and job.kind == "choice";
end

-- The effects that were switched on or off while the MPC loaded: it loads them as they were before.
local function switchAgain()
    for which, state in pairs(job.switches) do
        mpc.tracks.SetInsertEnabled(track, which, state);
    end
end

local function drop()
    if job ~= nil and job.step == "asked" then
        owed = answerTicks;
    elseif job ~= nil and job.step == "loaded" then
        switchAgain();
    end
    job = nil;
end

-- Close the list. The helper takes the choice from it, so that ends too, unless its file is there already.
local function close()
    if isChoosing() and job.step ~= "load" and job.step ~= "loaded" then
        drop();
    end
    if effects.open then
        effects.open = false;
        tell("C");
    end
end

effects.close = close;

local function goTo(step)
    job.step, job.ticks = step, answerTicks;
end

local function start(kind, step)
    job = { kind = kind, switches = {} };
    goTo(step);
end

-- Show nothing until the effects have been read again.
local function forget()
    drop();
    knobIn, used = nil, nil;
    on, allOn, effects.stale = {}, true, false;
    tell("X");
    readIn = trackTicks;
end

-- The MPC did not save, a message was lost, or the helper has gone.
local function fail()
    local kind = job.kind;
    misses = misses + 1;
    close();
    forget();
    if kind ~= "read" then
        show("Effects", "cannot be changed");
    elseif misses == maxMisses then
        show("Effects", "cannot be read");
    end
end

-- The MPC runs our timer while it saves or loads, and nothing else may start then.
local function run(call, ...)
    busy, quiet = true, quietTicks;
    local ok, result = pcall(call, ...);
    busy = false;
    return ok and result ~= false;
end
effects.run = run;
effects.tell = tell;

-- The MPC stands still while it saves or loads, and a take would miss notes.
function effects.isRecording()
    return engine.records(1, 2);
end
function effects.isBusy()
    return busy;
end

local function readState(which)
    if which == effectSlots then
        allOn = mpc.tracks.GetGlobalInsertEnabled(track);
    else
        on[which] = mpc.tracks.GetInsertEnabled(track, which);
    end
end

-- The next step of the job. The current track is the job's, and no window is up.
local function advance()
    local this = job;
    if job.step == "file" and effects.isRecording() then
        if job.kind ~= "read" then
            fail();
            show("Effects", "not while recording");
        end                                              -- else it is read after the take
    elseif job.step == "file" then
        local saved = run(mpc.project.SaveTrackFXRack, track, savedFile);
        if job ~= this then
            return;
        elseif saved then
            goTo("saved");
        else
            fail();
        end
    elseif job.step == "saved" and job.kind == "read" and knobIn ~= nil then
        job, readIn = nil, 1;                            -- a knob was turned meanwhile: its change first
    elseif job.step == "saved" then
        goTo("asked");
        tell(job.kind == "read" and "N" or "G", job.kind == "choice" and 1 or 0);
    elseif job.step == "load" then
        effects.loading = true;
        run(mpc.project.Load, changedFile);              -- it always returns true, so read them again
        effects.loading = false;
        if job == this then
            goTo("loaded");
        end
    elseif job.step == "loaded" then
        switchAgain();
        if isChoosing() then
            close();
        end
        job, readIn = nil, 1;
    end
end

local function countDown(ticks)
    return ticks ~= nil and math.max(0, ticks - 1) or nil;
end

-- Whose effects the page shows, and whether to read them again.
local function follow(name)
    local mode, window = mpc.engineMode.CurrentMode.value, effects.mpcPopup();
    local place = mode .. "/" .. window;
    if placeBefore ~= nil and place ~= placeBefore then
        -- After the MPC's own pages of effects at once, else with the next touch: the MPC shows a window for
        -- a moment each time.
        effects.stale = true;
        if string.find(placeBefore, "[Ff][Xx]") or string.find(placeBefore, "Effect") then
            readIn = readIn or trackTicks;
        end
    end
    placeBefore = place;
    if track ~= nil and track ~= name or (job ~= nil or knobIn ~= nil) and window ~= "No Popup" then
        close();                                         -- the MPC loads into the current track only, and in a
        drop();                                          -- window the effects can become other ones
        track, knobIn = nil, nil;
    end
    if not isPage() or idle then
        close();
        if job == nil and knobIn == nil then             -- a change is still finished
            track, readIn = nil, nil;
        end
    elseif track == nil then
        track, misses = name, 0;
        forget();
    elseif effects.stale and readIn == nil and (kompleteKontrolS61Controls.timer.Now() - lastTouch) & 0xFFFFFFFF < recentMs then
        readIn = trackTicks;
    end
    if not hasEffects() then
        readIn = nil;
    end
    if effects.open and (buttonView() ~= "fxlist" or encoder.lists[mode]) then
        close();                                         -- a window, the Setup page or another screen came up
    end
end

function effects.tick()
    if busy or instruments.loading() or kompleteKontrolS61 == nil or mpc.tracks.normalTracks.Count.value == 0 then
        return;
    end
    local popup = mpc.engineMode.CurrentPopup.value;
    quiet = popup == "Progress" and quiet or math.max(0, quiet - 1);
    follow(mpc.tracks.currentTrack.Name.value);
    readIn, knobIn, owed = countDown(readIn), countDown(knobIn), countDown(owed);
    if owed == 0 then
        owed = nil;
    end
    if job ~= nil then
        job.ticks = job.ticks - 1;
        if job.ticks <= 0 then
            fail();
        end
    end
    if popup ~= "No Popup" or owed ~= nil then
        return;
    elseif job ~= nil then
        advance();
    elseif knobIn == 0 then
        knobIn = nil;
        start("knobs", "file");
    elseif readIn == 0 and knobIn == nil and misses < maxMisses and not effects.isRecording() then
        start("read", "file");
        job.outdated = effects.stale;
        readIn, effects.stale = nil, false;
    elseif track ~= nil and hasEffects() then
        stateTurn = (stateTurn + 1) % ((effectSlots + 1) * stateTicks);
        if stateTurn % stateTicks == 0 then
            readState(stateTurn // stateTicks);
        end
    end
end

-- An answer of the helper.
function effects.answered(answer)
    if answer >= group then
        effects.group = answer - group;
    elseif answer == closed then
        close();
    elseif owed ~= nil then
        owed = nil;                                      -- its job was dropped meanwhile
    elseif job == nil or job.step ~= "asked" then
        return;
    elseif job.kind == "read" then
        if answer >= shown then
            job, used, misses = nil, answer - shown, 0;
            for which = 0, effectSlots do
                readState(which);
            end
        else
            goTo("answered");
            fail();
        end
    elseif answer == opened then
        job = nil;
    elseif answer == load then
        kompleteKontrolS61Controls.ShowMessage("Effects", "loading");
        goTo("load");
    elseif answer == save then
        goTo("file");
    elseif answer == changed or answer == failed then
        goTo("answered");
        close();
        job, readIn = nil, 1;
        if answer == failed then
            show("Effects", "cannot be changed");
        end
    end
end

-- Its track got another name: the effects stay as they were read.
function effects.renamed(was, now)
    if track == was then
        track = now;
    end
end

-- The Mixer page opens the page with the frame on the first slot.
function effects.frameFirst()
    slot = 0;
end

-- The encoder turned: another slot, or another line of the list.
function effects.turn(count)
    if panel.sound.inserts.open then
        panel.sound.inserts.turn(count);
    elseif not effects.open then
        slot = math.max(0, math.min(effectSlots - 1, slot + count));
    elseif not isChoosing() then
        tell("T", count);
    end
end

-- The encoder pushed: open the list, or take the line marked in it.
function effects.push()
    if panel.sound.inserts.open then
        panel.sound.inserts.push();
        return;
    end
    misses = 0;                                          -- if they could not be read, try again
    if not effects.open then
        if used ~= nil then
            effects.open = true;
            tell("O", slot);
        end
    elseif knobIn == nil and owed == nil and (job == nil or job.kind == "read" and job.step ~= "asked") then
        start("choice", "asked");
        tell("P");
    end
end

-- The encoder pushed to a side in the list.
function effects.step(note)
    if panel.sound.inserts.open then
        panel.sound.inserts.step(note == cursorUpNote and -rowsPerPush or note == cursorDownNote and rowsPerPush or 0, note == cursorLeftNote);
    elseif isChoosing() then
        return;
    elseif note == cursorUpNote or note == cursorDownNote then
        tell("T", note == cursorUpNote and -rowsPerPush or rowsPerPush);
    else
        tell(note == cursorLeftNote and "L" or "R");
    end
end

-- F1-F8 in the list.
function effects.showGroup(number)
    if panel.sound.inserts.open then
        panel.sound.inserts.showGroup(number);
    elseif not isChoosing() then
        tell("F", number);
    end
end

-- A knob turned: another preset, or on and off.
function kompleteKontrolS61Controls.TurnEffect(which, isPreset, places)
    misses = 0;
    if effects.open or not hasEffects() or used == nil or track ~= mpc.tracks.currentTrack.Name.value then
        return;
    end
    slot = which;
    if used >> which & 1 == 0 then
        show("Effect " .. which + 1, "none yet");
    elseif not isPreset then
        on[which] = places > 0;
        if job ~= nil and job.kind ~= "read" then
            job.switches[which] = on[which];             -- the MPC loads what it saved before: once more after it
        end
        if not effects.loading then
            mpc.tracks.SetInsertEnabled(track, which, on[which]);
        end
        show("Effect " .. which + 1, on[which] and "on" or "off");
    elseif knobIn == nil and (job == nil and effects.stale or job ~= nil and job.outdated) then
        readIn = job == nil and 1 or readIn;             -- the preset may be another one by now: read it first
    else
        tell("K", which, places);
        knobIn = knobTicks;
    end
end

-- Another track must not be selected then: the MPC loads into the current one.
function kompleteKontrolS61Controls.IsLoadingEffects()
    return effects.loading;
end

-- For the settings of an effect: the one marked and whether it is there (nil: not read yet), another one to mark, and whether the
-- MPC and the helper have nothing to do for this page.
function effects.marked()
    if used == nil then
        return slot, nil;
    end
    return slot, used >> slot & 1 == 1;
end
function effects.mark(which)
    local isUsed = used ~= nil and used >> which & 1 == 1;
    slot = isUsed and which or slot;
    return isUsed;
end
function effects.isIdle()
    return not busy and job == nil and knobIn == nil and owed == nil;
end

function effects.update()
    if panel.sound.inserts.open then
        panel.sound.inserts.update();
        return;
    end
    for which = 0, effectSlots - 1 do
        setText(slots.effectOn + which, on[which] == false and "0" or "1");
    end
    setText(slots.effectSlot, hasEffects() and (encoder.lists[mpc.engineMode.CurrentMode.value] and noSlot or slot) or "");
    setText(slots.effectsOn, allOn and "1" or "0");
end

end)();

---------------------------------------- PLUGIN PAGE ------------------------------------------

-- The page of the current track's instrument, or of an insert effect, copied off the MPC's screen: see
-- helper/window.c. SETTINGS below opens it with Plug-in, and a second press comes here. The encoder is the MPC's
-- data wheel and cursor there, which reach every control that takes the cursor. F8 turns it into a finger for the
-- others. In a function of its own, because Lua allows 200 local names in each.
(function()

mirror.tabKeys = 6;                        -- F1-F6 are the buttons under the MPC's screen
mirror.closeKey, mirror.touchKey = 7, 8;
mirror.firstAnswer = 96;                   -- of the helper's answers, the ones that tell the tabs
mirror.wanted = false;                     -- instead of the settings, see panel.pressed
mirror.touching = false;                   -- the encoder is a finger
mirror.names = {};                         -- knob -> the Q-Link of a knob that moves the finger
local effectWindow = "Insert Effect Parameter Edit";   -- never ask for it by name: that crashes the MPC
local left, top, right, bottom = 8, 118, 1271, 729;    -- of the plugin's page: the finger stays inside
local x, y = 640, 424;
local down = nil;                          -- where the finger is, while it touches the screen
local tabs = 7;                            -- which page is open, as the helper tells it, see window_tabs in helper/window.h
local stepping, pressedTab = nil, nil;     -- a Page button waits for an arrow to bring more tabs
local steppingTicks = 0;
local knobStep, tiltStep = 5, 64;          -- pixels

local function isEffect()
    return effects.mpcPopup() == effectWindow;
end

function mirror.shown()
    return mirror.wanted and panel.isOpen() and panel.isThere();
end

function mirror.open()
    mirror.wanted, mirror.touching = true, false;
    left, top, right, bottom, x, y = 8, 118, 1271, 729, 640, 424;
    message.ticks = 0;
end

-- Which Q-Links the knobs move: 1 = the first 8, 2 = the others.
function mirror.half()
    return (kompleteKontrolS61.settingsPage or 0) + 1;
end

-- The Page buttons walk through all of the plugin: Q-Links 1-8 of a tab, its 9-16 if it has any, then the
-- next tab.
local function tabBeside(direction)
    return tabs >> (direction < 0 and 3 or 4) & 1 == 1;
end

local function pressTab(direction)
    local open = tabs & 7;
    pressedTab = open == 7 and (direction < 0 and 0 or 5) or open + direction;
    mpc.controlSurface["fKey" .. pressedTab + 1].Press();
end

local function hasMoreKnobs()
    for knob = 0, 7 do
        if mirror.half() == 1 and kompleteKontrolS61.GetKnob(knob, true) ~= "" then
            return true;
        end
    end
    return false;
end

function mirror.stepPage(direction)
    local second = mirror.half() == 2;
    if direction > 0 and hasMoreKnobs() or direction < 0 and second then
        kompleteKontrolS61.ShowSettings(second and 0 or 1);
        kompleteKontrolS61Controls.ShowMessage("Q-Links " .. (second and "1-8" or "9-16"));
    elseif tabBeside(direction) then
        if second then
            kompleteKontrolS61.ShowSettings(0);
        end
        stepping, steppingTicks = direction, 20;
        pressTab(direction);
    end
end

-- Page and number of pages for the lights: only whether there are more on each side counts.
function mirror.pages()
    local before = mirror.half() == 2 or tabBeside(-1);
    return before and 2 or 1, (tabBeside(1) or hasMoreKnobs()) and 3 or before and 2 or 1;
end

-- The helper has seen other tabs. After an arrow the open one has moved: now the one beside it is there.
function mirror.answered(value)
    if mirror.screen.isOpen() then
        mirror.screen.answered(value);
        return;
    end
    tabs = value;
    local direction, open = stepping, value & 7;
    stepping = nil;
    if direction ~= nil and open ~= 7 and open ~= pressedTab and tabBeside(direction) and mirror.shown() then
        pressTab(direction);
    end
    updateLights();
end

function mirror.pressKey(key)
    if key <= mirror.tabKeys then
        mpc.controlSurface["fKey" .. key].Press();
    elseif key == mirror.touchKey then
        mirror.touching = not mirror.touching;
        if mirror.touching then
            kompleteKontrolS61Controls.ShowMessage("Knobs 1 and 2 move the finger, a push touches");
        end
    else
        panel.leave(true);
    end
end

function mirror.keyLight(key)
    return colorLight(white, key == mirror.touchKey and mirror.touching);
end

local function moveTo(newX, newY)
    x, y = math.max(left, math.min(newX, right)), math.max(top, math.min(newY, bottom));
    if down ~= nil then
        down.x, down.y = x, y;
        display.finger.drag(x, y);
    end
end

function mirror.turn(knob, count)
    local step = held[shiftNote] and 1 or knobStep;
    moveTo(x + (knob == 0 and count * step or 0), y + (knob == 1 and count * step or 0));
end

function mirror.step(note)
    local step = (note == cursorLeftNote or note == cursorUpNote) and -tiltStep or tiltStep;
    local upOrDown = note == cursorUpNote or note == cursorDownNote;
    moveTo(x + (upOrDown and 0 or step), y + (upOrDown and step or 0));
end

-- The push: a finger touches the MPC's screen, only while that shows the page.
function mirror.touch(on)
    if on and down == nil and (mirror.shown() or mirror.screen.isOpen()) then
        down = { x = x, y = y };
        display.finger.down(x, y);
    elseif not on and down ~= nil then
        display.finger.up(down.x, down.y);
        down = nil;
    end
end

-- Whether a knob (0-7) moves the finger and not its Q-Link.
function mirror.takesKnob(knob)
    return mirror.touching and knob <= 1 and (mirror.shown() or mirror.screen.isOpen());
end

function mirror.update()
    steppingTicks = math.max(0, steppingTicks - 1);
    stepping = steppingTicks > 0 and stepping or nil;
    setText(slots.popup, isEffect() and "INSERT EFFECT" or string.upper(mpc.tracks.currentTrack.Name.value));
    for key = 1, mirror.tabKeys do
        setText(slots.button + key - 1, "TAB " .. key);
    end
    setText(slots.button + mirror.closeKey - 1, "CLOSE");
    setText(slots.button + mirror.touchKey - 1, mirror.touching and "TOUCH ON" or "TOUCH");
    setText(slots.pointer, mirror.touching and x .. " " .. y or "");
    if mirror.touching and (focus == 0 or focus == 1) then
        setText(slots.focus, "");                             -- its Q-Link is not what it moves
    end
    for knob = 0, 1 do
        if mirror.takesKnob(knob) then
            mirror.names[knob] = texts[slots.knobName + knob];
            shownQLinks[knob], barKnobs[knob] = nil, nil;
            setText(slots.knobName + knob, "FINGER");
            setText(slots.knobValue + knob, knob == 0 and "Left/right" or "Up/down");
            setText(slots.knobBar + knob, tostring(knob == 0 and (x - left) * 1000 // (right - left) or (y - top) * 1000 // (bottom - top)));
        end
    end
    if mirror.screen.isOpen() then
        mirror.screen.update();
    end
end

-- What the copy is of. Another text makes the helper look for it anew.
function mirror.title()
    return mirror.screen.isOpen() and mpc.engineMode.CurrentMode.value or isEffect() and "effect" or "plugin";
end

-- The MPC's own Browser, Sampler, Sample Edit, List Edit and Looper: the parts of them that matter are copied to
-- both screens, and F1-F6 are the MPC's six buttons with the captions it has over them. The encoder stays the
-- MPC's. The button that opened one closes it, and so does F7. The Page buttons go from Q-Links 1-8 to 9-16, and past either end to the S61's
-- pages, which know nothing of the MPC's screen. Then the button brings the copy back.
mirror.screen = { half = 0 };
local screen = mirror.screen;
screen.numbers = { ["Browser"] = 1, ["Sampler"] = 2, ["Sample Edit"] = 3, ["List Edit"] = 4, ["Looper"] = 5 };       -- MPC_BROWSER and so on in helper/window.h
local itself, list, letters, records = 6, 14, 22, 30;    -- answers of the helper: PAGE_ITSELF and so on
local patience = 40;                                     -- ticks without a copy until the S61's own page returns
local backX, backY = 55, 55;                             -- the arrow that closes a list, number pad or keyboard
-- Where the finger starts, and what the F-buttons touch that the MPC leaves empty just then.
local fingers = {
    ["Browser"] = { 88, 147 },
    ["Sampler"] = { 858, 452, [itself] = { [6] = { 858, 452, name = "REC" } }, [records] = { [5] = { 858, 452, name = "STOP" } } },
    ["Sample Edit"] = { 1145, 582 }, ["List Edit"] = { 1019, 40 }, ["Looper"] = { 655, 64 },
};
local now, was = nil, nil;                               -- the screen that is copied, and the MPC's at the last tick
local over, waited = nil, 0;                             -- what the helper told last
local tapped = nil;                                      -- where the MPC's screen is touched for us
local function tap(atX, atY, note)
    if tapped == nil and down == nil then
        tapped = { x = atX, y = atY, ticks = 2, note = note };
        display.finger.down(atX, atY);
    end
end
-- The MPC's six buttons are pressed with a finger, too: Release() of fKey1-6 does not end the play button of the Browser,
-- the panel of AUDITION does not close with fKey3, and what closes a window can reach the page under it.
function screen.tapKey(key, note)
    tap(math.floor(213.3 * key - 107), 768, note);
end
local function lift()
    if tapped ~= nil then
        tapped.ticks = tapped.ticks - 1;
        if tapped.ticks <= 0 and not held[tapped.note or false] then
            display.finger.up(tapped.x, tapped.y);
            tapped = nil;
        end
    end
end

-- Whether it has a copy, if nothing of the S61's own is open.
function screen.shows(mode)
    return screen.numbers[mode] ~= nil and mode ~= screen.left and mode ~= screen.failed and effects.connected and kompleteKontrolS61 ~= nil;
end

function screen.isOpen()
    return buttonView() == "screen";
end

-- A button asks for a screen that is there already. True if the S61 only had to come back to it.
function screen.returns(mode)
    if mode ~= screen.left then
        return false;
    end
    screen.left = nil;
    return true;
end

-- Each tick, before the texts.
function screen.follow(mode)
    lift();
    if mode ~= was then
        was, screen.left, screen.failed = mode, nil, nil;
    end
    local open = screen.isOpen() and mode or nil;
    if open ~= now then
        mirror.touch(false);
        if now ~= nil and open == nil and not panel.isOpen() then
            kompleteKontrolS61.ShowSettings(nil);
        end
        now, over, waited = open, nil, 0;
        if open ~= nil then
            screen.half, mirror.touching = 0, false;
            left, top, right, bottom = 4, 4, 1275, 795;
            x, y = fingers[open][1], fingers[open][2];
        end
    end
    if open == nil then
        return;
    end
    kompleteKontrolS61.ShowSettings(screen.half);
    if over == nil and not idle then
        waited = waited + 1;
        if waited > patience then
            screen.failed = mode;                        -- a helper that cannot copy
        end
    end
end

function screen.answered(value)
    if value == itself or value == list or value == letters or value == records then
        if value == letters or over == letters then
            mirror.touching = value == letters;          -- the data wheel cannot type
            x, y = 640, 460;
        end
        over = value;
    end
end

-- What an F-button touches on the screen that is copied, or nil.
function screen.finger(key)
    local ours = now ~= nil and fingers[now][over];
    return ours and ours[key] or nil;
end

-- F1-F8, position 0-7. F1-F6 are held as long as the S61's: the Browser plays a sample meanwhile. Under a list, number pad
-- or keyboard the MPC has other things there.
function screen.press(position, note)
    if now == nil then
        return;
    elseif position + 1 == mirror.touchKey then
        mirror.pressKey(mirror.touchKey);
    elseif position + 1 == mirror.closeKey then
        if over == list or over == letters then
            tap(backX, backY);
        else
            screen.close(now);
        end
    elseif screen.finger(position + 1) ~= nil and not held[shiftNote] then
        local finger = screen.finger(position + 1);
        tap(finger[1], finger[2]);
    elseif over == itself or over == records then
        screen.tapKey(position + 1, note);
    end
end

function screen.stepPage(direction)
    if screen.half + direction == 0 or screen.half + direction == 1 then
        screen.half = screen.half + direction;
        kompleteKontrolS61.ShowSettings(screen.half);
        kompleteKontrolS61Controls.ShowMessage("Q-Links " .. (screen.half == 0 and "1-8" or "9-16"));
    else
        screen.left = now;
        kompleteKontrolS61Controls.ShowMessage(now .. " is still open on the MPC");
    end
end

function screen.update()
    for i = 1, 6 do
        local finger = screen.finger(i);
        setText(slots.button + i - 1, finger ~= nil and finger.name or "");
    end
    setText(slots.popup, string.upper(mpc.engineMode.CurrentMode.value));
    setText(slots.button + mirror.closeKey - 1, (over == list or over == letters) and "BACK" or "CLOSE");
end

end)();

---------------------------------------- INSTRUMENTS ------------------------------------------

-- What the encoder opens from the fields of the Track page: the instruments for a plugin track, the keygroups
-- for a keygroup track, the kits for a drum track, the types that any track can change to, and the question
-- whether to remove it. The Browser button opens the first three from anywhere.
-- The helper finds the files and tells the path of the one chosen (see helper/instruments.h).
-- Loading a preset file changes nothing but the instrument. The file of a keygroup or kit is a whole track, so what the
-- track had goes back after it: its volume, pan, sends, mute, solo, monitor, color and effects, and whether
-- those are on. The type changes the same way, with the file of an empty track. The MPC keeps the notes, but
-- an audio track cannot hold any.
-- In a function of its own, because Lua allows 200 local names in each.
(function()

local folder = "/tmp/s61fx/";
local pathFile, keptFile = folder .. "path.lua", folder .. "keep.xfx";
local kinds = { Plugin = "plugins", Keygroup = "keygroups", Drum = "kits" };               -- track type -> list
local kindNumbers = { plugins = 0, keygroups = 1, kits = 2 };                              -- for the helper
local rowsPerPush = 6;                                   -- the encoder pushed up or down
local answerTicks = 60;                                  -- an answer that takes longer is not coming
local browseTicks = 80;                                  -- how long a second press of Browser counts
local openTicks = 200;                                   -- the helper reads all plugins first
local kept = { "Volume", "Pan", "Send1", "Send2", "Send3", "Send4" };
local switches = { "Mute", "Solo" };
-- Types of tracks, as the helper numbers them from 0. sound: it has a volume, sends and effects of its own.
local types = {
    { name = "Drum", sound = true, own = "The drum kit" }, { name = "Keygroup", sound = true, own = "The keygroup" },
    { name = "Plugin", sound = true, own = "The instrument" }, { name = "MIDI", own = "The MIDI settings" },
    { name = "CV", own = "The CV settings" }, { name = "Audio", sound = true, own = "The recordings" },
};
-- Answers of the helper.
local load, closed, opened, failed, hasEffects, noEffects, written, tab = 64, 65, 66, 67, 68, 69, 70, 72;

instruments.tabs = { plugins = 3, keygroups = 3, kits = 3 };
instruments.browserNote = 34;

local index, name;                                       -- of the track that the list is for
local from, pick;                                        -- its type as a number of `types`, and the line marked
-- What is being done, or nil. step: "open" (the helper gets the list ready), "chosen" (it is asked for the
-- path), "write" (it writes the empty track), "save" (let the MPC save the effects), "effects" (the helper is
-- asked whether there are any), "load".
local job;
local working;                                           -- the MPC runs our timer while it saves or loads
local question;                                          -- "asked" if the MPC asked something while it loaded, and
                                                         -- "answered" once we did that, else nil
local undone;                                            -- what the last file put on the MPC's Undo list, or nil
local pushes = 0;                                        -- numbers the questions for a path
local browsedFrom;                                       -- the page and screen where Browser opened the list, or nil

instruments.opensAfter = 4;                              -- ticks from a new track to its list
instruments.isFrom = { track = true, qlinks = true };    -- the pages where a push opens a list
instruments.rows = 7;                                    -- the lines of a list on the screen (LIST_ROWS in helper/screens.c)

function instruments.reset()
    instruments.open = nil;                              -- the list that is there: one of `kinds`, "types" or
                                                         -- "remove"
    instruments.tab = nil;
    instruments.opensIn = nil;
    instruments.reading = nil;
    index, name, job, undone, browsedFrom = nil, nil, nil, nil, nil;     -- the MPC may still be loading: `working` stays
end

-- Where the user is: a page of the S61 and a screen of the MPC.
local function here()
    return kompleteKontrolS61.GetPage() .. mpc.engineMode.CurrentMode.value;
end

-- The list that a push opens, or nil.
function instruments.possible()
    return effects.connected and kinds[mpc.tracks.currentTrack.Type.value] or nil;
end

-- Whether the track is one whose type can change: not a return, an output or a submix.
function instruments.canChange()
    return effects.connected and currentNormalTrack() ~= nil;
end

-- The screens stand still while there is no track at all, so the last one stays.
function instruments.canRemove()
    return instruments.canChange() and mpc.tracks.normalTracks.Count.value > 1;
end

-- Scripts can go through the presets of plugins that bring their own list, but not of the MPC's own ones.
function instruments.hasPresets()
    local track = mpc.tracks.currentTrack;
    if track.PluginPresetIndex.value > 0 or presetList.track == track.Index.value and presetList.name(1) ~= "" then
        instruments.listed = track.Name.value;           -- the names are gone for a moment after a change
    end
    return instruments.listed == track.Name.value;
end

function instruments.loading()
    return job ~= nil and job.step ~= "open" and job.step ~= "chosen" or working;
end

local function tell(command, a)
    kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. "\7" .. command ..
        string.char(64 + math.max(-32, math.min(63, a or 0))), helperPortIndex);
end

local function close()
    if instruments.tabs[instruments.open] ~= nil then
        tell("C");
    end
    instruments.open, browsedFrom = nil, nil;
end

local function goTo(step, ticks)
    job.step, job.ticks = step, ticks or answerTicks;
end

local function fail()
    local what = instruments.open == "types" and "cannot be changed" or "cannot be loaded";
    job = nil;
    close();
    show(mpc.tracks.currentTrack.Name.value, what);
end

local function isThere()
    local current = mpc.tracks.currentTrack;
    return current.Index.value == index and current.Name.value == name and
        (instruments.tabs[instruments.open] == nil or kinds[current.Type.value] == instruments.open) and
        (instruments.open ~= "types" or types[from].name == current.Type.value);
end

-- The first thing that differs from what the track had, or nil.
local function changed(track, before)
    for _, what in ipairs(kept) do
        if before[what] ~= nil and math.abs(track[what].value - before[what]) > 0.0001 then
            return what;
        end
    end
    for _, what in ipairs(switches) do
        if track[what].value ~= before[what] then
            return what;
        end
    end
    return before.name ~= nil and track.Name.value ~= before.name and "Name" or nil;
end

-- The MPC tells names in UTF-8 but takes them in Latin-1: written back as they were read, letters with accents break.
function instruments.writeName(track, name)
    track.Name.value = string.gsub(name, "[\194\195][\128-\191]", function(letter)
        local first, second = string.byte(letter, 1, 2);
        return string.char((first & 3) << 6 | second & 63);
    end);
end

-- Give the track back what the file changed. Only that: each is a step of the MPC's Undo.
local function restore(track, before)
    if before.name ~= nil and track.Name.value ~= before.name then
        instruments.writeName(track, before.name);       -- first: the rest goes by the name
    end
    for _, what in ipairs(kept) do
        if before[what] ~= nil and math.abs(track[what].value - before[what]) > 0.0001 then
            track[what].value = before[what];
        end
    end
    for _, what in ipairs(switches) do
        if track[what].value ~= before[what] then
            track[what].value = before[what];
        end
    end
    local name = before.name or track.Name.value;
    if mpc.tracks.GetTrackMonitorState(name) ~= before.monitor then
        mpc.tracks.SetTrackMonitorState(name, before.monitor);
    end
    if track.Colour.value ~= before.color then
        mpc.tracks.SetTrackColour(name, before.color);
    end
    if before.both and mpc.tracks.GetGlobalInsertEnabled(name) ~= before.effectsOn then
        mpc.tracks.SetGlobalInsertEnabled(name, before.effectsOn);
    end
end

-- Undo takes back one step at a time. Nobody wants to undo each of ours: take back all of them at once.
-- Not after anything else was done or undone, here or on the MPC: the timer looks for that.
local function checkUndo()
    if undone ~= nil and (mpc.commandManager.NumCommands() ~= undone.last or mpc.commandManager.CanRedo()) then
        undone = nil;
    end
end

-- MPC 3.11 can crash when it takes back a loaded track that has clips. These steps stay in its list
-- until something else pushes them out, so remember where: first and last, and the older ones.
local risky;
local undoWhat, undoMore = "Undo", "can crash with clips, press again";
local historyMax = 512;                                  -- the MPC forgets older steps, and its count stands still

local function isWarned()
    return message.ticks > 0 and message.text == undoWhat .. ": " .. undoMore;
end

local function warnOfUndo()
    show(undoWhat, undoMore);
    message.ticks = browseTicks;
end

local function rememberRisk(first)
    local last = mpc.commandManager.NumCommands();
    risky = { first = first, last = last, full = last >= historyMax, older = risky };
end

-- For Undo as the MPC does it, one step. Whether the S61 asks first. The MPC does not tell where in its list it
-- is: its count stays the same until the next change. So count the newer steps down.
function instruments.asksUndo()
    local history = mpc.commandManager;
    local count, redo = history.NumCommands(), history.CanRedo();
    while risky ~= nil and count <= risky.first do
        risky = risky.older;                             -- it was taken back and something else came in its place
    end
    if risky == nil or not history.CanUndo() then
        return false;
    end
    if risky.full or redo and risky.count ~= count then
        risky.newer = 0;                                 -- not known
    elseif not redo then
        risky.newer = count >= historyMax and 0 or count - risky.last;
    end
    risky.count = count;
    if risky.newer > 0 then
        risky.newer = risky.newer - 1;
        return false;
    elseif isWarned() then
        return false;
    end
    warnOfUndo();
    return true;
end

-- Returns whether it did.
function instruments.undo()
    if working then
        return false;
    end
    checkUndo();
    local history, all = mpc.commandManager, undone;
    undone = nil;
    local track = all ~= nil and mpc.tracks.normalTracks[all.at] or nil;
    if track == nil then
        return false;
    end
    -- The MPC adds a change to its last step if that was one of the same value.
    if changed(track, all.before) ~= nil then
        return false;
    end
    -- MPC 3.11 can crash when it takes back a loaded track that has clips, also without this script.
    if all.clips and not isWarned() then
        undone = all;
        warnOfUndo();
        return true;
    end
    working = true;
    for _ = all.first + 1, all.last do
        effects.run(history.Undo);
    end
    track = mpc.tracks.normalTracks[all.at];
    if all.before.effectsOn == false and track ~= nil then
        -- The MPC brings effects back switched off one by one if they were switched off as a whole.
        for which, on in pairs(all.before.on) do
            if mpc.tracks.GetInsertEnabled(track.Name.value, which) ~= on then
                mpc.tracks.SetInsertEnabled(track.Name.value, which, on);
            end
        end
    end
    working = false;
    show(mpc.tracks.currentTrack.Name.value, "is back");
    return true;
end

-- Whether the track has a clip below its arrangement.
local function hasClips(at)
    for row = 1, mpc.clipMatrix.GetRows() - 1 do
        if mpc.clipMatrix.HasClip(at, row) then
            return true;
        end
    end
    return false;
end

-- Load a file that is a whole track. to: the type that it makes the track, when it is an empty one: then the
-- name stays, and the volume and effects if both types have them.
local function loadTrack(path, hasOwn, to)
    local at, before = index, {};                        -- index is gone if the keyboard is unplugged meanwhile
    local track = mpc.tracks.normalTracks[at];
    local both = to == nil or to.sound and types[from].sound;
    if both then
        for _, what in ipairs(kept) do
            before[what] = track[what] ~= nil and track[what].value or nil;
        end
    end
    if to == nil or types[from].sound then
        before.both = both;
        before.effectsOn, before.on = mpc.tracks.GetGlobalInsertEnabled(track.Name.value), {};
        for which = 0, 3 do
            before.on[which] = mpc.tracks.GetInsertEnabled(track.Name.value, which);
        end
    end
    for _, what in ipairs(switches) do
        before[what] = track[what].value;
    end
    before.name = to ~= nil and track.Name.value or nil;
    before.monitor = mpc.tracks.GetTrackMonitorState(track.Name.value);
    before.color = track.Colour.value;
    local oldName, count = track.Name.value, mpc.commandManager.NumCommands();
    question = nil;
    if not effects.run(mpc.project.Load, path) then
        return false;
    end
    local first = mpc.commandManager.NumCommands() - 1;  -- counted here: what could be redone before is gone now
    track = mpc.tracks.normalTracks[at];
    if track == nil or track.Type.value ~= (to or types[from]).name then
        return false;
    elseif question ~= nil and first + 1 == count and track.Name.value == oldName then
        return false;                                    -- the user said no
    end
    pcall(restore, track, before);                       -- whatever happens, Undo has to know of the change
    local good = not hasOwn or mpc.tracks.currentTrack.Index.value == at and effects.run(mpc.project.Load, keptFile);
    if hasOwn then
        pcall(restore, track, before);                   -- loading effects ends a solo
    end
    local last = mpc.commandManager.NumCommands();
    local clips = hasClips(at);
    if clips then
        rememberRisk(first);
    end
    undone = last > first and last < historyMax and { first = first, last = last, at = at, before = before, clips = clips } or nil;
    return good;
end

local function loadIt()
    local path, hasOwn, to, good, itsName = job.path, job.effects, job.to, nil, job.name;
    working, effects.loading = true, true;
    if instruments.open == "plugins" then
        good = effects.run(mpc.project.Load, path);
    else
        local ran, result = pcall(loadTrack, path, hasOwn, to);
        good = ran and result;
    end
    working, effects.loading = false, false;
    effects.stale = true;
    presetsFor, instruments.listed = nil, nil;           -- two instruments can have a preset of the same name
    instruments.known[mpc.tracks.currentTrack.Name.value] = nil;
    if not good then
        fail();
        return;
    end
    job = nil;
    close();
    if to ~= nil then
        encoder.stepField("track", 1);                   -- on to its instrument, keygroup or kit
        show(mpc.tracks.currentTrack.Name.value, "now " .. to.name);
        return;
    end
    local current = mpc.tracks.currentTrack;
    if type(itsName) == "string" then
        instruments.learn(current.Name.value, itsName);
    end
    show(current.Name.value, current.Type.value == "Plugin" and current.PluginPresetName.value ~= "" and
        current.PluginPresetName.value or "loaded");
end

-- The MPC asks when another track has the name of the one in the file, which any kit has that is loaded twice.
-- It offers to add a number, and that is all there is to say. Other questions are the user's. The MPC's Load
-- waits for the answer, and our timer runs meanwhile.
local function answerQuestion()
    if question == "answered" or mpc.engineMode.CurrentPopup.value ~= "MPC Question" then
        return;
    end
    question = "asked";
    for _, button in ipairs(mpc.ui.popups.GetButtons()) do
        if string.upper(button) == "RESOLVE" then
            question = "answered";                       -- first: the timer runs again before this is done
            mpc.ui.popups.PushButton(button);
            return;
        end
    end
end

-- Whether to ignore a button: the MPC is loading, and perhaps waits for an answer. It crashes if Undo comes in
-- between. F1-F8 press the buttons of its window.
function instruments.blocks(note)
    if not working and not tools.isBusy() and not sequences.isBusy() or note == shiftNote or trackNotes[note] ~= nil and not held[shiftNote] and buttonView() == "popup" then
        return false;
    elseif tools.isAsked() and tools.opening() ~= nil and (note == pushNote or cursorNotes[note] ~= nil) then
        return false;                                    -- the encoder works that window
    elseif (question == "asked" or tools.opening() ~= nil) and effects.mpcPopup() ~= "No Popup" then
        show("Loading", "answer with F1-F8 first");
    end
    return true;
end

function instruments.tick()
    if working then
        answerQuestion();
        return;
    end
    checkUndo();
    instruments.settling = math.max(0, (instruments.settling or 0) - 1);
    if instruments.opensIn ~= nil then
        instruments.opensIn = instruments.opensIn > 1 and instruments.opensIn - 1 or nil;
        if instruments.opensIn == nil and buttonView() == nil and instruments.possible() ~= nil then
            instruments.browse();                        -- a new track has no sound yet
        end
    end
    if not instruments.open then
        return;
    end
    if browsedFrom ~= nil and instruments.settling > 0 then
        browsedFrom = here();                            -- the MPC still goes back from the settings
    end
    if job ~= nil and mpc.engineMode.CurrentPopup.value == "Progress" then
        return;                                          -- the MPC is still saving
    elseif buttonView() ~= instruments.open or not isThere() or idle or kompleteKontrolS61 == nil or
        browsedFrom ~= nil and browsedFrom ~= here() or browsedFrom == nil and
        (encoder.lists[mpc.engineMode.CurrentMode.value] or not instruments.isFrom[knobPages[(kompleteKontrolS61.GetPage())]]) then
        job = nil;
        close();
    elseif job == nil then
        return;
    elseif (job.step == "save" or job.step == "load") and effects.isRecording() then
        job = nil;
        close();
        show("Loading", "not while recording");
    elseif job.step == "save" then
        working = true;
        local saved = effects.run(mpc.project.SaveTrackFXRack, mpc.tracks.currentTrack.Name.value, keptFile);
        working = false;
        if job == nil then
            return;                                      -- the keyboard was unplugged meanwhile
        elseif saved then
            goTo("effects");
            tell("E");
        else
            fail();
        end
    elseif job.step == "load" then
        loadIt();
    else
        job.ticks = job.ticks - 1;
        if job.ticks <= 0 then
            fail();
        end
    end
end

-- An answer of the helper.
function instruments.answered(answer)
    if answer >= tab then
        instruments.tab = answer - tab;
        if job ~= nil and job.step == "open" then
            job = nil;
        end
    elseif working then
        return;                                          -- too late for it
    elseif answer == closed then
        job = nil;
        close();
    elseif job == nil then
        return;                                          -- the list was closed meanwhile
    elseif answer == opened then
        job = nil;
    elseif answer == written and job.step == "write" then
        goTo(types[from].sound and job.to.sound and "save" or "load");
    elseif answer == load and job.step == "chosen" then
        local ok, path, number, itsName = pcall(dofile, pathFile);
        if ok and number ~= pushes then
            return;                                      -- a late answer to a push before this one
        elseif not ok or type(path) ~= "string" then
            fail();
            return;
        end
        job.path, job.name = path, itsName;
        kompleteKontrolS61Controls.ShowMessage(mpc.tracks.currentTrack.Name.value, "loading");
        goTo(instruments.open == "plugins" and "load" or "save");
    elseif (answer == hasEffects or answer == noEffects) and job.step == "effects" then
        job.effects = answer == hasEffects;
        goTo("load");
    elseif answer == failed then
        fail();
    end
end

-- Open one of the lists for the current track.
local function open(kind)
    if effects.loading or working then
        return false;
    end
    instruments.open, instruments.tab = kind, nil;
    index, name = mpc.tracks.currentTrack.Index.value, mpc.tracks.currentTrack.Name.value;
    from, pick = nil, 1;
    for i, entry in ipairs(types) do
        if entry.name == mpc.tracks.currentTrack.Type.value then
            from = i;
        end
    end
    return true;
end

local function removeIt()
    local track = mpc.tracks.normalTracks[index];
    if not isThere() or not instruments.canRemove() or track == nil or track.Name.value ~= name then
        close();
        return;
    end
    local was, count = name, mpc.tracks.normalTracks.Count;
    local all = count.value;
    close();
    pcall(mpc.clipMatrix.DeleteTrack, mpc.tracks.currentTrack.Index.value);
    effects.stale = true;
    show(was, count.value < all and "removed" or "cannot be removed");
end

-- The encoder turned on the Track page's TYPE: the list opens on the next one.
function instruments.openTypes(count)
    if instruments.canChange() and open("types") then
        if from == nil then
            close();                                     -- a type that is not in the list
            return;
        end
        pick = from;
        instruments.turn(count);
    end
end

-- What each track plays: a call for each, so one a tick. Index -> 0 = the arrangement, or the row of its clip, or
-- -1 = neither. seeks: the track whose clip is looked for, and the row.
local plays, playsTurn, seeks = {}, 0, nil;

-- The encoder pushed on the Track page's TRACK: the tracks, and after them lines that name and remove this one.
-- Nothing goes by one push. line: where the frame starts, if not on the current track.
-- A return, a submix or an output can only be named, so that list opens at once.
function instruments.openTracks(line)
    if not instruments.canChange() then
        instruments.openNames(mpc.tracks.currentTrack.Index.value);
    elseif open("tracks") then
        plays, seeks = {}, nil;
        pick, instruments.top = line or index + 1, nil;
    end
end

-- The list for the current track. Returns whether it opened.
local function openFiles()
    local kind = instruments.possible();
    if kind == nil or not open(kind) then
        return false;
    end
    job = {};
    goTo("open", openTicks);
    tell("I", kindNumbers[kind]);
    return true;
end

-- The Browser button. Returns false if it is time for the MPC's: the list is there already, the track has none
-- and the screens still say so, or the MPC shows its Browser, to go back from.
function instruments.browse()
    if effects.loading or working then
        return true;                                     -- not now
    elseif instruments.tabs[instruments.open] ~= nil then
        job = nil;
        close();
        return false;
    elseif mpc.engineMode.CurrentMode.value == "Browser" then
        return false;
    elseif effects.mpcPopup() ~= "No Popup" then
        show("Browser", "close the MPC's window first");
        return true;
    end
    if instruments.open then
        job = nil;
        close();
    end
    if instruments.possible() ~= nil then
        setup.open = false;
        effects.close();
        if openFiles() then
            browsedFrom = here();
        end
        return true;
    end
    local kind = mpc.tracks.currentTrack.Type.value;
    local what, more = (kind == "Send" and "Return" or kind) .. " track", "press again for MPC Browser";
    if message.ticks > 0 and message.text == what .. ": " .. more then
        message.ticks = 0;
        return false;
    end
    show(what, more);
    message.ticks = browseTicks;
    return true;
end

-- The lines of that list: the tracks, one that names the current track, and whether one to remove it comes after that.
local function trackLines()
    return mpc.tracks.normalTracks.Count.value, instruments.canRemove();
end

-- Names for a track: those that suit its type come first.
local naming = {
    drums = { "Drums", "Kick", "Snare", "Clap", "Hats", "Cymbals", "Toms", "Perc" },
    tones = { "Bass", "Keys", "Piano", "Pad", "Lead", "Pluck", "Chords", "Arp", "Strings", "Brass" },
    takes = { "Vox", "Guitar", "Sample", "Loop", "FX" },
    effects = { "Reverb", "Delay", "Echo", "Chorus", "Parallel", "FX" },
    groups = { "Drums", "Bass", "Music", "Vocals", "FX", "All" },
    outputs = { "Main", "Phones", "Click" },
};
naming.order = {
    Drum = { naming.drums, naming.takes, naming.tones }, Audio = { naming.takes, naming.tones, naming.drums },
    Send = { naming.effects }, Submix = { naming.groups }, Output = { naming.outputs },
};
naming.others = { naming.tones, naming.drums, naming.takes };

-- A track by its place among all of them: returns, submixes and outputs come after the others.
function naming.trackAt(at)
    local count = mpc.tracks.normalTracks.Count.value;
    if at < count then
        return mpc.tracks.normalTracks[at];
    end
    return at - count < mpc.tracks.masterTracks.Count.value and mpc.tracks.masterTracks[at - count] or nil;
end

-- The names in use, but for that of one track. Two tracks cannot have the same: the MPC would add "-1".
function naming.taken(but)
    local taken = {};
    for at = 0, mpc.tracks.normalTracks.Count.value + mpc.tracks.masterTracks.Count.value - 1 do
        if at ~= but then
            taken[naming.trackAt(at).Name.value] = true;
        end
    end
    return taken;
end

function naming.free(base, taken)
    local text, n = base, 1;
    while taken[text] do
        n = n + 1;
        text = base .. " " .. n;
    end
    return text;
end

-- The S61 keeps some things by the name of their track, because the MPC's functions take the name.
function naming.renamed(was, now)
    if was == now then
        return;
    end
    setup.monitors[now], setup.monitors[was] = setup.monitors[was], nil;
    grammar.renamed(was, now);
    effects.renamed(was, now);
    notes.renamed(was, now);
    panel.oldNames[was], panel.oldNames[now] = true, nil;
    if instruments.listed == was then
        instruments.listed = now;
    end
    instruments.known[now], instruments.known[was] = instruments.known[was], nil;
end

-- Each tick: whether the current track was named on the MPC. The same place alone does not tell, because tracks can
-- move. Its old name is gone then. Not while the MPC starts or makes a project: asking for names then may crash it.
function instruments.followNames()
    local tracks, before, mode = mpc.tracks.normalTracks, naming.seen, mpc.engineMode.CurrentMode.value;
    local count = tracks.Count.value;
    if count == 0 or mode == "Startup Wizard" or mode == "" then
        naming.seen = nil;
        return;
    elseif mpc.engineMode.CurrentPopup.value ~= "No Popup" then
        return;                                          -- the MPC's window for the name, for one
    end
    local now, at = mpc.tracks.currentTrack.Name.value, mpc.tracks.currentTrack.Index.value;
    if before ~= nil and before.name == now and before.at == at and before.count == count then
        return;
    end
    naming.seen = { name = now, at = at, count = count };
    if before == nil then
        instruments.known = {};                          -- another project
        return;
    elseif before.count ~= count then
        grammar.forgetOld();                             -- a new track can get the name of one that is gone
        instruments.forgetOld();
    elseif before.at == at and before.name ~= now then
        for i = 0, count - 1 do
            if tracks[i].Name.value == before.name then
                return;
            end
        end
        naming.renamed(before.name, now);
    end
end

-- No script function tells which instrument a plugin track has or which notes a track plays, but a file with the track does.
-- So the MPC saves one and the helper looks them up. The MPC shows a window meanwhile, so this waits until nothing has been
-- touched for a moment, and each track is read once, and again when something has changed.
instruments.known = {};                                  -- name of a track -> { name = of its instrument, or "",
                                                         -- sure = whether it still has it, for all we know, misses,
                                                         -- kind = of the track, notes = see keyLights.learn, heard =
                                                         -- whether these are still its notes, for all we know }
instruments.reading = nil;                               -- the track the helper is asked about, and ticks to wait for it
instruments.settles = 20;                                -- ticks on a track before it is read, or after a loaded one
instruments.calm = 0;                                    -- ticks after a read: the MPC can still show its window for it

function instruments.isReading()
    return instruments.reading ~= nil;
end

function instruments.shownName()
    local current = mpc.tracks.currentTrack;
    local known = current.Type.value == "Plugin" and instruments.known[current.Name.value] or nil;
    return known ~= nil and string.upper(known.name) or "";
end

-- track: its name. We know what it has.
function instruments.learn(track, itsName)
    local known = instruments.known[track] or { heard = false };
    instruments.known[track] = known;                    -- its notes stay as they are
    known.name, known.sure, known.misses, known.settling, known.kind = itsName or "", true, 0, instruments.settles, "Plugin";
end

-- The current track's presets are other ones now, so it has another instrument.
function instruments.wasChanged()
    local known = instruments.known[mpc.tracks.currentTrack.Name.value];
    if known ~= nil and known.settling == 0 then
        known.name, known.sure, known.misses = "", false, 0;
    end
end

-- The MPC loaded something or took something back: it can be an instrument.
function instruments.doubt()
    for _, known in pairs(instruments.known) do
        known.sure, known.heard, known.misses = false, false, 0;
    end
end

function instruments.forgetOld()
    local there, tracks = {}, mpc.tracks.normalTracks;
    for i = 0, tracks.Count.value - 1 do
        there[tracks[i].Name.value] = true;
    end
    for track in pairs(instruments.known) do
        instruments.known[track] = there[track] and instruments.known[track] or nil;
    end
end

-- Whether the MPC is free to save, and the page that shows the name is there, or for the notes one where nothing is chosen.
local function canRead(forNotes)
    local page, view = knobPages[(kompleteKontrolS61.GetPage())], buttonView();
    local fits = view == nil and (forNotes or page == "track" or page == "qlinks") or forNotes and view == "clips";
    return fits and not idle and effects.connected and effects.isIdle() and
        not instruments.loading() and not panel.isOpen() and not tools.isBusy() and not sequences.isBusy() and not effects.isRecording() and
        mpc.engineMode.CurrentPopup.value == "No Popup" and (kompleteKontrolS61Controls.timer.Now() - lastTouch) & 0xFFFFFFFF >= 1000;
end

function instruments.tickNames()
    local reading, current = instruments.reading, mpc.tracks.currentTrack;
    local track = current.Name.value;
    instruments.calm = math.max(0, instruments.calm - 1);
    if effects.isBusy() then
        return;                                          -- the MPC runs our timer while it saves
    elseif reading ~= nil then
        reading.ticks = reading.ticks - 1;
        if reading.ticks <= 0 then
            local known = instruments.known[reading.track];
            instruments.reading = nil;
            if known ~= nil then
                known.sure, known.heard, known.misses = false, false, known.misses + 1;
            end
        end
        return;
    elseif not keyLights.canPlay(current) then
        instruments.known[track] = nil;
        return;
    end
    local known, kind = instruments.known[track], current.Type.value;
    if known == nil or known.kind ~= kind then
        known = { name = "", sure = false, misses = 0, settling = 0, kind = kind };
        instruments.known[track] = known;
    end
    -- Instruments without a list of presets for scripts tell only the name of the one that was loaded.
    if kind == "Plugin" and known.settling == 0 and known.preset ~= nil and known.preset ~= current.PluginPresetName.value and not known.listed then
        instruments.wasChanged();
    end
    known.settling = math.max(0, known.settling - 1);
    known.preset, known.listed = current.PluginPresetName.value, instruments.hasPresets();
    local needed = known.misses < 2 and (kind == "Plugin" and not known.sure and canRead() or
        not known.heard and keyLights.wantNotes(known) and canRead(true));
    if not needed or instruments.restsOn ~= track then
        instruments.restsOn, instruments.rests = track, 0;
        return;
    end
    instruments.rests = instruments.rests + 1;
    if instruments.rests < instruments.settles then
        return;
    elseif not known.heard and keyLights.padIsHeld() then
        instruments.rests = 0;                           -- look again after as long a rest
        return;
    end
    known.sure, known.heard = true, true;                -- unless something changes them meanwhile
    instruments.reading = { track = track, ticks = 200 };          -- the helper waits up to 8 s for the MPC to have saved
    local saved = effects.run(mpc.project.SaveTrack, track, folder .. "track.xty");
    if instruments.reading == nil then
        return;                                          -- the keyboard was unplugged meanwhile
    elseif saved then
        instruments.reading.ticks, instruments.calm = 200, 40;
        tell("V", 4);
    else
        instruments.reading, known.sure, known.heard, known.misses = nil, false, false, known.misses + 1;
    end
end

-- The helper has written what it knows about the instrument and the notes.
function instruments.nameRead()
    local known = instruments.known[instruments.reading.track];
    instruments.reading = nil;
    local ok, plugin, which = pcall(dofile, folder .. "pages.lua");
    if known ~= nil and ok and type(plugin) == "table" and which == 4 then
        known.name = plugin.name or "";
        known.misses = keyLights.learn(known) and 0 or known.misses + 1;
    end
end

---------------- the notes that sound, for the key lights

-- Scripts cannot ask the MPC which notes sound. But the file has all notes of the track, and the playhead tells the place in the
-- arrangement. A clip starts at its beginning when the MPC says that it plays, and then goes round by itself: neither a jump
-- of the playhead nor the loop of the sequence moves it. So a clock for each track follows them.
-- When another sequence follows, the MPC tells that all clips are stopped, but the arrangements play on. In Next Sequence and
-- Song the playhead also counts on from sequence to sequence.
local playFile = "/tmp/s61fx/play.lua";                  -- must match helper/notes.h
local notesOn = { Drum = true, Keygroup = true, Plugin = true, MIDI = true, CV = true };       -- tracks that have notes
-- On these screens notes are made and changed by hand, and the window that opens for a read would get in the way.
local editors = { ["Grid View"] = true, ["List Edit"] = true, ["Step Sequencer"] = true, ["Arrange"] = true };
local shortestMs = 100;                                  -- how long a very short note shows
local gapMs = 40;                                        -- dark before the end, so that a repeated note shows
local aheadMs = 25;                                      -- the lights follow in steps of 50 ms
local lateMs = 150;                                      -- how late a clip can be noticed that started on a beat
local restLateMs = 650;                                  -- the same while the S61 is not connected, see engine.rests
local checkTicks = 5;                                    -- how often to look for changed notes
local handsOffTicks = 60;                                -- without a change on the screens above before a read
local editedTicks = 20;                                  -- how long after one of them was open a change counts as made there

local runs = {};                                         -- column -> { row = of the clip that plays, at = pulses since it
                                                         -- began, nil if not known, waits = pulses left in which another
                                                         -- one can follow }
local wasPlaying = nil;                                  -- nil: nothing is known yet
local countsOn = { ["Next Sequence"] = true, ["Song"] = true };
local carried, wereStopped = false, false;               -- whether the arrangements play though all clips count as stopped
local pass = { from = 0, length = nil };                 -- where this round of the sequence began, nil if not known, and its length
local shown = { track = nil, sequence = nil };           -- the arrangement last shown
local lastPulse, lastMs, columns = nil, nil, 0;
local tickMs, mostMs = 50, 5000;                         -- from one tick to the next: usual, and the most that is believed
local sounds, soundsFor = nil, nil;                      -- note -> true, and the name of the track
local changes, steady, watched, taken = 0, 0, 0, false;  -- commands of the MPC, ticks without a new one, ticks, and
                                                         -- whether a take was recorded since the last look
local editing = 0;                                       -- ticks left in which a change counts as one of the notes

function keyLights.forgetPlaying()
    runs, wasPlaying, lastPulse, lastMs, sounds, soundsFor = {}, nil, nil, nil, nil, nil;
    changes, steady, watched, taken = 0, 0, 0, false;
    carried, wereStopped, pass.from, pass.length, shown.track = false, false, 0, nil, nil;
end

-- Whether a track can have notes.
function keyLights.canPlay(track)
    return notesOn[track.Type.value] == true and currentNormalTrack() ~= nil;
end

-- The notes that sound on the current track: note -> true, or nil if that is not known.
function keyLights.sounding()
    return soundsFor == mpc.tracks.currentTrack.Name.value and sounds or nil;
end

-- The helper has written the notes of a track. Returns whether they are good.
function keyLights.learn(known)
    local ok, file = pcall(dofile, playFile);
    if not ok or type(file) ~= "table" then
        known.heard = false;
        return false;
    end
    local clips = { rows = {}, sequences = {} };
    for _, one in ipairs(file.clips) do
        local list, longest = {}, 0;
        for i = 1, #one.notes, 3 do
            table.insert(list, { t = one.notes[i], n = one.notes[i + 1], l = one.notes[i + 2] });
            longest = math.max(longest, one.notes[i + 2]);
        end
        table.sort(list, function(a, b) return a.t < b.t; end);
        one.same = table.concat(one.notes, " ");         -- copies of a sequence have the same notes
        one.notes, one.longest = list, longest;
        if one.row == 0 then
            clips.sequences[one.sequence] = one;
        else
            clips.rows[one.row] = one;
        end
    end
    known.notes, known.sooner, known.sizes = clips, false, known.sizes or {};
    return true;
end

-- Which sequence's arrangement plays. If the S61 cannot tell, the number of events in the selected clip and the length do.
local function arrangementOf(known, column)
    local sequencesHere, current = known.notes.sequences, sequences.current();
    if current == nil then
        local matrix = mpc.clipMatrix;
        local size = matrix.GetSelectedClipColumn() == column and matrix.GetSelectedClipRow() == 0 and
            matrix.selectedClip.events.GetSize() or nil;
        local length, best, several = engine.get("length", 5), 0, false;
        for sequence, clip in pairs(sequencesHere) do
            if size ~= nil and clip.count == size or size == nil and clip.count > 0 then
                local fits = (clip.to == length and 2 or 1) + (sequence == known.sequence and 0.5 or 0);
                if fits > best then
                    current, best, several = sequence, fits, false;
                elseif fits == best then
                    several = several or clip.same ~= sequencesHere[current].same;
                    current = math.min(current, sequence);
                end
            end
        end
        current = not several and current or known.sequence;
    end
    known.sequence = current;
    if shown.track == column and shown.sequence ~= current and mpc.clipMatrix.AllClipsStopped() then
        carried = mpc.sequencer.Playing.value;           -- the next sequence has begun
    end
    shown.track, shown.sequence = column, current;
    return sequencesHere[current];
end

-- How far a clip is that was just noticed. The MPC starts them on a bar, or as set in its Preferences.
local function begunAgo(pulse, late)
    for _, length in ipairs({ pulsesPerBar, pulsesPerBeat }) do
        local over = pulse % length;
        if over <= math.min(late, length / 2) then
            return over;
        elseif length - over <= late / 4 then
            return 0;
        end
    end
    return late / 6;
end

local function rowPlaying(column, likely)
    local matrix = mpc.clipMatrix;
    local function plays(row)                            -- one that records does not count as playing
        return matrix.ClipIsPlaying(column, row) or matrix.ClipIsRecording(column, row);
    end
    if likely ~= nil and plays(likely) then
        return likely;
    end
    for row = 0, matrix.GetRows() - 1 do
        if plays(row) then
            return row;
        end
    end
    return nil;
end

-- The clocks of all tracks, so that the right place is known when another one is selected.
local function followClips(pulse, moved, late)
    local matrix, count = mpc.clipMatrix, mpc.tracks.normalTracks.Count.value;
    local known = wasPlaying ~= nil and (columns == count or wasPlaying == false);
    if columns ~= count then
        runs, columns = {}, count;                       -- the tracks can have other columns now
    end
    local _, current = currentNormalTrack();
    local stopped = matrix.AllClipsStopped();
    carried = stopped and (carried or not wereStopped and wasPlaying == true and countsOn[mpc.engineMode.CurrentMode.value] == true);
    wereStopped = stopped;
    local arranged = carried or engine.records(2, 2);
    for column = 0, count - 1 do
        local run = runs[column];
        if matrix.TrackIsPlaying(column) or matrix.TrackIsRecording(column) then
            local starts, row = run == nil or run.waits ~= nil, nil;
            if starts or column == current or column == watched % count then
                row = rowPlaying(column, run ~= nil and run.row or nil);
            end
            if starts or row ~= nil and row ~= run.row then
                runs[column] = { row = row, at = known and begunAgo(pulse, late) or nil };
            elseif run.at ~= nil then
                run.at = run.at + moved;
            end
        elseif run ~= nil and not (arranged and run.row == 0) then
            -- Another clip was launched or this one is to stop, and until the next bar it still sounds.
            run.at = run.at ~= nil and run.at + moved or nil;
            run.waits = (run.waits or pulsesPerBar - pulse % pulsesPerBar + late) - moved;
            if run.waits <= 0 or matrix.TrackIsStopped(column) then
                runs[column] = nil;
            end
        elseif run == nil and arranged then
            runs[column] = { row = 0 };                  -- the MPC does not call a take in the arrangement playing either
        end
    end
end

-- How far the MPC has played since the last tick, also round the loop and past a jump of the playhead.
local function movedSince(pulse, ms, perMs)
    if lastPulse == nil then
        return 0;
    end
    local passed = (ms - lastMs) & 0xFFFFFFFF;
    if passed > mostMs then
        passed = tickMs;                                 -- the clock was set
    end
    local expected, by = passed * perMs, pulse - lastPulse;
    local slack = expected / 2 + 100 * perMs;
    if math.abs(by - expected) <= slack or by >= 0 and by <= 3 * tickMs * perMs then
        return by;                                       -- the second case: a usual tick, but the clock was set
    elseif mpc.sequencer.Loop.value then
        local length = engine.get("length", 1) - engine.get("loopStart", 1);
        if length > 0 then
            local round = by + length * math.max(1, math.floor((expected - by) / length + 0.5));
            if math.abs(round - expected) <= slack then
                return round;
            end
        end
    end
    return expected;
end

-- The place in the sequence, or nil if it is not known.
local function placeInSequence(pulse, guessed)
    local counts = countsOn[mpc.engineMode.CurrentMode.value];
    if guessed and counts then
        return pass.from ~= nil and pulse - pass.from or nil;
    end
    local length = engine.get("length", counts and 1 or 10);
    if not counts then
        pass.from, pass.length = 0, length;
        return pulse;
    end
    if lastPulse == nil and pulse < pulsesPerBeat or pass.from ~= nil and pass.from > 0 and pulse < pass.length then
        pass.from = 0;                                   -- from the start again
    elseif pass.from ~= nil and pass.length ~= nil and pulse >= pass.from + pass.length then
        pass.from = pass.from + pass.length;
    end
    if length ~= pass.length and pass.length ~= nil then
        pass.from = (pulse + pulsesPerBeat // 4) // pulsesPerBar * pulsesPerBar;         -- the next one has just begun
    elseif pass.from ~= nil and (pulse < pass.from or pulse >= pass.from + length) then
        pass.from = nil;                                 -- a jump. The next sequence with another length tells it again
    end
    pass.length = length;
    return pass.from ~= nil and pulse - pass.from or nil;
end

-- The place in a clip: once from its start, then round its loop.
local function placeIn(clip, at)
    local place, length = clip.from + at, clip.loopTo - clip.loopFrom;
    if length > 0 and place >= clip.loopTo then
        return clip.loopFrom + (place - clip.loopFrom) % length;
    end
    return place;
end

local function notesAt(clip, place, perMs)
    local list, found = clip.notes, {};
    local shortest, gap = shortestMs * perMs, gapMs * perMs;
    local low, high = 1, #list + 1;                      -- the first note that is still to come
    while low < high do
        local middle = (low + high) // 2;
        if list[middle].t <= place then
            low = middle + 1;
        else
            high = middle;
        end
    end
    for i = low - 1, 1, -1 do
        local one = list[i];
        if one.t < place - math.max(clip.longest, shortest) then
            break;
        elseif place < one.t + math.max(shortest, one.l - gap) then
            found[one.n] = true;
        end
    end
    return found;
end

local function isEditing()
    local popup = mpc.engineMode.CurrentPopup.value;     -- Progress: a file is saved or loaded
    return editors[mpc.engineMode.CurrentMode.value] == true or notes.open or popup ~= "No Popup" and popup ~= "Progress";
end

-- Notice when the current track has other notes than those read.
local function watch(track, column)
    watched, steady, editing = watched + 1, steady + 1, isEditing() and editedTicks or math.max(0, editing - 1);
    local isTake = engine.records(2);
    taken = taken or isTake;
    if watched % checkTicks ~= 0 then
        return;
    end
    local known, commands = instruments.known[track.Name.value], mpc.commandManager.NumCommands();
    local before = changes;
    changes = commands;
    if commands ~= before then
        steady = 0;
    end
    if known == nil or known.notes == nil or isTake then
        return;
    elseif commands < before or commands > before and editing > 0 then
        known.heard, known.misses = false, 0;
    end
    local matrix = mpc.clipMatrix;
    if matrix.GetSelectedClipColumn() ~= column then
        return;
    end
    local row = matrix.GetSelectedClipRow();
    local clip = row > 0 and known.notes.rows[row] or row == 0 and arrangementOf(known, column) or nil;
    local size = matrix.selectedClip.events.GetSize();
    if size == (clip ~= nil and clip.count or 0) then
        known.sizes[row] = nil;
    elseif known.sizes[row] ~= size then                 -- each size asks for one read
        known.sizes[row] = size;
        known.heard, known.misses, known.sooner = false, 0, taken;
    end
    taken = false;
end

-- Whether to read the notes of the current track now, as far as the MPC is concerned.
function keyLights.wantNotes(known)
    return options.keys ~= setup.keysOff and not (editors[mpc.engineMode.CurrentMode.value] and not known.sooner and
        (steady < handsOffTicks or known.notes ~= nil and not mpc.sequencer.Playing.value)) and not engine.records(2);
end

-- Whether a pad is held. A hit can get lost while the MPC saves, so ask right before, and not in each tick: it takes long.
function keyLights.padIsHeld()
    for pad = 1, 16 do
        if mpc.controlSurface.pads.IsPressed(pad) then
            return true;
        end
    end
    return false;
end

-- Each tick, before the key lights are sent.
function keyLights.follow()
    local track, column = currentNormalTrack();
    local before = keyLights.sounding();
    if track ~= nil then
        watch(track, column);
    end
    sounds, soundsFor = nil, nil;
    local known = track ~= nil and instruments.known[track.Name.value] or nil;
    if not mpc.sequencer.Playing.value then
        runs, wasPlaying, lastPulse = {}, false, nil;
        if known ~= nil and known.notes ~= nil then
            sounds, soundsFor = {}, track.Name.value;
        end
        return;
    end
    local pulse, ms, guessed = engine.playhead();
    local perMs = engine.get("speed", 20) * pulsesPerQuarter / 60000;
    local stands = pulse == lastPulse;                   -- in a count-in
    followClips(pulse, movedSince(pulse, ms, perMs), (effects.connected and lateMs or restLateMs) * perMs);
    local inSequence = placeInSequence(pulse, guessed);
    wasPlaying, lastPulse, lastMs = true, pulse, ms;
    if known == nil or known.notes == nil then
        return;
    end
    sounds, soundsFor = {}, track.Name.value;
    local since = (kompleteKontrolS61Controls.timer.Now() - ms) & 0xFFFFFFFF;            -- the MPC played on
    local run, ahead = runs[column], (aheadMs + (since < tickMs and since or 0)) * perMs;
    if run == nil or run.row == nil or stands or track.Mute.value then
        return;
    elseif run.row == 0 then
        local clip, place = arrangementOf(known, column), (inSequence or 0) + ahead;
        local ownLength = mpc.tracks.GetTrackIndependentLength(track.Name.value) or -1;
        if ownLength > 0 then
            place = place % ownLength;
        end
        sounds = clip ~= nil and inSequence ~= nil and notesAt(clip, place, perMs) or sounds;
    elseif run.at ~= nil and known.notes.rows[run.row] ~= nil then
        local clip = known.notes.rows[run.row];
        sounds = notesAt(clip, placeIn(clip, run.at + ahead), perMs);
    end
    local new, several = nil, false;
    for note in pairs(sounds) do
        if before ~= nil and not before[note] then
            new, several = note, new ~= nil;
        end
    end
    if new ~= nil and not several then
        keyLights.noteStarts(new);
    end
end

-- The names for one track, and a line to spell one. line: where to go back to in the list of tracks.
function instruments.openNames(at, line)
    local track = naming.trackAt(at);
    if track == nil or effects.loading or working then
        return;
    end
    local was, taken, number = track.Name.value, naming.taken(at), line ~= nil and "Track " .. at + 1 or track.Name.value;
    local home, color, letters = mpc.tracks.currentTrack.Index.value, hexColor(track.Colour.value), nil;
    -- The list and the letters close when another track is selected, or when this one is named on the MPC.
    local function stays()
        local now = naming.trackAt(at);
        return now ~= nil and now.Name.value == was and mpc.tracks.currentTrack.Index.value == home;
    end
    local function give(base)
        local now, text = naming.trackAt(at), naming.free(base, naming.taken(at));
        if effects.isRecording() then                    -- the name would go with the take when that is undone
            if tools.isTyping() then
                letters.hint = "Not while recording. Stop, then DONE again.";
            else
                tools.close();
                show(number, "not while recording");
            end
            return;
        end
        tools.close();
        if now == nil or now.Name.value ~= was then
            show(number, "has changed, not named");
        elseif text ~= was and not pcall(instruments.writeName, now, text) then
            show(number, "cannot be named");
        else
            naming.renamed(was, now.Name.value);
            naming.seen = nil;
            show(number, "is " .. now.Name.value);
        end
    end
    local undoes = "Undo brings the old name back.";
    local lines = { { "Another name...", "OPEN", "Letter by letter, with the encoder.", undoes, into = function()
        letters = tools.letters("Name", was, was, give, undoes);
        letters.color, letters.stays = color, stays;
        return letters;
    end } };
    for _, group in ipairs(naming.order[track.Type.value] or naming.others) do
        for _, base in ipairs(group) do
            local text = naming.free(base, taken);
            lines[#lines + 1] = { text, "NAME IT", text ~= base and base .. " is taken, so this one gets a number." or "Now: " .. was, undoes,
                run = function() give(base); end };
        end
    end
    tools.openList({ title = "Name", name = was, lines = lines, pick = 2, color = color, stays = stays,
        back = line ~= nil and function() instruments.openTracks(line); end or nil });
end

local function readPlays(from, last, picked)
    local matrix = mpc.clipMatrix;
    if seeks ~= nil and seeks.at == picked and plays[picked] ~= 0 then
        -- The one with the frame is away from the arrangement: look for its clip, row by row.
        if seeks.row < matrix.GetRows() then
            local there = matrix.HasClip(picked, seeks.row) and not matrix.ClipIsStopped(picked, seeks.row);
            seeks.row, plays[picked] = there and math.huge or seeks.row + 1, there and seeks.row or plays[picked];
            return;
        elseif seeks.row ~= math.huge then
            seeks.row, plays[picked] = math.huge, -1;
        end
    elseif plays[picked] ~= nil and plays[picked] ~= 0 then
        seeks = { at = picked, row = 1 };
        return;
    end
    playsTurn = playsTurn + 1;
    local at = from + playsTurn % math.max(1, last - from + 1);
    local away = matrix.ClipIsStopped(at, 0);
    if not away then
        plays[at] = 0;
    elseif plays[at] == nil or plays[at] == 0 then
        plays[at] = -1;
        seeks = nil;
    end
end

local typeLetters = { Drum = "D", Keygroup = "K", Plugin = "P", Audio = "A", MIDI = "M", CV = "V" };
-- Color, type and what it is set to, then its number and name: page_question in helper/screens.c takes it apart.
local function trackRow(at)
    local track = mpc.tracks.normalTracks[at];
    return hexColor(track.Colour.value) .. (typeLetters[track.Type.value] or "-") .. (track.Mute.value and "m" or "") .. (track.Solo.value and "s" or "") ..
        (track.RecArm.value and "a" or "") .. ((plays[at] or 0) ~= 0 and "c" or "") .. "|" .. at + 1 .. "  " .. track.Name.value;
end

-- Only the selected track tells the name of its preset.
local function trackSound(track, at)
    local kind, current = track.Type.value, mpc.tracks.currentTrack;
    local preset = kind == "Plugin" and at == current.Index.value and current.PluginPresetName.value or "";
    return kind .. (preset ~= "" and ", " .. preset or "");
end

local function trackLevel(track)
    local pan = kompleteKontrolS61.PanText(track);
    return kompleteKontrolS61.VolumeText(track) .. (pan == "" and "" or ", pan " .. (pan == 0 and "C" or pan < 0 and "L" .. -pan or "R" .. pan));
end

-- The encoder pushed: open the list, or take the line marked in it.
function instruments.push()
    if not instruments.open then
        openFiles();
    elseif job ~= nil then
        return;
    elseif instruments.open == "remove" then
        if pick == 2 and hasClips(index) then
            show("Remove track", "it has clips, use the MPC");  -- MPC 3.11 crashes when a script does it
        elseif pick == 2 then
            removeIt();
        else
            close();
        end
    elseif instruments.open == "tracks" then
        local count, removes = trackLines();
        if not isThere() then
            close();
        elseif pick == count + 1 then
            close();
            instruments.openNames(index, count + 1);
        elseif pick > count then
            if removes then
                instruments.open, pick = "remove", 1;    -- the question starts on "Keep it"
            end
        else
            local places = pick - 1 - index;
            close();
            if places ~= 0 and kompleteKontrolS61 ~= nil then
                kompleteKontrolS61.StepTrack(places);
            end
        end
    elseif instruments.open == "types" then
        if pick == from then
            close();
            return;
        elseif not isThere() then
            close();
            return;
        end
        job = { to = types[pick], path = folder .. types[pick].name .. ".xpm" };
        goTo("write");
        tell("Y", pick - 1);
        kompleteKontrolS61Controls.ShowMessage(name, "changing");
    else
        job = {};
        goTo("chosen");
        pushes = pushes % 32 + 1;
        tell("P", pushes);
    end
end

function instruments.turn(count)
    if job ~= nil then
        return;
    elseif instruments.tabs[instruments.open] ~= nil then
        tell("T", count);
    else
        local last = 2;
        if instruments.open == "types" then
            last = #types;
        elseif instruments.open == "tracks" then
            local tracks, removes = trackLines();
            last = tracks + (removes and 2 or 1);
        end
        pick = math.max(1, math.min(pick + count, last));
    end
end

function instruments.step(note)
    if job ~= nil and job.step == "open" and note == cursorLeftNote then
        job = nil;
        close();
    elseif job ~= nil then
        return;
    elseif instruments.tabs[instruments.open] == nil then
        if note == cursorLeftNote then
            close();
        elseif note == cursorRightNote and instruments.open == "tracks" then
            if pick > trackLines() then
                instruments.push();                      -- the last lines go in
            elseif isThere() then
                local line = pick;
                close();
                instruments.openNames(line - 1, line);
            end
        elseif note ~= cursorRightNote then
            local lines = instruments.open == "tracks" and instruments.rows or 1;      -- faster in a list that can be long
            instruments.turn(note == cursorUpNote and -lines or lines);
        end
    elseif note == cursorUpNote or note == cursorDownNote then
        tell("T", note == cursorUpNote and -rowsPerPush or rowsPerPush);
    else
        tell(note == cursorLeftNote and "L" or "R");
    end
end

-- F1-F3 in the list.
function instruments.showTab(number)
    if job == nil and number < (instruments.tabs[instruments.open] or 0) then
        tell("F", number);
    end
end

-- The texts of the list of types, or of the question.
function instruments.update()
    local lines, push, title, stays, goes, first, second = {}, "CLOSE", "", "", "", "", "";
    local top, now = 0, "";                              -- the line above the first one shown; the line marked NOW
    local captions = { "STAYS", "GOES" };
    if instruments.open == "tracks" then
        local count, removes = trackLines();
        local all = count + (removes and 2 or 1);
        pick = math.max(1, math.min(pick, all));         -- a track can go meanwhile
        -- The list moves with the frame, which stays off the first and last row while there is more.
        instruments.top = math.max(pick - instruments.rows + (pick < all and 1 or 0), math.min(instruments.top or 0, pick - (pick > 1 and 2 or 1)));
        instruments.top = math.max(0, math.min(instruments.top, all - instruments.rows));
        top = instruments.top;
        for row = 1, instruments.rows do
            local line = top + row;
            lines[row] = line <= count and trackRow(line - 1) or line == count + 1 and "Name " .. name .. "..." or
                line == all and removes and "Remove " .. name .. "..." or nil;
        end
        if count > 0 then
            readPlays(math.min(top, count - 1), math.min(top + instruments.rows, count) - 1, math.min(pick, count) - 1);
        end
        now = index - top >= 0 and index - top < instruments.rows and index - top or "";
        if pick == count + 1 then
            title, push = "Track " .. index + 1 .. ", " .. name, "OPEN";
            first, second = "From a list, or letter by letter.", "";
        elseif pick > count then
            title, push = "Track " .. index + 1 .. ", " .. name, "REMOVE...";
            first, second = "Asks before it removes the track.", "";
        else
            title = "Track " .. pick .. ", " .. mpc.tracks.normalTracks[pick - 1].Name.value;
            push = pick - 1 == index and "CLOSE" or "SELECT";
            local track, row = mpc.tracks.normalTracks[pick - 1], plays[pick - 1] or 0;
            captions, stays, goes = { "SOUND", "LEVEL" }, trackSound(track, pick - 1), trackLevel(track);
            first = row == 0 and "Plays the arrangement." or row > 0 and "Plays a clip, row " .. row .. "." or "Plays neither a clip nor the arrangement.";
            second = pick - 1 == index and "The current track." or "";
        end
    elseif instruments.open == "remove" then
        lines = { "Keep it", "Remove " .. name };
        title = "Track " .. index + 1 .. ", " .. name;
        if pick == 2 and hasClips(index) then
            push, first, second = "", "It has clips. Removing it from here can", "crash the MPC, so remove it on the MPC.";
        elseif pick == 2 then
            push, first, second = "REMOVE", "Its notes and sound go with it.", "Undo brings the whole track back.";
        else
            first = "Nothing changes.";
        end
    else
        local old, new = types[from], types[pick];
        for i, entry in ipairs(types) do
            lines[i] = entry.name;
        end
        title = old == new and new.name or old.name .. " to " .. new.name;
        if job ~= nil then
            push, first = "", "Changing...";
        elseif old == new then
            first = "Nothing changes.";
        else
            push = "CHANGE";
            local both, notes = old.sound and new.sound, old.name ~= "Audio" and new.name ~= "Audio";
            stays = (notes and "Notes, name" or "Name") .. (both and ", volume, pan, sends, effects" or ", color, mute");
            goes = old.own;
            if new.name == "Audio" then
                goes = "The notes and " .. string.lower(string.sub(goes, 1, 1)) .. string.sub(goes, 2);
                first, second = "Audio tracks can't hold notes.", hasClips(index) and "With clips, Undo can crash the MPC." or "Undo brings everything back.";
            else
                first = hasClips(index) and "With clips, Undo can crash the MPC." or "Undo brings everything back.";
            end
            if old.sound and not new.sound then
                goes = goes .. ", volume, pan, sends, effects";
            end
        end
    end
    for i = 1, 12 do
        setText(slots.choice + i - 1, lines[i] or "");
    end
    setText(slots.title, instruments.open == "remove" and "Remove track" or instruments.open == "tracks" and "Tracks" or "Track type");
    setText(slots.choiceNow, instruments.open == "types" and from ~= nil and from - 1 or now);
    setText(slots.choicePick, pick - 1 - top);
    setText(slots.popup, title);
    setText(slots.option, stays ~= "" and captions[1] or "");
    setText(slots.optionValue, stays);
    setText(slots.option + 1, goes ~= "" and captions[2] or "");
    setText(slots.optionValue + 1, goes);
    setText(slots.hint, first);
    setText(slots.hint + 1, second);
    setText(slots.button, push);
end

end)();

------------------------------------------ NOTES ----------------------------------------------

-- The Notes page: the notes and the automation of the selected clip, or of the arrangement when no clip is
-- selected. Scripts can change events but not read them. So the MPC saves the track to a file, once, and the
-- helper reads that (see helper/notes.c). From then on the list here follows from the changes made here. It is
-- read again when the MPC's own number of events or of changes tells that something else changed them.
--
-- An event is changed through the text that the MPC gave for it. For one that was not made here, the same
-- event is made once more and taken back at once: its text then works for the one that is there. It has to be
-- the same in everything, because Undo puts back what the text says: so it gets the ratchet and the modifiers too.
-- Scripts cannot mute a note, so muted ones stay as they are.
--
-- In a function of its own, because Lua allows 200 local names in each.
(function()

local trackFile, notesFile = "/tmp/s61fx/track", "/tmp/s61fx/notes.lua";       -- must match helper/notes.h
local read, readFailed = 80, 81;                         -- answers of the helper
notes.firstAnswer = read;
local answerTicks = 80;
local restTicks = 8;                                     -- another clip or track is read after this rest
local lookTicks = 10;                                    -- how often to look for changes made elsewhere
local quietTicks = 30;                                   -- how long the MPC must be left alone before it is read again
local settleTicks = 12;                                  -- a change is made once its knob has rested this long, and this
                                                         -- long after the one before: the MPC makes one Undo step
                                                         -- of changes that come faster
local workMs = 40;                                       -- a long change goes on in the next tick
local mostEvents, mostSteps = 256, 400;                  -- in one change. The MPC keeps the last 512 steps of Undo
local clicksPerStep = 6;
local headKnob = 5;                                      -- moves the playhead, counted from 0
-- The number of a modifier in the MPC's files, and its name for scripts.
local modifierNames = {
    [0] = "Tuning (coarse)", "Tuning (fine)", "Cutoff", "Resonance", "Filter Env Amount", "Pan", "Level", "Env Attack", "Env Decay",
    "Env Release", [14] = "Sample Layer", [15] = "Sample Slice",
};
local rollWidth = 896;                                   -- these must match helper/screens.c
local rollSlots, notesPerSlot, pointsPerSlot = 24, 7, 9;
local ticksPerPulse = 10;
local chordPulses = 60;                                  -- notes this close together are one chord

local note, chord, bars, all = 1, 2, 3, 4;               -- what a change is for
local scopeNames = { "NOTE", "CHORD", "BARS", "ALL" };
local steps = {
    { "1/4", 960 }, { "1/8", 480 }, { "1/8T", 320 }, { "1/16", 240 }, { "1/16T", 160 }, { "1/32", 120 }, { "1/64", 60 }, { "TICK", 10 },
};
local barCounts = { 1, 2, 4, 8 };
local rowCounts = { 13, 18, 26, 32, 43 };
local letters = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

-- Automation as the MPC records it: what it belongs to (257 = the mixer, 256 = the plugin, 0-127 = a pad) and
-- the number of the parameter.
local mixer, plugin, pluginFirst = 257, 256, 4096;
local mixerParameters = { { 7, "Volume" }, { 10, "Pan" }, { 91, "Send 1" }, { 92, "Send 2" }, { 93, "Send 3" }, { 94, "Send 4" }, { 256, "Mute" } };

local clip;                                              -- what the helper read: from, to, beats, beat, others
local list, points;                                      -- the events, in order: { t, n, v, l, p, r } and { t, owner, parameter, v }
local padOf;                                             -- note -> pad of a drum track, or nil
local noteOf;                                            -- pad -> note
local parameters;                                        -- of the track: { owner, parameter, name }
local at;                                                -- whose clip it is: track, name, column, row
local count, commands;                                   -- how many events and changes the MPC has, as far as known
local state;                                             -- "rest" (nothing read yet), "asked", "ready", "none" (see why)
local why, todo;                                         -- why not, and what helps
local wait;                                              -- ticks until the next read, or for the helper's answer
local tried;                                             -- the helper found no file: this is the second time
local stale;                                             -- something else changed the events
local now;                                               -- the note that the frame is on
local place;                                             -- the time where a new note or point goes
local first, barsShown;                                  -- the first bar shown, from 0, and an index of barCounts
local step, scope, velocity;                             -- step is an index of steps
local adding, asking;                                    -- asking = what to delete, with keep = true while "Keep it" is marked
local lines, parameter;                                  -- the page shows automation, and of which parameter
local noNotes;                                           -- an audio track has automation only
local clicks;                                            -- knob -> clicks not used yet
local edit;                                              -- a change that a knob makes: see begin
local work;                                              -- a change that the MPC makes: see start
local rested, added;                                     -- ticks since the last change on the MPC, and whether that only
                                                         -- added notes: these are always steps of their own
local history, redo;                                     -- the changes made here, to take each back as a whole, and
                                                         -- whether the MPC could redo something
local still, drew = 0, false;                            -- ticks since anything changed, and whether the last one drew
local stateBefore = "";                                  -- the state then
local played;                                            -- keys played while adding notes
local look;

function notes.reset()
    notes.open = false;
    clip, list, points, at, edit, work, asking, now = nil, {}, {}, nil, nil, nil, nil, nil;
    history, redo, played, rested, added, tried = {}, false, {}, settleTicks, false, false;
    padOf, noteOf, parameters = nil, {}, {};
    count, commands, state, why, wait, stale = 0, 0, "rest", "", 1, false;
    place, first, barsShown, step, scope, velocity = 0, 0, 2, 4, note, 100 / 127;
    adding, lines, noNotes, parameter, clicks, look = false, false, false, 1, {}, 0;
end

local function events()
    return mpc.clipMatrix.selectedClip.events;
end

local function round(value)
    return math.floor(value + 0.5);
end

local function barLength()
    return clip.beats * clip.beat;
end

local function shownLength()
    return barCounts[barsShown] * barLength();
end

local function shownFrom()
    return clip.from + first * barLength();
end

local function noteName(number)
    local pad = padOf ~= nil and padOf[number] or nil;
    if pad ~= nil then
        return string.format("%s%02d", string.char(65 + pad // 16), pad % 16 + 1);
    end
    return letters[number % 12 + 1] .. number // 12 - 2;
end

local function timeText(time)
    local pulses = time - clip.from;
    return string.format("%d.%d.%s", pulses // barLength() + 1, pulses % barLength() // clip.beat + 1, display.ticksText(pulses % clip.beat));
end

------------------- which clip, and reading it

-- Whose events the page would change now, or nil and why not.
local function findPlace()
    local track, index = currentNormalTrack();
    if track == nil then
        return nil, "Select a track that plays notes.";
    end
    for i = 0, mpc.tracks.normalTracks.Count.value - 1 do
        if i ~= index and mpc.tracks.normalTracks[i].Name.value == track.Name.value then
            return nil, "Two tracks have this name.";            -- the MPC finds the track to save by its name
        end
    end
    local matrix = mpc.clipMatrix;
    local column, row = matrix.GetSelectedClipColumn(), matrix.GetSelectedClipRow();
    if column ~= index then
        return nil, "Select a clip on this track.";
    elseif row > 0 and not matrix.HasClip(column, row) then
        return nil, "There is no clip in this slot.";
    end
    return { track = index, name = track.Name.value, column = column, row = row };
end

local function samePlace(other)
    if at == nil or other == nil then
        return at == other;
    end
    return at.track == other.track and at.name == other.name and at.row == other.row;
end

local function isRecording()
    return engine.records(1);
end

local function byTime(a, b)
    if a.t ~= b.t then
        return a.t < b.t;
    end
    return (a.n or 0) < (b.n or 0);
end

local function copyOf(events)
    local copy = {};
    for i, event in ipairs(events) do
        copy[i] = { t = event.t, n = event.n, v = event.v, l = event.l, p = event.p, r = event.r, more = event.more,
            owner = event.owner, number = event.number, added = event.added };
    end
    return copy;
end

function notes.renamed(was, now)
    if at ~= nil and at.name == was then
        at.name = now;                                   -- it is read again, and the frame stays
    end
end

local function snapshot()
    return { list = copyOf(list), points = copyOf(points), count = count, at = at, time = now ~= nil and now.t, note = now ~= nil and now.n };
end

local function none(reason, help)
    todo = help;
    state, why, clip, list, points, now, adding, asking, edit, work = "none", reason, nil, {}, {}, nil, false, nil, nil, nil;
end

local function startReading()
    local found, reason = findPlace();
    if found == nil then
        at = nil;
        none(reason);
        return;
    elseif isRecording() then
        if state ~= "ready" or not samePlace(found) then
            none("Recording. The notes show when it stops.");
        end
        stale, wait = true, lookTicks;
        return;
    elseif not effects.connected then
        none("The keyboard is not connected.");
        return;
    end
    local again = samePlace(found);
    at, stale = found, false;
    if not again then
        now, place, first, adding = nil, 0, 0, false;
    end
    count = events().GetSize();
    if mpc.commandManager.NumCommands() ~= commands or mpc.commandManager.CanRedo() ~= redo then
        history = {};
    end
    commands, redo, edit, work, asking, played = mpc.commandManager.NumCommands(), mpc.commandManager.CanRedo(), nil, nil, nil, {};
    state, wait = "asked", answerTicks;
    if effects.run(mpc.project.SaveTrack, found.name, trackFile) then
        effects.tell("W", found.row // 64, found.row % 64);
    else
        none("The MPC cannot save this track.");
    end
end

local function findParameters(names, kind)
    parameters = {};
    local known = {};
    local function add(owner, number, name, property)
        local key = owner .. " " .. number;
        if known[key] == nil then
            known[key] = true;
            table.insert(parameters, { owner = owner, number = number, name = name, property = property });
        end
    end
    if kind ~= 4 then                                    -- a MIDI track has controllers with these numbers
        for _, one in ipairs(mixerParameters) do
            add(mixer, one[1], one[2], (string.gsub(one[2], " ", "")));
        end
    end
    for i = 1, #names, 2 do
        add(kind == 3 and plugin or mixer, names[i] + (kind == 3 and pluginFirst or 0), names[i + 1]);
    end
    for _, point in ipairs(points) do                    -- the rest of what the clip has
        local pad = point.owner < 128 and string.format("%s%02d ", string.char(65 + point.owner // 16), point.owner % 16 + 1) or "";
        add(point.owner, point.number, pad .. "Parameter " .. point.number);
    end
    parameter = math.min(parameter, #parameters);
end

local function parameterNow()
    return parameters[parameter] or { owner = mixer, number = 7, name = "Volume" };
end

-- The points of the parameter shown.
local function pointsNow()
    local one, found = parameterNow(), {};
    for _, point in ipairs(points) do
        if point.owner == one.owner and point.number == one.number then
            table.insert(found, point);
        end
    end
    return found;
end

local function nearest(time)
    local best;
    for _, one in ipairs(list) do
        if best == nil or math.abs(one.t - time) < math.abs(best.t - time) then
            best = one;
        end
    end
    return best;
end

-- Show the bars that hold a time.
local function reveal(time)
    local bar, shown = (time - clip.from) // barLength(), barCounts[barsShown];
    if bar < first or bar >= first + shown then
        first = bar // shown * shown;
    end
end

local function sameNotes(one, other)
    return one.to == other.to and table.concat(one.notes, " ") == table.concat(other.notes, " ") and
        table.concat(one.automation, " ") == table.concat(other.automation, " ");
end

function notes.answered(answer)
    if state ~= "asked" then
        return;
    end
    local ok, file = pcall(dofile, notesFile);
    if answer == readFailed and not tried then
        state, wait, tried = "rest", restTicks, true;    -- once more
        return;
    end
    tried = false;
    if answer ~= read or not ok or type(file) ~= "table" then
        none("The notes cannot be read.");
        return;
    end
    -- Of the arrangement, the file has the clips of all sequences. If the S61 cannot tell which one is current, the
    -- number of events does.
    local found, twins;
    local current, last = at.row == 0 and sequences.current() or nil, mpc.sequencer.GetEndOrLoop();
    for _, one in ipairs(file.clips) do
        if #one.notes // 7 + #one.automation // 6 + one.others == count then
            if one.key == current then
                found, twins = one, false;
                break;
            end
            twins = twins or found ~= nil and count > 0 and not sameNotes(found, one);
            found = (found == nil or count == 0 and found.to ~= last and one.to == last) and one or found;
        end
    end
    if twins then
        none("Not sure which sequence this is", "Press Instance, then Pattern");
        return;
    end
    if found == nil and events().GetSize() ~= count then
        state, wait = "rest", quietTicks;                -- they changed meanwhile: once more
        return;
    elseif found == nil then
        none("The notes cannot be read.");
        return;
    end
    clip, list, points = found, {}, {};
    for i = 1, #found.notes, 7 do
        local n = found.notes;
        table.insert(list, { t = n[i], n = n[i + 1], v = n[i + 2], l = n[i + 3], p = n[i + 4], r = n[i + 5], more = n[i + 6] });
    end
    for i = 1, #found.automation, 6 do
        local a = found.automation;
        if a[i + 1] == 2 then                            -- the kind that the MPC records. Others stay as they are
            table.insert(points, { t = a[i], owner = a[i + 2], number = a[i + 3], v = a[i + 4], added = a[i + 5] == 1 });
        else
            clip.others = clip.others + 1;
        end
    end
    table.sort(list, byTime);
    table.sort(points, byTime);
    padOf, noteOf = nil, {};
    if file.pads ~= nil then
        padOf = {};
        for i, number in ipairs(file.pads) do
            if number >= 0 and padOf[number] == nil then
                padOf[number] = i - 1;
                noteOf[i - 1] = number;
            end
        end
    end
    findParameters(file.names, file.type);
    if noNotes ~= (file.type == 6) then
        noNotes = not noNotes;
        lines = noNotes;
        scope = scope == chord and note or scope;
    end
    state = "ready";
    place = math.max(clip.from, math.min(place, clip.to - 1));
    now = nearest(now ~= nil and now.t or place);
    if now ~= nil and not lines then
        place = now.t;
    end
    first = math.min(first, math.max(0, (clip.to - clip.from - 1) // barLength()));
    reveal(place);
end

------------------- what a change is for

-- The marked events: of the notes, or of the automation shown.
local function marked()
    local found, from = {}, shownFrom();
    for _, one in ipairs(lines and pointsNow() or list) do
        local is = scope == all;
        if scope == bars then
            is = one.t >= from and one.t < from + shownLength();
        elseif lines and scope < bars then
            is = one.t == place;
        elseif scope == note then
            is = one == now;
        elseif scope == chord then
            is = now ~= nil and math.abs(one.t - now.t) <= chordPulses;
        end
        if is and not one.added then
            table.insert(found, one);
        end
    end
    return found;
end

local function noteAt(time, number)
    for _, one in ipairs(list) do
        if one.t == time and one.n == number then
            return one;
        end
    end
    return nil;
end

local function what(events)
    local kind = lines and "point" or "note";
    return #events == 1 and "1 " .. kind or #events .. " " .. kind .. "s";
end

------------------- changing events

-- Put the list back as it was.
local function restore(before)
    list, points, now = before.list, before.points, nil;
    if before.time then
        now = noteAt(before.time, before.note) or nearest(before.time);
    end
end

-- Read all of it again, soon.
local function readAgain()
    stale, wait = true, 1;
end

-- Whether the clip is still the one shown, with what is shown. Asked right before every change.
local function ready()
    if state ~= "ready" or work ~= nil then
        return false;
    elseif isRecording() then
        show("Notes", "not while recording");
        return false;
    elseif mpc.engineMode.CurrentPopup.value ~= "No Popup" then
        show("Notes", "close the MPC's window first");
        return false;
    elseif stale or not samePlace(findPlace()) or events().GetSize() ~= count or mpc.commandManager.NumCommands() ~= commands then
        readAgain();
        show("Notes", "changed on the MPC, reading again");
        return false;
    end
    return true;
end

-- Have the MPC make a change: a list of functions, one after the other, over several ticks if it takes long.
-- Each returns how many steps of Undo it was.
local function start(jobs, before, done, adds)
    work = { jobs = jobs, at = 1, steps = 0, before = before, done = done, adds = adds };
end

local function finish(good)
    local done = work;
    work, rested, added = nil, 0, work.adds;
    commands, redo = mpc.commandManager.NumCommands(), mpc.commandManager.CanRedo();
    local size = events().GetSize();
    if done.steps > 0 then
        done.before.steps = done.steps;
        if commands < 512 then                           -- the MPC counts no further, see notes.undo
            table.insert(history, done.before);
        else
            history = {};
        end
        if #history > 50 then
            table.remove(history, 1);
        end
    end
    if not good then
        show("Notes", "the MPC did not take it");
        readAgain();
        return;
    end
    if done.done ~= nil then
        done.done();
    end
    table.sort(list, byTime);
    table.sort(points, byTime);
    if size ~= #list + #points + clip.others then
        readAgain();
    end
    count = size;
end

local function goOn()
    local started = kompleteKontrolS61Controls.timer.Now();
    local steps = mpc.commandManager.NumCommands();
    if not samePlace(findPlace()) or isRecording() or work.count ~= nil and work.count ~= steps then
        local others = work.count ~= nil and work.count ~= steps;
        finish(false);
        if others then
            history = {};                                -- something else was changed in between
        end
        return;
    end
    while work.at <= #work.jobs do
        local this = work;
        local ok, steps = pcall(work.jobs[work.at]);
        if work ~= this then
            return;                                      -- the MPC ran our timer meanwhile, and that ended it
        elseif not ok then
            finish(false);
            return;
        end
        work.steps, work.at = work.steps + (steps or 0), work.at + 1;
        if (kompleteKontrolS61Controls.timer.Now() - started) & 0xFFFFFFFF > workMs then
            break;
        end
    end
    work.count = mpc.commandManager.NumCommands();
    if work.at > #work.jobs then
        finish(true);
    end
end

-- Whether a note has something besides its pitch, place, length, velocity and probability.
local function hasExtras(one)
    return type(one.more) == "string" or (one.r or 1) > 1;
end

-- How many calls withExtras makes.
local function extrasOf(one)
    local count = (one.r or 1) > 1 and 1 or 0;
    if type(one.more) == "string" then
        count = count + select(2, one.more:gsub("=", ""));
    end
    return count;
end

-- Give a note that was just made, in whichever list, the ratchet and the modifiers of another one. The answer is its
-- text.
local function withExtras(id, one, where)
    if (one.r or 1) > 1 then
        id = where.SetNoteRatchet(id, one.r);
    end
    if type(one.more) == "string" then
        for number, value in one.more:gmatch("(%d+)=([^;]+)") do
            id = where.SetNoteOnModifier(id, modifierNames[tonumber(number)], tonumber(value));
        end
    end
    return id;
end

-- The MPC's text for a note with extras. It has to be made away from the note: a copy that lies on it and has all of
-- the same makes the MPC take one for the other, and the note loses its extras. So it is made in the list that is
-- not heard, or, when that has events of its own, at a pitch that is free at that time and moved from there.
local function textWithExtras(one, was)
    local away, size = mpc.currentSequence.events, events().GetSize();
    local awaySize = away.GetSize();
    local ok, id = pcall(function()
        if awaySize == 0 then
            return withExtras(away.CreateNoteEvent(was.n, was.t, was.v, was.l, one.p or 100), one, away);
        end
        local free = 0;
        while noteAt(was.t, free) ~= nil or free == was.n do
            free = free + 1;
        end
        return events().SetNote(withExtras(events().CreateNoteEvent(free, was.t, was.v, was.l, one.p or 100), one, events()), was.n);
    end);
    for _ = 0, extrasOf(one) + 1 do
        if events().GetSize() == size and away.GetSize() == awaySize then
            break;
        end
        mpc.commandManager.Undo();
    end
    if not ok or events().GetSize() ~= size or away.GetSize() ~= awaySize then
        error("not taken");
    end
    return id;
end

-- Jobs that ask the MPC's text for notes that were not made here.
local function askTexts(jobs, notes)
    for _, one in ipairs(notes) do
        if one.id == nil then
            table.insert(jobs, function()
                local was = one.was or one;
                if hasExtras(one) then
                    one.id = textWithExtras(one, was);
                    return;
                end
                one.id = events().CreateNoteEvent(was.n, was.t, was.v, was.l, one.p or 100);
                mpc.commandManager.Undo();
            end);
        end
    end
end

-- Two notes at the same time and pitch: the MPC could take the wrong one.
local function hasTwin(notes)
    local seen = {};
    for _, one in ipairs(list) do
        local key = one.t .. " " .. one.n;
        seen[key] = (seen[key] or 0) + 1;
    end
    for _, one in ipairs(notes) do
        if one.n ~= nil and seen[one.t .. " " .. one.n] > 1 then
            show("Notes", "two are in one place, use the MPC");
            return true;
        end
    end
    return false;
end

-- Whether scripts cannot change these notes and bring them back.
local function staysAsItIs(notes)
    if hasTwin(notes) then
        return true;
    end
    for _, one in ipairs(notes) do
        if one.more == 1 or one.more == 2 then
            show("Notes", one.more == 1 and "one is muted, use the MPC" or "one has modifiers, use the MPC");
            return true;
        end
    end
    return false;
end

-- Automation has to be made in another list for that: here it would take the place of the point that is there.
local function createPoint(where, point)
    if point.owner < 128 then
        return where.CreateInstrumentAutomationEvent(point.owner, point.number, "", point.t, point.v);
    end
    return where.CreateProgramAutomationEvent(point.number, "", point.t, point.v);
end

local function removePoint(point)
    local size = events().GetSize();
    local text = createPoint(mpc.currentSequence.events, point);
    local same = events().GetSize() == size;
    mpc.commandManager.Undo();
    if not same then
        error("the lists are one");
    end
    events().DeleteEvent(text);
    return 1;
end

-- The order in which the changed notes can go to their places without meeting another one on the way, as
-- functions, or nil if there is none.
local function waysTo(changedNotes)
    local taken, ways, left = {}, {}, {};
    local function key(time, number) return time .. " " .. number; end
    for _, one in ipairs(list) do
        local was = one.was or one;
        taken[key(was.t, was.n)] = true;
    end
    for _, one in ipairs(changedNotes) do
        table.insert(left, one);
    end
    while #left > 0 do
        local stay = {};
        for _, one in ipairs(left) do
            local was = one.was;
            local from, to = key(was.t, was.n), key(one.t, one.n);
            local noteFirst, timeFirst = key(was.t, one.n), key(one.t, was.n);
            local function free(place) return place == from or place == to or not taken[place]; end
            if to ~= from and taken[to] or not free(noteFirst) and not free(timeFirst) then
                table.insert(stay, one);
            else
                taken[from], taken[to] = nil, true;
                local early = free(noteFirst);
                table.insert(ways, function()
                    local make = events();
                    if early and one.n ~= was.n then
                        one.id = make.SetNote(one.id, one.n);
                    end
                    if one.t ~= was.t then
                        one.id = make.MoveEvent(one.id, one.t);
                    end
                    if not early and one.n ~= was.n then
                        one.id = make.SetNote(one.id, one.n);
                    end
                    if one.v ~= was.v then
                        one.id = make.SetNoteVelocity(one.id, one.v);
                    end
                    if one.l ~= was.l or one.t ~= was.t then
                        one.id = make.SetEventEnd(one.id, one.t + one.l);
                    end
                    one.was = nil;
                end);
            end
        end
        if #stay == #left then
            return nil;
        end
        left = stay;
    end
    return ways;
end

-- A knob begins to change the marked events. What it does is shown at once and made on the MPC once the knob
-- rests, so that a turn is one step of Undo.
local function begin()
    if edit ~= nil and edit.over then
        return false;                                    -- the MPC gets that one first
    elseif edit ~= nil then
        edit.rest = settleTicks;
        return true;
    elseif not ready() then
        return false;
    end
    local chosen = marked();
    if #chosen > mostEvents then
        show("Notes", "too many at once, show fewer bars");
        return false;
    elseif staysAsItIs(chosen) then
        return false;
    end
    edit = { before = snapshot(), events = chosen, rest = settleTicks, lines = lines };
    return true;
end

-- Another note or other bars get marked: what the knob did before is over.
local function endEdit()
    if edit ~= nil then
        edit.over, edit.rest = true, 0;
    end
end

local function was(one)
    if one.was == nil then
        one.was = { t = one.t, n = one.n, v = one.v, l = one.l };
    end
    return one.was;
end

local function commit()
    local done, jobs, changedOnes = edit, {}, {};
    edit = nil;
    table.insert(done.events, done.start);
    table.sort(done.events, byTime);
    for _, one in ipairs(done.events) do
        local old = one.was;
        if one.new or old ~= nil and (old.t ~= one.t or old.n ~= one.n or old.v ~= one.v or old.l ~= one.l) then
            table.insert(changedOnes, one);
        else
            one.was = nil;
        end
    end
    if #changedOnes == 0 then
        return;
    elseif not ready() then
        restore(done.before);
        return;
    end
    if done.lines then
        -- All of the old ones first: a new one could replace one. The last ones first: when a parameter has no
        -- points the MPC takes the value of the next one that comes, or comes back, for the start.
        for i = #changedOnes, 1, -1 do
            local one = changedOnes[i];
            if one.was ~= nil then
                table.insert(jobs, function()
                    return removePoint({ t = one.was.t, owner = one.owner, number = one.number, v = one.was.v });
                end);
            end
        end
        for _, one in ipairs(changedOnes) do
            table.insert(jobs, function()
                createPoint(events(), one);
                one.was, one.new = nil, nil;
                return 1;
            end);
        end
    else
        local ways = waysTo(changedOnes);
        if ways == nil then
            restore(done.before);
            show("Notes", "other notes are in the way");
            return;
        end
        askTexts(jobs, changedOnes);
        table.insert(jobs, function()                    -- all in one go: the MPC makes one step of Undo of it
            for i, way in ipairs(ways) do
                if not pcall(way) then
                    if i > 1 then
                        mpc.commandManager.Undo();
                    end
                    error("not taken");
                end
            end
            return 1;
        end);
    end
    start(jobs, done.before);
end

------------------- the tools

-- By how much all the marked ones can change, so that none goes too far.
local function limit(chosen, name, by, low, high)
    for _, one in ipairs(chosen) do
        by = math.max(low - one[name], math.min(by, high - one[name]));
    end
    return by;
end

local function meetsAnother(chosen)
    local mine, places = {}, {};
    for _, one in ipairs(chosen) do
        mine[one] = true;
        places[one.t .. " " .. (one.n or "")] = true;
    end
    for _, one in ipairs(edit.lines and pointsNow() or list) do
        if not mine[one] and not one.added and places[one.t .. " " .. (one.n or "")] then
            return true;
        end
    end
    return false;
end

-- Change a value of the marked ones, and take that back if one would lie on another.
local function change(name, by)
    for _, one in ipairs(edit.events) do
        was(one);
        one[name] = one[name] + by;
    end
    if (name == "t" or name == "n") and meetsAnother(edit.events) then
        for _, one in ipairs(edit.events) do
            one[name] = one[name] - by;
        end
        show("Notes", edit.lines and "another point is there" or "another note is there");
        return false;
    end
    return true;
end

local function nothingMarked()
    if edit ~= nil and #edit.events > 0 then
        return false;
    end
    edit = nil;
    show(lines and "Automation" or "Notes", lines and "no point here" or "none marked");
    return true;
end

local function pitch(by)
    if not begin() or nothingMarked() then
        return;
    elseif padOf == nil then
        change("n", limit(edit.events, "n", by, 0, 127));
        return;
    end
    local pads, to = {}, {};                             -- on a drum track to another pad
    for i, one in ipairs(edit.events) do
        pads[i] = { pad = padOf[one.n] or -1 };
        if pads[i].pad < 0 then
            show("Notes", "a note has no pad");
            return;
        end
    end
    by = limit(pads, "pad", by, 0, 127);
    for i, one in ipairs(edit.events) do
        to[i] = noteOf[pads[i].pad + by];
        if to[i] == nil then
            return;
        end
        was(one);
    end
    local old = {};
    for i, one in ipairs(edit.events) do
        old[i], one.n = one.n, to[i];
    end
    if meetsAnother(edit.events) then
        for i, one in ipairs(edit.events) do
            one.n = old[i];
        end
        show("Notes", "another note is there");
    end
end

local function move(by)
    if not begin() or nothingMarked() then
        return;
    end
    by = limit(edit.events, "t", by * steps[step][2], clip.from, clip.to - ticksPerPulse);
    if by ~= 0 and change("t", by) and scope < bars then
        place = lines and place + by or now.t;
        reveal(place);
    end
end

local function lengthen(by)
    if not begin() or nothingMarked() then
        return;
    end
    for _, one in ipairs(edit.events) do
        was(one);
        local longest = math.max(one.l, clip.to - one.t);
        one.l = math.max(math.min(ticksPerPulse, one.l), math.min(one.l + by * steps[step][2], longest));
    end
end

local function louder(by)
    if adding then
        velocity = math.max(1, math.min(round(velocity * 127) + by, 127)) / 127;
        return;
    elseif not begin() or nothingMarked() then
        return;
    end
    for _, one in ipairs(edit.events) do
        was(one);
        one.v = math.max(1, math.min(round(one.v * 127) + by, 127)) / 127;
    end
end

-- What the parameter's line has at a time. Without points it is what the track has now, as far as scripts can
-- read that.
local function lineAt(time)
    local one = parameterNow();
    local setting = one.property and mpc.tracks.currentTrack[one.property] or nil;
    local value = setting ~= nil and setting.value or 0.5;
    value = value == true and 1 or value or 0;
    for i, point in ipairs(pointsNow()) do
        if i == 1 or point.t <= time then
            value = point.v;
        end
    end
    return value;
end

local function setValue(by)
    if not begin() then
        return;
    end
    local one = parameterNow();
    if #edit.events == 0 and scope < bars then
        local point = { t = place, owner = one.owner, number = one.number, v = lineAt(place), new = true };
        for i, other in ipairs(points) do                -- the one that the MPC adds at the start
            if other.t == place and other.owner == one.owner and other.number == one.number then
                point.was = { t = place, v = other.v };
                table.remove(points, i);
                break;
            end
        end
        edit.events = { point };
        if #pointsNow() == 0 and place > clip.from then
            -- The first one of all: the track keeps what it has until there. The MPC would take the new value
            -- from the start.
            edit.start = { t = clip.from, owner = one.owner, number = one.number, v = point.v, new = true };
            edit.follows = one.property == nil;          -- what a plugin has is not known
            table.insert(points, edit.start);
        end
        table.insert(points, point);
        table.sort(points, byTime);
    elseif nothingMarked() then
        return;
    end
    for _, point in ipairs(edit.events) do
        if not point.new then
            was(point);
        end
        if one.property == "Mute" then
            point.v = by > 0 and 1 or 0;
        else
            point.v = math.max(0, math.min(round(point.v * 100) + by, 100)) / 100;
        end
        if edit.follows then
            edit.start.v = point.v;
        end
    end
end

-- The deletion waits for an answer when it is for bars or the whole clip.
local function delete()
    local chosen = marked();
    if #chosen == 0 then
        show(lines and "Automation" or "Notes", lines and "no point here" or "none marked");
        return;
    elseif #chosen > mostSteps then
        show("Notes", "too many at once, show fewer bars");
        return;
    elseif staysAsItIs(chosen) or not ready() then
        return;
    end
    local jobs, before = {}, snapshot();
    if not lines then
        askTexts(jobs, chosen);
    end
    local gone = {};
    for i = #chosen, 1, -1 do                            -- the last ones first, see commit
        local one = chosen[i];
        gone[one] = true;
        table.insert(jobs, lines and function() return removePoint(one); end or function()
            events().DeleteEvent(one.id);
            return 1;
        end);
    end
    start(jobs, before, function()
        local from, stay = lines and points or list, {};
        for _, one in ipairs(from) do
            if not gone[one] then
                table.insert(stay, one);
            end
        end
        if lines then
            points = stay;
        else
            list, now = stay, nil;
            now = nearest(chosen[1].t);
            place = now ~= nil and now.t or place;
        end
        show(lines and parameterNow().name or "Notes", what(chosen) .. " deleted");
    end);
end

local function create(jobs, one)
    table.insert(jobs, function()
        one.id = events().CreateNoteEvent(one.n, one.t, one.v, one.l, one.p or 100);
        table.insert(list, one);
        if hasExtras(one) then
            local steps = mpc.commandManager.NumCommands();
            one.id = withExtras(one.id, one, events());
            steps = mpc.commandManager.NumCommands() - steps;
            return 1 + (steps > 0 and steps or extrasOf(one));   -- the count stands still once the history is full
        end
        return 1;
    end);
end

-- The bars shown once more, right behind them.
local function copyBars()
    local from, length = shownFrom(), shownLength();
    if from + length >= clip.to then
        show("Copy bars", "the clip ends here");
        return;
    elseif not ready() then
        return;
    end
    local jobs, before, simpler, needed = {}, snapshot(), false, 0;
    if lines then
        local one = parameterNow();
        for _, point in ipairs(pointsNow()) do
            local time, there = point.t + length, false;
            for _, other in ipairs(pointsNow()) do
                there = there or other.t == time and not other.added;
            end
            if not point.added and point.t >= from and point.t < from + length and time < clip.to and not there then
                table.insert(jobs, function()
                    local copy = { t = time, owner = one.owner, number = one.number, v = point.v };
                    createPoint(events(), copy);
                    table.insert(points, copy);
                    return 1;
                end);
            end
        end
    else
        for _, one in ipairs(list) do
            local time = one.t + length;
            if one.t >= from and one.t < from + length and time < clip.to and noteAt(time, one.n) == nil then
                simpler = simpler or one.more == 1 or one.more == 2;
                create(jobs, { t = time, n = one.n, v = one.v, l = math.min(one.l, clip.to - time), p = one.p, r = one.r,
                    more = type(one.more) == "string" and one.more or 0 });
                needed = needed + 1 + extrasOf(one);
            end
        end
    end
    if #jobs == 0 then
        show("Copy bars", "nothing to copy");
        return;
    elseif math.max(#jobs, needed) > mostSteps then
        show("Copy bars", "too many at once, show fewer bars");
        return;
    end
    local copied = #jobs;
    start(jobs, before, function()
        first = first + barCounts[barsShown];
        show("Copy bars", copied .. (lines and " points" or " notes") .. (simpler and ", none muted" or ""));
    end);
end

-- A key played while notes are added: a note at the frame.
function notes.keyPressed(number)
    if notes.open and adding and state == "ready" and buttonView() == "notes" then
        table.insert(played, number);
    end
end

local function addPlayed()
    local number = table.remove(played, 1);
    local there = noteAt(place, number);
    if there ~= nil then
        now = there;
        return;
    elseif padOf ~= nil and padOf[number] == nil then
        show("Notes", "no pad for this key");
        return;
    elseif not ready() then
        played = {};
        return;
    end
    local one = { t = place, n = number, v = velocity, l = math.min(steps[step][2], clip.to - place) };
    local jobs = {};
    local before = snapshot();
    create(jobs, one);
    start(jobs, before, function() now = one; end, true);
end

-- Take the last change made here back as a whole. Returns whether it did: not when something else was done
-- since then, on the MPC or here.
function notes.undo()
    if work ~= nil then
        return true;                                     -- it is not over yet
    elseif edit ~= nil then
        restore(edit.before);
        edit = nil;
        return true;
    end
    local last = history[#history];
    if last == nil or mpc.commandManager.NumCommands() ~= commands or mpc.commandManager.CanRedo() ~= redo then
        history = {};
        stale = true;
        return false;
    end
    table.remove(history);
    for _ = 1, last.steps do
        mpc.commandManager.Undo();
    end
    commands, redo, rested, added = mpc.commandManager.NumCommands(), mpc.commandManager.CanRedo(), 0, false;
    if samePlace(last.at) and state == "ready" then
        count = events().GetSize();
        restore(last);
        reveal(now ~= nil and now.t or place);
        if count ~= last.count then
            readAgain();
        end
    end
    show("Undo", last.steps == 1 and "1 step" or last.steps .. " steps");
    return true;
end

-- Something else may have changed the events, such as Redo.
function notes.changedElsewhere()
    stale, wait, history = true, restTicks, {};
end

------------------- the controls

function notes.jobs()
    if lines then
        return { "Place", "Point, bars, all", "Step", "Bars" };
    elseif adding then
        return { "Place", "Point, bars, all", "Step", "Bars" };
    end
    return { scope >= bars and "Bars" or scope == chord and "Chord" or "Note", "Note, chord, bars", "Step", "Bars" };
end

local function setScope(new)
    endEdit();
    scope = new;
    if lines and scope == chord then
        scope = note;
    end
end

local function stepBars(count)
    local last = math.max(0, (clip.to - clip.from - 1) // barLength());
    first = math.max(0, math.min(first + count, last));
    if lines or adding then
        place = math.max(clip.from, math.min(shownFrom() + (place - clip.from) % barLength(), clip.to - 1));
    elseif scope < bars then
        now = nearest(shownFrom());
        for _, one in ipairs(list) do                    -- the first one in these bars
            if one.t >= shownFrom() then
                now = one;
                break;
            end
        end
        place = now ~= nil and now.t or place;
    end
end

-- The place goes along the steps, and stops at each point on the way.
local function stepPlace(count)
    local by = steps[step][2];
    for _ = 1, math.abs(count) do
        local at = (place - clip.from) // by * by + clip.from;
        local to = count > 0 and at + by or at == place and at - by or at;
        for _, point in ipairs(lines and pointsNow() or {}) do
            if not point.added and (count > 0 and point.t > place and point.t < to or count < 0 and point.t < place and point.t > to) then
                to = point.t;
            end
        end
        if to >= clip.from and to < clip.to then
            place = to;
        end
    end
    reveal(place);
end

local function stepNote(count)
    if now == nil then
        return;
    end
    local index = 1;
    for i, one in ipairs(list) do
        index = one == now and i or index;
    end
    if scope == chord then
        for _ = 1, math.abs(count) do
            local by, start = count > 0 and 1 or -1, list[index].t;
            while list[index + by] ~= nil and math.abs(list[index].t - start) <= chordPulses do
                index = index + by;
            end
        end
    else
        index = math.max(1, math.min(index + count, #list));
    end
    now = list[index];
    place = now.t;
    reveal(place);
end

function notes.turn(count)
    if asking ~= nil then
        asking.keep = count < 0;
        return;
    elseif state ~= "ready" or work ~= nil then
        return;
    end
    endEdit();
    if lines or adding then
        stepPlace(count);
    elseif scope >= bars then
        stepBars(count);
    else
        table.sort(list, byTime);
        stepNote(count);
    end
end

local function answer()
    local keep = asking.keep;
    asking = nil;
    if not keep then
        delete();
    end
end

function notes.push()
    if asking ~= nil then
        answer();
    elseif state ~= "ready" or stale then
        readAgain();
        state = state == "none" and "rest" or state;
    elseif not adding then
        setScope(lines and scope == note and bars or scope % all + 1);
    end
end

function notes.step(note)
    if asking ~= nil then
        if note == cursorLeftNote then
            asking = nil;
        elseif note ~= cursorRightNote then
            asking.keep = note == cursorUpNote;
        end
    elseif state ~= "ready" then
        return;
    elseif note == cursorUpNote or note == cursorDownNote then
        step = math.max(1, math.min(step + (note == cursorUpNote and -1 or 1), #steps));
    else
        endEdit();
        stepBars((note == cursorLeftNote and -1 or 1) * barCounts[barsShown]);
    end
end

-- F1-F8, from 0.
function notes.pressed(position)
    if asking ~= nil then
        asking = nil;
        return;
    elseif state ~= "ready" or work ~= nil then
        return;
    end
    if position < 4 then
        adding = false;
        setScope(position + 1);
    elseif edit ~= nil then
        endEdit();                                       -- first this: press again
    elseif position == 4 and not lines then
        adding = not adding;
        played = {};
        if adding then
            scope = note;
            place = (place - clip.from) // steps[step][2] * steps[step][2] + clip.from;
        end
    elseif position == 5 then
        if scope < bars then
            delete();
        elseif #marked() == 0 then
            show(lines and "Automation" or "Notes", "nothing to delete");
        else
            asking = { keep = true };
        end
    elseif position == 6 then
        copyBars();
    elseif position == 7 and not noNotes then
        lines, adding = not lines, false;
        scope = lines and scope == chord and note or scope;
    end
end

function notes.light(position)
    local on = asking == nil and (adding and position == 4 or not adding and position + 1 == scope or lines and not noNotes and position == 7);
    return state == "ready" and asking == nil and colorLight(white, on) or off;
end

-- What the first four knobs do with notes.
local knobs = { pitch, move, lengthen, louder };
-- From beat to beat, or with Shift from step to step. The page follows.
local function moveHead(count)
    if at.row > 0 then
        return;                                          -- a clip starts from its own beginning
    elseif effects.isRecording() then
        show("Playhead", "not while recording");
        return;
    end
    local by = held[shiftNote] and steps[step][2] or math.max(steps[step][2], clip.beat);
    local pulse = (mpc.sequencer.Playing.value and mpc.sequencer.PlayheadPosition() or slow.pulse or clip.from) - clip.from;
    local grid = count > 0 and pulse // by or -(-pulse // by);
    pulse = clip.from + math.max(0, math.min((grid + count) * by, clip.to - clip.from));
    mpc.sequencer.JumpToPulse(pulse);
    slow.pulse = pulse;                                  -- so that the next count goes on from there
    slowTurn = 3;                                        -- read the position in the next tick
    reveal(math.min(pulse, clip.to - 1));
end

function notes.knobTurned(knob, count)
    if asking ~= nil or state ~= "ready" or work ~= nil then
        return;
    end
    clicks[knob] = (clicks[knob] or 0) + count;
    local fine = (knob == 3) and 2 or clicksPerStep;     -- velocity and values go faster
    local by = clicks[knob] >= 0 and clicks[knob] // fine or -(-clicks[knob] // fine);
    if by == 0 then
        return;
    end
    clicks[knob] = clicks[knob] - by * fine;
    if knob == 4 then
        step = math.max(1, math.min(step + by, #steps));
    elseif knob == headKnob then
        endEdit();
        moveHead(by);
    elseif knob == 7 then
        endEdit();
        barsShown = math.max(1, math.min(barsShown + by, #barCounts));
        first = first // barCounts[barsShown] * barCounts[barsShown];
        reveal(place);
    elseif lines then
        if knob == 0 then
            endEdit();
            parameter = math.max(1, math.min(parameter + by, #parameters));
        elseif knob == 1 then
            move(by);
        elseif knob == 3 then
            setValue(by);
        end
    elseif knob < 4 and (not adding or knob == 3) then
        knobs[knob + 1](by);
    end
end

function notes.show(on)
    if on and not notes.open then
        notes.open, state, wait, asking = true, "rest", 1, nil;
    elseif not on and notes.open then
        endEdit();
        notes.open, asking, adding = false, nil, false;
    end
end

function kompleteKontrolS61Controls.ShowNotes(on)
    notes.show(on == nil and not notes.open or on);
end

function notes.tick()
    local stateNow = state .. tostring(stale);
    still = (edit ~= nil or work ~= nil or not drew or stateNow ~= stateBefore) and 0 or still + 1;
    stateBefore, drew = stateNow, false;
    if edit ~= nil then
        edit.rest = edit.rest - 1;
        if edit.rest <= 0 and rested >= settleTicks and work == nil then
            commit();
        end
    end
    rested = rested + 1;
    if work == nil and #history > 0 and (mpc.commandManager.NumCommands() ~= commands or mpc.commandManager.CanRedo() ~= redo) then
        history = {};                                    -- something else was done or undone
    end
    if work ~= nil then
        if work.at > 1 or rested >= settleTicks or work.adds and added then
            goOn();
        end
        return;
    elseif not notes.open or edit ~= nil then
        return;
    elseif state == "asked" then
        wait = wait - 1;
        if wait <= 0 then
            none("The notes cannot be read.");
        end
        return;
    elseif state == "rest" or stale and (wait <= 1 or not mpc.sequencer.Playing.value) then
        wait = wait - 1;
        if wait <= 0 and mpc.engineMode.CurrentPopup.value == "No Popup" and not effects.isBusy() and not instruments.loading() then
            startReading();
        end
        return;
    elseif #played > 0 then
        addPlayed();
        return;
    end
    look = look + 1;                                     -- one question at a time
    if look % lookTicks == 0 then
        if not samePlace(findPlace()) then
            state, wait = "rest", restTicks;
        end
    elseif look % lookTicks == 5 and state == "ready" and not stale then
        if events().GetSize() ~= count or mpc.commandManager.NumCommands() ~= commands then
            stale, wait = true, quietTicks;
        end
    end
end

------------------- what the screens show

local function sixBits(value)
    value = math.max(0, math.min(value, 63));
    return string.char(48 + value);
end

local function twelveBits(value)
    value = math.max(0, math.min(value, 4095));
    return sixBits(value // 64) .. sixBits(value % 64);
end

local lowest, rows = 48, 26;                             -- the rows shown

local function rowOf(one)
    return padOf == nil and one.n or padOf[one.n];
end

-- Choose the rows: all notes of the clip if they fit, and always the marked one.
local function chooseRows()
    local low, high;
    for _, one in ipairs(list) do
        local row = rowOf(one);
        if row ~= nil then
            low, high = math.min(low or row, row), math.max(high or row, row);
        end
    end
    if padOf ~= nil then
        low, high = (low or 0) // 16 * 16, (high or 0) // 16 * 16 + 15;
        rows = high - low < 16 and 16 or 32;
    else
        low, high = (low or 60) - 1, (high or 71) + 1;
        rows = rowCounts[#rowCounts];
        for i = #rowCounts, 1, -1 do
            rows = high - low < rowCounts[i] and rowCounts[i] or rows;
        end
    end
    if high - low < rows then
        if low < lowest or high >= lowest + rows then
            lowest = padOf ~= nil and low or low - (rows - (high - low + 1)) // 2;
        end
    elseif now ~= nil and rowOf(now) ~= nil and (rowOf(now) < lowest or rowOf(now) >= lowest + rows) then
        lowest = rowOf(now) - rows // 2;
        lowest = padOf ~= nil and lowest // 16 * 16 or lowest;
    end
    lowest = math.max(0, math.min(lowest, 128 - rows));
end

local function xOf(time)
    return (time - shownFrom()) * rollWidth // shownLength();
end

local function noteItems(mark)
    local isMarked, items, hidden = {}, {}, false;
    for _, one in ipairs(mark) do
        isMarked[one] = true;
    end
    for turn = 1, 2 do                                   -- the marked ones first: there may be more than fit
        for _, one in ipairs(list) do
            local row = rowOf(one);
            local from, to = xOf(one.t), xOf(one.t + one.l);
            local inSight = row ~= nil and row >= lowest and row < lowest + rows;
            hidden = hidden or not inSight and from < rollWidth and to > 0;
            if inSight and (isMarked[one] ~= nil) == (turn == 1) and from < rollWidth and to > 0 then
                from, to = math.max(0, from), math.min(to, rollWidth);
                table.insert(items, twelveBits(from) .. twelveBits(math.max(1, to - from)) .. sixBits(row - lowest) ..
                    sixBits(round(one.v * 31) + (isMarked[one] and 32 or 0)));
            end
        end
    end
    return items, notesPerSlot, hidden;
end

local function pointItems(mark)
    local isMarked, items, before = {}, {}, nil;
    for _, one in ipairs(mark) do
        isMarked[one] = true;
    end
    for _, point in ipairs(pointsNow()) do
        local x = xOf(point.t);
        if x < 0 or point.added and x == 0 then
            before = point.v;
        elseif x < rollWidth then
            table.insert(items, twelveBits(x) .. twelveBits(round(point.v * 1000)) .. (isMarked[point] and "1" or point.added and "2" or "0"));
        end
    end
    if before ~= nil then
        table.insert(items, 1, twelveBits(0) .. twelveBits(round(before * 1000)) .. "2");
    end
    return items, pointsPerSlot;
end

local function valueText(value)
    local one = parameterNow();
    if one.property == "Volume" then              -- as in the MPC's mixer, -INF to +6
        return value <= 0 and "-INF dB" or string.format("%+.1fdB", 40 * math.log(value, 10) + 6);
    elseif one.property ~= nil and string.find(one.property, "^Send") then
        return value <= 0 and "-INF dB" or string.format("%.1fdB", 20 * math.log(value, 10));
    elseif one.property == "Pan" then
        local pan = round((value - 0.5) * 100);
        return pan == 0 and "C" or string.format("%+d", pan);
    elseif one.property == "Mute" then
        return value >= 0.5 and "On" or "Off";
    end
    return round(value * 100) .. "%";
end

-- As the STEP knob calls it, or beats and ticks.
local function lengthText(length)
    for i = 1, #steps - 1 do
        if steps[i][2] == length then
            return steps[i][1];
        end
    end
    return length == barLength() and "1 bar" or string.format("%d:%s", length // clip.beat, display.ticksText(length % clip.beat));
end

-- All the same, or a range of them.
local function range(chosen, name, tell, between)
    local low, high;
    for _, one in ipairs(chosen) do
        low, high = math.min(low or one[name], one[name]), math.max(high or one[name], one[name]);
    end
    if low == nil then
        return "-";
    end
    return low == high and tell(low) or tell(low) .. (between or "-") .. tell(high);
end

local function velocityText(value)
    return tostring(round(value * 127));
end

local function updateQuestion()
    local chosen = marked();
    setText(slots.choice, "Keep " .. (#chosen == 1 and "it" or "them"));
    setText(slots.choice + 1, "Delete " .. what(chosen));
    for i = 2, 11 do
        setText(slots.choice + i, "");
    end
    setText(slots.title, lines and "Delete automation" or "Delete notes");
    setText(slots.choiceNow, "");
    setText(slots.choicePick, asking.keep and 0 or 1);
    setText(slots.popup, lines and parameterNow().name or at.row == 0 and "Arrangement" or "Clip in row " .. at.row);
    setText(slots.option, scope == bars and "BARS" or "");
    setText(slots.optionValue, scope == bars and first + 1 .. " to " .. first + barCounts[barsShown] or "");
    setText(slots.option + 1, "");
    setText(slots.optionValue + 1, "");
    setText(slots.hint, asking.keep and "Nothing changes." or scope == all and "All of them, in all bars." or "The ones in these bars.");
    setText(slots.hint + 1, not asking.keep and "Undo brings them back." or "");
    setText(slots.button, asking.keep and "CLOSE" or "DELETE");
end

function notes.page()
    return asking ~= nil and "remove" or "notes";
end

-- The playhead of the arrangement. Scripts cannot ask where a clip has got to.
local function hasHead()
    return clip ~= nil and at ~= nil and at.row == 0 and slow.pulse ~= nil;
end

local function headText()
    return hasHead() and (mpc.sequencer.Playing.value and string.match(timeText(slow.pulse), "^%d+%.%d+") or timeText(slow.pulse)) or "";
end

local function updateHead()
    local head = hasHead() and xOf(slow.pulse) or -1;
    setText(slots.rollHead, head >= 0 and head < rollWidth and head or "");
    if asking == nil then
        setText(slots.knobName + headKnob, hasHead() and "PLAYHEAD" or "");
        setText(slots.knobValue + headKnob, headText());
    end
    setText(slots.focus, focus or "");
end

function notes.update()
    drew = true;
    updateHead();
    if still > 2 and legendWait == nil then
        return;                                          -- all of it is there: there can be 1000 notes
    end
    if asking ~= nil then
        if state ~= "ready" then
            asking = nil;
        else
            updateQuestion();
        end
        return;
    end
    local shown = state == "ready" or clip ~= nil;
    local names, values, bar = { "", "", "", "", "", "", "", "" }, { "", "", "", "", "", "", "", "" }, {};
    local captions, mark = { "", "", "", "", "", "", "", "" }, "";
    if shown then
        local chosen = marked();
        captions = { lines and "POINT" or "NOTE", lines and "" or "CHORD", "BARS", "ALL", lines and "" or "ADD", "DELETE",
            "COPY BARS", noNotes and "" or lines and "NOTES" or "AUTOMATION" };
        mark = adding and "4" or tostring(scope - 1);
        names[5], values[5] = "STEP", steps[step][1];
        names[headKnob + 1], values[headKnob + 1] = hasHead() and "PLAYHEAD" or "", headText();
        names[8], values[8] = "BARS", tostring(barCounts[barsShown]);
        local items, perSlot, hidden;
        local info;
        if lines then
            items, perSlot = pointItems(chosen);
            local value = #chosen == 1 and chosen[1].v or lineAt(place);
            names[1], values[1] = "PARAMETER", parameterNow().name;
            names[2], values[2] = "MOVE", #chosen == 0 and "-" or scope >= bars and what(chosen) or timeText(place);
            names[4], values[4] = "VALUE", scope >= bars and (string.gsub(range(chosen, "v", valueText, "/"), "dB/", "/")) or #pointsNow() == 0 and "-" or valueText(value);
            bar[4] = #chosen > 0 and chosen[1].v or scope < bars and #pointsNow() > 0 and value or nil;
            info = parameterNow().name .. "   " .. (scope >= bars and what(chosen) or timeText(place) .. "   " .. values[4]);
            setText(slots.rollView, string.format("0 1 %d %d %d %d 2", clip.beats, barCounts[barsShown], first + 1,
                math.max(0, math.min(xOf(clip.to), rollWidth))));
        else
            chooseRows();
            items, perSlot, hidden = noteItems(chosen);
            if adding then
                names[2], values[2] = "PLACE", timeText(place);
                names[3], values[3] = "LENGTH", steps[step][1];
                names[4], values[4], bar[4] = "VELOCITY", velocityText(velocity), velocity;
                info = "Play a key to add a note at " .. timeText(place);
            else
                names[1], values[1] = padOf ~= nil and "PAD" or "PITCH", range(chosen, "n", noteName);
                names[2], values[2] = "MOVE", #chosen == 0 and "-" or scope >= bars and what(chosen) or timeText(chosen[1].t);
                names[3], values[3] = "LENGTH", range(chosen, "l", lengthText);
                names[4], values[4] = "VELOCITY", range(chosen, "v", velocityText);
                bar[4] = #chosen == 1 and chosen[1].v or nil;
                info = #list == 0 and "No notes yet" or #chosen ~= 1 and what(chosen) or
                    noteName(chosen[1].n) .. "   " .. timeText(chosen[1].t) .. "   " .. velocityText(chosen[1].v);
            end
            setText(slots.rollView, string.format("%d %d %d %d %d %d %d", lowest, rows, clip.beats, barCounts[barsShown], first + 1,
                math.max(0, math.min(xOf(clip.to), rollWidth)), padOf ~= nil and 1 or 0));
        end
        if stale then
            info = "Changed on the MPC. Push to read";
        elseif hidden or #items > rollSlots * perSlot then
            info = info .. "   (not all shown)";
        end
        setText(slots.rollInfo, info);
        setText(slots.rollClip, at == nil and "" or at.row == 0 and "Arrangement" or "Row " .. at.row);
        for i = 0, rollSlots - 1 do
            setText(slots.rollItem + i, table.concat(items, "", i * perSlot + 1, math.min(#items, (i + 1) * perSlot)));
        end
        local x = xOf(place);
        setText(slots.rollPlace, (adding or lines and scope < bars) and x >= 0 and x < rollWidth and
            x .. " " .. math.max(6, adding and steps[step][2] * rollWidth // shownLength() or 0) or "");
    else
        setText(slots.rollView, "");
        setText(slots.rollInfo, "");
        setText(slots.rollClip, "");
        setText(slots.hint, state == "none" and why or "Reading the notes...");
        setText(slots.hint + 1, state == "none" and todo or "");
    end
    setText(slots.rollMark, mark);
    for i = 1, 8 do
        setText(slots.button + i - 1, captions[i]);
        setText(slots.knobName + i - 1, names[i]);
        setText(slots.knobValue + i - 1, values[i]);
        setText(slots.knobBar + i - 1, bar[i] ~= nil and round(bar[i] * 1000) or "");
        shownQLinks[i - 1], barKnobs[i - 1] = nil, nil;
    end
    setText(slots.knobPage, "");
end

-- After each of these the page may look different.
for _, name in ipairs({ "turn", "push", "step", "pressed", "knobTurned", "undo", "keyPressed", "answered", "show", "changedElsewhere" }) do
    local job = notes[name];
    notes[name] = function(...)
        still = 0;
        return job(...);
    end;
end

end)();

----------------------------------------- ARRANGE ---------------------------------------------

-- The Arrange page: it comes up with the MPC's Arrange screen, as the Mixer page does with the Track Mixer.
-- It shows what each track plays, the arrangement or a clip in its place, and the song as a timeline. What
-- lies on the timeline is read off the MPC's screen by the helper (see helper/levels.c).
-- In a function of its own, because Lua allows 200 local names in each.
(function()

local timelineWidth = 960;                 -- pixels, on both screens
local steps = { { "1 beat" }, { "1 bar", 1 }, { "4 bars", 4 }, { "8 bars", 8 } };      -- what one count of the encoder moves
local step = 2;
local loopFrom = nil;                      -- the bar where a push began a loop, until the second push ends it
local song = { bars = 1, from = 1, to = 1 };                       -- in bars, "to" is the loop's last one
local punch = { on = false };              -- as set here: scripts cannot read the MPC's own
local away = {};                           -- track index -> true if it does not play the arrangement
local awayTurn = -1;
local wasPrimed = false;                   -- the MPC was going to record
local readWait = 0;                        -- ticks until the MPC's values are read again, see arrange.update
local readTicks = 4;

local function onPage()
    return kompleteKontrolS61 ~= nil and kompleteKontrolS61.GetPage() == kompleteKontrolS61.arrangePage;
end

-- One of the Q-Links that the MPC has in Arrange, or its twin of the Project mode. nil when the Q-Links are in
-- another mode. Only through them can a script set the loop and the length.
local function qlink(name, other)
    for i = 0, 15 do
        local link = mpc.controlSurface.qlinks[i];
        local target = link ~= nil and link.TargetName.value or nil;
        if target == name or target == other then
            return link;
        end
    end
    return nil;
end
local function songLinks()
    return qlink("BARS", "SEQUENCE LENGTH"), qlink("LOOP START", "SEQUENCE LOOP START"), qlink("LOOP END", "SEQUENCE LOOP END");
end
local function numberIn(link)
    return tonumber(string.match(link.ValueString.value, "%d+"));
end

local function readSong()
    local length, from, to = songLinks();
    if length ~= nil and from ~= nil and to ~= nil then
        local bars, last = numberIn(length) or song.bars, numberIn(to) or song.to;
        local changed = sequences.changed;               -- the MPC's Q-Link still has the length of the sequence before
        if changed ~= nil and (changed.linked or bars) == bars then
            changed.linked, bars = bars, changed.bars;
        else
            sequences.changed = nil;
        end
        song = { bars = math.max(bars, last), from = numberIn(from) or song.from, to = last, linked = true };
    elseif slow.length ~= nil then                       -- with Loop on this is the end of the loop only
        local ends = math.max(1, math.ceil(slow.length / pulsesPerBar));
        local loop = mpc.sequencer.Loop.value;
        song = { bars = loop and math.max(song.bars, ends) or ends, from = loop and (slow.first or 0) // pulsesPerBar + 1 or song.from,
            to = loop and ends or song.to };
    end
end

local function busy()
    if mpc.sequencer.RecordState.value == 2 or mpc.sequencer.OverdubState.value == 2 then
        show("Playhead", "not while recording");
        return true;
    end
    return false;
end

local function whole(value)
    return math.floor(value + 0.5);
end

-- Whether the Q-Links have the loop and the length. If not, the MPC goes to their Screen mode first. The turn that asked
-- for it changes nothing: what the screens show can be old. after: what to do once they are there.
local function linked(after)
    if not song.linked then
        display.toScreenMode(function()
            local length, from, to = songLinks();
            return length ~= nil and from ~= nil and to ~= nil;
        end, function()
            readSong();
            arrange.fit, readWait = 2, 0;
            if after ~= nil and song.linked and onPage() then
                after();
            end
        end);
    end
    return song.linked;
end

-- The loop's first and last bar. The one that moves away from the other goes first, because the MPC takes
-- none that would turn it around.
local function setLoop(from, to)
    local _, start, stop = songLinks();
    if start == nil or stop == nil then
        return;
    end
    from, to = math.max(1, from), math.min(to, song.bars);
    if from > to then
        return;
    end
    if from > song.to then
        stop.SetValue(to);
        start.SetValue(from - 1);                        -- counted from 0
    else
        start.SetValue(from - 1);
        stop.SetValue(to);
    end
    song.from, song.to = from, to;
    readWait = readTicks;                                -- the Q-Links' texts follow a little later
end

local function setPunch()
    local recorder = mpc.sequencer.recorderProperties;
    recorder.SetPunchInEndBBP(punch.to + 1, 1, 0);       -- the MPC keeps the start before the end, so twice
    recorder.SetPunchInStartBBP(punch.from, 1, 0);
    recorder.SetPunchInEndBBP(punch.to + 1, 1, 0);
end

local function jumpTo(pulse)
    pulse = math.max(0, math.min(pulse, song.bars * pulsesPerBar));
    mpc.sequencer.JumpToPulse(pulse);
    slow.pulse = pulse;                                  -- so that the next count goes on from there
    slow.bar = pulse // pulsesPerBar + 1;
    slowTurn = 3;                                        -- read the position in the next tick
    mpc.ui.ShowTUIFeedback("Playhead", "Bar " .. slow.bar .. " Beat " .. pulse % pulsesPerBar // pulsesPerBeat + 1);
end

-- Along the song, from grid line to grid line.
local function move(count, grid)
    if count == 0 or busy() then
        return;
    end
    local pulse = slow.pulse or 0;
    if mpc.sequencer.Playing.value then
        pulse = math.max(0, mpc.sequencer.PlayheadPosition());
    end
    local at = count > 0 and pulse // grid or -(-pulse // grid);
    jumpTo((at + count) * grid);
end

-- To the next or last place of note: the ends of the song, of the loop, and of punch in and out.
local function jump(direction)
    if busy() then
        return;
    end
    local pulse, target = math.max(0, mpc.sequencer.PlayheadPosition()), nil;
    local slack = mpc.sequencer.Playing.value and direction < 0 and pulsesPerBeat or 0;    -- else it would not get away
    for _, bar in ipairs({ 1, song.from, song.to + 1, song.bars + 1, punch.on and punch.from or 1,
        punch.on and punch.to + 1 or 1 }) do
        local place = (bar - 1) * pulsesPerBar;
        if (place - pulse) * direction > slack and (target == nil or (target - place) * direction > 0) then
            target = place;
        end
    end
    if target ~= nil then
        jumpTo(target);
        show("Bar " .. slow.bar);
    end
end

-- Whether a track plays something else than the arrangement: a clip, or nothing after all clips were stopped.
local function isAway(index)
    return mpc.clipMatrix.ClipIsStopped(index, 0);
end

local function arrangementShown()
    return clipAt(0, 0).IsArrangement.value;             -- an option of the MPC hides that row
end

-- Tracks that are not in the 8 shown take a function call each, so read one of them now and then.
local function readAway()
    local count = mpc.tracks.normalTracks.Count.value;
    if count <= tracksPerGroup or not arrangementShown() then
        return;
    end
    awayTurn = (awayTurn + 1) % count;
    away[awayTurn] = isAway(awayTurn) or nil;
end

local function countAway()
    local count = 0;
    for index in pairs(away) do
        count = count + (index < mpc.tracks.normalTracks.Count.value and 1 or 0);
    end
    return count;
end

local function backToArrangement(index)
    -- TriggerRow does it for all at once, but starts the MPC when it stands still.
    mpc.clipMatrix.TriggerArrangeTrack(index);
    away[index] = nil;
    readWait = 2;                                        -- the MPC switches in the next tick
end

local function allBack()
    for index = 0, mpc.tracks.normalTracks.Count.value - 1 do
        if away[index] or isAway(index) then
            backToArrangement(index);
        end
    end
    show("All tracks", "play the arrangement");
end

-- What a track (0-7 of those shown) plays: see S_SONG_SOURCE in helper/screens.h.
local function sourceOf(column, index)
    local first = arrangementShown() and 1 or 0;
    local source, waits = "a", nil;
    for row = first, clipRows - 1 do
        local clip = clipAt(column, row);
        local state = clip.State.value;
        if state == 3 or state == 6 or state == 9 then
            waits = "q" .. clip.Name.value;
        elseif state > 3 then
            source = "c" .. clip.Name.value;
        end
    end
    if first == 1 and source == "a" and clipAt(column, 0).State.value == 2 then
        source = "-";                                    -- or a clip in a row further down
    end
    away[index] = source ~= "a" or nil;
    return waits or source;
end

-- Called when the MPC's Arrange screen opens or closes, and while it is open.
function arrange.follow(opened)
    if opened then
        loopFrom = nil;
        readWait = 0;
        arrange.fit = 2;                                 -- see below: once the MPC has its Q-Links there
    end
    local aperture = kompleteKontrolS61Controls.clipMatrixAperture;
    if aperture.OriginX.value ~= firstTrack() or aperture.OriginY.value ~= 0 then
        aperture.MoveTo(firstTrack(), 0);
        readWait = 2;
    end
    -- The helper can read the MPC's timeline only while that shows the whole song and the first tracks.
    if arrange.fit ~= nil then
        arrange.fit = arrange.fit - 1;
        if arrange.fit <= 0 then
            arrange.fit = nil;
            local small = mpc.tracks.normalTracks.Count.value > tracksPerGroup;
            for _, name in ipairs({ "HORIZONTAL ZOOM", small and "VERTICAL ZOOM" or "", "VERTICAL SCROLL" }) do
                local link = qlink(name);
                if link ~= nil and link.ValueString.value ~= "0%" then
                    link.SetValue(0);
                end
            end
        end
    end
end

function arrange.readSlow()
    if onPage() then
        readAway();
    end
end

function arrange.update()
    readWait = readWait - 1;
    local reads = readWait <= 0;
    if reads then
        readWait = readTicks;
        local bars = song.bars;
        readSong();
        if song.bars ~= bars then
            arrange.fit = arrange.fit or 4;              -- the MPC zooms in when the length changes
        end
        local zoom, scroll = qlink("HORIZONTAL ZOOM"), qlink("VERTICAL SCROLL");
        arrange.readable = zoom ~= nil and zoom.ValueString.value == "0%" and scroll ~= nil and scroll.ValueString.value == "0%";
    end
    local primed = engine.get("record", 2) ~= 0;
    if primed and not wasPrimed then
        show("Recording", mpc.clipMatrix.GetSelectedClipRow() > 0 and clips.shortTarget() or punch.on and "bar " .. punch.from .. " to " .. punch.to or
            mpc.sequencer.Loop.value and "loops bar " .. song.from .. " to " .. song.to or "the song grows");
    end
    wasPrimed = primed;
    local function place(pulse)
        return whole(pulse * timelineWidth / (song.bars * pulsesPerBar));
    end
    local function range(from, to)
        return place((from - 1) * pulsesPerBar) .. " " .. place(to * pulsesPerBar);
    end
    for column = 0, reads and tracksPerGroup - 1 or -1 do
        local track, index, isMaster = kompleteKontrolS61.GetStrip(column);
        setText(slots.songSource + column, track ~= nil and not isMaster and sourceOf(column, index) or "");
    end
    setText(slots.songView, "1 " .. song.bars .. " " .. song.bars);
    setText(slots.songHead, math.min(place(slow.pulse or 0), timelineWidth - 1));
    setText(slots.songLoop, loopFrom ~= nil and range(loopFrom, loopFrom) or range(song.from, song.to));
    setText(slots.songPunch, punch.on and range(punch.from, punch.to) or "");
    setText(slots.songAway, countAway());
end

------------------------------ Called by the buttons and knobs --------------------------

-- What the encoder does, for the screens and lights.
function arrange.jobs()
    return { steps[step][1], countAway() > 0 and "All to arr." or loopFrom ~= nil and "Loop end" or "Loop start", "Step size", "Loop, ends" };
end

function arrange.turn(count)
    move(count, (steps[step][2] or 1) * (steps[step][2] ~= nil and pulsesPerBar or pulsesPerBeat));
end

function arrange.push()
    if countAway() > 0 then
        allBack();
    else
        arrange.markLoop();
    end
end

-- Begin a loop at the playhead, or end it there. Shift + Loop does it too, also while a push brings tracks back.
function arrange.markLoop(pulse)
    pulse = pulse or math.max(0, mpc.sequencer.PlayheadPosition());
    if not onPage() then
        show("Set the loop", "on the Arrange page");
        return;
    elseif not linked(function() arrange.markLoop(pulse); end) then
        return;
    end
    if loopFrom == nil then
        loopFrom = math.min(pulse // pulsesPerBar + 1, song.bars);
        show("Loop from bar " .. loopFrom, "push at its end");
        return;
    end
    -- With the playhead at the start of a bar, the loop ends before that bar.
    local from, to = loopFrom, math.max(1, math.ceil(pulse / pulsesPerBar));
    if pulse // pulsesPerBar + 1 < from then
        from, to = pulse // pulsesPerBar + 1, from - 1;
    end
    loopFrom = nil;
    setLoop(from, math.max(from, to));
    mpc.sequencer.Loop.value = true;
    show("Loop", "bar " .. song.from .. " to " .. song.to);
end

function arrange.tilt(upOrDown, direction)
    if upOrDown then
        step = math.max(1, math.min(step - direction, #steps));
        show("Encoder", steps[step][1]);
    else
        jump(direction);
    end
end

-- Shift + F1-F8. Returns false if the track plays the arrangement, and the button does what it does elsewhere.
function arrange.pressTrack(index, name)
    if not onPage() or not away[index] then
        return false;
    end
    backToArrangement(index);
    show(name, "plays the arrangement");
    return true;
end

function arrange.isAway(index)
    return onPage() and away[index] or false;
end

local function clampBar(bar, low, high)
    return math.max(low, math.min(bar, high));
end

-- PUNCH IN and PUNCH OUT. Turned up from "Off" they take the bars of the loop, and PUNCH IN goes back to "Off"
-- below bar 1.
local function turnPunch(knob, count)
    if not punch.on then
        if count < 0 then
            return;
        end
        punch = { on = true, from = song.from, to = song.to };
    elseif knob == 4 and punch.from + count < 1 then
        punch.on = false;
    elseif knob == 4 then
        punch.from = clampBar(punch.from + count, 1, punch.to);
    else
        punch.to = clampBar(punch.to + count, punch.from, song.bars);
    end
    if punch.on then
        setPunch();
    end
    mpc.sequencer.recorderProperties.EnablePunchIn(punch.on);
end

-- A knob (0-7) turned by a number of items.
function kompleteKontrolS61Controls.TurnArrange(knob, count)
    local length = songLinks();
    if knob == 0 then
        move(count, held[shiftNote] and pulsesPerBeat or pulsesPerBar);
    elseif knob >= 1 and knob <= 3 then
        if not linked() then
            return;
        elseif knob == 1 then
            setLoop(clampBar(song.from + count, 1, song.to), song.to);
        elseif knob == 2 then
            setLoop(song.from, clampBar(song.to + count, song.from, song.bars));
        else
            count = clampBar(count, 1 - song.from, song.bars - song.to);
            setLoop(song.from + count, song.to + count);
        end
    elseif knob == 4 or knob == 5 then
        turnPunch(knob, count);
    elseif knob == 6 and linked() and length ~= nil then
        local wholeSong = song.to == song.bars;
        song.bars = clampBar(song.bars + count, 1, 999);
        song.to = wholeSong and song.bars or math.min(song.to, song.bars);       -- as the MPC does it
        song.from = math.min(song.from, song.to);
        length.SetValue(song.bars);
        arrange.fit = 4;                                 -- the MPC zooms in when the length changes
        readWait = readTicks;
    elseif knob == 7 then
        mpc.project.BPM.value = math.max(20, math.min(mpc.project.BPM.value + (held[shiftNote] and count / 10 or count), 999));
    end
end

-- What a knob shows: name, value and bar.
function kompleteKontrolS61Controls.ArrangeKnob(knob)
    if knob == 0 then
        return "POSITION", "Bar " .. (slow.bar or 1), nil;
    elseif knob == 1 then
        return "LOOP START", tostring(song.from), nil;
    elseif knob == 2 then
        return "LOOP END", tostring(song.to), nil;
    elseif knob == 3 then
        local length = song.to - song.from + 1;
        return "MOVE LOOP", length .. (length == 1 and " bar" or " bars"), nil;
    elseif knob == 4 then
        return "PUNCH IN", punch.on and tostring(punch.from) or "Off", nil;
    elseif knob == 5 then
        return "PUNCH OUT", punch.on and tostring(punch.to) or "Off", nil;
    elseif knob == 6 then
        return "SONG LENGTH", song.bars .. (song.bars == 1 and " bar" or " bars"), nil;
    end
    return "TEMPO", string.format("%.1f", (engine.get("tempo", 2))), nil;
end

function arrange.reset()
    step, loopFrom, punch, away, awayTurn = 2, nil, { on = false }, {}, -1;
    song = { bars = 1, from = 1, to = 1 };
end

end)();

------------------------------------------- TOOLS ---------------------------------------------

-- What Shift + Clear opens. On the clips page: what can be done with the clip in the outlined row of the current
-- track, or with that row: copy it, delete it, and more. Everywhere: saving a new version of a project, opening
-- one, and the export. Left goes back, right goes into a line with more in it. The list of projects is also there
-- by itself while the MPC asks for one after it was switched on.
-- An MPC app of 3.11 without the Pro Pack crashes when a clip goes away, by its own Delete too, and when Undo takes
-- a copied one back. With it, both work.
-- In a function of its own, because Lua allows 200 local names in each.
(function()

tools.note = 29;                                         -- Clear, with Shift
tools.progress = 0;
tools.firstAnswer = 88;                                  -- of the helper, up to the largest

local linesShown = 7;                                    -- the screens have room for these
local rowsPerPush = 6;                                   -- the encoder pushed up or down
local names = { "Intro", "Verse", "Pre-Chorus", "Chorus", "Bridge", "Break", "Build", "Drop", "Fill", "Outro" };
local lengths = { 1, 2, 4, 8, 16, 32 };                  -- bars
local rowColors = { { "Red", 0xFF0000 }, { "Orange", 0xFF8000 }, { "Yellow", 0xFFFF00 }, { "Green", 0x00FF00 },
    { "Cyan", 0x00FFFF }, { "Blue", 0x0060FF }, { "Purple", 0x9600FF }, { "Pink", 0xFF00B0 }, { "White", 0xFFFFFF } };
-- The list that is there: title, lines, pick (the line marked) and first (the first one shown). A line has a
-- text, what a push does (for the screens), up to two texts that tell more, and run, or into for a list.
local list;
local above;                                             -- the lists that it was opened from
local column, row, track;                                -- of the clip, counted from 0, and its track's name
local projectsFile = "/tmp/s61fx/projects.lua";
local projectsThere, projectsFailed = 88, 89;
local start = {};                                        -- the MPC's first screens, see below
local answerTicks = 200;                                 -- it reads the folders of all drives first
-- What is being done with a project, or nil. step: "list" (the helper looks for them), "save", "load", or
-- "check" (it looks whether the new file is there: the MPC says "saved" even when it could not), or "asks" (the MPC
-- waits for an answer before it loads).
local job;
local choreTicks = 40;                                   -- the MPC has this long for a copy or the like
local checked;                                           -- the one that was asked for: see chore

local function close()
    tools.open, tools.atStart, list, above, column = nil, nil, nil, {}, nil;
    if job ~= nil and (job.step == "list" or job.step == "folder" or job.step == "look") then
        job = nil;
    end
end

tools.close = close;

-- While the MPC saves or loads a project. It runs our timer and buttons meanwhile.
function tools.isBusy()
    return job ~= nil and (job.step == "busy" or job.opening ~= nil);
end

function tools.reset()
    close();
    job, checked = nil, nil;
end
tools.reset();

local function enter(new)
    new.pick, new.first = new.pick or 1, 1;
    list = new;
end

-- A question that is about a song that plays.
function tools.isOver()
    return tools.open and list ~= nil and list.whilePlaying and not mpc.sequencer.Playing.value;
end

-- A name of one's own, letter by letter with the encoder. done(text) gets it.
local letterRows = { "ABCDEFGHIJKLMNOPQRSTUVWXYZ", "abcdefghijklmnopqrstuvwxyz", "0123456789-&+#/.,()'!?" };
local lettersMost = 16;
local oneLetter = "[%z\1-\127\194-\244][\128-\191]*";
function tools.letters(title, its, text, done, hint)
    return { letters = true, title = title, name = its, text = text, row = text == "" and 1 or 2, at = 1, done = done, hint = hint, lines = { { "" } } };
end

local function letterCount()
    local count = 0;
    for _ in string.gmatch(list.text, oneLetter) do
        count = count + 1;
    end
    return count;
end

function tools.isTyping()
    return tools.open and list ~= nil and list.letters == true;
end

local function addLetter(letter)
    if letterCount() >= lettersMost then
        return;                                          -- the screens tell how many there are
    end
    list.text = list.text .. letter;
    if letter == " " then
        list.row = 1;                                    -- a word begins with a capital, and goes on without
    elseif list.row == 1 and string.find(list.text, "^%u$") or string.find(list.text, " %u$") then
        list.row = 2;
    end
    list.at = math.min(list.at, #letterRows[list.row]);
end

local function turnLetters(count)
    local row, at = list.row, list.at + count;
    while at < 1 and row > 1 do
        row = row - 1;
        at = at + #letterRows[row];
    end
    while at > #letterRows[row] and row < #letterRows do
        at = at - #letterRows[row];
        row = row + 1;
    end
    list.row, list.at = row, math.max(1, math.min(at, #letterRows[row]));
end

local function leaveLetters()
    if #above > 0 then
        list = table.remove(above);
    else
        close();
    end
end

-- F1, F7 and F8 while a name is typed. Returns false if there is none.
function tools.pressKey(position)
    if not tools.isTyping() then
        return false;
    elseif position == 0 then
        list.text, list.row = "", 1;
    elseif position == 6 then
        leaveLetters();
    elseif position == 7 then
        local text = string.match(list.text, "^%s*(.-)%s*$");
        if text ~= "" then
            list.done(text);
        end
    end
    return true;
end

function tools.keyLight(position)
    return position == 6 or list.text ~= "" and (position == 0 or position == 7);
end

local lettersJobs = { "Letter", "Add it", "Capitals, small, numbers", "Delete / space" };
function tools.jobs()
    return tools.isTyping() and lettersJobs or nil;
end

-- A list from elsewhere, with a name in place of the track's.
function tools.openList(new)
    setup.open, tools.open = false, true;
    enter(new);
end

local function isClip()
    return mpc.clipMatrix.HasClip(column, row);
end

local function rename(name)
    return function()
        local ok = pcall(mpc.clipMatrix.SetClipName, column, row, name);         -- it takes no other letters
        show(ok and track or "Not named", ok and "clip " .. row .. " is " .. name or "only A-Z, 0-9, - and #");
        close();
    end;
end

local function nameList()
    local lines = {};
    for i, name in ipairs(names) do
        lines[i] = { name, "NAME IT", "Now: " .. mpc.clipMatrix.GetClipName(column, row), "Undo brings the old name back.",
            run = rename(name) };
    end
    local c, r = column, row;
    lines[#lines + 1] = { "Another name...", "OPEN", "Letter by letter, with the encoder.", "Undo brings the old name back.", into = function()
        return tools.letters("Name of the clip", track, mpc.clipMatrix.GetClipName(c, r), function(text) rename(text)(); end, "Undo brings the old name back.");
    end };
    return { title = "Name of the clip", lines = lines };
end

local function lengthList()
    local lines = {};
    for i, bars in ipairs(lengths) do
        local text = bars .. (bars == 1 and " bar" or " bars");
        lines[i] = { text, "SET", "Bars of " .. pulsesPerBar // pulsesPerBeat .. " beats, then it starts over.", "Undo brings the old length back.",
            run = function()
                mpc.clipMatrix.SetClipLoopEnd(column, row, bars * pulsesPerBar);
                show(track, "loops " .. text);
                close();
            end };
    end
    return { title = "Length of the loop", lines = lines };
end

-- The MPC's own window for the clip: name, color, launch mode and quantization.
local function clipSettings()
    mpc.clipMatrix.EditClip(column, row);
    close();
end

local function rowColorList()
    local lines = {};
    for i, color in ipairs(rowColors) do
        lines[i] = { color[1], "COLOR IT", "The color of the row's button on the MPC.", "Undo brings the old color back.",
            run = function()
                mpc.clipMatrix.SetRowColour(row, 0xFF000000 | color[2]);
                show("Row " .. row, color[1]);
                close();
            end };
    end
    return { title = "Color of row " .. row, lines = lines };
end

local function nameOf(path)
    return string.match(path, "([^/]*)%.xpj$") or path;
end

local function tell()
    kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. "\7J@", helperPortIndex);
end

-- The newest projects, once the helper has found them. what: "save" for a new version, "load" to open one.
local function askForProjects(what)
    job = { step = "list", what = what, ticks = answerTicks };
    tell();
    return { project = true, title = what == "save" and "New version of" or "Open", lines = { { "Looking for projects...", "" } } };
end

local projectList;

-- The demos or templates of the expansions, in a list of their own.
local function starters(title, projects, now)
    return { title .. "...", "OPEN", #projects == 1 and "1 project." or #projects .. " projects.", into = function()
        return projectList("load", { now = now, only = title, table.unpack(projects) });
    end };
end

projectList = function(what, projects)
    local lines, pick, now = {}, 1, projects.now;
    if what == "save" and projects.unsaved then
        lines[1] = { "Not saved yet", "", "Shift + Browser opens the MPC's window", "to give it a name and a place." };
    end
    -- A new version is of the open project. Without knowing which one that is, any of them can be meant, and a
    -- second push on the button must not save by itself.
    if what == "save" and now == nil and not projects.unsaved and #projects > 0 then
        lines[1] = { "Which one is open?", "", "Turn to the name at the top of the MPC's", "screen. If it is untitled: Shift + Browser." };
    end
    for i, project in ipairs(what == "save" and (now ~= nil and { now } or projects.unsaved and {}) or projects) do
        local name, path, when, drive, version, number = table.unpack(project);
        local to = what == "save" and version or path;
        -- An expansion for a larger model can have demos that need more memory than there is, so its name comes first.
        local from = what == "load" and project.from;
        lines[#lines + 1] = { what == "save" and now ~= nil and nameOf(version) or name, what == "save" and "SAVE" or "OPEN",
            now ~= nil and path == now[2] and "Open now, saved " .. when .. "." or from and "From " .. from or when .. " on " .. drive,
            what == "save" and "Saves a copy as " .. nameOf(version) .. "." or tools.atStart and (from and when .. " on " .. drive or "") or "The MPC asks if your work is not saved.",
            run = to ~= "" and (what == "load" and start.opener(path, number) or function()
                close();
                job = { step = what, path = to, from = path };
                show(nameOf(to), "saving");
            end) or nil };
        pick = now ~= nil and path == now[2] and #lines or pick;
    end
    if #lines == 0 then
        lines[1] = { "No projects", "", projects.failed and "The drives could not be read." or "None on the MPC's drives.", "" };
    end
    if projects.only ~= nil then
        return { project = true, title = projects.only, lines = lines, pick = pick };
    end
    if what == "load" then
        for _, kind in ipairs({ "Templates", "Demos" }) do
            local those = projects[kind:lower()] or {};
            if #those > 0 then
                table.insert(lines, 1, starters(kind, those, now));
                pick = pick + 1;
            end
        end
        lines[#lines + 1] = { "Look on the drives...", "OPEN", "All folders, for an older project.", into = function() return start.askForFolder(0, "Drives"); end };
    end
    if tools.atStart and start.isUntouched() then
        table.insert(lines, 1, start.emptyLine);
        pick = 1;
    end
    return { project = true, title = what == "save" and "New version of" or "Open", lines = lines, pick = pick };
end;

-- One of the MPC's own windows.
local function window(name)
    return function()
        close();
        mpc.engineMode.RequestModeChange(name);
    end;
end

local toolsForProject;
function tools.forProject()
    return toolsForProject();
end
toolsForProject = function()
    return { project = true, title = "", lines = {
        { "Save new version...", "OPEN", "A copy with the next number beside it.", "It never replaces a file.", into = function() return askForProjects("save"); end },
        { "Open a project...", "OPEN", "The newest ones of all drives.", into = function() return askForProjects("load"); end },
        { "New project...", "OPEN", "It asks first.", into = start.askNew },
        { "Export mix", "OPEN", "The MPC's window: length and format,", "then EXPORT.", run = window("Audio Mixdown Export") },
        { "Notes and automation", "OPEN", "Of the selected clip or the arrangement.", "", run = function() close(); notes.show(true); end },
    } };
end

-- The chores: copy, capture and delete. The MPC may need a moment for them, so tools.tick looks until isDone
-- says that it happened, and tells good or bad.
local function chore(run, isDone, title, good, bad)
    close();
    if effects.isRecording() then
        show(title, "not while recording");
        return;
    end
    run();
    checked = { ticks = choreTicks, isDone = isDone, title = title, good = good, bad = bad };
end

-- What a row holds, as one text: which tracks have a clip there, and its name.
local function contents(of)
    local matrix, found = mpc.clipMatrix, {};
    for i = 0, matrix.GetColumns() - 1 do
        found[#found + 1] = of < matrix.GetRows() and matrix.HasClip(i, of) and i .. "=" .. matrix.GetClipName(i, of) or nil;
    end
    return table.concat(found, ";");
end

-- The next row below without a clip, of this track or of all. After the last one there is a new one.
local function nextEmpty(ofAll)
    local matrix, to = mpc.clipMatrix, row + 1;
    while to < matrix.GetRows() and (ofAll and contents(to) ~= "" or not ofAll and matrix.HasClip(column, to)) do
        to = to + 1;
    end
    return to;
end

local function copyClip()
    if isClip() then
        local c, r, to = column, row, nextEmpty(false);
        chore(function() mpc.clipMatrix.CopyClip(c, r, c, to); end, function() return mpc.clipMatrix.HasClip(c, to); end,
            "Clip", "copied to row " .. to, "was not copied");
    end
end

local function copyRow()
    local r, to = row, nextEmpty(true);
    chore(function() mpc.clipMatrix.CopyRow(r, to); end, function() return contents(to) ~= ""; end,
        "Row " .. r, "copied to row " .. to, "was not copied");
end

-- The clips that play go into a new row under the outlined one.
local function captureRow()
    local rows, below, to = mpc.clipMatrix.GetRows(), contents(row + 1), row + 1;
    chore(function() mpc.clipMatrix.InsertRowAndCapture(to); end,
        function() return mpc.clipMatrix.GetRows() > rows or contents(to) ~= below; end,
        "New row", "has the clips that play", "was not made");
end

local function deleteClip()
    if isClip() then
        local c, r = column, row;
        chore(function() mpc.clipMatrix.DeleteClip(c, r); end, function() return not mpc.clipMatrix.HasClip(c, r); end,
            "Clip", "deleted, Undo brings it back", "was not deleted");
    end
end

-- The rows below move up. With two rows alike and as many rows as before, only the count of changes tells.
local function deleteRow()
    local r, rows, was, commands = row, mpc.clipMatrix.GetRows(), contents(row), mpc.commandManager.NumCommands();
    chore(function() mpc.clipMatrix.DeleteRow(r); end, function()
        return mpc.clipMatrix.GetRows() < rows or contents(r) ~= was or mpc.commandManager.NumCommands() ~= commands;
    end, "Row " .. r, "deleted, Undo brings it back", "was not deleted");
end

local function back()
    list = table.remove(above);
end
tools.back = back;

-- The question before it. It starts on "Keep it".
local function question(title, name, hint, run)
    return function()
        return { title = title, lines = {
            { "Keep it", "CLOSE", "Nothing changes.", run = back },
            { name, "DELETE", hint, "Undo brings it back.", run = run },
        } };
    end;
end

local function clipList()
    local lines, there = {}, row < mpc.clipMatrix.GetRows();       -- F1-F8 can add the row after the last one
    local name = isClip() and mpc.clipMatrix.GetClipName(column, row) or nil;
    if name ~= nil then
        lines = {
            { "Duplicate clip", "COPY", "To the next empty slot of the track,", "row " .. nextEmpty(false) .. ".", run = copyClip },
            { "Name...", "OPEN", "Now: " .. name, into = nameList },
            { "Length of the loop...", "OPEN", "From the start of the clip, in bars.", into = lengthList },
            { "Clip settings", "OPEN", "The MPC's window: color, launch mode,", "launch quantization, time signature.", run = clipSettings },
            { "Delete clip...", "OPEN", "It asks first.", into = question("Delete the clip?", "Delete " .. name, "Only this clip, in row " .. row .. ".", deleteClip) },
        };
    end
    if there and contents(row) ~= "" then
        lines[#lines + 1] = { "Duplicate row", "COPY", "All its clips, to the next empty row.", run = copyRow };
    end
    if there and mpc.sequencer.Playing.value then
        lines[#lines + 1] = { "New row from what plays", "ADD", "The clips that play now, together in a", "new row under this one.", run = captureRow };
    end
    lines[#lines + 1] = { "Row into the arrangement", "OPEN", "The MPC's window: pick the row, then", "INSERT or REPLACE at the playhead.",
        run = window("Insert Clip Row") };
    if there then
        lines[#lines + 1] = { "Color of the row...", "OPEN", "For all tracks: row " .. row .. ".", into = rowColorList };
        lines[#lines + 1] = { "Delete row...", "OPEN", "It asks first.", into = question("Delete row " .. row .. "?", "Delete row " .. row,
            "All its clips. The rows below move up.", deleteRow) };
    end
    lines[#lines + 1] = { "Project...", "OPEN", "New, open, save a version, export.", into = toolsForProject };
    return { title = "Clip tools, row " .. row, lines = lines };
end

local function isThere()
    if tools.atStart then
        return start.isPage();
    end
    if list ~= nil and list.stays ~= nil and not list.stays() then
        return false;
    end
    local current = mpc.tracks.currentTrack;
    return buttonView() == "tools" and not idle and (column == nil or current.Index.value == column and
        current.Name.value == track and clips.shown);
end

function tools.pressed()
    if tools.open then
        if not tools.atStart then
            close();
        end
        return;
    end
    local current, index = currentNormalTrack();
    if job ~= nil or effects.loading then
        return;
    elseif effects.mpcPopup() ~= "No Popup" then
        show("Tools", "close the MPC's window first");
        return;
    elseif sequences.opensTools() then
        return;
    elseif buttonView() == nil and mpc.engineMode.CurrentMode.value == "Arrange" and knobPages[(kompleteKontrolS61.GetPage())] == "arrange" then
        sequences.arrangeTools();
        return;
    end
    setup.open = false;
    tools.open = true;
    if clips.shown and current ~= nil and rowsBefore + clipRow > 0 then
        column, row, track = index, rowsBefore + clipRow, current.Name.value;
        enter(clipList());
    else
        enter(toolsForProject());
    end
end

function tools.goesIn()
    return list ~= nil and (list.letters or list.lines[list.pick].into ~= nil);
end

function tools.push()
    if tools.atStart and not start.isPage() then
        return;                                          -- something was tapped on the MPC, and it loads that now
    elseif list.letters then
        addLetter(string.sub(letterRows[list.row], list.at, list.at));
        return;
    end
    local line = list.lines[list.pick];
    if line.into ~= nil then
        above[#above + 1] = list;
        enter(line.into());
    elseif line.run ~= nil then
        line.run();
    end
end

function tools.turn(count)
    if list.letters then
        turnLetters(count);
        return;
    end
    list.pick = math.max(1, math.min(list.pick + count, #list.lines));
    list.first = math.max(list.pick - linesShown + 1, math.min(list.first, list.pick));
end

function tools.step(note)
    if list.letters then
        if note == cursorRightNote then
            if list.text ~= "" then
                addLetter(" ");
            end
        elseif note ~= cursorLeftNote then
            list.row = math.max(1, math.min(list.row + (note == cursorUpNote and -1 or 1), #letterRows));
            list.at = math.min(list.at, #letterRows[list.row]);
        elseif list.text == "" then
            leaveLetters();
        else
            list.text = string.gsub(list.text, oneLetter .. "$", "");
        end
    elseif note == cursorUpNote or note == cursorDownNote then
        tools.turn(note == cursorUpNote and -rowsPerPush or rowsPerPush);
    elseif note == cursorRightNote then
        if tools.goesIn() then
            tools.push();
        end
    elseif #above > 0 then
        list, job = table.remove(above), nil;
    elseif not tools.atStart then
        local goBack = list.back;                        -- to another kind of list
        close();
        if goBack ~= nil then
            goBack();
        end
    end
end

-- An answer of the helper.
function tools.answered(answer)
    if job == nil or job.step ~= "list" and job.step ~= "check" then
        return;                                          -- the list was closed meanwhile
    end
    local now, ok, projects = job, pcall(dofile, projectsFile);
    job = nil;
    projects = answer == projectsThere and ok and type(projects) == "table" and projects or { failed = true };
    if now.step == "list" then
        enter(projectList(now.what, projects));
        tools.turn(0);
        return;
    end
    -- The file is there when its name is no longer free.
    local good = projects.now ~= nil and projects.now[2] == now.from and projects.now[5] ~= now.path;
    for _, project in ipairs(projects) do
        good = good or project[2] == now.from and project[5] ~= now.path;
    end
    show(nameOf(now.path), good and "saved" or "was not saved");
end

-- The MPC runs our timer while it saves or loads, and it can ask first whether to save what is open.
local function carryOut()
    local now = job;
    local name = now.name or nameOf(now.path);
    job, effects.loading = { step = "busy", opening = now.step ~= "save" and name or nil }, true;
    local good = effects.run(now.step == "save" and mpc.project.Save or now.step == "empty" and mpc.project.New or mpc.project.Load, now.path);
    job, effects.loading = nil, false;
    if now.step ~= "save" and tools.isAsked() then
        job = { step = "asks", opening = name, ticks = start.goneTicks,       -- the MPC loads once that is answered
            loads = mpc.tracks.normalTracks.Count.value == 0 };                -- it shows no "Progress" over its first screens
        return;
    elseif now.step == "save" then
        job = { step = "check", path = now.path, from = now.from, ticks = answerTicks };
        tell();
        return;
    end
    start.finish(name, good);
end

-- The MPC has another project, or still the one from before.
function start.finish(name, good)
    effects.stale = true;
    arrange.reset();                                     -- its loop and punch were the other project's
    sequences.reset();
    sequences.endVisit();
    lastMode = nil;
    if good and start.modes[mpc.engineMode.CurrentMode.value] then
        if effects.mpcPopup() == "New Project" then
            mpc.ui.popups.CloseCurrentPopup();
        end
        mpc.engineMode.RequestModeChange("Main Mode");   -- the first screens stay otherwise
    end
    show(name, good and "is open" or "not opened");
end

-- The MPC's first screens. While it asks for a project, the S61 lists the newest ones. Whatever else it shows then,
-- such as the license or the sign-in, has no list, no track and nothing here that answers it.
start.modes = { ["Startup Wizard"] = true, ["New Project"] = true };       -- they stay when a script opens a project
start.goneTicks = 10;                                    -- the MPC can ask twice, and shows nothing in between
start.settleTicks = 10;                                  -- its pages slide in and out
start.ticks = 0;                                         -- how long it has been asking

function start.isPage()
    local popup = mpc.engineMode.CurrentPopup.value;
    return mpc.tracks.normalTracks.Count.value == 0 and
        (popup == "New Project" or popup == "No Popup" and mpc.engineMode.CurrentMode.value == "New Project");
end

-- Nothing to lose: these screens also come up over a project that has lost its last track, and the line below
-- does not ask.
function start.isUntouched()
    return mpc.commandManager.NumCommands() == 0;
end

start.emptyLine = { "Empty project", "OPEN", "One drum track, no sounds.", run = function()
    close();
    start.open("Empty project", { step = "empty", path = true, name = "Empty project", atStart = true });
end };

-- The screens tell first: the MPC can stand still while it loads.
function start.open(name, new)
    job = new;
    job.opening, job.wait = name, 5;
    start.since = nil;
end

-- The MPC makes a new project at once, and no script can tell whether the open one is saved.
function start.askNew()
    return { project = true, title = "New project?", lines = {
        { "Keep this project", "BACK", "Nothing changes.", "", run = tools.back },
        { "Save new version first...", "OPEN", "Then come back here for the new project.", "", into = function() return askForProjects("save"); end },
        { "New project", "START", "One drum track, no sounds. Unsaved work is", "lost, and Undo cannot bring it back.", run = function()
            close();
            start.open("New project", { step = "empty", path = true, name = "New project" });
        end },
    } };
end

function start.load(path)
    local atStart = tools.atStart;
    close();
    start.open(nameOf(path), { step = "load", path = path, atStart = atStart });
end

-- The MPC can crash on a project that was cut off, so the helper looks first whether it is all there.
function start.opener(path, number)
    return function()
        above[#above + 1] = list;
        enter({ project = true, title = "Open", lines = { { nameOf(path), "", "One moment..." } } });
        start.ask("s", number or 0, { step = "look", path = path, ticks = 3 * answerTicks });
    end;
end

start.asked = 0;                                         -- questions that the helper has not answered yet
function start.ask(command, number, new)
    job = new;
    start.asked = start.asked + 1;
    kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. "\7" .. command .. string.char(64 + number // 64, 64 + number % 64), helperPortIndex);
end

-- The folders of the drives, one list for each. The helper numbers them, 0 = the drives.
start.folderFile = "/tmp/s61fx/folder.lua";
start.folderThere = 75;                                  -- 76: it failed. 77: the project may be too large
start.memoryFile = "/tmp/s61fx/memory.lua";
function start.askForFolder(number, name)
    start.ask("S", number, { step = "folder", number = number, name = name, ticks = answerTicks });
    return { project = true, title = name, lines = { { "One moment...", "" } } };
end

-- Megabytes, in words.
local function memoryText(size)
    return size < 1000 and size .. " MB" or string.format("%.1f GB", size / 1024);
end

-- The samples of a project need more memory than there is.
function start.askAboutMemory(path)
    local ok, memory = pcall(dofile, start.memoryFile);
    ok = ok and type(memory) == "table" and type(memory[1]) == "number" and type(memory[2]) == "number";
    enter({ project = true, title = nameOf(path), lines = {
        { "Go back", "BACK", "Its samples need " .. (ok and memoryText(memory[1]) or "a lot") .. " of memory.",
            ok and "About " .. memoryText(memory[2]) .. " is free." or "", run = function()
                list, job = table.remove(above), nil;
            end },
        { "Open it anyway", "OPEN", "The MPC may run out of memory.", "", run = function() start.load(path); end },
    } });
end

function tools.folderAnswered(answer)
    start.asked = answer ~= nil and math.max(start.asked - 1, 0) or 0;
    if start.asked > 0 or job == nil or job.step ~= "folder" and job.step ~= "look" then
        return;                                          -- the list was closed or left meanwhile
    elseif job.step == "look" and answer == start.folderThere + 2 then
        local path = job.path;
        job = nil;
        start.askAboutMemory(path);
        return;
    elseif job.step == "look" and answer ~= start.folderThere + 1 then
        start.load(job.path);
        return;
    elseif job.step == "look" then
        enter({ project = true, title = "Open", lines = { { nameOf(job.path), "", "This file is damaged. The MPC can crash", "on it, so it was not opened." } } });
        job = nil;
        return;
    end
    local now, ok, folder = job, pcall(dofile, start.folderFile);
    ok = answer == start.folderThere and ok and type(folder) == "table";
    if ok and folder.number ~= now.number then
        return;                                          -- of a list that was left before it came
    end
    local lines = {};
    for i, entry in ipairs(ok and folder or {}) do
        local name, path, when, number = table.unpack(entry);
        lines[i] = when == nil and { name .. "...", "OPEN", "", into = function() return start.askForFolder(path, name); end } or
            { name, "OPEN", when, not tools.atStart and "The MPC asks if your work is not saved." or nil, run = start.opener(path, number) };
    end
    if #lines == 0 then
        lines[1] = { not ok and "Not there" or now.number == 0 and "No drives" or "Nothing here", "",
            not ok and "This folder could not be read." or now.number > 0 and "No project and no other folder." or "" };
    end
    job = nil;
    enter({ project = true, title = now.name, lines = lines });
end

-- Whether the MPC asks something, other than for a project: what to take over from one of MPC 2, or which plugins are missing.
function tools.isAsked()
    local popup = mpc.engineMode.CurrentPopup.value;
    return popup ~= "No Popup" and popup ~= "New Project" and popup ~= "Progress";
end

function tools.sawProgress()
    if job ~= nil and job.step == "asks" then
        job.loads, job.ticks = true, start.goneTicks;
    end
end

-- The name of the project that the MPC is loading for us, and the page meanwhile. It reads nothing of the MPC.
function tools.opening()
    return job ~= nil and job.opening or nil;
end

function tools.updateOpening()
    local now = kompleteKontrolS61Controls.timer.Now();
    start.since = start.since or now;
    local seconds = ((now - start.since) & 0xFFFFFFFF) // 1000;
    setText(slots.page, "tools");
    setText(slots.status, "----");
    setText(slots.window, "");
    setText(slots.color, "");
    setText(slots.encoder, "");
    setText(slots.encoderTouch, "");
    setText(slots.name, "Project");
    setText(slots.title, "Opening");
    for i = 1, 12 do
        setText(slots.choice + i - 1, i == 1 and tools.opening() or "");
    end
    setText(slots.choiceNow, "");
    setText(slots.choicePick, -1);
    setText(slots.popup, seconds > 0 and string.format("%d:%02d", seconds // 60, seconds % 60) or "");
    for i = 0, 1 do
        setText(slots.option + i, "");
        setText(slots.optionValue + i, "");
        setText(slots.hint + i, i == 0 and "The MPC loads it. A large project can" or "take minutes.");
    end
    setText(slots.button, "");
end

function tools.tickAtStart()
    start.ticks = start.isPage() and start.ticks + 1 or 0;
    if start.ticks >= start.settleTicks and options.startList == 1 and setup.isLoaded() and effects.connected and not tools.open and job == nil then
        tools.open, tools.atStart = true, true;
        enter(askForProjects("load"));
    end
end

function tools.tick()
    if tools.open and not isThere() then
        close();
    end
    if checked ~= nil then
        local good = checked.isDone();
        checked.ticks = checked.ticks - 1;
        if good or checked.ticks <= 0 then
            show(checked.title, good and checked.good or checked.bad);
            checked = nil;
        end
    end
    if job == nil then
        return;
    elseif (job.step == "save" or job.step == "load" or job.step == "empty") and effects.isRecording() then
        job = nil;
        show("Project", "not while recording");
    elseif job.atStart and not start.isPage() then
        job = nil;                                       -- another one was tapped on the MPC first
    elseif job.wait ~= nil and job.wait > 0 then
        job.wait = job.wait - 1;
    elseif job.step == "asks" then
        job.ticks = tools.isAsked() and start.goneTicks or job.ticks - 1;
        if job.ticks <= 0 then
            local now = job;
            job = nil;
            start.finish(now.opening, now.loads and mpc.tracks.normalTracks.Count.value > 0);
        end
    elseif job.step == "save" or job.step == "load" or job.step == "empty" then
        carryOut();
    elseif job.ticks ~= nil then
        job.ticks = job.ticks - 1;
        if job.ticks <= 0 and (job.step == "folder" or job.step == "look") then
            tools.folderAnswered(nil);
        elseif job.ticks <= 0 then
            tools.answered(projectsFailed);
        end
    end
end

function tools.update()
    if list.color ~= nil then
        setText(slots.color, list.color);
    end
    if list.letters then
        setText(slots.page, "letters");
        for i = 0, 7 do
            setText(slots.button + i, tools.keyLight(i) and (i == 0 and "CLEAR" or i == 6 and "CANCEL" or "DONE") or "");
        end
        if list.name ~= nil then
            setText(slots.name, list.name);
        end
        setText(slots.title, list.title);
        setText(slots.option, list.text);
        for i, letters in ipairs(letterRows) do
            setText(slots.choice + i - 1, letters);
        end
        setText(slots.choiceNow, list.row - 1);
        setText(slots.choicePick, list.at - 1);
        setText(slots.popup, letterCount() .. " of " .. lettersMost .. " letters");
        setText(slots.hint, list.hint or "");
        return;
    end
    local line = list.lines[list.pick];
    for i = 1, 12 do
        local shown = i <= linesShown and list.lines[list.first + i - 1] or nil;
        setText(slots.choice + i - 1, shown ~= nil and shown[1] or "");
    end
    if list.project or list.name ~= nil then
        setText(slots.name, list.name or "Project");     -- in place of the track's
    end
    setText(slots.title, list.title .. (#list.lines > linesShown and ", " .. list.pick .. " of " .. #list.lines or ""));
    setText(slots.choiceNow, "");
    setText(slots.choicePick, list.pick - list.first);
    setText(slots.popup, line[1]);
    for i = 0, 1 do
        setText(slots.option + i, "");
        setText(slots.optionValue + i, "");
        setText(slots.hint + i, line[3 + i] or "");
    end
    setText(slots.button, line[2]);
end

end)();

------------------------------------------ SOUND ----------------------------------------------

-- The sound of a drum or keygroup track, for SETTINGS below: the pages of the MPC's Track Edit, the pad or keygroup
-- that they work on, its envelopes as a drawing, and its Mod Matrix. The Q-Links carry most of it. What they leave
-- out in the Mod Matrix is reached with a tap on the field and the MPC's data wheel. No script can read those
-- fields, so the MPC saves the track when the pages open, and the helper reads them there.
panel.sound = {};

(function()

local sound = panel.sound;
sound.points = 32;                                       -- of the Mod Matrix
sound.pad = nil;                                         -- the pad or keygroup that the MPC edits, from 0
sound.opened = {};                                       -- names of the tracks whose sound has been open here
sound.parts = {};                                        -- pad -> what the helper has read, see tell_sound there

-- The tabs of Track Edit, as F1-F8, and their pages: { title, tab, place, a Q-Link that no other page has }. A tab
-- that is pressed again goes to its next page.
local function matrix(tab)
    local pages = {};
    for place = 0, 7 do
        pages[place + 1] = { "MOD MATRIX", tab, place, "Mod " .. place * 4 + 1 .. " Source" };
    end
    return pages;
end
sound.tabs = {
    Drum = {
        { "GLOBAL", { "GLOBAL", 0, 0, "Velocity Scaling" }, { "PLAY", 0, 0, "Velocity Scaling" } },
        { "SAMPLES", { "SAMPLE", 1, 0, "Startx1000" }, { "TUNE / MIX", 1, 1, "Layer 1 Semi Tune" }, { "VELOCITY", 1, 2, "Layer 1 Vel Start" },
            { "RANDOM", 1, 3, "Layer 1 Pitch Random" }, { "TUNE 5-8", 1, 1, "Layer 5 Semi Tune" }, { "VELOCITY 5-8", 1, 2, "Layer 5 Vel Start" },
            { "RANDOM 5-8", 1, 3, "Layer 5 Pitch Random" } },
        { "ENVELOPES", { "AMP ENV", 2, 0, "Amp Env Attack" }, { "FILTER ENV", 2, 1, "Filter Env Attack" }, { "PITCH ENV", 2, 2, "Pitch Env Attack" } },
        { "MODS", { "MODS", 3, 0, "Velocity to Start" } },
        { "EFFECTS", { "SENDS", 4, 0, "Send 1" }, { "DRUM FX", 4, 1, "DrumFX Type1" }, { "INSERTS", 4, 0, "Send 1" } },
        { "LFOS", { "LFO 1", 5, 0, "LFO Wave" }, { "LFO 2", 5, 1, "LFO 2 Wave" } },
        { "UTILITIES", { "UTILITIES", 6, 0, "Ramp 1 Time" } },
        { "MATRIX", table.unpack(matrix(7)) },
    },
    Keygroup = {
        { "GLOBAL", { "GLOBAL", 0, 0, "Keygroup Low Note" } },
        { "SAMPLES", { "SAMPLE", 1, 0, "Startx1000" }, { "TUNE / MIX", 1, 1, "Layer 1 Semi Tune" }, { "VELOCITY", 1, 2, "Layer 1 Vel Start" },
            { "TUNE 5-8", 1, 1, "Layer 5 Semi Tune" }, { "VELOCITY 5-8", 1, 2, "Layer 5 Vel Start" } },
        { "FILTERS", { "FILTERS", 2, 0, "Filter Routing" } },
        { "ENVELOPES", { "AMP ENV", 3, 0, "Amp Env Attack" }, { "FILTER ENV", 3, 1, "Filter Env Attack" }, { "PITCH ENV", 3, 2, "Pitch Env Attack" },
            { "AUX ENV", 3, 3, "Aux Env Attack" } },
        { "LFOS", { "LFO 1", 4, 0, "LFO Wave" }, { "LFO 2", 4, 1, "LFO 2 Wave" }, { "GLOBAL LFO 1", 4, 2, "Global LFO 1 Wave" },
            { "GLOBAL LFO 2", 4, 3, "Global LFO 2 Wave" } },
        { "UTILITIES", { "UTILITIES", 5, 0, "Ramp 1 Time" }, { "SENSITIVITY", 5, 1, "Vel To Filter Cutoff" }, { "RANDOM 1-4", 8, 0, "Layer 1 Pitch Random" },
            { "RANDOM 5-8", 8, 1, "Layer 5 Pitch Random" } },
        { "KG STACK", { "KG STACK", 6, 0, "Unison Voices" }, { "STACK NOTES", 6, 1, "Note 1 Shift" }, { "STACK DELAY", 6, 2, "Note 1 Enabled" } },
        { "MATRIX", table.unpack(matrix(7)) },
    },
    Legacy = {
        { "GLOBAL", { "GLOBAL", 0, 0, "Keygroup Low Note" } },
        { "SAMPLES", { "SAMPLE", 1, 0, "Startx1000" }, { "TUNE / MIX", 1, 1, "Layer 1 Semi Tune" }, { "VELOCITY", 1, 2, "Layer 1 Vel Start" },
            { "RANDOM", 1, 3, "Layer 1 Pitch Random" },
            { "TUNE 5-8", 1, 1, "Layer 5 Semi Tune" }, { "VELOCITY 5-8", 1, 2, "Layer 5 Vel Start" }, { "RANDOM 5-8", 1, 3, "Layer 5 Pitch Random" } },
        { "ENVELOPES", { "AMP ENV", 2, 0, "Amp Env Attack" }, { "FILTER ENV", 2, 1, "Filter Env Attack" }, { "PITCH ENV", 2, 2, "Pitch Env Attack" } },
        { "LFO", { "LFO", 3, 0, "LFO Wave" } },
        { "MODS", { "MODS", 4, 0, "Portamento Time" } },
        { "EFFECTS", { "SENDS", 5, 0, "Send 1" } },
    },
};

-- All of a type's pages in one list, as panel's: each with its tab here from 1.
function sound.pagesOf(kind)
    local pages = {};
    for number, tab in ipairs(sound.tabs[kind]) do
        for i = 2, #tab do
            local page = tab[i];
            pages[#pages + 1] = { page[1], page[2], page[3], sign = page[4], tab = number };
        end
    end
    return pages;
end

local function qlinkNamed(name)
    local qlinks = mpc.controlSurface.qlinks;
    for i = 0, 15 do
        if qlinks[i].TargetName.value == name then
            return qlinks[i];
        end
    end
end
sound.qlinkNamed = qlinkNamed;

function sound.signed(page)
    if qlinkNamed(page.sign) ~= nil or page[1] ~= "SAMPLE" then
        return qlinkNamed(page.sign) ~= nil;
    end
    return qlinkNamed("Oscillator") ~= nil or qlinkNamed("Zoom") ~= nil or sound.isNameless();    -- nothing on it can keep Zoom
end

-- A page of layers 5-8 on a pad or keygroup that has no sound on any of them.
function sound.isEmpty(page)
    if sound.everyone or not sound.parts.ok or not string.find(page[1], "5-8", 1, true) then
        return false;
    end
    local part = sound.parts[sound.pad];                 -- nil: it has nothing at all
    return part == nil or part.layer ~= nil and part.layer[5] == nil and part.layer[6] == nil and part.layer[7] == nil and part.layer[8] == nil;
end

-- No Q-Link has a name: the SAMPLES page with nothing on the layer, or for a while any page after the MPC has saved.
function sound.isNameless()
    for i = 0, 15 do
        local name = mpc.controlSurface.qlinks[i].TargetName.value;
        if name ~= "" and name ~= "OFF" then
            return false;
        end
    end
    return true;
end

-- What a page changes. The keygroups of a track share most of it: only Global, the samples, the level and pan beside
-- the amp envelope and the tuning beside the pitch envelope are each one's own. In Legacy each has all of it.
local samplesTab = 1;
sound.nameless = 0;                                      -- how often its Q-Links had none of its names, as around a save
local own = { GLOBAL = true, ["AMP ENV"] = true, ["PITCH ENV"] = true, ["RANDOM 1-4"] = true, ["RANDOM 5-8"] = true };
function sound.text(page)
    if sound.pad == nil then
        return "";
    elseif sound.everyone and page ~= nil and page[1] == "SAMPLE" or
            sound.kind == "Keygroup" and page ~= nil and not own[page[1]] and page[2] ~= samplesTab then
        return "All keygroups";
    end
    local part = sound.parts[sound.pad];
    local name = part ~= nil and part.name or "";
    if sound.kind == "Drum" then
        return string.format("%s%02d  %s", string.char(65 + sound.pad // 16 % 8), sound.pad % 16 + 1, name);
    end
    return "KG " .. sound.pad + 1 .. "  " .. name;
end

-------------------------------- Envelopes ------------------------------

local envelopes = { "Amp", "Filter", "Pitch", "Aux" };
local shapeParts = { "Delay", "Attack", "Hold", "Decay", "Sustain", "Release" };

-- Which Q-Link each knob turns on some pages, or nil for the MPC's order. On a drum track and an old keygroup the stages
-- of an envelope are below its curve, then what goes with them; the page's fields have the rest. And on VELOCITY, also of keygroups, the
-- samples have no knob: one click of it takes the sample off.
local stages = { "Attack", "Hold", "Decay", "Sustain", "Release" };
local mpcOrder = { 12, 8, 4, 0, 13, 9, 5, 1, 14, 10, 6, 2, 15, 11, 7, 3 };       -- the Q-Links by row, from the top
local besides = {
    Amp = { "Level", "Pan", "Velocity To Amp", "Velocity To Amp Attack" },
    Filter = { "Filter Cutoff", "Filter Resonance", "Filter Env Depth", "Vel To Filter Cutoff" },
    Pitch = { "Pitch Env Depth", "Velocity To Pitch", "Global Semi Tune", "Global Fine Tune" },
};
function sound.orderOf(page)
    local title = page ~= nil and page[1] or "";
    local envelope, isVelocity = sound.kind ~= "Keygroup" and string.match(title, "^(%u+) ENV$") or nil, string.sub(title, 1, 8) == "VELOCITY";
    if envelope == nil and not isVelocity and title ~= "DRUM FX" then
        return nil;
    end
    local at, order = {}, {};
    for i = 0, 15 do
        at[mpc.controlSurface.qlinks[i].TargetName.value] = i;
    end
    at[""] = nil;
    if at[page.sign] == nil then
        return order;                                    -- the MPC shows another page yet
    elseif title == "DRUM FX" then                       -- the amounts. What each one is, the fields tell
        for i = 1, 8 do
            order[i] = at["DrumFX " .. i];
        end
        return order;
    elseif isVelocity then
        local first = tonumber(string.match(page.sign, "%d"));
        for place, name in ipairs({ "Vel Start", "Vel End", "Offset" }) do
            for i = 0, 3 do
                order[place * 4 - 3 + i] = at["Layer " .. first + i .. " " .. name];
            end
        end
        return order;
    end
    envelope = envelope:sub(1, 1) .. envelope:sub(2):lower();
    for _, stage in ipairs(stages) do
        local name = envelope .. " Env " .. stage;
        order[#order + 1] = at[name];
        at[name] = nil;
    end
    if sound.kind == "Legacy" then
        -- Then the MPC's order. The curve covers knobs 9-12.
        local rest = {};
        for _, i in ipairs(mpcOrder) do
            local name = mpc.controlSurface.qlinks[i].TargetName.value;
            if at[name] == i then
                rest[#rest + 1] = i;
            end
        end
        for k, i in ipairs(rest) do
            order[k <= 4 and 4 + k or 8 + k] = i;
        end
        return order;
    end
    for i, name in ipairs(besides[envelope]) do
        order[4 + i] = at[name];
    end
    return order;
end

-- The envelope of a page as the helper draws it, or nothing. marked: the name of the setting that the encoder is on.
function sound.shape(page, marked)
    for number, envelope in ipairs(envelopes) do
        if page ~= nil and page.tab ~= nil and page[1] == string.upper(envelope) .. " ENV" then
            local words, turned, sustains = {}, -1, false;
            for i, part in ipairs(shapeParts) do
                local name = envelope .. " Env " .. part;
                local qlink = qlinkNamed(name);
                words[i] = qlink ~= nil and math.floor(qlink.GetPosition() / 1.27 + 0.5) or 0;
                sustains = sustains or part == "Sustain" and qlink ~= nil;
                turned = marked == name and i - 1 or turned;
            end
            local part = sound.parts[sound.pad];
            for i = 1, 3 do
                local bend = part ~= nil and part.curves[(number - 1) * 3 + i] or 0.375;
                words[#words + 1] = math.floor(bend * 100 + 0.5);
            end
            words[#words + 1] = turned;
            local mode = qlinkNamed(envelope .. " Env Decay Mode");
            local atEnd = mode ~= nil and (mode.ValueString.value == "End" or mode.ValueString.value == "ON");
            return (sustains and "s " or atEnd and "e " or "a ") .. table.concat(words, " ");
        end
    end
    return "";
end

end)();

------------------------------- Mod Matrix ------------------------------

-- In a function of its own, because Lua allows 200 local names in each.
(function()

local sound = panel.sound;
local fieldX = { source = 89, amount = 235, target = 380, viaAmount = 919, min = 576, max = 650, bipolar = 502, via = 772, shaper = 1063, shaperAmount = 1208 };  -- on the MPC
local firstRowY, rowHeight = 326, 116;
local tapTicks, waitTicks, keepTicks = 2, 2, 12;          -- a tap lasts, the MPC needs, the field stays chosen
local twistMax = 60;                                     -- the data wheel takes no more at once
local lineCount = 5;
local checkTicks = 4;                                    -- until a Q-Link's text has followed
local clicksPerItem = 6;                                 -- as the other knobs that step through a list
-- What a point has: the order in which the helper tells it, and what it is when the MPC has made it.
local order = { "source", "amount", "target", "bipolar", "min", "max", "via", "viaAmount", "shaper", "shaperAmount" };
local usual = { source = 0, amount = 1, target = 0, bipolar = 0, min = 0, max = 1, via = 0, viaAmount = 1, shaper = 0, shaperAmount = 1 };
local fields = { "SOURCE", "TARGET", "DIRECTION", "VIA SOURCE", "SHAPER", "POINT" };
local keys = { "source", "target", "bipolar", "via", "shaper" };
-- The knobs, and the Q-Link that carries each, or nil: then it takes a tap and the data wheel.
local knobs = { { "Source", "source", "Source" }, { "Amount", "amount", "Amount" }, { "Target", "target", "Target" }, { "Min", "min" },
    { "Max", "max" }, { "Via Source", "via" }, { "Via Amount", "viaAmount", "Via Amount" }, { "Shaper Amount", "shaperAmount" } };

local lists = {};                                        -- see below
local points, pointsFor = {}, nil;                       -- of the pad pointsFor
local told = {};                                         -- Q-Link -> its value. In MPC 3.11 these stay with the pad that was edited
                                                         -- first, so the file tells what is there, and a value counts when it changes
local known = {};                                        -- pad -> its points, as the helper read them and as changed here
local marked, field, choosing = 1, nil, nil;             -- the point, 1-6 or nil, { key, pick }
local fresh;                                             -- a point just added, which has nothing yet
local adding = false;                                    -- the frame is on Add
local wheel = {};                                        -- turns for the data wheel, in order: { point, key, count }
local chosen, chosenTicks, hand = nil, 0, nil;           -- the field that the wheel moves, and a finger there
local left = {};                                         -- knob -> clicks not used yet
local waiting = 0;                                       -- ticks until the Q-Links' texts count

-- The entries in the MPC's order: { number in the file, name }. The MPC has other names for the values of an
-- oscillator, which depend on its type; the screens show them once one is chosen.
-- In a line here # stands for a layer, *8 for eight entries with it, and +6 for what the numbers grow by.
local function listFrom(...)
    local list = {};
    for number, name, count, grow in string.gmatch(table.concat({ ... }, "|"), "(%d+) ([^|*]+)%*?(%d*)%+?(%d*)") do
        for i = 1, tonumber(count) or 1 do
            list[#list + 1] = { number + (i - 1) * (tonumber(grow) or 1), (string.gsub(name, "#", i)) };
        end
    end
    table.sort(list, function(a, b) return a[1] < b[1]; end);
    return list;
end

lists.shapers = listFrom("0 Linear|1 Square|2 Cubic|3 Inv Square|4 Inv Cubic|5 Square Root|6 Cube Root|7 Double Sine|8 Quantize 0025|9 Quantize 0050",
    "10 Quantize 0075|11 Quantize 2550|12 Quantize 5075|13 Quantize 75100");
-- What drum and keygroup tracks both have, then what only one of them has.
local common = "0 None|1 LFO 1|2 LFO 2|5 Amp Env|6 Filter Env|7 Pitch Env|9 Ramp 1|10 Ramp 2|11 Velocity|16 Mod Wheel|17 Pitch Wheel" ..
    "|18 Poly Aftertouch|19 Channel Pressure|20 Expression|21 Sustain|22 Breath Control|23 Note Counter 1|24 Random 1|25 Random 2|26 Global Drift" ..
    "|27 Voice Drift|28 Note Counter 2";
lists.DrumSources = listFrom(common, "29 Pad X|30 Pad Y|31 Pad XY Center Dist|41 Pad XY Press Dist|42 Pad dX|43 Pad dY");
lists.KeygroupSources = listFrom(common, "3 Global LFO 1|4 Global LFO 2|8 Aux Env|12 Key Track|13 Key Track (88 keys)|14 Key Track (61 keys)|15 Key Track (49 keys)");
common = "0 None|1 Cutoff 1|3 Res 1|5 Filter 1 Level|8 Level|9 Pan|10 Pitch|11 Layer # Level*8|19 Layer # Pan*8|27 Layer # Tune*8|35 Layer # Fine*8" ..
    "|43 Sample Start|44 LFO # Speed*2|46 LFO # Level*2|48 LFO # Delay*2|50 LFO # Fade In*2" ..
    "|57 Amp Env Attack|58 Amp Env Hold|59 Amp Env Decay|60 Amp Env Sustain|61 Amp Env Release" ..
    "|63 Filter 1 Env Amount|65 Filter Env Attack|66 Filter Env Hold|67 Filter Env Decay|68 Filter Env Sustain|69 Filter Env Release" ..
    "|71 Pitch Env Amount|72 Pitch Env Attack|73 Pitch Env Hold|74 Pitch Env Decay|75 Pitch Env Sustain|76 Pitch Env Release|78 Aux Env Amount" ..
    "|89 Layer # Osc Start Phase*8+6|90 Layer # Osc Precision*8+6|91 Layer # Osc Fuzz*8+6|92 Layer # Osc 4*8+6|93 Layer # Osc 5*8+6|94 Layer # Osc 6*8+6" ..
    "|137 Layer # Sample Start*8|145 Layer # Play Offset*8|153 Layer Crossfade X|154 Layer Crossfade Y|163 Layer # Slice Index*8|171 Layer # Osc Decay*8";
lists.DrumTargets = listFrom(common, "155 Drum FX # Amount*8");
lists.KeygroupTargets = listFrom(common, "2 Cutoff 2|4 Res 2|6 Filter 2 Level|7 Filter Blend|52 Global LFO # Speed*2|54 Global LFO # Level*2|56 Portamento Time",
    "62 Amp Env Time Scale|64 Filter 2 Env Amount|70 Filter Env Time Scale|77 Pitch Env Time Scale|79 Aux Env Attack|80 Aux Env Hold|81 Aux Env Decay",
    "82 Aux Env Sustain|83 Aux Env Release|84 Aux Env Time Scale|85 Ramp # Time*2|87 Unison Detune|88 Harmonizer Mix");
-- F1-F8 while a list is open: from which number on.
lists.sourceGroups = { { "LFOS", 1 }, { "ENVS", 5 }, { "RAMPS", 9 }, { "PLAYING", 11 }, { "NOTES", 23 }, { "DRIFT", 26 }, { "PAD XY", 29 } };
lists.targetGroups = { { "SOUND", 1 }, { "LAYERS", 11 }, { "LFOS", 44 }, { "ENVS", 57 }, { "OSCS", 89 }, { "SAMPLES", 137 }, { "DRUM FX", 155 }, { "SLICES", 163 } };

local function listOf(key)
    return key == "shaper" and lists.shapers or lists[key == "target" and sound.kind .. "Targets" or sound.kind .. "Sources"] or {};
end

local function placeOf(key, number)
    for i, entry in ipairs(listOf(key)) do
        if entry[1] == number then
            return i;
        end
    end
end

local function nameOf(key, number)
    local place = placeOf(key, number);
    return place ~= nil and listOf(key)[place][2] or "No. " .. math.floor(number);
end

local function readPoints()
    pointsFor, fresh, choosing = sound.pad, nil, nil;
    local owner = sound.kind == "Keygroup" and "track" or sound.pad;  -- all keygroups of a track share one matrix
    if known[owner] ~= nil then
        points = known[owner];
        return;
    end
    points = {};
    known[owner] = points;
    local part = owner == "track" and sound.parts or sound.parts[owner];
    for number = 1, sound.points do
        local point, saved = {}, part ~= nil and part.points ~= nil and part.points[number] or {};
        for i, key in ipairs(order) do
            point[key] = saved[i] or usual[key];
        end
        points[number] = point;
    end
end

local function isUsed(number)
    return points[number].source ~= 0 or points[number].target ~= 0 or number == marked and not adding;
end

local function usedPoints()
    local used, free = {}, nil;
    for number = 1, sound.points do
        if isUsed(number) then
            used[#used + 1] = number;
        else
            free = free or number;
        end
    end
    return used, free;
end

function sound.resetMatrix()
    pointsFor, field, choosing, marked, adding, fresh = nil, nil, nil, 1, false, nil;
    told = {};
    sound.releaseHand();
end

-- The track was read again: the same pad can have other values now.
function sound.readAgain()
    known = {};
    if pointsFor == sound.pad and pointsFor ~= nil then
        readPoints();
        waiting = checkTicks;
    end
end

function sound.releaseHand()
    if hand ~= nil and hand.down then
        display.finger.up(hand.x, hand.y);
    end
    sound.old = sound.old or #wheel > 0;                 -- the screens show it already, and the MPC never got it
    hand, chosen, wheel = nil, nil, {};
end

-- The MPC's page must stay until the wheel has done what it has to.
function sound.isTurning()
    return #wheel > 0 or hand ~= nil;
end

-- The place (0-7) of the MPC's page with the marked point.
function sound.matrixPlace()
    return (marked - 1) // 4;
end

local function qlink(what)
    return sound.qlinkNamed("Mod " .. marked .. " " .. what);
end

-- The Q-Links are those of the point that the screens show.
function sound.matrixReady()
    return pointsFor == sound.pad and qlink("Source") ~= nil and panel.isThere();
end

-- Once a tick while the MPC shows the matrix.
function sound.matrixTick(ready)
    if pointsFor ~= sound.pad then
        sound.releaseHand();
        readPoints();
        adding = true;
        local used = usedPoints();
        marked, adding = used[1] or 1, #used == 0;
        field = nil;
        waiting = checkTicks;
    end
    if not ready or not sound.matrixReady() then
        waiting = checkTicks;
        return;
    end
    local point = points[marked];
    waiting = math.max(0, waiting - 1);
    if waiting == 0 then
        for _, what in ipairs({ "Source", "Target", "Amount", "Via Amount" }) do
            local link, key = qlink(what), what == "Via Amount" and "viaAmount" or string.lower(what);
            local name, now = link.TargetName.value, link.GetValue();
            if told[name] ~= nil and told[name] ~= now then
                if key == "amount" then
                    point.amount = now * 2 - 1;
                elseif key == "viaAmount" then
                    point.viaAmount = now;
                else
                    local entry = listOf(key)[math.floor(now * (#listOf(key) - 1) + 1.5)];
                    point[key .. "Text"] = string.match(link.ValueString.value, "^%s*(.-)%s*$");
                    point[key] = entry ~= nil and entry[1] or point[key];
                end
            end
            told[name] = now;
        end
        waiting = checkTicks;
    end
end

local playSign = "Velocity Scaling";                     -- a Q-Link of the page with Layer Play

-- One step a tick: a tap on the field, then the data wheel moves it. Not on another page than the point's.
function sound.turnWheel()
    chosenTicks = math.max(0, chosenTicks - 1);
    if hand ~= nil then
        hand.ticks = hand.ticks - 1;
        if hand.ticks <= 0 and hand.down then
            display.finger.up(hand.x, hand.y);
            hand.down, hand.ticks = false, waitTicks;
        elseif hand.ticks <= 0 then
            chosen, chosenTicks, hand = hand.field, keepTicks, nil;
        end
        return;
    end
    local job = wheel[1];
    if job == nil then
        return;
    elseif sound.qlinkNamed(job.x ~= nil and playSign or "Mod " .. job.point .. " Source") == nil then
        sound.releaseHand();
        return;
    elseif chosen ~= job.key .. job.point or chosenTicks == 0 then
        hand = { field = job.key .. job.point, x = job.x or fieldX[job.key], y = job.y or firstRowY + (job.point - 1) % 4 * rowHeight, ticks = tapTicks, down = true };
        display.finger.down(hand.x, hand.y);
        return;
    end
    local count = math.max(-twistMax, math.min(job.count, twistMax));
    mpc.controlSurface.dataDial.Twist(count);
    job.count, chosenTicks = job.count - count, keepTicks;
    if job.count == 0 then
        table.remove(wheel, 1);
    end
end

-- x and y are for a field of another page of Track Edit.
local function addTurn(key, count, x, y)
    for i, job in ipairs(wheel) do
        if job.key == key and (x ~= nil or job.point == marked) then
            job.count = job.count + count;
            if job.count == 0 then
                table.remove(wheel, i);
            end
            return;
        end
    end
    if count ~= 0 then
        wheel[#wheel + 1] = { point = x == nil and marked or 0, key = key, count = count, x = x, y = y };
    end
end

local onQLink = { source = "Source", amount = "Amount", target = "Target", viaAmount = "Via Amount" };

local function isQueued(key)
    for _, job in ipairs(wheel) do
        if job.key == key and job.point == marked then
            return true;
        end
    end
    return false;
end

-- Set a field of the marked point to a value as the file has it. The MPC drops a value that its Q-Link says already, even
-- if that is another pad's (see told), so such a one goes by the data wheel.
local function set(key, value)
    local point = points[marked];
    local count, position;                               -- for the data wheel, and for the Q-Link
    if key == "bipolar" then
        count = value - point[key];
    elseif key == "source" or key == "target" or key == "via" or key == "shaper" then
        count = placeOf(key, value) - (placeOf(key, point[key]) or 1);
        position = (placeOf(key, value) - 1) / (#listOf(key) - 1);
    else
        count = math.floor(value * 100 + 0.5) - math.floor(point[key] * 100 + 0.5);
        position = key == "amount" and (value + 1) / 2 or value;
    end
    local link = onQLink[key] ~= nil and qlink(onQLink[key]) or nil;
    if link == nil or isQueued(key) or math.abs(link.GetValue() - position) < 0.0005 then
        addTurn(key, count);
    else
        link.SetValue(position);
        waiting = checkTicks;
    end
    point[key] = value;
    if key == "source" or key == "target" then
        point[key .. "Text"] = nil;
    end
end

local function stepIn(list, place, count)
    return math.max(1, math.min(place + count, #list));
end

function sound.matrixKnob(knob)
    if pointsFor ~= sound.pad or adding then
        return "", "", nil;
    end
    local name, key = knobs[knob + 1][1], knobs[knob + 1][2];
    local value = points[marked][key];
    if key == "source" or key == "target" or key == "via" then
        local count = #listOf(key);
        return name, points[marked][key .. "Text"] or nameOf(key, value), count > 1 and ((placeOf(key, value) or 1) - 1) / (count - 1) or 0;
    elseif key == "amount" then
        return name, string.format("%d", math.floor(value * 100 + 0.5)), (value + 1) / 2, "center";
    end
    return name, string.format("%d", math.floor(value * 100 + 0.5)), value;
end

-- Whole entries for the clicks of a knob.
local function itemsFrom(knob, clicks)
    local sum = (left[knob] or 0) * clicks < 0 and clicks or (left[knob] or 0) + clicks;
    local items = sum > 0 and sum // clicksPerItem or -(-sum // clicksPerItem);
    left[knob] = sum - items * clicksPerItem;
    return items;
end

function sound.matrixTurned(knob, clicks)
    if adding or not sound.matrixReady() then
        return;
    end
    local key = knobs[knob + 1][2];
    local value = points[marked][key];
    if key == "source" or key == "target" or key == "via" then
        local items = itemsFrom(knob, clicks);
        local place = stepIn(listOf(key), placeOf(key, value) or 1, items);
        if items ~= 0 and listOf(key)[place][1] ~= value then
            set(key, listOf(key)[place][1]);
        end
        return;
    end
    local moved = math.max(key == "amount" and -100 or 0, math.min(math.floor(value * 100 + 0.5) + clicks, 100)) / 100;
    if moved ~= value then
        set(key, moved);
    end
end

---------------------- A pad's settings without Q-Links ----------------------

-- With Random and Crossfade the MPC has one field more below the first, so the others move.
local playFields = {
    { "Layer Play", "layerPlay", 250, 250, { "Cycle", "Velocity", "Random", "Crossfade" } },
    { "Sample Play", "samplePlay", 399, 520, { "One Shot", "Note Off", "Note On", "Toggle" } },
    { "Poly", "poly", 540, 625, { "Poly", "Mono" }, 32 },
    { "Mute Group", "muteGroup", 680, 730, { "Off" }, 32 },
};
local playX, random = 680, 2;

function sound.playKnob(knob)
    local item, part = playFields[knob + 1], sound.parts[sound.pad];
    if item == nil or part == nil then
        return "", "", nil;
    end
    local value = part[item[2]];
    return item[1], item[5][value + 1] or tostring(value), value / (item[6] or #item[5] - 1);
end

function sound.playTurned(knob, clicks, items)
    local item, part = playFields[knob + 1], sound.parts[sound.pad];
    if item == nil or part == nil or not panel.isThere() then
        return;
    end
    local value = part[item[2]];
    local count = math.max(0, math.min(value + (items or itemsFrom(knob, clicks)), item[6] or #item[5] - 1)) - value;
    if count ~= 0 and (item[2] == "layerPlay" or not sound.isTurning() or wheel[1] ~= nil and wheel[1].key == item[2]) then
        addTurn(item[2], count, playX, part.layerPlay >= random and item[4] or item[3]);
        part[item[2]] = value + count;
    end
end

-- Pushed: the next of its values, and after the last one the first.
function sound.playPush(knob)
    local item, part = playFields[knob + 1], sound.parts[sound.pad];
    if item ~= nil and part ~= nil then
        local value = part[item[2]];
        sound.playTurned(knob, 0, value == (item[6] or #item[5] - 1) and -value or 1);
    end
end

---------------------- Q-Links that keep another pad ---------------------

-- On a drum track these Q-Links go on telling the values of the pad that was edited first, as those of the Mod Matrix
-- do (MPC 3.11), though turning them sets this pad's. So their values come from the file: { place there, what it is }.
local kept = {
    ["Ramp 1 Time"] = { 1, "ramp" }, ["Ramp 2 Time"] = { 2, "ramp" }, ["Note Counter 1 Size"] = { 3, "counter" }, ["Note Counter 2 Size"] = { 4, "counter" },
    ["Voice Drift Speed"] = { 5, "drift" }, ["LFO Delay"] = { 6, "time" }, ["LFO Delay Sync"] = { 7, "sync" }, ["LFO Fade In"] = { 8, "time" },
    ["LFO Fade In Sync"] = { 9, "sync" }, ["LFO Level"] = { 10, "level" }, ["LFO 2 Delay"] = { 11, "time" }, ["LFO 2 Delay Sync"] = { 12, "sync" },
    ["LFO 2 Fade In"] = { 13, "time" }, ["LFO 2 Fade In Sync"] = { 14, "sync" }, ["LFO 2 Level"] = { 15, "level" }, ["LFO 2 Wave"] = { 16, "wave" },
    ["LFO 2 Rate"] = { 17, "rate" }, ["LFO 2 Sync"] = { 18, "sync" }, ["LFO 2 Reset"] = { 19, "reset" },
};
local choices = {
    wave = { "Sine", "Tri", "S&H", "Saw", "SawD", "Sqr", "Noise" },
    sync = { "None", "1", "1/2.", "1/2", "1/4.", "1/2T", "1/4", "1/8.", "1/4T", "1/8", "1/16.", "1/8T", "1/16", "1/16T", "1/32", "8", "6", "4", "3", "2", "1." },
    reset = { "Off", "On" },
};
local counterMin, counterMax = 2, 64;
local longest = 30000;                                   -- ms
local same = 0.0005;                                     -- a Q-Link that says this already drops the value
local said = {};                                         -- Q-Link -> what it said last

-- The values that the pad has, and the place of a Q-Link's there with what it is, or nil if the Q-Link itself is right.
local function keptOf(name)
    local item, part = kept[name], sound.parts[sound.pad];
    if item == nil or sound.kind ~= "Drum" or part == nil then
        return nil;
    end
    return part.kept, item[1], item[2];
end

-- Of the values in the file: from 0 to 1, as the Q-Links have it, and back.
local function toPosition(value, what)
    return what == "counter" and (value - counterMin) / (counterMax - counterMin) or choices[what] ~= nil and value / (#choices[what] - 1) or value;
end
local function fromPosition(position, what)
    return what == "counter" and math.floor(position * (counterMax - counterMin) + counterMin + 0.5) or
        choices[what] ~= nil and math.floor(position * (#choices[what] - 1) + 0.5) or position;
end

-- The text and place of such a setting, or nil. A finger on the MPC moves its Q-Link, too: then that is right.
function sound.keptKnob(name)
    local values, place, what = keptOf(name);
    if values == nil then
        return nil;
    end
    local link = sound.qlinkNamed(name);
    local now = link ~= nil and link.GetValue() or said[name];
    if said[name] ~= nil and said[name] ~= now then
        values[place] = fromPosition(now, what);
    end
    said[name] = now;
    local value = values[place];
    local text;
    if choices[what] ~= nil then
        text = choices[what][value + 1] or "";
    elseif what == "counter" then
        text = tostring(math.floor(value));
    elseif what == "level" then
        text = tostring(math.floor(value * 127 + 0.5));
    elseif what == "time" or what == "ramp" then
        local ms = (value > 0 or what == "time") and longest ^ value or 0;
        text = ms < 1000 and string.format("%.1f ms", ms) or string.format("%.2f s", ms / 1000);
    else
        text = string.format("%.2f Hz", what == "rate" and 0.02 * 10000 ^ value or 0.01 + 29.99 * value);
    end
    return text, toPosition(value, what);
end

function sound.forgetKept()
    said = {};
end

-- Returns false if the knob's Q-Link is to be turned as usual. next: to the next one of its choices.
function sound.turnKept(knob, name, clicks, next)
    local values, place, what = keptOf(name);
    if values == nil then
        return false;
    elseif not panel.isThere() or sound.qlinkNamed(name) == nil then
        return true;
    end
    local value = values[place];
    if choices[what] ~= nil then
        local last = #choices[what] - 1;
        value = next and (value + 1) % (last + 1) or math.max(0, math.min(value + itemsFrom(knob, clicks), last));
    elseif what == "counter" then
        value = math.max(counterMin, math.min(value + clicks, counterMax));
    else
        value = math.max(0, math.min(value + clicks / 127, 1));
    end
    if value ~= values[place] then
        values[place] = value;
        local link, position = sound.qlinkNamed(name), toPosition(value, what);
        if math.abs(link.GetValue() - position) < same then
            position = position > 0.5 and position - 4 * same or position + 4 * same;
            values[place] = fromPosition(position, what);
        end
        link.SetValue(position);
        said[name] = nil;                                -- what it says next is ours, or the other pad's
    end
    return true;
end

-------------------------------- Encoder --------------------------------

local function groupsOf(key)
    return key == "target" and lists.targetGroups or key ~= "shaper" and lists.sourceGroups or {};
end

local function openList(key)
    choosing = { key = key, pick = placeOf(key, points[marked][key]) or 1 };
end

function sound.matrixTurn(count)
    if choosing == nil and pointsFor ~= sound.pad then
        return;                                          -- not read yet
    end
    if choosing ~= nil then
        choosing.pick = stepIn(listOf(choosing.key), choosing.pick, count);
    elseif field ~= nil then
        field = math.max(1, math.min(field + count, #fields));
    else
        local used, free = usedPoints();
        local at = #used + 1;
        for i, number in ipairs(used) do
            at = not adding and number == marked and i or at;
        end
        at = math.max(1, math.min(at + count, #used + (free ~= nil and 1 or 0)));
        adding = used[at] == nil;
        marked = used[at] or marked;
    end
end

local function clear()
    for _, key in ipairs(order) do
        if points[marked][key] ~= usual[key] then
            set(key, usual[key]);
        end
    end
    points[marked].sourceText, points[marked].targetText = nil, nil;
    show("Point " .. marked, "cleared");
    field, fresh, adding = nil, nil, true;
    local used = usedPoints();
    local next = used[#used];                            -- the frame goes to the one after it, or the last one
    for i = #used, 1, -1 do
        next = used[i] > marked and used[i] or next;
    end
    marked, adding = next or marked, next == nil;
end

function sound.matrixPush()
    if choosing == nil and pointsFor ~= sound.pad then
        return;                                          -- not read yet
    end
    if choosing ~= nil then
        if not sound.matrixReady() then
            return;
        end
        local key, value = choosing.key, listOf(choosing.key)[choosing.pick][1];
        if value ~= points[marked][key] then
            set(key, value);
        end
        choosing = nil;
        if marked == fresh and key == "source" and value ~= 0 then
            field = 2;
            openList("target");                          -- a new point needs both
        elseif marked == fresh and key == "target" then
            fresh = nil;
        end
    elseif field == nil then
        if adding then
            local _, free = usedPoints();
            if free == nil then
                return;
            end
            marked, fresh, adding = free, free, false;
            field = 1;
            openList("source");
        else
            field = 1;
        end
    elseif not sound.matrixReady() then
        return;
    elseif field == #fields then
        clear();
    elseif keys[field] == "bipolar" then
        set("bipolar", 1 - points[marked].bipolar);
    else
        openList(keys[field]);
    end
end

-- To a side. Returns false if that leaves the page.
function sound.matrixStep(count)
    if choosing ~= nil then
        if count > 0 then
            sound.matrixPush();
        else
            choosing = nil;
            if marked == fresh and points[marked].source == 0 then
                fresh, field, adding = nil, nil, true;   -- it was not to be
            end
        end
    elseif count < 0 and field ~= nil then
        field = nil;
    elseif count < 0 then
        return false;
    elseif field == nil then
        sound.matrixPush();
    else
        field = math.min(field + 1, #fields);
    end
    return true;
end

-- Up or down in a list. Returns false if none is open.
function sound.matrixTilt(count)
    if choosing == nil then
        return false;
    end
    sound.matrixTurn(count * lineCount);
    return true;
end

-- F1-F8 while a list is open: its parts. Returns false if none is open.
function sound.matrixKey(position)
    if choosing == nil then
        return false;
    end
    local group = groupsOf(choosing.key)[position + 1];
    if sound.matrixTab(position) ~= "" then
        for i, entry in ipairs(listOf(choosing.key)) do
            if entry[1] >= group[2] then
                choosing.pick = i;
                break;
            end
        end
    end
    return true;
end

-- The caption of F1-F8 there and whether it is lit, or nil if no list is open.
function sound.matrixTab(position)
    if choosing == nil then
        return nil;
    end
    local groups = groupsOf(choosing.key);
    local group, after = groups[position + 1], groups[position + 2];
    if group == nil or sound.kind ~= "Drum" and (group[1] == "DRUM FX" or group[1] == "PAD XY") then
        return "", nil;
    end
    local number = listOf(choosing.key)[choosing.pick][1];
    return group[1], number >= group[2] and (after == nil or number < after[2]);
end

function sound.matrixJobs()
    if choosing ~= nil then
        return "Line", "Choose", lineCount .. " lines", "Back";
    elseif field == nil then
        return "Point", adding and "Add a point" or "Its fields", "", adding and "Back" or "Back / in";
    end
    return "Field", field == #fields and "Clear" or keys[field] == "bipolar" and "Switch" or "Open list", "", "Back / next";
end

function sound.updateMatrix()
    if pointsFor ~= sound.pad then
        return;
    end
    local texts, total, first, pick, now = {}, 0, 0, 0, nil;
    if choosing ~= nil then
        local list = listOf(choosing.key);
        total, pick, now = #list, choosing.pick - 1, placeOf(choosing.key, points[marked][choosing.key]);
        now = now ~= nil and now - 1 or nil;
        first = math.max(0, math.min(pick - lineCount // 2, total - lineCount));
        for i = 1, lineCount do
            texts[i] = list[first + i] ~= nil and list[first + i][2] or "";
        end
    else
        local used, free = usedPoints();
        total = #used + (free ~= nil and 1 or 0);
        pick = #used;
        for i, number in ipairs(used) do
            pick = not adding and number == marked and i - 1 or pick;
        end
        first = math.max(0, math.min(pick - lineCount // 2, total - lineCount));
        for i = 1, lineCount do
            local number = used[first + i];
            local point = points[number];
            texts[i] = point ~= nil and table.concat({ number, math.floor(point.amount * 100 + 0.5), point.sourceText or nameOf("source", point.source),
                point.targetText or nameOf("target", point.target) }, "|") or first + i == total and free ~= nil and "+ Add a point" or "";
        end
    end
    for i = 1, lineCount do
        setText(slots.choice + i - 1, texts[i]);
    end
    setText(slots.choicePick, pick - first);
    setText(slots.choiceNow, now ~= nil and now >= first and now < first + lineCount and now - first or "");
    setText(slots.shape, (choosing ~= nil and "choose " or "points ") .. first .. " " .. total);
    local point = points[marked];
    for i = 1, #keys do
        local key = keys[i];
        setText(slots.option + i - 1, fields[i]);
        setText(slots.optionValue + i - 1, adding and "" or key == "bipolar" and (point.bipolar ~= 0 and "Bipolar" or "Unipolar") or
            point[key .. "Text"] or nameOf(key, point[key]));
    end
    setText(slots.hint, adding and "" or "Clear");
    setText(slots.optionRow, field ~= nil and field - 1 or "");
end

end)();

------------------------------------------ DRUM PAD -------------------------------------------

-- The pages of a drum track's pad that have their graphic above the knobs that change it: the sample or oscillator of a
-- layer with its waveform, and the three envelopes. A keygroup has the first of them, and what is said of a pad here goes
-- for it, too: the MPC's page is the same. What has no knob is a field, which the encoder turns. A sample has
-- few Q-Links: the rest takes a tap on the MPC's page and its data wheel. So before each of these the helper looks at the
-- MPC's screen, whether the SAMPLES page is there with the layer that the S61 shows. In a function of its own, because
-- Lua allows 200 local names in each.
(function()

local sound = panel.sound;
local answerLayer, answerSwitches, lastAnswer = 40, 57, 60;       -- of the helper to Q, see helper/effects.h
local answerAll, lastAll = 90, 93;                       -- the switches, if the MPC edits all keygroups at once
local layerCount, lineCount, fieldCount = 8, 7, 8;
local padSlice, allSlices, sliceMax = 129, 128, 129;     -- in the file. Its Q-Link has Pad at 0, then All, then the slices
local noteOn = 2;                                        -- of Sample Play
local historyMax = 512;                                  -- the MPC forgets older steps, and its count stands still
local dialMax = 60;                                      -- the data wheel takes no more at once
local semiMax, fineMax = 36, 99;
local clicksPerItem, clicksPerLine, clicksPerSemi = 6, 3, 3;
local viewLeast, viewSteps = 200, 200;                   -- samples in view at the highest zoom; clicks from edge to edge
local sureTicks, awayTicks, answerTicks = 10, 20, 30;    -- a look at the MPC's screen counts this long, then comes again if its page is
                                                         -- not there, and is answered in this time
local drawTicks, changeTicks, goalTicks = 4, 4, 30;      -- until the MPC has drawn a change, has made one, has opened a layer
local focusTicks = 12;                                   -- a field that was tapped stays chosen
local readAgainTicks = 30;
local warnedFor = 4000;                                  -- ms in which Undo pressed again means it
local padModes = { [0] = "Off", "Forward", "Alternating", "Reverse" };
local playNames = { [0] = "One Shot", "Note Off", "Note On", "Toggle" };
-- Places on the MPC's SAMPLES page.
local place = { sample = { 200, 487 }, loop = { 700, 487 }, semi = { 200, 697 }, fine = { 515, 697 }, trash = { 32, 470 }, reverse = { 719, 577 },
    padLoop = { 877, 577 }, toSample = { 87, 594 }, toOsc = { 87, 674 } };
local layerX, layerWidth, layerY = 109, 1062 / 7, 385;
local bothSigns = { "Startx1", "Oscillator" };           -- a layer with a sample, and one with an oscillator
local qlinkOf = { first = 0, last = 1, zoom = 3, scroll = 7, slice = 15, osc = 12 };
local oscKnobs, oscTune, oscFine = { 8, 4, 0, 13, 9, 5, 1 }, 14, 10;

local function split(text)
    local parts = {};
    for part in string.gmatch(text, "[^|]+") do
        parts[#parts + 1] = part;
    end
    return parts;
end

local filterTypes = split("Off|Low 1|Low 2|Low 4|Low 6|Low 8|High 1|High 2|High 4|High 6|High 8|Band 2|Band 4|Band 6|Band 8|BS 2P|BS 4P|BS 6P|BS 8P" ..
    "|BB 2P|BB 4P|BB 6P|BB 8P|Model 1|Model 2|Model 3|Vocal 1|Vocal 2|Vocal 3|MPC LP|Jura LP|Iona LP");
local effectTypes = split("RingMod|BitCrush|Decimator|TubeDrive|SoftClipper|HardClipper|LowPass|HighPass|Rectifier|BassE (Tight)|BassE (Med)|BassE (Wide)" ..
    "|WaveFolder|Gain");
-- The types of oscillators in the MPC's order (3.11). Its Q-Link tells and takes their number, from 0.
local oscillators = split("Warm Sine|Digital Sine|Saw Square|Digital Saw|Pulse|Noise|FM2|RM3" ..
    "|2 Sines|3 Sines|Clipped Sine|Crushed Sine 2|Crushed Sine 3|Crushed Sine 4|Crushed Sine 6|Crushed Sine 8|Elastic 1|Elastic 2|Elastic 3" ..
    "|Fibonacci|Folded Sine 2|Folded Sine 3|Folded Sine 4|Folded Sine 5|Folded Sine 6|Formant 2|Formant 3|Formant 4|Formant 5|Formant 6|Formant 7" ..
    "|Formant 8|Fractal Sine|Half-Sine 1|Half-Sine 2|Hashed Sine 1|Hashed Sine 2|Hashed Sine 3|Hashed Sine 4|Noisy Sine 1|Noisy Sine 2|Noisy Sine 3" ..
    "|RingMod1|RingMod2|RingMod3|Signal 1|Signal 2|Signal 3|Signal 4|Skewed Sine 1|Skewed Sine 2|Skewed Sine 3|TX 2|TX 3|TX 4|TX 5|TX 6|TX 7|TX 8" ..
    "|Vesuvio|Clipped Triangle|Crushed Triangle 4|Crushed Triangle 6|Crushed Triangle 8|Flash|Folded Triangle 2|Folded Triangle 3|Folded Triangle 4" ..
    "|Folded Triangle 5|Gyzeh|Gyzeh x2|Skewed Triangle 1|Skewed Triangle 2|Skewed Triangle 3|Skewed Triangle 4|Tri & Sine|Triangle|Triangle x2" ..
    "|Triangle x3|Triangle x4|Circular Saw|Crushed Saw 4|Crushed Saw 6|Crushed Saw 8|Folded Saw 2|Folded Saw 3|Folded Saw 4|Folded Saw 5|Gapped Saw" ..
    "|3 Stairs|4 Stairs|5 Stairs|Axel 1|Axel 2|Axel 3|Saw & Sqr|Sine & Sqr|Twin Mirrors|Two Towers|Angular 1|Angular 2|Angular 3|Aqueduct|Bat" ..
    "|Buggy Camel|Camel|Chaos|Devil's Tower|Double Duckie|Duckie|Jagged|Sharkfin 1|Sharkfin 2|Sharkfin 3|Logic 1|Logic 2|Logic 3|Parabola" ..
    "|Semi Circle|Skateboard|Kick|Snare|Hi-Hat (Open)|Hi-Hat (Closed)|Cymbal|Cowbell|Clave|RimShot|Clap|Maracas|Low Tom|Mid Tom|Hi Tom|Low Conga" ..
    "|Mid Conga|Hi Conga|Kick|Snare|RimShot|Clap|Low Tom|Mid Tom|Hi Tom|Hi-Hat (Closed)|Hi-Hat (Open)|Crash|Ride|Super Saw");
local oscKinds = { { "Basic", 0 }, { "Algorithmic", 8 }, { "Drum Model 8", 120 }, { "Drum Model 9", 136 }, { "Super Saw", 147 } };

local layer, switches = nil, 0;                          -- what the MPC has open, as last seen on its screen
local toldAll = false;                                   -- its Keygroup field is on All: the answer that comes next is about that
local goal, goalLeft;                                    -- the layer that it was told to open, and ticks left for it
local looking, dropped = nil, false;                     -- ticks since the helper was asked, or nil; its answer is too old
local doubted = false;                                   -- its last answer told of other switches than we know
local lookAge, quiet, again = math.huge, 0, false;       -- ticks since it answered, and until it is worth asking; ask then
local steps, rest = {}, 0;                               -- what is still to do on the MPC, one a tick
local field = {};                                        -- page -> the field with the frame
local list;                                              -- open: { tab, pick, question, want, finish, careful }
-- The tab with the files on the drives. The helper keeps that list and shows it. A file that was chosen becomes a target
-- like the lines of the other tabs, with its path: see sound.drive.load.
sound.drive = { open = false, last = false, pushes = 0, asked = 0, adding = false, added = {} };        -- added: path -> what it is in the project
local try;                                               -- the layer from before, and what we did since, see begin
local kept;                                              -- the same once it was kept, for Undo
local fixed;                                             -- the MPC's count of steps after we put start and end back
local checking;                                          -- an original that was put back: { pad, layer, loop } to compare with the file
local turns = {};                                        -- setting -> clicks of its knob that the MPC has not got yet
local left = {};                                         -- knob -> clicks not used yet
local focused, focusLeft = nil, 0;                       -- the MPC's field that the data wheel moves, and ticks that this counts
local opening;                                           -- the list that opens once the track is read
local names, lengths, channels = {}, {}, {};                           -- the samples of the project
local picture, hidden = 0, false;                        -- counts what the waveform has to follow; the old one is wrong
local toldBefore, ours = "", 0;                          -- the texts of the Q-Links; ticks that a change of them is ours
local countBefore = 0;                                   -- the MPC's count of steps
local savedAt, savedAgain = nil, false;                  -- the same when it began to save; the file is read once more
local waiting = 0;                                       -- ticks since something is not known that the file tells
local loopLock, learning;                                -- whether the loop goes with the start, or nil: the MPC does not tell. What
                                                         -- it has to be if not, for the next time that the file is read: { pad, layer, loop }
local typeText, typeNumber = "", 0;                      -- of the oscillator
local turned, turnedFor = {}, 0;                         -- Q-Link of an oscillator -> its position, and ticks since the last one
local frozen;                                            -- what the knobs showed before their values are read again
local behind;                                            -- the picture can still have the other layer open after that: { layer, ticks left }
local freshTicks, behindTicks = 10, 60;                  -- then they are; a busy MPC draws late

local function qlink(what)
    return mpc.controlSurface.qlinks[qlinkOf[what]];
end

local function has(what)
    return mpc.controlSurface.qlinks[what == "osc" and qlinkOf.osc or qlinkOf.first].TargetName.value == bothSigns[what == "osc" and 2 or 1];
end

-- What the open layer has: "sample", "osc" or "empty".
local function contents()
    return has("osc") and "osc" or has("sample") and "sample" or "empty";
end

local function numberOf(what)
    return tonumber(qlink(what).ValueString.value) or 0;
end

local function part()
    return sound.parts[sound.pad];
end

-- What the file and we know about the open layer, or nil.
local function record()
    return part() ~= nil and part().layer ~= nil and part().layer[layer or 0] or nil;
end

local function clean(name)
    return (string.gsub(name, "|", "/"));
end

-- The pad or keygroup that is open, and what the lines call it.
local function padName()
    return sound.kind == "Drum" and string.format("%s%02d", string.char(65 + sound.pad // 16 % 8), sound.pad % 16 + 1) or "KG " .. sound.pad + 1;
end

local function word()
    return sound.kind == "Drum" and "pad" or "keygroup";
end

-- Whole entries for the clicks of a knob.
local function itemsFrom(knob, clicks, size)
    local sum = (left[knob] or 0) * clicks < 0 and clicks or (left[knob] or 0) + clicks;
    local items = sum > 0 and sum // size or -(-sum // size);
    left[knob] = sum - items * size;
    return items;
end

-- With All in the MPC's Keygroup field a sample, start or end would go to every keygroup, and Undo would leave them all
-- with what the first one had. So the S61 only looks then. Returns whether it is so.
local function isForAll()
    if sound.everyone then
        show("All keygroups", "tilt down to pick one");
    end
    return sound.everyone;
end

-- The keys of a keygroup, and the one that plays the sample as it is, in the MPC's words.
local letters = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
local function keysOf(now, known)
    if now == nil or now.low == nil then
        return "";
    end
    local function key(number)
        return letters[number % 12 + 1] .. number // 12 - 2;
    end
    return "KEYS " .. key(now.low) .. " TO " .. key(now.high) .. ((known == nil or known.root == nil) and "" or known.root > 0 and "   ROOT " .. key(known.root - 1) or "   ROOT: SAMPLE'S");
end

local function placeOf(name)
    for i, other in ipairs(names) do
        if other == name then
            return i;
        end
    end
end

-- The MPC keeps the names in the order of the alphabet, so a sample that comes or goes moves the numbers of the others.
local function readNames()
    local before = names;
    names = mpc.samples.GetSampleNames() or {};
    local function follow(from, key, osc)
        if from ~= nil and not osc and from[key] ~= nil and from[key] > 0 then
            from[key] = placeOf(before[from[key]]) or 0;
        end
    end
    if try ~= nil then
        follow(try, "base", try.osc);
        follow(try, "other", not try.osc);
        follow(try.start, "number", try.start.osc);
        if try.now ~= try.start then
            follow(try.now, "number", try.now.osc);
        end
        if list ~= nil and list.want ~= try.now then
            follow(list.want, "number", list.want ~= nil and list.want.osc);
        end
        if list ~= nil and list.tab == "sample" then
            follow(list, "pick", list.pick > #before);
        end
    end
end

local function lengthOf(name)
    if lengths[name] == nil then
        local ok, about = pcall(mpc.samples.GetSampleMetadata, name);
        lengths[name] = ok and about ~= nil and tonumber(about._samples) or 0;
        channels[name] = ok and about ~= nil and tonumber(about._channels) or 0;
    end
    return lengths[name] > 0 and lengths[name] or nil;
end

-- What the helper has to look for in the waveform.
local function kindOfWave(name)
    if name ~= nil and name ~= "" then
        lengthOf(name);
    end
    return channels[name or ""] == 1 and "mono " or channels[name or ""] == 2 and "stereo " or "wave ";
end

-- What the MPC's history is at. After an Undo its next step has the same number.
local function countNow()
    return mpc.commandManager.NumCommands() * (mpc.commandManager.CanRedo() and -1 or 1);
end

local function typeNow()
    return math.floor(qlink("osc").GetValue() + 0.5);    -- some names are there twice
end

local function kindOf(number)
    local kind = oscKinds[1][1];
    for _, entry in ipairs(oscKinds) do
        kind = number >= entry[2] and entry[1] or kind;
    end
    return kind;
end

-- The MPC's waveform is another one now. wrong: what the S61 shows of it does not even belong to this sound.
local function redraw(wrong)
    picture = picture % 9999 + 1;
    hidden = hidden or wrong == true;
end

-------------------------------- The MPC's page --------------------------

local function look()
    if looking == nil and quiet == 0 then
        looking, dropped, again = 0, false, false;
        kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. "\7Q" .. string.char(64, 64), helperPortIndex);
    end
end

-- We have changed something there: what the helper has seen is from before. on: other things than its switches.
local function changed(on)
    quiet, ours = drawTicks, 2 * drawTicks;
    if not on then
        dropped, again = looking ~= nil, true;
    end
end

-- An answer of the helper: the open layer, with a sample or an oscillator, and before that the switches of a sample.
sound.missed, sound.missesTold = 0, 3;                   -- looks in a row without the page: the first can come too early
function sound.looked(answer)
    if answer >= sound.drive.chosen and answer <= sound.drive.none then
        sound.drive.answered(answer);
        return true;
    elseif answer >= answerAll and answer <= lastAll then
        switches, toldAll = answer - answerAll, true;
        return true;
    elseif answer < answerLayer or answer > lastAnswer then
        return false;
    elseif answer >= answerSwitches then
        switches, toldAll = answer - answerSwitches, false;
        return true;
    end
    local old, isAll = dropped, toldAll;
    looking, dropped, toldAll = nil, false, false;
    if old or frozen ~= nil then
        return true;
    end
    local page = answer - answerLayer;
    local now = page > 0 and (page - 1) % layerCount + 1 or nil;
    if behind ~= nil and (now == nil or now == behind.layer) then
        quiet, again = drawTicks, true;                  -- the knobs wait, as nobody knows which layer they would turn
        return true;
    end
    behind, lookAge = now == layer and behind or nil, 0; -- the other one can still come: this picture may be from before
    sound.missed = now == nil and sound.missed + 1 or 0;
    if now ~= nil then
        sound.everyone = isAll;
    end
    if now ~= nil and try ~= nil and now ~= try.layer then
        sound.closePad(true);                            -- a finger on the MPC has opened another one: what was tried stays
    end
    if now ~= layer then
        layer, turns = now, {};
        redraw(true);
    end
    if goal ~= nil and goal == now then
        goal = nil;
    elseif goal ~= nil then
        quiet, again = drawTicks, true;                  -- not drawn yet
    end
    local known = record();
    -- Of a keygroup this can still be the picture of the last one. There the MPC's history tells of a finger, see watch.
    if known ~= nil and page > 0 and page <= layerCount and known.osc == nil and known.slice ~= nil and (sound.kind == "Drum" or mpc.commandManager.NumCommands() >= historyMax) then
        local differs = switches & 3 ~= known.reverse + (known.mode > 0 and 2 or 0);
        doubted = differs and not doubted;
        if doubted then
            quiet, again = drawTicks, true;              -- perhaps not drawn yet
            return true;
        elseif differs then
            known.reverse, known.mode = switches & 1, switches & 2 == 0 and 0 or math.max(known.mode, 1);
            known.loop = nil;                            -- the file tells which of the three it is, or that the picture was old
        end
    end
    return true;
end

local function add(run, ticks)
    steps[#steps + 1] = { run = run, ticks = ticks or 0 };
end

local function tapOn(what)
    focused, focusLeft = nil, 0;
    sound.tap(place[what][1], place[what][2]);
    changed();
end

-- The data wheel moves a field once that was tapped.
local function choose(what)
    add(function()
        if focused ~= what then
            tapOn(what);
        end
        focused, focusLeft = what, focusTicks;
    end, focused ~= what and 4 or 2);                    -- a busy MPC needs some time for a tap
end

local function stop(text)
    sound.drive.shut();
    steps, list, try, goal, turns, turned, frozen = {}, nil, nil, nil, {}, {}, nil;
    sound.old = true;                                    -- what is there now, only the file tells
    show(padName(), text);
    return false;
end

-- The next steps only if the MPC still has the layer open that the S61 shows.
local function sure(which)
    local waited = 0;
    which = which or layer;
    add(function()
        if lookAge > sureTicks or layer == nil then
            waited = waited + 1;
            if waited > 3 * answerTicks then
                return stop("the MPC does not show it");
            end
            look();
            return "again";
        elseif layer ~= which then
            return stop("changed on the MPC");
        elseif sound.everyone then
            return stop("the MPC has all keygroups now");
        end
    end);
end

------------------------------- Another sound ----------------------------

-- Turning in the list puts each sound on the pad. The MPC takes a sample back with two steps of its Undo, but then start,
-- end, and loop are those that the sample itself has, not the pad's. So they are put back as well, see markers. Where that
-- would not give the loop back as it was, the list only shows names until one is chosen (careful).
local function begin()
    local known, history = record(), mpc.commandManager;
    local copy = known ~= nil and {} or nil;
    for key, value in pairs(known or {}) do
        copy[key] = value;
    end
    try = { pad = sound.pad, name = padName(), track = mpc.tracks.currentTrack.Index.value, layer = layer, known = copy, osc = has("osc"), switched = false, own = 0 };
    try.base = try.osc and typeNow() or (copy == nil or copy.name == "") and 0 or placeOf(copy.name);
    try.start = { osc = try.osc, number = try.base };
    try.now = try.start;
    try.undone = history.CanRedo();
    try.count = not try.undone and history.NumCommands() or nil;
    try.check = copy ~= nil and copy.name ~= "" and copy.osc == nil and (copy.tail or copy.loop > 0 and copy.loop ~= copy.first or copy.loop == 0 and copy.mode > 0);
end

local function isWhole(known)
    return known.first == 0 and known.last >= (lengthOf(known.name) or math.huge) - 1;
end

local function isExact(known)
    if known == nil or known.name == "" then
        return true;
    elseif known.tail or known.loop == nil then
        return false;
    elseif known.slice ~= padSlice then                  -- the pad's own start and end wait until Slice is on Pad again
        return isWhole(known) and known.loop == 0;
    end
    return known.loop == known.first or loopLock == false or isWhole(known);
end

-- The values of start and end, one after the other, that also bring the loop to its place. It has no Q-Link, but the end
-- does not go below it and neither does the start above it. With Loop Lock on it goes along with the start.
local function markers(known)
    local first, last, loop = known.first, known.last, known.loop or known.first;
    if loop == 0 or loop >= last then
        return { { "first", 0 }, { "last", last }, { "first", first } };
    end
    return { { "first", 0 }, { "last", loop }, { "last", last }, { "first", loop }, { "first", first } };
end

-- Whether the last steps in the MPC's history are ours. It does not count down with Undo.
local function isOurs(work)
    local history, own = mpc.commandManager, work.own + (work.switched and 1 or 0);
    if work.undone then
        return history.CanRedo();
    end
    return not history.CanRedo() and (work.count == nil or history.NumCommands() == math.min(work.count + own, historyMax));
end

local function takeBack(work, count)
    for _ = 1, count do
        mpc.commandManager.Undo();
    end
    if count > 0 then
        work.undone = true;
        changed();
    end
    if count > 0 and work.added then
        work.added = false;                              -- the sample has left the project with it
        readNames();
    end
end

-- We have made that many steps of the MPC's history. Returns whether it counts them, too.
local function made(work, count)
    local own = work.own + (work.switched and 1 or 0);
    if count > 0 then
        work.undone = false;
        work.count = work.count or mpc.commandManager.NumCommands() - own;
    end
    return isOurs(work);
end

local function notOurs()
    return stop("changed on the MPC, kept");
end

-- Add a file to the project before it goes on the pad. The MPC counts that as a step, which Undo takes back. So what was
-- only tried leaves nothing in the project, and for the rest it is one more of our steps. But where the MPC finds that it
-- has the sample already, its Undo takes away the one that was there, off all its pads. So a file never gets a name that
-- the project has, and one that we have added before is not added again.
function sound.drive.load(target)
    add(function()
        if not isOurs(try) then
            return notOurs();
        end
        takeBack(try, try.own);
        try.own = 0;
        try.now = try.switched and { osc = false, number = try.other } or try.start;
        sound.drive.tell("a", 2);
        local before = sound.drive.added[target.path];
        readNames();
        if before ~= nil and placeOf(before.name) ~= nil then
            lengths[before.name] = nil;
            if lengthOf(before.name) == before.length then
                target.name, target.number = before.name, placeOf(before.name);
                return;
            end
        end
        show(padName(), "loading " .. clean(target.name));
    end, sound.drive.showTicks);
    add(function()
        if target.number > 0 then
            return;
        end
        local work, there, name, number = try, {}, target.name, 1;
        readNames();
        for _, other in ipairs(names) do
            there[other] = true;
        end
        while there[name] do
            number = number + 1;
            name = target.name .. " (" .. number .. ")";
        end
        sound.drive.adding = true;                             -- the MPC runs our timer meanwhile
        pcall(mpc.samples.AddSample, target.path, name);
        sound.drive.adding = false;
        readNames();
        local failed, new = mpc.engineMode.CurrentPopup.value == sound.drive.failedPopup, nil;
        for _, other in ipairs(names) do
            new = there[other] and new or other;
        end
        if failed then
            mpc.ui.popups.CloseCurrentPopup();
        end
        changed();
        if try ~= work then                              -- the list was closed meanwhile
            work.own = 0;
            if not failed and new ~= nil then
                mpc.commandManager.Undo();
            end
            return;
        elseif failed or new == nil then
            takeBack(work, work.switched and 1 or 0);
            work.switched, work.now, steps = false, work.start, {};
            if list.want == target then
                list.want = nil;
            end
            redraw();
            show(padName(), "the MPC cannot load it");
            return;
        end
        lengths[new], channels[new] = nil, nil;
        target.name, target.number = new, placeOf(new);
        sound.drive.added[target.path] = { name = new, length = lengthOf(new) };
        work.own, work.added = 1, true;
        if not made(work, 1) then
            return notOurs();
        end
    end, changeTicks);
    sure(try.layer);
end

-- Put a sound on the pad: { osc = true or false, number }, and for a file { path, name }.
local function put(target)
    local other = target.osc ~= try.osc;
    sure(try.layer);
    if other ~= try.switched then
        add(function()
            if not isOurs(try) then
                return notOurs();
            end
            takeBack(try, try.own + (try.switched and 1 or 0));
            try.own, try.switched = 0, false;
        end, changeTicks);
        if other then
            add(function() tapOn(target.osc and "toOsc" or "toSample"); end, changeTicks);
            add(function()
                if has("osc") ~= target.osc then
                    return stop("did not change");
                end
                try.switched = true;
                if not made(try, 1) then
                    return notOurs();
                end
                try.other = target.osc and typeNow() or try.known ~= nil and placeOf(try.known.name) or 0;
            end);
        end
    end
    if target.path ~= nil then
        sound.drive.load(target);
    end
    if not target.osc then
        choose("sample");
    end
    local own = 0;
    add(function()
        if not isOurs(try) then
            return notOurs();
        end
        own = target.path ~= nil and try.own or 0;       -- the file is in the project now
        takeBack(try, try.own - own);
        try.own = own;
        local count = target.number - (try.switched and try.other or try.base);
        if target.osc and count ~= 0 then
            qlink("osc").SetValue(target.number);
            own = own + 1;
        end
        while count ~= 0 and not target.osc do
            local some = math.max(-dialMax, math.min(count, dialMax));
            mpc.controlSurface.dataDial.Twist(some);
            count, own = count - some, own + 2;
        end
        focusLeft = focusTicks;
        changed();
        redraw(true);
    end, changeTicks);
    add(function()
        local before = try.count ~= nil and try.count + (try.switched and 1 or 0) or nil;
        try.own = own;
        if not made(try, own) then
            if before ~= nil then                        -- the wheel has moved something else
                try.own = 0;
                takeBack(try, math.max(0, math.min(mpc.commandManager.NumCommands() - before, own)));
            end
            return stop("did not change");
        end
        try.now = target;
        if target.path ~= nil then
            sound.drive.tell("a", 1);
            show(padName(), "has " .. clean(target.name));
        end
        redraw();
    end);
end

-- What the layer has now, for the screens and the next time.
local function setRecord(pad, which, value)
    local now = sound.parts[pad];
    if now == nil or now.layer == nil then
        now = { layer = {}, name = "", samplePlay = 0 };
        sound.parts[pad], sound.old = now, true;         -- the pad was empty: the file tells the rest
    end
    now.layer[which], now.name = value, "";
    for i = layerCount, 1, -1 do
        local other = now.layer[i];
        now.name = other ~= nil and (other.osc or other.name) or now.name;
    end
end

-- Put the original sound back, with all it had. Then done.
local function bringBack(work, done)
    local known = work.known;
    sure(work.layer);
    add(function()
        if not isOurs(work) then
            return notOurs();
        end
        work.moved = work.own > 0 and work.osc == work.switched and known ~= nil and known.name ~= "";
        takeBack(work, work.own);
        work.own = 0;
        redraw(true);
    end, changeTicks);
    add(function()
        local set = work.moved and known.slice == padSlice and has("sample") and
            (known.first ~= numberOf("first") or known.last ~= numberOf("last") or known.first > 0);
        if set then
            add(function()
                for _, marker in ipairs(markers(known)) do
                    qlink(marker[1]).SetValue(marker[2]);
                end
                changed();
            end, changeTicks);
        end
        add(function()
            if work.switched and set then
                tapOn(work.osc and "toOsc" or "toSample");
            elseif work.switched then
                takeBack(work, 1);
            end
            work.switched = false;
        end, changeTicks);
        add(function()
            fixed = set and mpc.commandManager.NumCommands() or nil;
            setRecord(work.pad, work.layer, known);
            redraw();
            done();
            if work.moved and has("sample") and (known.first ~= numberOf("first") or known.last ~= numberOf("last")) and known.slice == padSlice then
                show(padName(), "start and end are not as before");
                sound.old = true;
            elseif work.moved and known.slice == padSlice and has("sample") then
                checking, sound.old = { pad = work.pad, layer = work.layer, loop = known.loop, mode = known.mode, name = work.name }, true;
            elseif work.moved and work.check then
                checking, sound.old = { pad = work.pad, layer = work.layer, loop = known.loop }, true;
            end
        end);
    end);
end

-- After its Undo the MPC has the sample's own Pad Loop, too: off or one of three kinds. Each press is the next one. This
-- waits for the file, because for a while after the Undo the MPC takes no touch there, and then until its page is back.
-- Should a press get lost all the same, the next look into the file tells, up to three times.
local function bringLoop(now, asked)
    lookAge = math.huge;
    sure(asked.layer);
    add(function() end, awayTicks);
    for _ = 1, (asked.mode - now.mode) % 4 do
        add(function() tapOn("padLoop"); end, changeTicks);
    end
    add(function()
        fixed, asked.tries = mpc.commandManager.NumCommands(), (asked.tries or 0) + 1;
        now.mode, checking, sound.old = asked.mode, asked, true;                -- the file tells whether that worked
        redraw();
    end);
end

-- The MPC saves the track now, for the helper.
function sound.savePad()
    savedAt = countNow();
end

-- The file was read again. An Undo or a change while the MPC saved is not in it.
function sound.readPad()
    savedAgain = savedAt ~= nil and savedAt ~= countNow() and not savedAgain;
    sound.old, savedAt = sound.old or savedAgain, nil;
    local known = checking ~= nil and sound.parts[checking.pad] ~= nil and sound.parts[checking.pad].layer or nil;
    local now = known ~= nil and known[checking.layer] or nil;
    if now ~= nil and checking.mode ~= nil and checking.mode ~= now.mode and (checking.tries or 0) < 3 and #steps == 0 and list == nil and sound.pad == checking.pad and layer == checking.layer then
        bringLoop(now, checking);
    elseif now ~= nil and (now.loop ~= checking.loop or now.mode ~= (checking.mode or now.mode)) then
        show(checking.name or padName(), "the loop is not as before");
    end
    known = learning ~= nil and sound.parts[learning.pad] ~= nil and sound.parts[learning.pad].layer or nil;
    known = known ~= nil and known[learning.layer] or nil;
    if known ~= nil and known.loop ~= nil and learning.loop ~= known.first and (known.loop == known.first or known.loop == learning.loop) then
        loopLock = known.loop == known.first;
    end
    learning = nil;
    checking, waiting, countBefore = nil, 0, countNow();
end

-- What was tried stays. gone: the MPC does not show it any more.
local function keep(gone)
    local work, now = try, try.now;
    local name = now.osc and oscillators[now.number + 1] or names[now.number];
    list, try = nil, nil;
    if work.own == 0 and not work.switched then
        return;
    end
    local known, old = {}, work.known or { name = "", reverse = 0, semi = 0, fine = 0, slice = padSlice };
    for key, value in pairs(old) do
        known[key] = value;
    end
    if now.osc then
        known.osc = name;
    else
        known.osc, known.name = nil, name;
        known.slice = old.name ~= "" and old.slice or padSlice;
        known.first, known.last = not gone and numberOf("first") or 0, not gone and numberOf("last") or 0;
        known.loop, known.mode, known.tail = nil, 0, false;                -- its own loop, only the file tells
    end
    setRecord(work.pad, work.layer, known);
    sound.old = sound.old or gone == true;
    kept, fixed = work, nil;
    show(work.name, "keeps " .. clean(name));
end

-- The sample comes off the pad. The MPC does it without a question, so the S61 has asked.
local function remove()
    local work, gone = try, try.known.name;
    sure(work.layer);
    add(function()
        if not isOurs(work) then
            return notOurs();
        end
        takeBack(work, work.own + (work.switched and 1 or 0));
        work.own, work.switched = 0, false;
    end, changeTicks);
    sure(work.layer);
    add(function() tapOn("trash"); redraw(true); end, changeTicks);
    add(function()
        if contents() ~= "empty" then
            return stop("not removed");
        end
        work.own = 2;
        made(work, 2);
        list, try, kept, fixed = nil, nil, work, nil;
        setRecord(work.pad, work.layer, nil);
        show(padName(), clean(gone) .. " removed");
    end);
end

-- Undo was pressed. Returns whether that is dealt with.
function sound.undoPad()
    if sound.inserts.isWorking() then
        show("Undo", "one moment");
        return true;
    end
    local open = panel.isSound() and panel.ownKnobs() == "sample";
    if open and list ~= nil then
        sound.padKey(7);
        return true;
    elseif open and #steps > 0 then
        return true;
    end
    if open and kept ~= nil and isForAll() then
        return true;
    end
    local work, was, history = kept, fixed, mpc.commandManager;
    kept, fixed = nil, nil;
    if work ~= nil and mpc.tracks.currentTrack.Index.value == work.track and work.own + (work.switched and 1 or 0) > 0 and isOurs(work) then
        local known = work.known;
        if open and panel.isThere() and sound.pad == work.pad and layer == work.layer then
            bringBack(work, function() show(padName(), work.check and "is back" or "is back as it was"); end);
            return true;
        elseif known == nil or known.name == "" or work.osc ~= work.switched or isWhole(known) and known.mode == 0 then
            takeBack(work, work.own + (work.switched and 1 or 0));
            sound.old = true;
            show("Undo", "the sound is back");
            return true;
        elseif work.warned == nil or (kompleteKontrolS61Controls.timer.Now() - work.warned) & 0xFFFFFFFF > warnedFor then
            work.warned, kept = kompleteKontrolS61Controls.timer.Now(), work;
            show("Undo", string.format("go to %s, layer %d, or press again", work.name, work.layer));
            return true;                                 -- then it is the MPC's: without the pad's start and end
        end
        takeBack(work, work.own + (work.switched and 1 or 0));
        sound.old = true;
        return true;
    elseif was ~= nil and history.NumCommands() == was and not history.CanRedo() then
        show("Undo", "moves start and end, press again");
        return true;
    end
    return false;
end

--------------------------------- The list -------------------------------

sound.drive.chosen, sound.drive.left, sound.drive.none = 61, 62, 63;       -- the helper's answers, see helper/instruments.h
sound.drive.file = "/tmp/s61fx/sample.lua";
sound.drive.kind = 3;                                          -- of its lists
sound.drive.showTicks, sound.drive.answerTicks = 4, 100;             -- until the message is on the screens; a drive can have to start
sound.drive.failedPopup = "MPC Question";                      -- "Load Sample failed"

function sound.drive.tell(command, a)
    kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. "\7" .. command .. string.char(64 + math.max(-32, math.min(a, 63)), 64), helperPortIndex);
end

function sound.drive.shut()
    if sound.drive.open then
        sound.drive.open, sound.drive.asked = false, 0;
        sound.drive.tell("a", 0);
    end
end

function sound.drive.show()
    sound.drive.open = true;
    sound.drive.tell("I", sound.drive.kind);
    sound.drive.tell("a", try.now.path ~= nil and 1 or 2);
end

function sound.drive.push()
    if sound.drive.asked == 0 then
        sound.drive.pushes = sound.drive.pushes % 60 + 1;
        sound.drive.asked = sound.drive.answerTicks;
        sound.drive.tell("P", sound.drive.pushes);
    end
end

function sound.drive.answered(answer)
    if list == nil or list.tab ~= "drive" or list.finish ~= nil then
        return;
    elseif answer == sound.drive.left then
        list.want, list.finish = nil, "back";
        return;
    end
    local ok, path, name, frames, number = pcall(dofile, sound.drive.file);
    if answer == sound.drive.none then
        sound.drive.asked = 0;                                 -- a folder has opened
    elseif not ok or number ~= sound.drive.pushes or sound.drive.asked == 0 then
        return;                                          -- of a push before this one
    else
        sound.drive.asked = 0;
        if path == "" then
            show(padName(), "the file is gone");
        elseif frames < 0 then
            show(padName(), "the MPC cannot load it");
        elseif list.want ~= nil and list.want.path == path then
            list.finish = "keep";                        -- pushed again
        else
            list.want = { osc = false, number = -1, path = path, name = name };
        end
    end
end

-- Once a tick while the list is open.
function sound.drive.tick()
    if sound.drive.asked > 0 then
        sound.drive.asked = sound.drive.asked - 1;
        if sound.drive.asked == 0 then
            show(padName(), "the drive does not answer");
        end
    end
end

local function total()
    return list.tab == "drive" and 0 or list.tab == "sample" and #names or list.tab == "osc" and #oscillators or #list.types;
end

local function canRemove()
    return list.tab == "sample" and #names > 0 and try ~= nil and not try.osc and try.known ~= nil and try.known.name ~= "";
end

local function showTab(tab)
    local now = list.want or try.now;
    list.tab, list.question = tab, nil;
    if tab == "drive" then
        sound.drive.show();
    else
        sound.drive.shut();
    end
    sound.drive.last = tab == "drive" or tab == "osc" and sound.drive.last;
    list.pick = now.osc == (tab == "osc") and (tab == "osc" and now.number + 1 or now.number) or 0;
end

local function openList(tab)
    local known = record();
    if effects.isRecording() then
        show("Sound", "not while recording");
        return;
    elseif layer == nil or lookAge > sureTicks or #steps > 0 or goal ~= nil then
        opening = tab;                                   -- once the MPC's page is known
        look();
        return;
    elseif isForAll() then
        opening = nil;
        return;
    elseif known == nil and contents() ~= "empty" or known ~= nil and known.name ~= "" and known.loop == nil then
        opening, sound.old = tab, true;
        return;
    end
    readNames();
    opening = nil;
    begin();
    if try.base == nil then
        try = nil;
        show(padName(), "is not in the MPC's list");
        return;
    end
    list = { careful = not isExact(try.known) };
    showTab(tab);
end

-- Done with the list: what is on the pad stays. gone: the MPC shows something else by now.
local function closeList(gone)
    opening = nil;
    sound.drive.shut();
    if list == nil then
        return;
    elseif list.tab == "types" then
        list = nil;
    elseif #steps > 0 then
        kept, steps, list, try, sound.old = try, {}, nil, nil, true;
        show("Sound", "list closed, the last one stays");
    else
        keep(gone);
    end
end

-- The page SAMPLE has no names although there is a sound on the layer, and nothing takes it off.
function sound.isBlank(page)
    return page[1] == "SAMPLE" and #steps == 0 and record() ~= nil and sound.isNameless();
end

function sound.isChanging()
    return #steps > 0;
end

function sound.closePad(gone)
    closeList(gone);
end

local function reset()
    turns, opening, goal, layer, focused, rest = {}, nil, nil, nil, nil, 0;
    redraw(true);
    lookAge, quiet, again, dropped, waiting = math.huge, drawTicks, false, looking ~= nil, 0;
    sound.everyone, sound.lookIn = false, sound.kind ~= "Drum" and awayTicks or 0;
    sound.missed = 0;
    turned, frozen, behind = {}, nil, nil;
end

-- Whether the helper still looks which layer the MPC has open.
function sound.isUnread()
    return layer == nil and sound.missed < sound.missesTold;
end

-- The list that is open, or nil.
function sound.listShown()
    return list ~= nil and (list.question ~= nil and "question" or list.tab) or nil;
end

-- The MPC has another pad, page or screen now.
function sound.leavePad()
    sound.inserts.left();
    closeList(true);
    if mpc.engineMode.CurrentPopup.value == "Slice Edit Properties" then
        loopLock = nil;                                  -- it is set there
    end
    if #steps > 0 then
        steps, sound.old = {}, true;
    end
    reset();
end

function sound.forgetPad()
    sound.inserts.drop();
    if try ~= nil then
        kept = try;                                      -- the sound that was being tried stays
    end
    steps, list, try = {}, nil, nil;
    sound.drive.shut();
    reset();
    field, lengths, channels = {}, {}, {};
end

-- A list of the values of a Q-Link, which has them at even distances.
local function setType(number)
    local link = sound.qlinkNamed(list.link);
    if link ~= nil then
        link.SetValue((number - 1) / (#list.types - 1));
    end
end

local function openTypes(name, types)
    local link = sound.qlinkNamed(name);
    for i, value in ipairs(types) do
        if link ~= nil and value == link.ValueString.value then
            list = { tab = "types", types = types, link = name, pick = i, now = i };
        end
    end
end

local function pickLine(count)
    if list.tab == "drive" then
        sound.drive.tell("T", count);
        return;
    end
    if list.question ~= nil then
        list.question = math.max(1, math.min(list.question + count, 2));
        return;
    end
    local last = total() + (canRemove() and 1 or 0);
    if last == 0 then
        return;
    end
    list.pick = math.max(1, math.min(list.pick + count, last));
    if list.pick > total() then
        return;
    elseif list.tab == "types" then
        setType(list.pick);
    elseif not list.careful or list.tab == "osc" then
        list.want = { osc = list.tab == "osc", number = list.tab == "osc" and list.pick - 1 or list.pick };
    end
end

local function pushLine()
    if list.tab == "drive" then
        sound.drive.push();
    elseif list.tab == "types" then
        list = nil;
    elseif list.question == 1 then
        list.question = nil;
    elseif list.question == 2 then
        list.finish = "remove";
    elseif list.pick > total() then
        list.question = 1;
    else
        if list.careful and list.pick > 0 then
            list.want = { osc = list.tab == "osc", number = list.tab == "osc" and list.pick - 1 or list.pick };
        end
        list.finish = "keep";
    end
end

local function backLine()
    if list.question ~= nil and list.finish == nil then
        list.question = nil;
    elseif list.tab == "types" then
        setType(list.now);
        list = nil;
    elseif list.tab == "drive" and list.finish == nil then
        sound.drive.tell("L", 0);                              -- out of the folder, and from the drives out of the list
    elseif list.finish == nil then
        list.want, list.finish = nil, "back";
    end
end

-- Once a tick while a list of sounds is open and nothing is being done.
local function followList()
    local want = list.want;
    if list.finish ~= nil then
        sound.drive.shut();
    end
    if effects.isRecording() then
        closeList();
    elseif want ~= nil and list.finish ~= "back" and (want.osc ~= try.now.osc or want.number ~= try.now.number) then
        put(want);
    elseif list.finish == "keep" then
        keep();
    elseif list.finish == "remove" then
        remove();
    elseif list.finish == "back" then
        if try.own == 0 and not try.switched then
            list, try = nil, nil;
            return;
        end
        local work = try;
        bringBack(work, function() list, try = nil, nil; end);
    end
end

------------------------------- Layers and fields ------------------------

local function openLayer(number)
    if number ~= (goal or layer) and layer ~= nil then
        goal, goalLeft = number, goalTicks;
        add(function()
            sound.tap(math.floor(layerX + (number - 1) * layerWidth), layerY);
            focused, lookAge, behind = nil, math.huge, nil;
            changed();
        end);
    end
end

-- The switch between a sample and an oscillator. One step for the MPC's Undo, which is exact.
local function switchSound(count)
    local osc = has("osc");
    if count ~= nil and (count > 0) == osc or #steps > 0 or layer == nil or isForAll() then
        return;
    elseif effects.isRecording() then
        show("Sound", "not while recording");
        return;
    end
    local pad, which = sound.pad, layer;
    kept, fixed = nil, nil;
    sure();
    add(function() tapOn(osc and "toSample" or "toOsc"); redraw(true); end, changeTicks);
    add(function()
        if has("osc") == osc then
            return stop("did not change");
        end
        local known = record() or { name = "", reverse = 0, semi = 0, fine = 0, slice = padSlice };
        known.osc = not osc and oscillators[typeNow() + 1] or nil;
        setRecord(pad, which, (known.osc ~= nil or known.name ~= "") and known or nil);
        redraw();
    end);
end

local function press(what, times, done)
    if #steps > 0 or layer == nil or times == 0 or isForAll() then
        return;
    end
    kept, fixed = nil, nil;
    sure();
    for _ = 1, times do
        add(function() tapOn(what); end, changeTicks);
    end
    add(function()
        local known = record();                          -- the file can have been read since the press
        if known ~= nil then
            done(known);
        end
        redraw();
    end);
end

local function turnLoop(count)
    local known = record();
    if known == nil or known.slice ~= padSlice then
        show("Pad Loop", "needs Slice Pad");
        return;
    end
    local mode = (known.mode + count) % 4;
    press("padLoop", count % 4, function(now)            -- each press is the next one
        now.mode = mode;
        if mode > 0 and part().samplePlay ~= noteOn then
            show("Pad Loop", "needs Sample Play Note On");
        end
    end);
end

local function setSlice(all)
    if isForAll() then
        return;
    end
    kept, fixed = nil, nil;
    qlink("slice").SetValue(all and 1 / sliceMax or 0);
    changed();
    redraw();
end

local function playField()
    local now = part();
    if now == nil then
        return nil;                                      -- an empty pad
    end
    return { "=SAMPLE PLAYS", playNames[now.samplePlay] or "", job = "", pushed = "Its page",
        push = function() sound.openPage(sound.kind == "Drum" and "PLAY" or "GLOBAL"); end };
end

local function sampleFields()
    local what, known = contents(), record();
    if layer == nil then
        return {};
    elseif what == "osc" then
        local text = qlink("osc").ValueString.value .. picture;
        if text ~= typeText then
            typeText, typeNumber = text, typeNow();
        end
        return {
            { "OSCILLATOR", qlink("osc").ValueString.value, job = "List", pushed = "List", turn = function() openList("osc"); end,
                push = function() openList("osc"); end },
            { "SOUND", "Oscillator", job = "Sample", pushed = "Sample", turn = switchSound, push = switchSound },
            { "=KIND", kindOf(typeNumber), job = "", pushed = "" },
            playField(),
        };
    end
    local fields = {
        { "SAMPLE", what == "sample" and known ~= nil and string.sub(clean(known.name), 1, 38) or what == "sample" and "" or "None", job = "List", pushed = "List",
            turn = function() openList("sample"); end, push = function() openList(sound.drive.last and "drive" or "sample"); end },
        { "SOUND", "Sample", job = "Oscillator", pushed = "Oscillator", turn = switchSound, push = switchSound },
    };
    if what == "sample" and known ~= nil then
        local slice = qlink("slice").ValueString.value;
        fields[3] = { "SLICE", slice, job = "Pad or All", pushed = "Pad or All", turn = function(count) setSlice(count > 0); end,
            push = function() setSlice(slice == "Pad"); end };
        local other = 1 - known.reverse;
        local function reverse()
            press("reverse", 1, function(now) now.reverse = other; end);
        end
        fields[4] = { "REVERSE", other == 0 and "On" or "Off", job = "On or off", pushed = "On or off", push = reverse, turn = function(count)
            if (count > 0) == (other == 1) then
                reverse();
            end
        end };
        fields[5] = { slice == "Pad" and "PAD LOOP" or "-PAD LOOP", slice == "Pad" and (padModes[known.mode] or "") or "Needs Slice Pad", job = "Next", pushed = "Next",
            turn = function(count) turnLoop(count > 0 and 1 or -1); end, push = function() turnLoop(1); end };
    end
    fields[#fields + 1] = playField();
    return fields;
end

-- A field that moves a Q-Link: with numbers, or with two words. names: what the S61 calls them.
local function numberField(title, name)
    local link = sound.qlinkNamed(name);
    return { (link == nil and "-" or "") .. title, link ~= nil and link.ValueString.value or "", job = "Value", pushed = "", turn = function(count)
        if link ~= nil then
            link.SetPosition(math.max(0, math.min(math.floor(link.GetPosition() + 0.5) + count, 127)));
        end
    end };
end

local function wordField(title, name, words)
    local link = sound.qlinkNamed(name);
    local value = link ~= nil and link.ValueString.value or "";
    local function set(high)
        if link ~= nil then
            link.SetPosition(high and 127 or 0);
        end
    end
    return { (link == nil and "-" or "") .. title, link == nil and "Only with AD" or words ~= nil and words[value] or value, job = "Value", pushed = "Next value",
        turn = function(count) set(count > 0); end, push = function() set(link ~= nil and link.GetPosition() < 64); end };
end

local decayWords = { Start = "At once", OFF = "At once", End = "At the end", ON = "At the end" };
local function envelopeFields(page)
    local envelope = string.match(page[1], "^(%u+) ENV$");
    envelope = envelope:sub(1, 1) .. envelope:sub(2):lower();
    local shape = wordField("TYPE", envelope .. " Env Type");
    if sound.qlinkNamed(envelope .. " Env Sustain") ~= nil and shape[1] == "-TYPE" then
        shape = { "=TYPE", "ADSR", job = "", pushed = "" };             -- with Sample Play on Note On there is no other
    end
    local decay = wordField("DECAY STARTS", envelope .. " Env Decay Mode", decayWords);
    if envelope == "Amp" then
        return { shape, decay, numberField("VEL > PAN", "Velocity To Pan"), playField() };
    elseif envelope == "Pitch" then
        return { shape, decay, playField() };
    end
    local link = sound.qlinkNamed("Filter Type");
    local function openFilters()
        openTypes("Filter Type", filterTypes);
    end
    return { { "FILTER", link ~= nil and link.ValueString.value or "", job = "Type", pushed = "List", push = openFilters, turn = function(count)
            openFilters();
            if list ~= nil then
                pickLine(count);
                list = nil;
            end
        end }, shape, decay, numberField("VEL > ATTACK", "Vel To Filter Attack"), numberField("VEL > DEPTH", "Velocity To Filter Depth"), playField() };
end

-- The eight effects of a pad, each above the knob with its amount.
local function effectFields()
    local fields = {};
    for i = 1, 8 do
        local name = "DrumFX Type" .. i;
        local link = sound.qlinkNamed(name);
        local function open()
            openTypes(name, effectTypes);
        end
        fields[i] = { "FX " .. i, link ~= nil and link.ValueString.value or "", job = "List", pushed = "List", turn = open, push = open };
    end
    return fields;
end

local function fieldsOf(page)
    if page[1] == "DRUM FX" then
        return effectFields();
    end
    return page[1] == "SAMPLE" and sampleFields() or page[1] ~= "SAMPLE" and envelopeFields(page) or {};
end

-- Whether a page has fields for the encoder.
function sound.hasFields(page)
    return sound.inserts.is(page) or page ~= nil and (page[1] == "SAMPLE" or sound.kind == "Drum" and (page[1] == "DRUM FX" or string.match(page[1], "^%u+ ENV$") ~= nil));
end

local function framed(page, fields)
    return math.max(1, math.min(field[page[1]] or 1, #fields));
end

-- While the page is read again, fields are missing for a moment. The frame counts on with those there were, and a turn
-- or a push does not go to another field.
local most = {};
local function isRead(page)
    return sound.saving or page[1] == "SAMPLE" and layer == nil;
end

local function isMissing(page, fields)
    return isRead(page) and (field[page[1]] or 1) > #fields;
end

function sound.padTurn(page, count)
    if sound.inserts.is(page) then
        sound.inserts.turn(count);
        return;
    end
    local fields = list == nil and frozen == nil and fieldsOf(page) or {};
    local now = not isMissing(page, fields) and fields[framed(page, fields)] or nil;
    if list ~= nil and list.finish == nil then
        pickLine(count);
    elseif now ~= nil and now.turn ~= nil then
        now.turn(count);
    end
end

function sound.padPush(page)
    if sound.inserts.is(page) then
        sound.inserts.push();
        return;
    end
    local fields = list == nil and frozen == nil and fieldsOf(page) or {};
    local now = not isMissing(page, fields) and fields[framed(page, fields)] or nil;
    if list ~= nil and list.finish == nil then
        pushLine();
    elseif now ~= nil and now.push ~= nil then
        now.push();
    end
end

-- Pushed while the MPC saves the track: the push waits for the page. Not in a list, whose lines can take a sound away.
local later;                                             -- the box that was pushed: { page, title, time }
local laterMs = 6000;
function sound.keepPush(page)
    if sound.inserts.is(page) then
        show("Effects", "the MPC saves, push again");
        return;
    end
    local at = field[page[1]] or 1;
    local title = string.match(texts[slots.choice + at - 1] or "", "^([^|]+)|");
    if list ~= nil or title == nil then
        show("Sound", "the MPC saves, push again");
        return;
    end
    later = { page = page[1], title = title, time = kompleteKontrolS61Controls.timer.Now() };
    show("Sound", "one moment");
end

-- The page is back: do what was pushed, if the frame is still on it.
local function doLater(page)
    local now = later;
    local fields = list == nil and frozen == nil and #steps == 0 and goal == nil and fieldsOf(page) or nil;
    if (kompleteKontrolS61Controls.timer.Now() - now.time) & 0xFFFFFFFF > laterMs or now.page ~= page[1] or list ~= nil then
        later = nil;
    elseif fields ~= nil and #fields > 0 then
        local at = fields[framed(page, fields)];
        later = nil;
        if at[1] == now.title and at.push ~= nil then
            message.ticks = 0;
            at.push();
        end
    end
end

-- To a side: the next field, or in a list out and in. Returns false if that leaves the page.
function sound.padStep(count, page)
    if sound.inserts.is(page) then
        return sound.inserts.side(count);
    end
    if list ~= nil then
        if count < 0 then
            backLine();
        elseif list.tab == "drive" then
            sound.drive.tell("R", 0);                          -- into a folder: only a push loads a file
        elseif list.finish == nil then
            pushLine();
        end
        return true;
    elseif #steps > 0 and count < 0 then
        return true;                                     -- a list that is on its way out
    end
    local total = math.max(1, #fieldsOf(page));
    if isRead(page) then
        total = math.max(total, most[page[1]] or 1);
    else
        most[page[1]] = total;
    end
    local now = math.min(field[page[1]] or 1, total);
    if count < 0 and now <= 1 then
        return false;
    end
    field[page[1]] = math.min(now + count, total);
    return true;
end

-- Up or down in a list. Returns false if none is open.
function sound.padTilt(count)
    if sound.inserts.isWorking() then
        return true;
    elseif list == nil then
        if sound.kind ~= "Drum" then
            focused, focusLeft = nil, 0;                 -- the MPC's wheel goes to another field
            changed();                                   -- from All to the first one the number stays
            sound.lookIn = awayTicks;
        end
        return false;
    elseif list.tab == "drive" then
        sound.drive.tell("A", count);                          -- the more files, the more lines
    elseif list.finish == nil then
        pickLine(list.question ~= nil and count or count * (lineCount - 2));
    end
    return true;
end

-- F1-F8 while a list is open. Returns false if that is not for it.
function sound.padKey(position)
    if sound.inserts.isWorking() then
        return true;
    elseif list == nil then
        return false;
    elseif position == 7 then
        list.question = nil;
        if list.tab == "drive" then
            list.want, list.finish = nil, "back";
        else
            backLine();
        end
    elseif position <= 2 and list.tab ~= "types" and list.finish == nil then
        showTab(position == 0 and "sample" or position == 1 and "osc" or "drive");
    end
    return true;
end

-- The caption of F1-F8 there and whether it is lit, or nil if no list is open.
function sound.padTab(position)
    if list == nil then
        return nil;
    elseif position == 7 then
        return "CANCEL", false;
    elseif list.tab == "types" or position > 2 then
        return "", nil;
    elseif position == 2 then
        return "FROM DRIVE", list.tab == "drive";
    end
    return position == 0 and "IN PROJECT" or "OSCILLATORS", (position == 0) == (list.tab == "sample");
end

function sound.padJobs(page)
    if sound.inserts.is(page) then
        return sound.inserts.jobs();
    elseif list ~= nil and list.tab == "drive" then
        return "Line", "Open, load", "Out / in", "Faster";
    elseif list ~= nil then
        return "Line", list.question ~= nil and "Choose" or list.pick > total() and "Remove" or "Keep it", "Back / keep", lineCount - 2 .. " lines";
    end
    local fields = fieldsOf(page);
    local now = fields[framed(page, fields)];
    return now ~= nil and now.job or "", now ~= nil and now.pushed or "", "Field", sound.kind == "Drum" and "Pad" or "Keygroup";
end

----------------------------------- Knobs --------------------------------

-- The Q-Link of a knob for an oscillator, or nil: what it has depends on its type.
local function oscLink(knob, half)
    if half == 1 then
        return oscKnobs[knob + 5];
    end
    return knob < 4 and oscKnobs[knob + 1] or knob == 6 and oscTune or knob == 7 and oscFine or nil;
end

-- As GetKnob, for the page SAMPLE. half: 0, or 1 for the other knobs.
function sound.sampleKnob(knob, half)
    if frozen ~= nil then
        return table.unpack(frozen[knob + 8 * half], 1, 4);
    end
    local what, known = contents(), record();
    local qlinks = mpc.controlSurface.qlinks;
    local function of(title, number)
        local link = qlinks[number];
        return title or string.upper(link.TargetName.value), link.ValueString.value, link;
    end
    if knob == 4 and half == 0 then
        local now = goal or layer;
        return "LAYER", now ~= nil and now .. " of " .. layerCount or "", now ~= nil and (now - 1) / (layerCount - 1) or nil;
    elseif what == "osc" then
        local number = oscLink(knob, half);
        if half == 0 and knob == 5 then
            return of("OSCILLATOR", qlinkOf.osc);
        elseif number == nil or qlinks[number].TargetName.value == "" or qlinks[number].TargetName.value == "OFF" then
            return "", "", nil;
        elseif turned[number] ~= nil then
            return string.upper(qlinks[number].TargetName.value), "...", turned[number] / 127;
        end
        return of(number == oscTune and "SEMI" or number == oscFine and "FINE" or nil, number);
    elseif half == 0 and knob == 5 then
        local now = list ~= nil and list.want or try ~= nil and try.now or nil;
        local at = known ~= nil and placeOf(known.name) or nil;
        return "SAMPLE", layer == nil and "" or now ~= nil and not now.osc and clean(now.name or names[now.number] or "None") or known ~= nil and what == "sample" and clean(known.name) or "None",
            at ~= nil and layer ~= nil and #names > 1 and (at - 1) / (#names - 1) or nil;
    elseif what == "empty" then
        return "", "", nil;
    elseif half == 1 then
        if knob == 0 then
            return of("SLICE", qlinkOf.slice);
        elseif knob == 1 then
            return of("SCROLL", qlinkOf.scroll);
        end
        return "", "", nil;
    elseif knob == 0 or knob == 1 then
        return of(knob == 0 and "START" or "END", knob);
    elseif knob == 2 then
        if qlink("slice").ValueString.value ~= "Pad" then
            return "", "", nil;
        end
        return "LOOP FROM", list ~= nil and try.now ~= try.start and "" or known ~= nil and known.loop ~= nil and tostring(math.floor(known.loop)) or "...", nil;
    elseif knob == 3 then
        return of("ZOOM", qlinkOf.zoom);
    elseif known == nil or known.semi == nil then
        return "", "", nil;
    elseif knob == 6 then
        return "SEMI", string.format("%d", known.semi), (known.semi + semiMax) / 2 / semiMax, "center";
    end
    return "FINE", string.format("%d", known.fine), (known.fine + fineMax) / 2 / fineMax, "center";
end

local sampleKeys = { [0] = "first", "last", "loop", "zoom", [6] = "semi", [7] = "fine" };
function sound.sampleTurned(knob, clicks)
    local half = panel.bank();
    if not panel.isThere() or frozen ~= nil and half == 0 and (knob == 4 or knob == 5) then
        return;
    elseif knob == 4 and half == 0 then
        local items = itemsFrom("layer", clicks, clicksPerItem);
        if items ~= 0 then
            closeList();
            openLayer(math.max(1, math.min((goal or layer or 1) + items, layerCount)));
        end
        return;
    elseif knob == 5 and half == 0 then
        if list == nil then
            left.line = 0;
            openList(has("osc") and "osc" or "sample");
        elseif list.finish == nil then
            local items = itemsFrom("line", clicks, clicksPerLine);
            if items ~= 0 then
                pickLine(items);
            end
        end
        return;
    end
    closeList();
    if (sound.sampleKnob(knob, half)) == "" or goal ~= nil or (half == 1 and knob == 0 or half == 0 and knob ~= 3 or has("osc")) and isForAll() then
        return;                                          -- zoom and scroll change nothing
    end
    local key = (frozen ~= nil or has("osc")) and oscLink(knob, half);
    if not key then
        key = half == 1 and (knob == 0 and "slice" or "scroll") or sampleKeys[knob];
    end
    turns[key] = (turns[key] or 0) + clicks;
end

local function turnMarker(what, clicks)
    local known = record();
    local first, last = numberOf("first"), numberOf("last");
    local length = known ~= nil and lengthOf(known.name) or math.max(last, 1);
    local zoom = (tonumber(string.match(qlink("zoom").ValueString.value, "%d+")) or 0) / 100;
    local size = held[shiftNote] and 1 or                -- as far as the MPC draws them apart, see viewLeast
         math.max(1, math.floor(length ^ (1 - zoom) * viewLeast ^ zoom / viewSteps + 0.5));
    if what == "first" then
        first = math.max(0, math.min(first + clicks * size, last - 1));
        qlink("first").SetValue(first);
    else
        qlink("last").SetValue(math.max(first + 1, math.min(last + clicks * size, length)));
    end
    changed(true);
end

-- What the knobs have asked for since the last tick.
local function takeTurns()
    local key, clicks = next(turns);
    if key == nil then
        return;
    elseif lookAge > sureTicks then                      -- is it still that layer?
        look();
        return;
    elseif key ~= "zoom" and key ~= "scroll" and isForAll() then
        turns = {};
        return;
    end
    kept, fixed = nil, nil;
    local qlinks, known = mpc.controlSurface.qlinks, record();
    if key == "first" or key == "last" then
        turns[key] = nil;
        turnMarker(key, clicks);
    elseif key == "zoom" or key == "scroll" then
        turns[key] = nil;
        qlink(key).SetValue(math.max(0, math.min(qlink(key).GetValue() + clicks / 127, 1)));
        changed(true);
    elseif type(key) == "number" or key == "slice" then
        turns[key] = nil;
        local link = key == "slice" and qlink(key) or qlinks[key];
        local at = math.max(0, math.min(math.floor((turned[key] or link.GetPosition()) + 0.5) + clicks, 127));
        link.SetPosition(at);
        if key ~= "slice" and key ~= oscTune and key ~= oscFine then
            turned[key], turnedFor = at, 0;
        end
        changed();
    else                                                 -- a field for the data wheel
        turns[key] = nil;
        local count = key == "semi" and itemsFrom(key, clicks, clicksPerSemi) or math.max(-dialMax, math.min(clicks, dialMax));
        if known == nil or count == 0 then
            return;
        elseif key ~= "loop" then
            local most = key == "semi" and semiMax or fineMax;
            local value = math.max(-most, math.min(known[key] + count, most));
            count = value - known[key];
            known[key] = value;
        else
            known.loop = nil;                            -- how far a click goes, only the MPC knows
        end
        if count ~= 0 then
            local isNew, before = focused ~= key, nil;
            local function twist()
                before = countNow();
                mpc.controlSurface.dataDial.Twist(count);
                focusLeft = focusTicks;
                changed(true);
            end
            choose(key);
            add(twist, isNew and changeTicks or 0);
            if isNew then
                add(function()                           -- a busy MPC took the tap after the wheel: nothing has changed
                    if countNow() == before and mpc.commandManager.NumCommands() < historyMax then
                        twist();
                        known.loop = nil;                -- the file tells whether it worked now
                    end
                end);
            end
        end
    end
    redraw();
end

-- The MPC does not tell a script what most knobs of an oscillator have come to, not before another layer was open.
local function freshen()
    local which = layer;
    sure();
    add(function()
        local now = {};
        for i = 0, 15 do
            now[i] = table.pack(sound.sampleKnob(i % 8, i // 8));
        end
        frozen = now;
        sound.tap(math.floor(layerX + which % layerCount * layerWidth), layerY);
    end, 5);
    add(function() sound.tap(math.floor(layerX + (which - 1) * layerWidth), layerY); end, 5);
    add(function()
        turned, frozen, behind = {}, nil, { layer = which % layerCount + 1, left = behindTicks };
        changed();
    end);
end

---------------------------------- Timer ---------------------------------

-- What the Q-Links tell: whatever has moved them, the waveform is another one.
local function watch()
    local qlinks, now = mpc.controlSurface.qlinks, {};
    for i = 0, 15 do
        now[i + 1] = qlinks[i].ValueString.value;
    end
    local count = countNow();
    local stepped = count ~= countBefore;
    countBefore = count;
    now = table.concat(now, "|");
    local known, before = record(), toldBefore;
    ours = math.max(0, ours - 1);
    toldBefore = now;
    if before ~= now then
        redraw();
        if ours == 0 then                                -- changed on the MPC, perhaps with another layer
            lookAge, again = math.huge, true;
        end
    elseif known ~= nil and has("sample") and list == nil and #steps == 0 and quiet == 0 and lookAge < math.huge then
        local slice = qlink("slice").ValueString.value;
        known.slice = slice == "Pad" and padSlice or slice == "All" and allSlices or known.slice < allSlices and known.slice or 0;
        if slice == "Pad" then
            local first, last = numberOf("first"), numberOf("last");
            local pushed = known.loop or learning ~= nil and learning.loop or nil;
            if pushed ~= nil and (first ~= known.first or last ~= known.last) then
                pushed = math.max(first, math.min(pushed, last));               -- by the start or the end
                if first == known.first then
                    known.loop = known.loop ~= nil and pushed or nil;
                elseif loopLock ~= nil or pushed == first then
                    known.loop = loopLock == false and pushed or first;
                else
                    known.loop, learning = nil, { pad = sound.pad, layer = layer, loop = pushed };
                end
            end
            if first == 0 and last ~= known.last and last < (lengthOf(known.name) or 0) - 1 and ours == 0 then
                known.loop = nil;                        -- another sample was chosen on the MPC, or its end was moved there
            end
            known.first, known.last = first, last;
        end
    end
    if stepped and ours == 0 and known ~= nil and list == nil and #steps == 0 then
        known.loop = nil;                                -- something was changed on the MPC
    end
    -- What only the file tells is read once nothing moves.
    local open = known ~= nil and known.osc == nil and known.loop == nil and list == nil and #steps == 0 and next(turns) == nil and before == now and not stepped;
    waiting = open and waiting + 1 or 0;
    if waiting > readAgainTicks then
        waiting, sound.old = 0, true;
    end
end

-- The tuning of the layers, which the page SAMPLE has no Q-Link for.
local function readTuning(page)
    local now, first = part(), string.find(page[1], "5-8", 1, true) ~= nil and 5 or 1;
    for i = first, first + 3 do
        local known = now ~= nil and now.layer ~= nil and now.layer[i] or nil;
        for key, name in pairs(known ~= nil and { semi = "Semi", fine = "Fine" } or {}) do
            local link = sound.qlinkNamed("Layer " .. i .. " " .. name .. " Tune");
            known[key] = link ~= nil and tonumber(link.ValueString.value) or known[key];
        end
    end
end

-- Once a tick while the MPC shows one of these pages.
function sound.padTick(page)
    if sound.inserts.tick(page) or sound.drive.adding then
        return;
    elseif later ~= nil then
        doLater(page);
    end
    sound.drive.tick();
    quiet, focusLeft, lookAge = math.max(0, quiet - 1), math.max(0, focusLeft - 1), lookAge + 1;
    focused = focusLeft > 0 and focused or nil;
    if behind ~= nil then
        behind.left = behind.left - 1;
        behind = behind.left > 0 and behind or nil;      -- it is really open
    end
    if looking ~= nil then
        looking = looking + 1;
        if looking > answerTicks then                    -- no helper that can look
            looking, dropped, layer, lookAge, sound.missed = nil, false, nil, 0, sound.missesTold;
        end
    end
    if string.sub(page[1], 1, 4) == "TUNE" then
        readTuning(page);
    elseif page[1] == "GLOBAL" and sound.kind ~= "Drum" and part() ~= nil then
        local plays = sound.qlinkNamed("Sample Play");   -- a keygroup has it on a page with Q-Links
        for number, name in pairs(playNames) do
            part().samplePlay = plays ~= nil and plays.ValueString.value == name and number or part().samplePlay;
        end
        for key, name in pairs({ low = "Keygroup Low Note", high = "Keygroup High Note" }) do
            local link = sound.qlinkNamed(name);
            part()[key] = link ~= nil and math.floor(link.GetValue() * 127 + 0.5) or part()[key];
        end
    end
    if page[1] ~= "SAMPLE" then
        countBefore = countNow();
        return;
    end
    if (sound.lookIn or 0) > 0 then                      -- once more, when the MPC has surely drawn another keygroup
        sound.lookIn = sound.lookIn - 1;
        again = again or sound.lookIn == 0;
    end
    if again or (layer == nil or sound.everyone) and lookAge > awayTicks then
        look();
    end
    if goal ~= nil then
        goalLeft = goalLeft - 1;
        if goalLeft <= 0 then
            goal, again = nil, true;
        end
    end
    if frozen == nil then
        watch();
    end
    turnedFor = turnedFor + 1;
    if rest > 0 then
        rest = rest - 1;
    elseif #steps > 0 then
        local step = table.remove(steps, 1);
        if step.run() == "again" then
            table.insert(steps, 1, step);
        else
            rest = step.ticks;
        end
    elseif list ~= nil then
        followList();
    elseif opening ~= nil and not sound.old then
        openList(opening);
    elseif layer ~= nil and goal == nil and next(turns) == nil and next(turned) ~= nil and turnedFor > freshTicks then
        freshen();
    elseif layer ~= nil and goal == nil then
        takeTurns();
    end
end

--------------------------------- Screens --------------------------------

local shortTitles = { ["TUNE / MIX"] = "TUNE 1-4", ["VELOCITY"] = "VELOCITY 1-4", ["RANDOM"] = "RANDOM 1-4" };

-- "2 |AMP|FILTER|PITCH": the pages of the tab, and which of them is shown.
local function titleOf(page, pages)
    local titles, now, second = {}, 0, string.find(page[1], "5-8", 1, true) ~= nil;
    for _, other in ipairs(pages) do
        local isSecond = string.find(other[1], "5-8", 1, true) ~= nil;
        if other.tab == page.tab and (isSecond == second or other[1] == "SAMPLE") then
            titles[#titles + 1] = shortTitles[other[1]] or string.match(other[1], "^(%u+) ENV$") or other[1];
            now = other == page and #titles or now;
        end
    end
    return now .. " |" .. table.concat(titles, "|");
end
sound.titleOf = titleOf;

local function layersOf(page)
    local text, now = "", part();
    for i = 1, layerCount do
        local known = now ~= nil and now.layer ~= nil and now.layer[i] or nil;
        text = text .. (known == nil and "-" or known.osc ~= nil and "o" or "s");
    end
    return text .. (page[1] == "SAMPLE" and (goal or layer) or "");
end

local function updateList()
    if list.tab == "drive" then
        return;                                          -- the helper shows it
    end
    local pick, now, last = list.pick, nil, total() + (canRemove() and 1 or 0);
    if list.question ~= nil then
        local lines = { "=Remove " .. string.sub(clean(try.known.name), 1, 24) .. " from the " .. word() .. "?", "Keep it", "Remove it" };
        for i = 1, fieldCount do
            setText(slots.choice + i - 1, lines[i] or "");
        end
        setText(slots.choicePick, list.question);
        setText(slots.choiceNow, "");
        setText(slots.option + 3, "");
        return;
    end
    local first = math.max(0, math.min(pick - 1 - lineCount // 2, last - lineCount));
    for i = 1, lineCount do
        local number = first + i;
        local text = number > last and "" or number > total() and "Remove from the " .. word() or list.tab == "sample" and string.sub(clean(names[number]), 1, 36) .. "|" ..
            (lengthOf(names[number]) or "") or list.tab == "osc" and oscillators[number] .. "|" .. kindOf(number - 1) or list.types[number];
        setText(slots.choice + i - 1, last == 0 and i == 1 and "=The project has no samples" or text);
    end
    if list.tab == "types" then
        now = list.now;
    elseif try ~= nil and try.start.osc == (list.tab == "osc") then
        now = try.start.osc and try.start.number + 1 or try.start.number;
    end
    setText(slots.choicePick, pick > 0 and pick - 1 - first or "");
    setText(slots.choiceNow, now ~= nil and now > first and now <= first + lineCount and now - 1 - first or "");
    setText(slots.choice + fieldCount - 1, "");
    setText(slots.option + 3, first .. " " .. last);
end

-- The waveform that the page needs, for the slot window: the helper reads it off the MPC's screen when this changes.
function sound.window()
    if frozen ~= nil then
        return sentTexts[slots.window] or "";
    end
    if display.isHeld() then
        hidden = false;                                  -- the old one stays until the new one is there
        return sentTexts[slots.window] or "";
    elseif hidden and not display.wasHeld and sentTexts[slots.window] ~= "" then
        return "";                                       -- the helper has to forget the old one first
    end
    hidden = false;
    if sound.saving and layer ~= nil and panel.ownKnobs() == "sample" and mpc.tracks.currentTrack.currentInstrument.Index.value == sound.pad then
        return sentTexts[slots.window] or "";            -- the MPC's window hides it for a moment
    end
    local what = contents();
    if not panel.isThere() or panel.ownKnobs() ~= "sample" or layer == nil or goal ~= nil or what == "empty" then
        return "";
    end
    local known, loop = record(), "";
    if what == "sample" and list == nil and known ~= nil and known.mode > 0 and known.loop ~= nil and known.slice == padSlice and known.last > known.first then
        loop = " " .. math.floor((known.loop - known.first) * 1000 / (known.last - known.first));
    end
    local tried = list ~= nil and try ~= nil and not try.now.osc and names[try.now.number] or nil;
    return (what == "osc" and "curve " or kindOfWave(tried or known ~= nil and known.name or nil)) .. picture .. " " .. layer .. loop;
end

local function updateSample()
    local what, known = contents(), record();
    local above, right, instead = "", "", "";
    local tried = list ~= nil and try ~= nil and try.now ~= try.start;
    local name = tried and not try.now.osc and names[try.now.number] or known ~= nil and known.name or nil;
    if layer == nil then
        instead = lookAge < math.huge and sound.missed >= sound.missesTold and "The MPC does not show its SAMPLES page" or "";
    elseif what == "empty" then
        instead = "No sample on layer " .. (goal or layer);
    elseif what == "osc" then
        above = string.upper(qlink("osc").ValueString.value);
    elseif name ~= nil then
        local slice = qlink("slice").ValueString.value;
        local length, zoom = lengthOf(name), qlink("zoom").ValueString.value;
        above = sound.everyone and "THE MPC EDITS ALL KEYGROUPS: TILT DOWN" or
            not tried and known.mode ~= nil and known.mode > 0 and slice == "Pad" and part().samplePlay ~= noteOn and "PAD LOOP NEEDS SAMPLE PLAY NOTE ON" or
            slice == "All" and "SLICE ALL: START, END FOR EVERY " .. string.upper(word()) or slice ~= "Pad" and "SLICE " .. slice or
            keysOf(part(), known);
        right = (zoom ~= "0%" and "ZOOM " .. zoom .. "   " or "") .. (length ~= nil and length .. " SAMPLES" or "");
    end
    if list ~= nil and list.careful and list.tab == "sample" then
        above = "NAMES ONLY: THE LOOP HAS ITS OWN START";
    elseif list ~= nil and list.tab == "drive" then
        above = "ON THE " .. string.upper(word()) .. ": " .. (what == "osc" and qlink("osc").ValueString.value or name ~= nil and string.sub(clean(name), 1, 34) or "");
    end
    setText(slots.option, above);
    setText(slots.option + 1, right);
    setText(slots.option + 2, instead);
end

local captions = { ["AMP ENV"] = "THIS PAD", ["FILTER ENV"] = "FILTER", ["PITCH ENV"] = "PITCH", ["DRUM FX"] = "PUSH: LIST OF EFFECTS" };

-- The page of a drum track's pad: page may be nil while it opens.
function sound.updatePad(page, pages, there)
    if frozen ~= nil then
        return;
    end
    if page == nil then
        setText(slots.title, "");
        setText(slots.hint, "");
        setText(slots.hint + 1, "");
        setText(slots.shape, "wave");
        setText(slots.option + 2, #pages == 0 and "" or "This page is only on the MPC's screen");
        for i = 1, fieldCount do
            setText(slots.choice + i - 1, "");
        end
        return;
    end
    setText(slots.title, titleOf(page, pages));
    setText(slots.hint + 1, layersOf(page));
    if sound.inserts.is(page) then
        setText(slots.shape, "inserts");
        sound.inserts.update();
        return;
    end
    if not sound.hasFields(page) then
        setText(slots.hint, "");
        setText(slots.shape, "");
        return;
    end
    if page[1] == "SAMPLE" then
        updateSample();
    end
    if list ~= nil then
        setText(slots.shape, list.tab == "drive" and "drive" or "list");
        updateList();
        if list.tab == "types" then
            local place = string.match(list.link, "^DrumFX Type(%d)$");
            local amount = place ~= nil and sound.qlinkNamed("DrumFX " .. place) or nil;
            setText(slots.option + 2, amount ~= nil and amount.ValueString.value == "OFF" and "FX " .. place .. " is off: turn knob " .. place .. " to hear it" or
                "Turn, and the pad has it");
        end
        setText(slots.hint, list.tab == "drive" and (#steps > 0 and "ONE MOMENT" or try ~= nil and try.now.path ~= nil and "PUSH AGAIN: KEEP IT   F8: THE OLD ONE BACK" or
            "PUSH: OPEN OR LOAD   TILT LEFT: OUT") or list.question ~= nil and "PUSH: CHOOSE   TILT LEFT: BACK" or list.careful and list.tab == "sample" and "PUSH: PUT IT ON THE " .. string.upper(word()) .. "   TILT LEFT: BACK" or
            "PUSH: KEEP IT   TILT LEFT: THE OLD ONE BACK");
        return;
    end
    local shape = there and page[1] ~= "SAMPLE" and sound.shape(page) or "";
    setText(slots.shape, page[1] == "SAMPLE" and "wave" or page[1] == "DRUM FX" and "slots" or shape ~= "" and shape or "none");
    setText(slots.hint, page[1] == "SAMPLE" and (layer ~= nil and "LAYER " .. (goal or layer) or "") or captions[page[1]]);
    local fields = there and fieldsOf(page) or {};
    for i = 1, fieldCount do
        setText(slots.choice + i - 1, fields[i] ~= nil and fields[i][1] .. "|" .. fields[i][2] or "");
    end
    setText(slots.choicePick, #fields > 0 and framed(page, fields) - 1 or "");
    setText(slots.choiceNow, "");
    setText(slots.option + 3, "");
end

end)();

------------------------------ Effects of a pad --------------------------

-- The four insert effects of a pad, as the Effects page has the track's. A script can load effects onto a track only, so
-- the MPC's own way is used for a pad: its page of the pad's effects has a Load window with the user's FX Racks. The
-- helper puts one with the change there, whose name comes first, looks at the MPC's screen that it is the one chosen, and
-- deletes it again (see "the effects of one pad" in helper/effects.c). The MPC takes it back with one Undo.
-- In a function of its own, because Lua allows 200 local names in each.
(function()

local sound = panel.sound;
local inserts = {};
sound.inserts = inserts;
local trackFile, soundFile, lookFile = "/tmp/s61fx/track.xty", "/tmp/s61fx/sound.lua", "/tmp/s61fx/inserts.lua";
local loadWindow = "Save";                               -- what the MPC calls its Load window
local slotCount = 4;
local load, save, closed, changed, failed, opened, soundRead = 1, 2, 3, 4, 5, 6, 14;  -- answers of the helper, see helper/effects.h
local shown, done, other, looked = 82, 83, 84, 85;
-- On the MPC's screen: the button that opens the user's racks, the pencil and the switch of the first slot.
local racksX, racksY, pencilX, switchX, firstY, slotHeight = 761, 167, 761, 1005, 286, 122;
local twistMax = 60;                                     -- the data wheel takes no more at once
local knobTicks = 8;                                     -- a preset is loaded once its knob has rested this long
local answerTicks, windowTicks, longTicks = 60, 60, 400; -- a step that takes longer has failed
local drawTicks, looksMax, triesMax = 3, 20, 3;
local clicksPerItem = 6;

inserts.open = false;                                    -- the list is there
inserts.window = nil;                                    -- the MPC shows the settings of an effect of this pad: "A01"
local slot = 0;                                          -- the one marked
-- What is being done, one at a time, or nil. kind: "choice", "knobs", "switch" or "window". step: see steps.
local job;
local knobIn;                                            -- ticks until a knob has rested, or nil
local told, toldParts, toldFor;                          -- the helper shows the effects of this pad, as they were read
local asked = 0;                                         -- ticks left for its answer to that
local wanted = {};                                       -- slot -> on or off, not done yet
local left = {};                                         -- knob -> clicks not used yet
local listPad;                                           -- whose list it is
local commands;                                          -- what the MPC could undo and redo when the file was read
local windowUsed = 0;                                    -- the slots whose settings can be opened, while some are open

local function history()
    return mpc.commandManager.NumCommands() * 2 + (mpc.commandManager.CanRedo() and 1 or 0);
end

function inserts.is(page)
    return page ~= nil and page[1] == "INSERTS";
end

-- The helper has the pad's effects in place of the track's.
function inserts.isActive()
    return inserts.window ~= nil or panel.isSound() and panel.ownKnobs() == "inserts";
end

function inserts.isWorking()
    return job ~= nil;
end

-- The slots used and those on, 1 + 2 + 4 + 8, and whether they are on as a whole.
local function chain()
    local all = sound.parts.inserts or {};
    return all[sound.pad] or { 0, 0, true };
end

local function isUsed(which)
    return chain()[1] >> which & 1 == 1;
end

local function isOn(which)
    if wanted[which] ~= nil then
        return wanted[which];
    end
    return chain()[2] >> which & 1 == 1;
end

local function close()
    if inserts.open then
        inserts.open = false;
        effects.tell("C");
    end
end

local function goTo(step, ticks)
    job.step, job.ticks, job.rest, job.looks = step, ticks or answerTicks, 0, 0;
end

local function start(kind, step)
    job = { kind = kind, pad = sound.pad, track = mpc.tracks.currentTrack.Index.value, tries = 0 };
    goTo(step);
end

-- Leave the MPC's window as it was found, and delete the rack.
local function finish(text)
    local before = job;
    job, wanted = nil, {};
    if before == nil then
        return;
    end
    close();
    if before.window and mpc.engineMode.CurrentPopup.value == loadWindow then
        mpc.controlSurface.fKey5.Press();                -- Cancel
    end
    if before.rack then
        effects.tell("Z", -1);
    end
    toldFor = nil;                                       -- show what is there
    if text ~= nil then
        show("Effects", text);
    end
end

-- The page is left.
function inserts.drop()
    finish(job ~= nil and job.rack and "loading was interrupted" or nil);
    close();
    knobIn, toldFor = nil, nil;
end

-- Another pad, or another page.
function inserts.left()
    close();
    knobIn, toldFor, wanted = nil, nil, {};
end

local function isRight()
    return mpc.tracks.currentTrack.currentInstrument.Index.value == job.pad;
end

local function tapSlot(x, which)
    sound.tap(x, firstY + which * slotHeight);
end

local function saveTrack(after)
    if effects.isRecording() then
        finish("not while recording");
        return;
    end
    local this = job;
    sound.savePad();
    effects.run(mpc.project.SaveTrack, mpc.tracks.currentTrack.Name.value, trackFile);
    if job == this then
        goTo("saved");
        job.after = after;
    end
end

-- Ask the helper what the MPC's screen shows. The screen follows a little later, so some looks can come too early.
local function look(after)
    job.looks = job.looks + 1;
    if job.looks > looksMax then
        finish(job.step == "marked" and "the MPC does not show its rack" or "cannot be changed");
        return;
    end
    local looks = job.looks;
    goTo("looking");
    job.after, job.looks = after, looks;
    effects.tell("z");
end

-- Each is called once a tick, but not while the MPC's screen is touched or job.rest runs.
local steps = {};

-- The track is saved before a change too: what a finger has set on the MPC must stay in the other effects.
function steps.save()
    saveTrack("change");
end
function steps.again()
    if job.rest == 0 then
        saveTrack("check");
    end
end
function steps.saved(popup)
    if popup == "No Popup" then
        local after = job.after;
        goTo("read", longTicks);
        job.after = after;
        effects.tell("D", 0);
    end
end

-- The rack is there. The button must be where it is expected before it is touched.
function steps.load(popup)
    if popup == "No Popup" then
        look("page");
    end
end
function steps.opening(popup)
    if popup == loadWindow then
        local rest = drawTicks;
        goTo("window");
        job.rest, job.window = rest, true;
    end
end
function steps.window()
    look("window");
end
-- To the first line, and past those that come before the rack. The MPC marks the line that it had last.
function steps.wheel()
    if job.up > 0 then
        mpc.controlSurface.dataDial.Twist(-twistMax);
        job.up = job.up - 1;
    elseif job.down > 0 then
        mpc.controlSurface.dataDial.Twist(math.min(job.down, twistMax));
        job.down = math.max(0, job.down - twistMax);
    else
        mpc.controlSurface.enter.Press();                -- puts it in File Name
        goTo("marked");
        job.rest = drawTicks;
    end
end
function steps.marked()
    look("marked");
end
function steps.loading(popup)
    if popup == "No Popup" then
        job.window = false;
        goTo("again");
        job.rest = drawTicks;
    elseif popup ~= loadWindow and popup ~= "Progress" then
        mpc.ui.popups.CloseCurrentPopup();               -- the MPC tells why not
        finish("cannot be changed");
    end
end

-- Switch the first slot that is not as wanted.
function steps.switch(popup)
    if popup == "No Popup" then
        look("switch");
    end
end

function steps.settings(popup)
    if popup == "No Popup" then
        look("settings");
    end
end

local after = {};
function after.page(seen)
    if not seen.page then
        goTo("load");
        job.rest, job.looks = drawTicks, job.before;
    elseif not isRight() then
        finish("another pad was chosen");
    else
        goTo("opening", windowTicks);
        sound.tap(racksX, racksY);
    end
end
function after.window(seen)
    if not seen.window then
        goTo("window");
        job.rest, job.looks = drawTicks, job.before;
    else
        goTo("wheel", answerTicks + seen.total);
        job.up, job.down = seen.total // twistMax + 1, seen.before;
    end
end
function after.marked(seen)
    if not isRight() then
        finish("another pad was chosen");
    elseif not seen.named then
        goTo("marked");
        job.rest, job.looks = drawTicks, job.before;
    else
        goTo("loading", longTicks);
        mpc.controlSurface.fKey6.Press();                -- Load
    end
end
function after.switch(seen)
    if not seen.page then
        goTo("switch");
        job.rest, job.looks = drawTicks, job.before;
        return;
    elseif not isRight() then
        finish("another pad was chosen");
        return;
    end
    local now = chain();
    now[2], now[3] = seen.on & now[1], seen.all;
    for which = 0, slotCount - 1 do
        if wanted[which] ~= nil and wanted[which] == (now[2] >> which & 1 == 1) then
            wanted[which] = nil;
        elseif wanted[which] ~= nil then
            goTo("switch");
            job.rest = drawTicks;
            if job.tapped ~= which then
                job.tapped, job.waits = which, looksMax;
                tapSlot(switchX, which);
            else                                         -- not tapped again: the screen follows late, and twice is not at all
                job.waits = job.waits - 1;
                if job.waits <= 0 then
                    sound.old = true;
                    finish("cannot be changed");
                end
            end
            return;
        end
    end
    job = nil;
end
function after.settings(seen)
    if not seen.page then
        goTo("settings");
        job.rest, job.looks = drawTicks, job.before;
    elseif not isRight() then
        finish("another pad was chosen");
    else
        job = nil;
        inserts.window, windowUsed = string.match(sound.text(nil), "^(.-)  ") or "", chain()[1] & chain()[2];
        panel.openInsert(slot);
    end
end

-- Once a tick while the track's pages are open. Returns false if there is nothing to do for these effects.
function inserts.work(mode, current)
    if job == nil then
        return false;
    end
    local popup = mpc.engineMode.CurrentPopup.value;
    if mode ~= "Track Edit" or current.Index.value ~= job.track then
        inserts.drop();
        return false;
    end
    job.ticks = job.ticks - 1;
    if job.ticks <= 0 then
        finish(job.after == "check" and "the MPC did not tell what changed" or "cannot be changed");
    elseif job.rest > 0 then
        job.rest = job.rest - 1;
    elseif steps[job.step] ~= nil then
        steps[job.step](popup);
    end
    return true;
end

-- The file was read, before the change or after it.
local function read()
    local ok, parts = pcall(dofile, soundFile);
    if not ok or type(parts) ~= "table" or not parts.ok then
        finish("cannot be read");
        return;
    end
    sound.parts, sound.old = parts, false;
    sound.readAgain();
    sound.readPad();
    sound.forgetKept();
    if sound.old and job.tries < triesMax then           -- something changed while the MPC saved
        job.tries = job.tries + 1;
        goTo(job.after == "check" and "again" or "save");
    elseif sound.old then
        finish("cannot be read");
    elseif job.after == "check" then
        goTo("checking");
        effects.tell("Z", job.pad % 64, job.pad // 64);
    elseif not isRight() then
        finish("another pad was chosen");
    else
        goTo("asked");
        effects.tell("G", job.kind == "choice" and 1 or 0);
    end
end

-- An answer of the helper. Returns whether it was for these effects.
function inserts.answered(answer)
    if answer == looked then
        if job ~= nil and job.step == "looking" then
            local ok, seen = pcall(dofile, lookFile);
            job.before = job.looks;
            if ok and type(seen) == "table" then
                after[job.after](seen);
            end
        end
        return true;
    elseif answer >= shown and answer <= other then
        if job ~= nil and job.step == "checking" then
            told, toldParts, toldFor, commands = true, sound.parts, job.pad, history();
            job = nil;
            show("Effects", answer == other and "not as chosen, Undo takes it back" or "loaded");
        elseif toldFor == sound.pad then
            told, asked = true, 0;
        end
        return true;
    elseif answer == soundRead and job ~= nil and job.step == "read" then
        read();
        return true;
    elseif answer == closed and inserts.open then
        close();
        return true;
    elseif job == nil or job.step ~= "asked" then
        return false;
    elseif answer == opened then
        job = nil;
    elseif answer == save then
        goTo("save");
    elseif answer == load then
        close();
        show("Effects", "loading");
        goTo("load", longTicks);
        job.rack = true;
    elseif answer == changed or answer == failed then
        finish("cannot be changed");
    else
        return false;
    end
    return true;
end

-- Once a tick while the MPC shows the page. Returns false if it is another one.
function inserts.tick(page)
    if not inserts.is(page) then
        toldFor = nil;
        return false;
    end
    if inserts.open and listPad ~= sound.pad then
        close();
    end
    asked = math.max(0, asked - 1);
    if toldParts ~= sound.parts then
        commands = history();
    elseif commands ~= history() and not effects.isRecording() then
        sound.old = true;                                -- an effect may have been removed or moved on the MPC: read them again
        return true;
    end
    if not effects.isIdle() then                         -- it still finishes a change of the track's
        return true;
    elseif toldFor ~= sound.pad or toldParts ~= sound.parts or not told and asked == 0 then
        told, toldFor, toldParts, asked = false, sound.pad, sound.parts, answerTicks;
        effects.tell("Z", sound.pad % 64, sound.pad // 64);
    elseif knobIn ~= nil then
        knobIn = knobIn - 1;
        if knobIn <= 0 then
            knobIn = nil;
            start("knobs", "save");
        end
    elseif next(wanted) ~= nil then
        start("switch", "switch");
    end
    return true;
end

---- What the encoder does. On the page, and in the list.
function inserts.turn(count)
    if inserts.open and job == nil then
        effects.tell("T", count);
    elseif not inserts.open and job == nil then
        slot = math.max(0, math.min(slotCount - 1, slot + count));
    end
end

function inserts.push()
    if job ~= nil then
        return;
    elseif not inserts.open then
        if told and knobIn == nil and next(wanted) == nil then
            inserts.open, listPad = true, sound.pad;
            effects.tell("O", slot);
        end
    else
        start("choice", "asked");
        effects.tell("P");
    end
end

-- The encoder pushed to a side in the list: up and down by some lines, or left and right.
function inserts.step(count, isLeft)
    if job ~= nil then
        return;
    elseif count ~= 0 then
        effects.tell("T", count);
    else
        effects.tell(isLeft and "L" or "R");
    end
end

function inserts.close()
    if job == nil then
        close();
    end
end

function inserts.showGroup(number)
    if job == nil then
        effects.tell("F", number);
    end
end

-- To a side on the page: another slot. Returns false if that leaves the page.
function inserts.side(count)
    if job == nil and slot + count < 0 then
        return false;
    end
    inserts.turn(count);
    return true;
end

-- Another slot to mark, for the settings, if its effect is on.
function inserts.mark(which)
    local isThere = windowUsed >> which & 1 == 1;
    slot = isThere and which or slot;
    return isThere;
end

function inserts.tapPencil(which)
    tapSlot(pencilX, which);
end

-- Plug-in: the settings of the effect.
function inserts.pressPlugIn()
    if job ~= nil then
        return;
    elseif not told then
        show("Effect " .. slot + 1, "one moment");
    elseif not isUsed(slot) then
        show("Effect " .. slot + 1, "none yet");
    elseif not isOn(slot) or not chain()[3] then
        show("Effect " .. slot + 1, "switch it on first");   -- the MPC opens no other
    elseif knobIn == nil and next(wanted) == nil then
        start("window", "settings");
    end
end

---- The knobs: a preset and on or off for each slot.
function sound.insertsKnob()
    return "", "", nil;                                  -- the helper shows them
end

function sound.insertsTurned(knob, clicks)
    local sum = (left[knob] or 0) * clicks < 0 and clicks or (left[knob] or 0) + clicks;
    local items = sum > 0 and sum // clicksPerItem or -(-sum // clicksPerItem);
    left[knob] = sum - items * clicksPerItem;
    if items == 0 or not told or inserts.open then
        return;
    end
    local which, isPreset = knob // 2, knob % 2 == 0;
    if job ~= nil and (isPreset or job.kind ~= "switch" or job.tapped == which) then
        return;                                          -- the page says that it loads
    end
    slot = which;
    if not isUsed(which) then
        show("Effect " .. which + 1, "none yet");
    elseif isPreset then
        effects.tell("K", which, items);
        knobIn = knobTicks;
    elseif isOn(which) ~= (items > 0) then
        wanted[which] = items > 0;
        show("Effect " .. which + 1, items > 0 and "on" or "off");
    end
end

---- The screens.
function inserts.jobs()
    return "Slot", job == nil and "Open list" or "", "Slot", "Pad";
end

local hints = { choice = "LOADING, ONE MOMENT", knobs = "LOADING, ONE MOMENT", window = "OPENING, ONE MOMENT" };
function inserts.update()
    for which = 0, slotCount - 1 do
        setText(slots.effectOn + which, isUsed(which) and not isOn(which) and "0" or "1");
    end
    setText(slots.effectSlot, slot);
    setText(slots.effectsOn, chain()[3] and "1" or "0");
    setText(slots.hint, job ~= nil and hints[job.kind] or "PUSH: LIST OF EFFECTS   PLUG-IN: SETTINGS");
end

end)();

----------------------------------------- SETTINGS --------------------------------------------

-- All settings of an effect or of a plugin track's instrument. A script reaches them only through the 16 Q-Links,
-- and those follow what the MPC shows. So the MPC opens the effect's window or Track Edit, the knobs move what is on
-- that page, and F1-F7 stand for its pages. No function opens the window of an effect (asking for it by name ends
-- the MPC), but a tap on it in the Track Mixer does. In a function of its own, because Lua allows 200 local names
-- in each.
(function()

local pagesFile, stripsFile, trackFile = "/tmp/s61fx/pages.lua", "/tmp/s61fx/strips.lua", "/tmp/s61fx/track.xty";
local effectWindow = "Insert Effect Parameter Edit";
local answerPages, answerStrips, answerSound = 8, 9, 14;  -- the helper's answers to V, U and D, see helper/effects.h
local soundFile = "/tmp/s61fx/sound.lua";
local instrumentPlace = 4;                               -- V's place for the instrument
local answerTicks, soundTicks = 60, 400;                 -- a step that takes longer has failed
local screenTicks, tapTicks, drawTicks = 40, 2, 3;       -- until a screen is there, a tap lasts, the MPC has drawn
local swipeTicks = 8;                                    -- until the mixer stands still after a swipe
local settleTicks = 3;                                   -- until the Q-Links have followed a page
local tabCount = 7;                                      -- F1-F7. F8 closes
local pushStep, textTicks = 8, 2;                        -- a push turns a Q-Link by 8 of its 128 places every 2 ticks
local mpcKeys = 6;                                       -- the buttons under the MPC's screen
local keygroupX, keygroupY = 430, 71;                    -- the Keygroup field of Track Edit
local layersX, layersY = 164, 134;                       -- its button Layer 1-4 / 5-8
local padCount = 128;
local turnAfter;                                         -- the data wheel, after a tap on that field: { count, wait, ... }

local sound = panel.sound;
local lookTicks = 6;                                     -- between looks for a page that the S61 does not have
local modeTry = 3;                                       -- from here on the Q-Links' mode can be the reason
local tryMax = 12;                                       -- presses until a page of Track Edit must be there
local quietly = 0.004;                                   -- the velocity (0-1) that selects a pad

local kind;                                              -- "effect", "instrument", "sound" or nil
local slot;                                              -- 0-3, or nil for a window that was opened on the MPC
local track;                                             -- index of the current track then
local screenBefore;                                      -- the MPC's screen to go back to
local step, ticks;                                       -- what is being done to open it, or nil
local name, pages;                                       -- of the plugin. pages: { name, button, place }, from 0
local shown, wanted;                                     -- numbers of pages, or nil if not known
local seen;                                              -- page -> the names on its Q-Links
local settling;                                          -- ticks until they are read
local there = false;                                     -- the MPC shows it: the knobs may move
local bank;                                              -- 0 = the first 8 Q-Links, 1 = the others
local marked;                                            -- 0-7: the knob whose setting the encoder is on
local turned;                                            -- a push turns the framed setting: { ... }, or nil
local swipe, swipes, misses;                                     -- a finger that moves there, and how often it did
local tapped;                                            -- where the MPC's screen is touched for us, or nil
local reading;                                           -- Plug-in came before the slots were read: { ... }, or nil
local plugInTicks;                                       -- since Plug-in was pressed on a plugin track, or nil
local qlinksBefore;                                      -- the Q-Links' names before that: in Screen mode a plugin changes them
local keyTicks = 0;                                      -- left until the MPC has dealt with a button
local volumeTab = true;                                  -- false: we left the Track Mixer on its Effects tab
local closing;                                           -- ticks left to close the MPC's window, or nil
local tries = 0;                                         -- presses since a page of Track Edit was asked for
local covered = false;                                   -- the MPC shows something else than the sound's pages
local keyAt;                                             -- the MPC's button (0-5) that its tab is on, or nil if not known

local function forget()
    kind, slot, track, step, there = nil, nil, nil, nil, false;
    mirror.wanted = false;
    name, pages, shown, wanted, seen, settling, bank, marked, turned = "", {}, nil, nil, {}, 0, 0, 0, nil;
    lastKnob, lastTarget = nil, nil;                     -- the touch strip must not move another plugin's setting
    tries, keyAt, covered, turnAfter = 0, nil, false, nil;
    sound.kind, sound.pad, sound.old = nil, nil, false;
    sound.forgetKept();
    sound.resetMatrix();
    sound.forgetPad();
    if kompleteKontrolS61 ~= nil then
        kompleteKontrolS61.ShowSettings(nil);
    end
end

local function release()
    if tapped ~= nil then
        display.finger.up(tapped.x, tapped.y);
        tapped, swipe = nil, nil;
    end
end

function panel.reset()
    release();
    reading, plugInTicks, closing, screenBefore, sound.inserts.window, qlinksBefore = nil, nil, nil, nil, nil, nil;
    forget();
end

-- It is on the S61's screens, or about to be.
function panel.isOpen()
    return kind ~= nil and (there or step ~= nil or kind == "sound" and not covered);
end

function panel.bank()
    return bank;
end

local function goTo(next, count)
    step, ticks = next, count or answerTicks;
end

local function tap(x, y, next, count)
    tapped = { x = x, y = y, ticks = tapTicks };
    display.finger.down(x, y);
    goTo(next, count);
end

function sound.tap(x, y)
    tap(x, y, nil);
end

-- Leave it, and the MPC's window of an effect with it. back: also go to the MPC's screen from before.
-- The Q-Links follow the MPC's page a little later.
function panel.isSettling()
    return kind ~= nil and settling ~= nil and settling > 0;
end

function panel.isClosing()
    return closing ~= nil;
end

-- Whether what the knobs move is not on the S61's screens, so that the touch strip leaves it alone.
function panel.hidesKnobs(knob)
    return instruments.open or tools.open or notes.open or mirror.takesKnob(knob) or panel.isOpen() and
        (not panel.isThere() or panel.ownKnobs() ~= nil or
        kind == "sound" and sound.keptKnob((kompleteKontrolS61.GetKnob(knob))) ~= nil);
end

function panel.leave(back)
    if kind == nil then
        return;
    end
    release();
    local isEffect = kind == "effect";
    forget();
    if isEffect then
        closing = screenTicks;
    end
    if not back then
        screenBefore, sound.inserts.window = nil, nil;
    elseif not isEffect then
        clips.back(screenBefore or "Main Mode");
    end
end

local function fail(text)
    local title = kind == "effect" and slot ~= nil and "Effect " .. slot + 1 or "Settings";
    panel.leave(true);
    show(title, text);
end

local function open(what, which)
    release();
    forget();
    kind, slot, track = what, which, mpc.tracks.currentTrack.Index.value;
    swipes, misses = 0, 0;
    goTo("wait");
end

local function qlinkNames()
    local names = {};
    for i = 0, 15 do
        names[i + 1] = mpc.controlSurface.qlinks[i].TargetName.value or "";
    end
    return table.concat(names, "\n");
end

-- The plugin is there, but the Q-Links kept what they had: they are in another mode.
local function checkMode()
    local before = qlinksBefore;
    qlinksBefore = nil;
    if before == nil or qlinkNames() ~= before then
        return;
    end
    display.toScreenMode(function() return qlinkNames() ~= before; end, function()
        seen, settling = {}, shown ~= nil and settleTicks or 0;   -- what was read of them is not the plugin's
        kompleteKontrolS61.ForgetQLinks();
    end, kind == "effect" and effectWindow or nil);
end

-- The settings of an effect of the pad that is open. They close to this pad.
function panel.openInsert(which)
    qlinksBefore = nil;                                  -- the pad's own page has seen to the mode
    open("effect", which);
end

-- Whether the knobs move this plugin. Asked before each turn, too: the MPC can close its window at any time.
function panel.isThere()
    if kind == nil then
        return false;
    end
    local popup, current = mpc.engineMode.CurrentPopup.value, mpc.tracks.currentTrack;
    if current.Index.value ~= track then
        return false;
    elseif kind == "effect" then
        return popup == effectWindow;
    end
    if popup ~= "No Popup" or mpc.engineMode.CurrentMode.value ~= "Track Edit" or panel.kindOf(current.Type.value) ~= kind then
        return false;
    end
    return kind ~= "sound" or step == nil and wanted == nil and panel.isOnPage();
end

-- The MPC has the pad and the page of Track Edit that the S61 has.
function panel.isOnPage()
    return shown ~= nil and settling == 0 and sound.pad == mpc.tracks.currentTrack.currentInstrument.Index.value and sound.signed(pages[shown]);
end

-- What Plug-in opens for a type of track, or nil.
function panel.kindOf(trackType)
    return trackType == "Plugin" and "instrument" or (trackType == "Drum" or trackType == "Keygroup") and "sound" or nil;
end

-- The page's name, or nil while it is not known, and the list that is open on it, or nil.
function panel.shownPage()
    local page = pages[wanted or shown or 0];
    return page ~= nil and page[1] or nil, kind == "sound" and sound.listShown() or nil;
end

-- Whether what the page has still has to be read.
function panel.isReading()
    if step ~= nil or kind ~= "sound" or covered then
        return step ~= nil;
    end
    local pad = mpc.tracks.currentTrack.currentInstrument.Index.value;
    return not there or sound.pad ~= nil and sound.pad ~= pad or panel.ownKnobs() == "sample" and sound.isUnread();
end

function panel.isSound()
    return kind == "sound";
end

-- "matrix", "play" or "sample" for a page whose knobs are not just Q-Links, or nil.
local padPages = { ["MOD MATRIX"] = "matrix", PLAY = "play", SAMPLE = "sample", INSERTS = "inserts" };
function panel.ownKnobs()
    local page = kind == "sound" and pages[wanted or shown or 0] or nil;
    return page ~= nil and padPages[page[1]] or nil;
end

-- What a knob is, as GetKnob.
function panel.knob(knob, other)
    if panel.ownKnobs() == nil then
        local name, value, bar, from = kompleteKontrolS61.GetKnob(knob, other);
        if kind == "sound" then
            local text, position = sound.keptKnob(name);
            if text ~= nil then
                return name, text, position;
            end
        end
        return name, value, bar, from;
    elseif panel.ownKnobs() == "sample" then
        return sound.sampleKnob(knob, other and 1 - bank or bank);
    elseif other then
        return "", "", nil;
    end
    return sound[panel.ownKnobs() .. "Knob"](knob);
end

-- The page for the screens: "matrix", "sound" for a sample and the rest of a drum track, or "settings".
function panel.page()
    return panel.ownKnobs() == "matrix" and "matrix" or
        panel.ownKnobs() == "sample" and "sound" or
        kind == "sound" and (sound.kind or mpc.tracks.currentTrack.Type.value) == "Drum" and "sound" or "settings";
end

-------------------------------- Opening --------------------------------

-- Plug-in was pressed. Returns whether that is dealt with: if not, it is the MPC's button.
function panel.pressed()
    local current = mpc.tracks.currentTrack;
    if panel.ownKnobs() == "inserts" and panel.isOpen() then
        sound.inserts.pressPlugIn();
        return true;
    elseif panel.isOpen() then
        if not mirror.wanted and kind ~= "sound" then
            mirror.open();                               -- the second press: the plugin's page itself, once it is there
        else
            panel.leave(true);
        end
        return true;
    end
    if encoder.home() == "effects" and effects.possible() then
        local which, isUsed = effects.marked();
        if isUsed == nil and reading == nil then
            reading = { slot = which, track = current.Index.value, ticks = answerTicks };
            show("Effect " .. which + 1, "opens when it is read");
        elseif not isUsed then
            reading = nil;                               -- a second press takes it back
            show("Effect " .. which + 1, isUsed == nil and "not opened" or "none yet");
        else
            reading = nil;
            screenBefore = clips.home();
            qlinksBefore = qlinkNames();
            open("effect", which);
        end
        return true;
    end
    if effects.connected and panel.kindOf(current.Type.value) ~= nil then
        local mode = mpc.engineMode.CurrentMode.value;
        local home = clips.home();
        screenBefore = home ~= "Track Edit" and home or "Main Mode";
        plugInTicks = screenTicks;
        qlinksBefore = mode ~= "Track Edit" and qlinkNames() or nil;
        return mode == "Track Edit" and mpc.engineMode.CurrentPopup.value == "No Popup";
    elseif effects.possible() and effects.connected then
        effects.frameFirst();
        kompleteKontrolS61.GoToPage(2);
        clips.pageStepped();
        if mpc.engineMode.CurrentMode.value == "Step Sequencer" then
            mpc.engineMode.RequestModeChange("Main Mode");           -- it has the knobs
        end
        show("Plug-in", "no instrument here, so its effects");
        return true;
    elseif not effects.possible() then
        show("Plug-in", "a " .. current.Type.value .. " track has nothing to set");
        return true;
    end
    return false;
end

local function tell(command, value)
    kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. "\7" .. command .. string.char(64 + value, 64), helperPortIndex);
end

-- The Track Mixer's Effects tab: columns of 159 pixels, each with a strip's name and its four effects. In it are the
-- tracks, then submixes, returns and outputs. It can stand anywhere, and no script can tell. The helper reads what the
-- columns are off the screen, such as t12, s1, r1, o1. Only the one that is the current track is touched.
local columnWidth, firstEffectY, effectHeight, nameY = 159, 370, 86, 60;
-- A swipe that is short, or that lets go while it still moves, springs back to the same eight columns.
local swipeFrom, swipeTo, swipeSteps, swipeRest, swipeMax = 60, 1220, 10, 3, 12;
local missesMax = 5;
local stripOrder = { t = 0, s = 1, r = 2, o = 3 };
local stripLetters = { Submix = "s", Send = "r", Output = "o" };

-- The letter and the number of the current track there, or nil.
local function stripOf()
    local count, masters = mpc.tracks.normalTracks.Count.value, mpc.tracks.masterTracks;
    if track < count then
        return "t", track + 1;
    end
    local letter, number = stripLetters[mpc.tracks.currentTrack.Type.value], 0;
    if letter == nil or track - count >= masters.Count.value then
        return nil;
    end
    for index = 0, track - count do
        number = number + (stripLetters[masters[index].Type.value] == letter and 1 or 0);
    end
    return letter, number;
end

local function tapEffect(strips)
    local letter, number = stripOf();
    if #strips == 0 then                                 -- not drawn yet, or the MPC missed the button
        misses = misses + 1;
        if misses > missesMax then
            fail("cannot be opened");
        else
            goTo(misses % 2 == 0 and "tab" or "drawn");
        end
        return;
    end
    misses = 0;
    local ahead = false;
    for column, strip in ipairs(strips) do
        if letter ~= nil and strip == letter .. number then
            tap(columnWidth // 2 + (column - 1) * columnWidth, firstEffectY + slot * effectHeight, "window", screenTicks);
            return;
        elseif strip ~= "" and letter ~= nil then
            local order, at = stripOrder[string.sub(strip, 1, 1)], tonumber(string.sub(strip, 2));
            ahead = order < stripOrder[letter] or order == stripOrder[letter] and at < number;
        end
    end
    swipes = swipes + 1;
    if swipes > swipeMax or letter == nil then
        fail("cannot be opened");
        return;
    end
    swipe = { x = ahead and swipeTo or swipeFrom, step = (ahead and -1 or 1) * (swipeTo - swipeFrom) // swipeSteps, left = swipeSteps + swipeRest };
    tapped = { x = swipe.x, y = nameY, ticks = 1 };
    display.finger.down(swipe.x, nameY);
    goTo("swipe");
end

-- The pages are open and only had to be read again: they stay, and it is tried once more. Returns false if they are not.
function sound.readFailed()
    if kind ~= "sound" or #pages == 0 or shown == nil then
        return false;
    end
    step, sound.failed = nil, (sound.failed or 0) + 1;
    sound.old = sound.failed < 2;
    if not sound.old then
        sound.failed = 0;
        sound.closePad();
        show("Settings", "the MPC did not tell what changed");
    end
    return true;
end

-- One step a tick, until the plugin's window is there and its pages are known.
local function advance()
    if instruments.isReading() and (step == "save" or step == "ask") then
        return;                                          -- its answer would pass for ours
    end
    local mode, popup = mpc.engineMode.CurrentMode.value, effects.mpcPopup();
    ticks = ticks - 1;
    if mpc.tracks.currentTrack.Index.value ~= track then
        fail("another track");
    elseif ticks <= 0 and step == "asked" and mirror.wanted then
        step, there = nil, panel.isThere();              -- the copy of the plugin's page needs no list of its knobs
    elseif ticks <= 0 then
        if not sound.readFailed() then
            fail("cannot be opened");
        end
    elseif step == "wait" then
        if popup == effectWindow and kind == "effect" then
            mpc.ui.popups.CloseCurrentPopup();
        elseif popup ~= "No Popup" and kind == "effect" then
            fail("close the MPC's window first");
        elseif effects.isIdle() and not instruments.loading() then
            if kind ~= "effect" then
                goTo("save");
            elseif sound.inserts.window ~= nil then
                sound.inserts.tapPencil(slot);
                goTo("window", screenTicks);
            elseif mode ~= "Track Mixer" then
                mpc.engineMode.RequestModeChange("Track Mixer");
                goTo("mixer", screenTicks);
            else
                goTo("tab");
            end
        end
    elseif step == "mixer" and mode == "Track Mixer" then
        goTo("tab", answerTicks - drawTicks);
    elseif step == "tab" and ticks < answerTicks - 2 * drawTicks then
        mpc.controlSurface.fKey4.Press();                -- Effects
        volumeTab = false;
        goTo("drawn");
    elseif step == "drawn" and ticks < answerTicks - drawTicks then
        goTo("strips");
        tell("U", 0);
    elseif step == "window" and popup == effectWindow then
        goTo("ask");
    elseif step == "window" and popup ~= "No Popup" then
        mpc.ui.popups.CloseCurrentPopup();
        fail("cannot be opened");
    elseif step == "save" and effects.isRecording() then
        fail("not while recording");
    elseif step == "save" then
        effects.run(mpc.project.SaveTrack, mpc.tracks.currentTrack.Name.value, trackFile);
        if step == "save" then
            goTo("ask");
        end
    elseif step == "ask" then
        goTo("asked", kind == "sound" and soundTicks or nil);     -- the helper waits up to 8 s for the MPC to have saved
        if kind == "sound" then
            tell("D", 0);
        else
            tell("V", slot or instrumentPlace);
        end
    end
end

-- The page of Track Edit that the MPC shows, by the names on its Q-Links, or nil.
local function signedPage()
    for number, page in ipairs(pages) do
        if sound.signed(page) then
            return number;
        end
    end
end

-- The helper has written what is in the drum or keygroup track.
local function readSound()
    local ok, parts = pcall(dofile, soundFile);
    if not ok or type(parts) ~= "table" or not parts.ok then
        if not sound.readFailed() then
            fail("cannot be read");
        end
        return;
    end
    sound.failed = 0;
    local again = #pages > 0;                            -- after an Undo
    local trackType, before = mpc.tracks.currentTrack.Type.value, sound.kind;
    sound.kind, sound.parts, sound.old = trackType == "Keygroup" and parts.legacy and "Legacy" or trackType, parts, false;
    sound.pad = mpc.tracks.currentTrack.currentInstrument.Index.value;
    sound.readAgain();
    sound.readPad();
    sound.forgetKept();
    pages, step = sound.pagesOf(sound.kind), nil;
    shown = again and sound.saving and before == sound.kind and shown or signedPage();
    wanted = not (again and shown ~= nil) and (shown or 1) or nil;
    local its = mpc.tracks.currentTrack.Name.value;
    if not again and sound.kind == "Drum" and pages[wanted][1] == "GLOBAL" and not sound.opened[its] then
        sound.openPage("SAMPLE");                        -- where the MPC begins with a kit there is little to set
    end
    sound.opened[its] = true;
    if sound.inserts.window ~= nil then                  -- back from the settings of an effect
        sound.inserts.window = nil;
        sound.openPage("INSERTS");
    end
    keyAt, tries, settling = nil, 0, 0;
    there = panel.isThere();
end

-- The helper has written what it knows about the plugin.
function panel.answered(answer)
    if sound.inserts.answered(answer) or sound.looked(answer) then
        return true;
    elseif answer == answerPages and instruments.isReading() then
        instruments.nameRead();
        return true;
    elseif answer == answerStrips then
        if step == "strips" then
            local ok, strips = pcall(dofile, stripsFile);
            tapEffect(ok and type(strips) == "table" and strips or {});
        end
        return true;
    elseif answer == answerSound then
        if step == "asked" and kind == "sound" then
            readSound();
        end
        return true;
    elseif answer ~= answerPages or step ~= "asked" then
        return answer == answerPages;
    end
    local ok, plugin, which = pcall(dofile, pagesFile);
    if ok and type(plugin) == "table" and which == (slot or instrumentPlace) then
        name, pages = plugin.name, plugin.pages;
        if slot == nil then
            instruments.learn(mpc.tracks.currentTrack.Name.value, name);
        end
    end
    step = nil;
    wanted = #pages > 0 and 1 or nil;                    -- which one the MPC shows is not known, so go to the first
    there = panel.isThere();
    return true;
end

--------------------------------- Pages ---------------------------------

-- Whether a knob has something to move. half: 0 or 1, of the 16 Q-Links.
local function isUsed(half, knob)
    return panel.knob(knob, half ~= bank) ~= "";
end

local function isHalfUsed(half)
    for knob = 0, tracksPerGroup - 1 do
        if isUsed(half, knob) then
            return true;
        end
    end
    return false;
end

local function showHalf(half)
    bank, turned = half, nil;
    kompleteKontrolS61.ShowSettings(bank);
end

-- Open a page with the buttons under the MPC's screen, from anywhere. A plugin with more than 6 has < and > on the
-- first and last button, which move them by one, and a button pressed again goes to its next page.
local function openPage(number)
    local button, repeats, count = pages[number][2], pages[number][3], 0;
    for _, page in ipairs(pages) do
        count = math.max(count, page[2] + 1);
    end
    local function press(key, times)
        for _ = 1, times or 1 do
            mpc.controlSurface["fKey" .. key + 1].Press();
        end
    end
    local hidden = math.max(0, count - mpcKeys);
    press(0, hidden);                                    -- to the first ones
    if count > 1 then
        press(button == 0 and 1 or 0);                   -- away from the page, so that it opens from its first one
        local moved = hidden > 0 and button > mpcKeys - 2 and math.min(button - mpcKeys + 2, hidden) or 0;
        press(mpcKeys - 1, moved);
        press(button - moved, 1 + repeats);
    end
    shown, settling, marked, turned = number, settleTicks, 0, nil;
    kompleteKontrolS61.ForgetQLinks();
end

-- The same for a page of Track Edit. The MPC opens a tab on the page that it had last, so what the Q-Links are called
-- tells where that is, and its button is pressed until the page is there. One step, then the Q-Links have to follow.
local function openSoundPage()
    local page = pages[wanted];
    if sound.signed(page) then
        shown, wanted, tries, marked, turned = wanted, nil, 0, 0, nil;
        kompleteKontrolS61.knobOrder = sound.orderOf(page);
        bank = (isHalfUsed(bank) or not isHalfUsed(1 - bank)) and bank or 1 - bank;
        while marked < tracksPerGroup - 1 and not isUsed(bank, marked) do
            marked = marked + 1;
        end
        kompleteKontrolS61.ShowSettings(bank);
        kompleteKontrolS61.ForgetQLinks();
        return;
    end
    tries = tries + 1;
    if tries > tryMax then
        fail("page not found");
        return;
    end
    local now = signedPage();
    if tries == modeTry and now == nil then              -- none of the pages: the Q-Links are in another mode
        display.toScreenMode(function() return signedPage() ~= nil; end);
        return;
    end
    local count, places = 0, 0;                          -- of tabs, and of pages of this one
    for _, other in ipairs(pages) do
        count = math.max(count, other[2] + 1);
        places = other[2] == page[2] and math.max(places, other[3] + 1) or places;
    end
    local function press(key, times)
        for _ = 1, times do
            mpc.controlSurface["fKey" .. key + 1].Press();
        end
    end
    if keyAt == nil or keyAt.tab ~= page[2] or now ~= nil and pages[now][2] ~= page[2] then
        local hidden = math.max(0, count - mpcKeys);
        local moved = page[2] > mpcKeys - 2 and math.min(page[2] - mpcKeys + 2, hidden) or 0;
        press(0, hidden);                                -- to the first ones
        press(mpcKeys - 1, moved);
        press(page[2] - moved, 1);
        keyAt = { tab = page[2], key = page[2] - moved };
    elseif now ~= nil and pages[now][3] == page[3] then  -- the same page with the other four layers
        tap(layersX, layersY);
    else
        press(keyAt.key, now ~= nil and (page[3] - pages[now][3]) % places or 1);
    end
    shown, settling = nil, settleTicks;
end

-- The MPC writes a name that it takes for the track's as "Track (Low)". On the page of an envelope its name says enough.
function panel.nameOf(name)
    if kind == "sound" then
        local title = pages[shown] ~= nil and string.match(pages[shown][1], "^(%u+) ENV$") or nil;
        if title ~= nil and string.upper(string.sub(name, 1, #title + 5)) == title .. " ENV " then
            return string.sub(name, #title + 6);
        end
        name = string.gsub(name, "^Velocity [Tt]o", "Vel To");
        if sound.kind == "Drum" and pages[shown] ~= nil then     -- what the title says already
            name = title == "FILTER" and string.gsub(name, "Filter ", "") or
                title == nil and pages[shown][1] == "DRUM FX" and string.gsub(name, "^DrumFX (%d)$", "FX %1 Amount") or
                string.sub(pages[shown][1], 1, 6) == "RANDOM" and string.gsub(name, " Random$", "") or name;
        end
        return name;
    end
    local function without(track)
        local start = track .. " (";
        return string.sub(name, 1, #start) == start and string.match(string.sub(name, #start + 1), "^(.+)%)$") or nil;
    end
    local short = without(mpc.tracks.currentTrack.Name.value);
    for old in pairs(short == nil and panel.oldNames or {}) do
        short = short or without(old);
    end
    return short or name;
end

-- The MPC's Q-Links keep the old name of a track until their page opens again.
panel.oldNames = {};

local function readNames()
    local names = {};
    for i = 0, 7 do
        names[i + 1] = texts[slots.knobName + i] == "FINGER" and mirror.names[i] or texts[slots.knobName + i];
        names[i + 9] = texts[slots.otherName + i];
    end
    return names;
end

-- How many names two pages share, 0-16.
local function alike(one, other)
    local same = 0;
    for i = 1, 16 do
        same = same + (one[i] == other[i] and 1 or 0);
    end
    return same;
end

-- A finger on the MPC can open another page. The names on the Q-Links tell which, once it was seen.
local function followPage()
    if settling > 0 then
        settling = settling - 1;
        if settling == 0 then
            if bank == 1 and not isUsed(1, 0) then
                showHalf(0);                             -- a page with 8 settings or fewer
                settling = 1;
                return;
            end
            seen[shown] = { bank = bank, names = readNames() };
        end
        return;
    end
    local names, last = readNames(), shown ~= nil and seen[shown] or nil;
    if last ~= nil and (last.bank ~= bank or alike(names, last.names) == 16) then
        if last.bank ~= bank then                        -- the two halves have changed places
            seen[shown] = { bank = bank, names = names };
        end
        return;
    end
    for number, page in pairs(seen) do
        if page.bank == bank and alike(names, page.names) == 16 then
            shown = number;
            kompleteKontrolS61.ForgetQLinks();
            return;
        end
    end
    if last ~= nil and alike(names, last.names) < 8 then -- fewer: a setting has changed the names of others
        shown = nil;
        kompleteKontrolS61.ForgetQLinks();
    elseif last ~= nil then
        seen[shown].names = names;
    end
end

local function firstTab()
    return math.max(0, math.min((shown or 1) - 1 - tabCount // 2, #pages - tabCount));
end

-- F1-F8 for the sound of a track: a tab, and pressed again its next page.
local function pressSoundTab(position)
    if panel.page() == "matrix" and sound.matrixKey(position) or sound.padKey(position) then
        return;
    end
    local first, last;
    for number, page in ipairs(pages) do
        if page.tab == position + 1 and not sound.isEmpty(page) then
            first, last = first or number, number;
        end
    end
    local now = wanted or shown;
    if first == nil then
        return;
    elseif pages[first][1] == "MOD MATRIX" then
        wanted = first + sound.matrixPlace();
    else
        local after = now ~= nil and now >= first and now < last and now + 1 or first;
        while sound.isEmpty(pages[after]) do
            after = after + 1;                           -- `last` is not
        end
        wanted = after;
    end
    bank, tries = 0, 0;
end

function sound.openPage(title)
    for number, page in ipairs(pages) do
        if page[1] == title then
            wanted, bank, tries = number, 0, 0;
        end
    end
end

-- F1-F8, from 0. Without the names of the pages F1-F6 are the MPC's.
function panel.pressKey(position)
    if kind == "sound" then
        if step == nil then
            pressSoundTab(position);
        end
        return;
    elseif position == tabCount then
        panel.leave(true);
    elseif step ~= nil or not panel.isThere() then
        return;
    elseif pages[firstTab() + position + 1] ~= nil then
        wanted, bank = firstTab() + position + 1, 0;
    elseif #pages == 0 and position < mpcKeys then
        mpc.controlSurface["fKey" .. position + 1].Press();
        kompleteKontrolS61.ForgetQLinks();
    end
end

function panel.keyLit(position)
    if kind == "sound" then
        local _, lit = sound.matrixTab(position);
        if panel.page() == "matrix" and sound.matrixTab(position) ~= nil then
            return lit;
        elseif sound.padTab(position) ~= nil then
            return select(2, sound.padTab(position));
        end
        local page, tabs = pages[wanted or shown or 0], sound.tabs[sound.kind] or {};
        if tabs[position + 1] == nil then
            return nil;
        end
        return page ~= nil and page.tab == position + 1;
    elseif position == tabCount then
        return false;
    elseif #pages == 0 then
        return step == nil and position < mpcKeys and false or nil;
    end
    local number = firstTab() + position + 1;
    return pages[number] ~= nil and number == shown or pages[number] == nil and nil;
end

-- The next page of the sound with something on it: those of layers 5-8 are left out while the pad has none of these.
local function soundPageAfter(number, direction)
    repeat
        number = number + direction;
    until pages[number] == nil or not sound.isEmpty(pages[number]);
    return number;
end

-- The page buttons: the other 8 settings, then the plugin's next page. Returns what comes: half, page, or nil.
local function pageAfter(direction)
    if kind == "sound" then
        local now = wanted or shown or 0;
        if step ~= nil or sound.inserts.isWorking() or panel.page() == "matrix" and direction > 0 then
            return nil;
        elseif panel.page() ~= "matrix" and isHalfUsed(1 - bank) and (direction > 0) == (bank == 0) and wanted == nil then
            return 1 - bank;
        end
        while pages[now + direction] ~= nil and direction < 0 and pages[now][1] == "MOD MATRIX" and pages[now + direction][1] == "MOD MATRIX" do
            now = now + direction;
        end
        local after = soundPageAfter(now, direction);
        if pages[after] ~= nil then
            return direction < 0 and 1 or 0, after;
        end
        return nil;
    end
    if not there then
        return nil;
    elseif direction < 0 and bank == 1 or direction > 0 and bank == 0 and isUsed(1, 0) then
        return 1 - bank;
    end
    local number = (wanted or shown or 0) + direction;
    if pages[number] ~= nil then
        return direction < 0 and 1 or 0, number;
    end
end

function panel.hasPage(direction)
    return pageAfter(direction) ~= nil;
end

function panel.pageStepped(direction)
    local half, number = pageAfter(direction);
    sound.closePad();
    if number ~= nil then
        wanted, bank, tries = number, half, 0;
    elseif half ~= nil then
        showHalf(half);
        marked = 0;
    end
end

-------------------------------- Encoder --------------------------------

-- Turned: to another setting of the page.
function panel.turn(count)
    if panel.page() == "matrix" then
        sound.matrixTurn(count);
        return;
    elseif there and sound.hasFields(pages[shown]) then
        sound.padTurn(pages[shown], count);
        return;
    elseif not there or settling > 0 then
        return;
    end
    local place, direction = bank * tracksPerGroup + marked, count < 0 and -1 or 1;
    for _ = 1, math.abs(count) do
        local next = place + direction;
        while next >= 0 and next < 16 and not isUsed(next // tracksPerGroup, next % tracksPerGroup) do
            next = next + direction;
        end
        place = next >= 0 and next < 16 and next or place;
    end
    marked = place % tracksPerGroup;
    if place // tracksPerGroup ~= bank then
        showHalf(place // tracksPerGroup);
    end
end

-- A setting with words for values, such as On or Shelf. No script can read which ones there are.
local function isChoice(value)
    return value ~= "" and string.find(value, "%d") == nil;
end

-- Pushed: the next of its values, and after the last one the first. The MPC does not tell them, so its knob is turned
-- until the text changes.
function panel.push()
    if panel.page() == "matrix" then
        sound.matrixPush();
        return;
    elseif sound.hasFields(pages[wanted or shown]) then
        if there then
            sound.padPush(pages[shown]);
        elseif sound.saving then
            sound.keepPush(pages[wanted or shown]);
        end
        return;
    elseif panel.ownKnobs() ~= nil then
        sound.playPush(marked);
        return;
    elseif not there or turned ~= nil then
        return;
    end
    local name, value, qlink = kompleteKontrolS61.GetKnob(marked);
    if name == "" or kind == "sound" and isChoice(select(2, panel.knob(marked))) and sound.turnKept(marked, name, 0, true) then
        return;
    elseif not isChoice(value) then
        show(panel.nameOf(name), "turn knob " .. marked + 1);
        return;
    end
    local from = qlink.GetPosition();
    turned = { knob = marked, name = name, value = value, from = from, at = from, ticks = 0 };
end

local function keepTurning()
    local name, value, qlink = kompleteKontrolS61.GetKnob(turned.knob);
    turned.ticks = turned.ticks + 1;
    if name ~= turned.name or value ~= turned.value or turned.ticks > answerTicks then
        turned = nil;
        kompleteKontrolS61.ForgetQLinks();
        return;
    elseif turned.ticks % textTicks ~= 1 then
        return;                                          -- the text follows the knob later
    end
    local switch = string.lower(string.match(value, "^%s*(.-)%s*$"));
    if switch == "on" or switch == "off" then
        turned.at = switch == "on" and 0 or 127;
    elseif turned.at >= 127 then
        turned.at = 0;
    else
        turned.at = math.min(127, turned.at + pushStep);
    end
    if qlink.GetPosition() ~= turned.at then
        qlink.SetPosition(turned.at);
    end
end

-- Tilted up or down: the pad or keygroup before or after, or some lines on in a list.
function panel.tilt(count)
    if kind ~= "sound" or step ~= nil or sound.pad == nil then
        return;
    elseif panel.page() == "matrix" and sound.matrixTilt(count) or sound.padTilt(count) then
        return;
    elseif not panel.isThere() or tapped ~= nil then
        return;
    elseif sound.kind ~= "Drum" then
        if sound.pad == 0 and count < 0 or sound.isChanging() then
            return;                                      -- there is All, which no script can tell from the first one
        end
        tap(keygroupX, keygroupY, nil);
        turnAfter = { count = count, wait = drawTicks };
        return;
    elseif (slow.recording or 0) > 0 or (slow.overdubbing or 0) > 0 then
        show("Pad", "not while recording");              -- selecting one plays it
        return;
    end
    local next = sound.pad + count;
    while next >= 0 and next < padCount and sound.parts[next] == nil do
        next = next + count;
    end
    if next >= 0 and next < padCount then
        mpc.controlSurface.pads.PressVirtual(next + 1, quietly);
        mpc.controlSurface.pads.ReleaseVirtual(next + 1);
    end
end

-- Pushed to a side: left = back, right = the next effect of the track, or the next track with a plugin.
function panel.step(count)
    if panel.page() == "matrix" and sound.matrixStep(count) then
        return;
    elseif sound.hasFields(pages[wanted or shown]) and there and sound.padStep(count, pages[shown]) then
        return;
    elseif count < 0 then
        panel.leave(true);
    elseif step ~= nil then
        return;
    elseif kind ~= "effect" then
        local tracks = mpc.tracks.normalTracks;
        local total = tracks.Count.value;
        for more = 1, total - 1 do
            local index = (track + more) % total;
            if panel.kindOf(tracks[index].Type.value) ~= nil then
                kompleteKontrolS61.SelectTrack(index);
                return;
            end
        end
        show("Track", "no other sound");
    elseif slot ~= nil then
        for more = 1, instrumentPlace - 1 do
            local which = (slot + more) % instrumentPlace;
            if (sound.inserts.window ~= nil and sound.inserts or effects).mark(which) then
                open("effect", which);
                return;
            end
        end
        show("Effect", "no other one");
    end
end

local function padJob()
    return kind == "sound" and (sound.kind == "Drum" and "Pad" or "Keygroup") or "";
end

-- What turn, push, left or right, and up or down do, for the hint bar.
function panel.jobs()
    if panel.page() == "matrix" then
        local turned, pushed, upright, sideways = sound.matrixJobs();
        return turned, pushed, sideways, upright ~= "" and upright or padJob();
    elseif not there then
        return "", "", "Back";
    elseif sound.hasFields(pages[shown]) then
        return sound.padJobs(pages[shown]);
    end
    local _, value = panel.knob(marked);
    return "Setting", panel.ownKnobs() ~= nil and "Next value" or isChoice(value) and "Next value" or "", (kind ~= "effect" or slot ~= nil) and "Back / next" or "Back", padJob();
end

---------------------------------- Timer ---------------------------------

-- The S61's meters need the Track Mixer's Volume tab.
local function showVolumeTab()
    if not volumeTab and mpc.engineMode.CurrentMode.value == "Track Mixer" and mpc.engineMode.CurrentPopup.value == "No Popup" then
        volumeTab = true;
        mpc.controlSurface.fKey1.Press();
        return true;
    end
    return false;
end

local function close()
    local popup = mpc.engineMode.CurrentPopup.value;
    closing = closing - 1;
    if popup == effectWindow or popup == "Insert Effects List" then
        if closing % drawTicks == 0 then
            mpc.ui.popups.CloseCurrentPopup();
        end
    elseif showVolumeTab() then
        closing = screenTicks;
        keyTicks = drawTicks;
    elseif keyTicks > 0 then
        keyTicks = keyTicks - 1;                         -- F1 reaches the next screen if that comes too soon
    else
        closing = nil;
        if sound.inserts.window ~= nil and mpc.engineMode.CurrentMode.value == "Track Edit" then
            open("sound");                               -- the pad again
            return;
        elseif screenBefore ~= nil then
            clips.back(screenBefore);
        end
        screenBefore, sound.inserts.window = nil, nil;
    end
    if closing == 0 then
        closing = nil;
        show("Settings", "still open on the MPC");
    end
end

-- The sound of a track while its pages are open. Returns false if the MPC does not show it any more.
local function tickSound(mode, current)
    if sound.inserts.work(mode, current) then
        return true;
    end
    if mode ~= "Track Edit" or current.Index.value ~= track or mpc.engineMode.CurrentPopup.value ~= "No Popup" then
        if mode == "Track Edit" and current.Index.value == track and mpc.engineMode.CurrentPopup.value == "Progress" then
            settling, there = math.max(settling, settleTicks), false;            -- saved on the MPC: its page comes back
            sound.saving = true;
            return true;
        end
        sound.saving = false;
        if not covered then
            sound.leavePad();
        end
        if mode == "Track Edit" and (panel.ownKnobs() == "sample" or panel.ownKnobs() == "inserts") then
            sound.old = true;                            -- the loop or an effect can have been changed there
        end
        there, covered = false, true;
        sound.releaseHand();
        return false;
    end
    covered = false;
    kompleteKontrolS61.ShowSettings(bank);
    if sound.old and next(pressing) == nil and not sound.isChanging() and not effects.isRecording() then
        sound.savePad();
        goTo("save");                                    -- Undo can have changed what only the file tells
        sound.saving = true;
        return true;
    end
    local pad = current.currentInstrument.Index.value;
    if pad ~= sound.pad then                             -- played, or chosen on the MPC
        sound.releaseHand();
        sound.leavePad();
        sound.pad, settling, turned = pad, settleTicks, nil;
        kompleteKontrolS61.ForgetQLinks();
    end
    if settling > 0 then
        settling, there = settling - 1, false;
        return true;
    elseif sound.isTurning() then
        sound.turnWheel();
        there = panel.isThere();
        return true;
    end
    if panel.page() == "matrix" and wanted == nil and pages[shown][3] ~= sound.matrixPlace() then
        wanted, tries = shown - pages[shown][3] + sound.matrixPlace(), 0;
    end
    if wanted ~= nil then
        sound.leavePad();
        openSoundPage();
    elseif shown ~= nil and sound.nameless < 4 and (sound.isBlank(pages[shown]) or
            not sound.signed(pages[shown]) and (sound.saving or sound.isNameless() or signedPage() == nil)) then
        sound.nameless, settling, there = sound.nameless + 1, lookTicks, false;
        return true;                                     -- around a save the names of the Q-Links go and come one by one
    elseif shown == nil or not sound.signed(pages[shown]) then
        sound.leavePad();
        shown, keyAt = signedPage(), nil;                -- a finger on the MPC has opened another one
        if shown ~= nil then
            wanted, tries = shown, 0;
        else
            settling = lookTicks;
        end
    elseif not sound.isBlank(pages[shown]) then
        sound.nameless = 0;
    end
    there = kind == "sound" and panel.isThere();
    sound.saving = false;
    if panel.page() == "matrix" then
        sound.matrixTick(there);
    elseif there and turned ~= nil then
        keepTurning();
    elseif there then
        sound.padTick(pages[shown]);
    end
    return true;
end

-- After the tap on the Keygroup field the wheel has to turn. A busy MPC can take the tap after it. Then the wheel has moved
-- nothing or the field from before, so that is taken back, and it turns once more. Returns whether the wheel was turned.
local function turnKeygroup()
    local job, history, at = turnAfter, mpc.commandManager, mpc.tracks.currentTrack.currentInstrument.Index.value;
    job.wait = job.wait - 1;
    if job.wait > 0 then
        return false;
    end
    turnAfter = nil;
    if not panel.isThere() or sound.isChanging() then
        return false;
    elseif job.at == nil then
        job.at, job.steps, job.wait = at, history.NumCommands(), 2 * drawTicks;
        turnAfter = not sound.everyone and job or nil;   -- from All to the first one the number stays
    elseif at ~= job.at then
        return false;
    elseif history.NumCommands() == job.steps + 1 and not history.CanRedo() then
        history.Undo();
    end
    mpc.controlSurface.dataDial.Twist(job.count);
    return true;
end

function panel.tick()
    if display.isSwitching() then
        return;                                          -- the MPC's window of the Q-Link modes covers the page
    end
    if effects.isBusy() then
        return;                                          -- the MPC runs our timer while it saves
    elseif swipe ~= nil then
        swipe.left = swipe.left - 1;
        tapped.x = tapped.x + (swipe.left >= swipeRest and swipe.step or 0);
        display.finger.drag(tapped.x, tapped.y);
        if swipe.left == 0 then
            release();
            goTo("drawn", answerTicks + swipeTicks);
        end
        return;
    elseif tapped ~= nil then
        tapped.ticks = tapped.ticks - 1;
        if tapped.ticks <= 0 then
            release();
        end
        return;
    elseif turnAfter ~= nil and turnKeygroup() then
        return;
    elseif closing ~= nil then
        close();
        return;
    end
    local mode, current = mpc.engineMode.CurrentMode.value, mpc.tracks.currentTrack;
    if plugInTicks ~= nil then
        plugInTicks = plugInTicks - 1;
        if mode == "Track Edit" and next(pressing) == nil and panel.kindOf(current.Type.value) ~= nil then
            plugInTicks = nil;
            open(panel.kindOf(current.Type.value));
        elseif plugInTicks == 0 then
            plugInTicks = nil;
        end
    end
    if kind == nil and mpc.engineMode.CurrentPopup.value == effectWindow and effects.connected then
        forget();                                        -- opened on the MPC: which effect it is, no script can tell
        kind, track = "effect", current.Index.value;
    end
    if reading ~= nil then
        local which, isUsed = effects.marked();
        reading.ticks = reading.ticks - 1;
        if kind ~= nil or which ~= reading.slot or current.Index.value ~= reading.track or reading.ticks <= 0 or
            isUsed ~= nil and encoder.home() ~= "effects" then
            reading = nil;
        elseif isUsed ~= nil then
            panel.pressed();
        end
    end
    if kind == nil then
        showVolumeTab();
        return;
    elseif step ~= nil then
        advance();
        return;
    end
    if kind == "sound" and tickSound(mode, current) then
        return;
    end
    there = panel.isThere();
    if there and kind ~= "sound" and settling == 0 and qlinksBefore ~= nil then
        checkMode();
        if display.isSwitching() then
            return;
        end
    end
    if there and mirror.wanted then
        kompleteKontrolS61.ShowSettings(mirror.half() - 1);
        return;
    elseif there then
        kompleteKontrolS61.ShowSettings(bank);
        if wanted ~= nil and wanted ~= shown and settling == 0 then
            openPage(wanted);
        elseif #pages > 0 and texts[slots.page] == "settings" then
            followPage();
        end
        if wanted == shown then
            wanted = nil;
            kompleteKontrolS61.ShowSettings(bank);
        end
        if turned ~= nil then
            keepTurning();
        end
        return;
    end
    kompleteKontrolS61.ShowSettings(nil);
    if kind == "effect" then
        local moved = current.Index.value ~= track;
        panel.leave(mpc.engineMode.CurrentPopup.value == "No Popup" and mode == (sound.inserts.window and "Track Edit" or "Track Mixer") or moved);
        show("Settings", moved and "closed: another track" or "closed on the MPC");
    elseif mode ~= "Track Edit" then
        forget();
    elseif current.Index.value ~= track then
        if panel.kindOf(current.Type.value) ~= nil then
            open(panel.kindOf(current.Type.value));
        else
            forget();
        end
    end                                                  -- else a window covers it for a while
end

local function updateSound()
    local page = pages[wanted or shown or 0];
    local first, last = 0, 0;
    for number, other in ipairs(pages) do
        if page ~= nil and other.tab == page.tab then
            first, last = first == 0 and number or first, number;
        end
    end
    kompleteKontrolS61.knobOrder = sound.orderOf(page);
    setText(slots.title, page ~= nil and page[1] or sound.kind == nil and "SOUND" or "ONLY ON THE MPC");
    setText(slots.popup, step ~= nil and #pages == 0 and "Opening" or sound.text(pages[wanted or shown or 0]) .. (sound.saving and "  Reading..." or ""));
    for i = 0, 7 do
        local tab = sound.kind ~= nil and sound.tabs[sound.kind][i + 1];
        setText(slots.button + i, tab and tab[1] or "");
    end
    setText(slots.tab, page ~= nil and page.tab - 1 or "");
    setText(slots.pad, there and marked or "");
    if panel.page() == "matrix" then
        for i = 0, 7 do
            local caption, lit = sound.matrixTab(i);
            if caption ~= nil then
                setText(slots.button + i, caption);
                if lit then
                    setText(slots.tab, i);
                end
            end
        end
        sound.updateMatrix();
        return;
    elseif panel.page() == "sound" then
        for i = 0, 7 do
            local caption, lit = sound.padTab(i);
            if caption ~= nil then
                setText(slots.button + i, caption);
                setText(slots.tab, lit and i or i > 0 and texts[slots.tab] or "");
            end
        end
        setText(slots.pad, there and not sound.hasFields(page) and marked or "");
        sound.updatePad(page, pages, there or step ~= nil and page ~= nil and wanted == nil and sound.signed(page));
        return;
    end
    setText(slots.hint, "");
    setText(slots.strip, last > first and sound.titleOf(page, pages) or "");
    setText(slots.shape, there and sound.shape(pages[shown], (panel.knob(marked))) or "");
end

function panel.update()
    if kind == "sound" then
        updateSound();
        return;
    end
    kompleteKontrolS61.knobOrder = nil;
    setText(slots.shape, "");
    setText(slots.title, kind == "instrument" and "INSTRUMENT" or slot ~= nil and (sound.inserts.window ~= nil and sound.inserts.window .. " " or "") .. "EFFECT " .. slot + 1 or "EFFECT");
    setText(slots.popup, name ~= "" and name or step ~= nil and "Opening" or "Open on the MPC");
    if kind == "effect" and slot == nil then
        setText(slots.number, "");                       -- it can be an effect of a return, too
        setText(slots.name, "");
    end
    for i = 0, tabCount - 1 do
        local page = pages[firstTab() + i + 1];
        setText(slots.button + i, page ~= nil and string.upper(page[1]) or #pages == 0 and step == nil and i < mpcKeys and
            "F" .. i + 1 or "");
    end
    setText(slots.button + tabCount, "CLOSE");
    setText(slots.pad, there and settling == 0 and marked or "");
    setText(slots.tab, shown ~= nil and shown - 1 - firstTab() or "");
    setText(slots.hint, #pages == 0 and step == nil and "F1-F6 work the MPC's" or "");
    -- F1-F7 have room for seven of them: the current one, the next, and where that is.
    local place = "";
    if #pages > tabCount and shown ~= nil then
        local after = pages[shown + 1];
        place = string.format("1|%.16s%s|%d of %d", string.upper(pages[shown][1]), after ~= nil and string.format("|%.16s", string.upper(after[1])) or "", shown, #pages);
    end
    setText(slots.strip, place);
end

end)();

------------------------------------------ MIXER ----------------------------------------------

-- With the Mixer page there, Shift + Mixer goes to the outputs and returns, and back to the tracks. Plug-in goes to
-- the Effects page of the track marked, and Mixer comes back from it.

-- Whether the Mixer page is there with nothing over it.
function mixer.isOpen()
    return encoder.home() == "mixer";
end

-- Whether the Effects page is there instead, after Plug-in.
function mixer.inEffects()
    return kompleteKontrolS61 ~= nil and kompleteKontrolS61.pageBefore ~= nil;
end

-- What Shift + Mixer does, for the legend.
function mixer.wayText()
    return kompleteKontrolS61.MastersShown() and "Back to the tracks" or "Outputs, returns";
end

-- Plug-in was pressed. Returns whether that is dealt with: if not, it is the MPC's button.
function mixer.pressPlugIn()
    if held[shiftNote] or not mixer.isOpen() then
        return false;
    elseif not effects.possible() then
        show(mpc.tracks.currentTrack.Name.value, "no effects");
    else
        effects.frameFirst();
        kompleteKontrolS61.ShowEffects();
    end
    return true;
end

-- Mixer was pressed. The same.
function mixer.press()
    if not held[shiftNote] or not mixer.isOpen() then
        return false;
    end
    kompleteKontrolS61.SwapMasters();
    return true;
end

----------------------------------------- BUTTONS ---------------------------------------------

-- Ask the MPC for a screen or window. It can refuse without a word: checkAsked tells.
local askedTicks = 10;
local function askFor(mode)
    asked = { mode = mode, popup = effects.mpcPopup(), ticks = askedTicks };
    clips.placing = nil;
    mpc.engineMode.RequestModeChange(mode);
end

local function checkAsked()
    if asked == nil then
        return;
    end
    local popup = effects.mpcPopup();
    if mpc.engineMode.CurrentMode.value == asked.mode or popup == asked.mode or popup ~= asked.popup then
        asked = nil;                                     -- it is there, or the MPC tells something itself
        return;
    end
    asked.ticks = asked.ticks - 1;
    if asked.ticks <= 0 then
        show(setup.nameOf(asked.mode), "not available");
        modeOpened, clips.placing = nil, nil;
        asked = nil;
    end
end

local function toggleMode(mode)
    local current = mpc.engineMode.CurrentMode.value;
    if current == mode and mirror.screen.returns(mode) then
        return;
    end
    if current == mode then
        if modeBefore == "Clip Matrix" then
            clips.show();
        else
            askFor(modeBefore or "Main Mode");
        end
        return;
    end
    -- From one screen of a mode button to another, still go back to the screen before both.
    if clips.shown or clips.placed then
        modeBefore = clips.shown and "Clip Matrix" or clips.before;
    elseif current ~= modeOpened then
        modeBefore = current;
    end
    modeOpened = mode;
    askFor(mode);
end
mirror.screen.close = toggleMode;

------------------------------------------- CLIPS ---------------------------------------------

-- The clip page. It is the S61's own: the MPC can show another screen meanwhile. Without a word (an option),
-- that is its Track Mixer, because the helper reads the level meters there, on the clip page and on the Track
-- page. The page buttons go from here to the knob pages, and Scene comes back.
-- In a function of its own, because Lua allows 200 local names in each.
(function()

local meters = 1;                                        -- the choice of the option clipScreen
local apertureShown = false;

function clips.reset()
    clips.shown = false;                                 -- the S61 shows the clip page
    clips.placing = nil;                                 -- the screen that the S61 just asked the MPC for, for itself
    clips.placed = false;                                -- the MPC shows the Track Mixer for the S61, not for the user
    clips.before = nil;                                  -- the user's screen, before that
    clips.wanted = nil;                                  -- the slot that F1-F8 asked the MPC to select
    clips.undoTicks = 0;                                 -- the Undo button was just pressed
end

-- Without the MPC's "Use Clip Workflow" (Preferences) nothing can be recorded into a slot, and none selected.
local function recordsIntoSlots()
    return mpc.features.UseClipWorkflow.value ~= false;
end

-- Ask the MPC for a screen without going along with it.
local function place(mode)
    askFor(mode);
    clips.placing = mode;
end

-- The S61 went to another of its pages: bring the MPC to the screen that this one needs. The Q-Links
-- follow the MPC's screen, so for them it goes back to the user's.
function clips.follow()
    local mode, page = mpc.engineMode.CurrentMode.value, clips.shown and "clips" or knobPages[(kompleteKontrolS61.GetPage())];
    local ours = clips.placed or clips.placing ~= nil;
    local wanted = nil;
    if page == "clips" then
        wanted = options.clipScreen == meters and "Track Mixer" or "Clip Matrix";
    elseif page == "track" and mode == "Clip Matrix" and options.clipScreen == meters then
        wanted = "Track Mixer";
    elseif page == "qlinks" and ours then
        wanted = clips.before ~= "Step Sequencer" and clips.before or "Main Mode";
    end
    if wanted ~= nil and (wanted ~= mode or clips.placing ~= nil) then
        if not ours then
            clips.before = mode;
        end
        place(wanted);
    end
end

-- The MPC shows another screen.
function clips.followMode(mode)
    if clips.undoTicks > 0 and lastMode ~= nil and
        (clips.shown or mode == "Track Mixer" and knobPages[(kompleteKontrolS61.GetPage())] ~= "mixer") then
        -- Undo also brings back the screen where the undone thing was done. The S61 keeps its page.
        clips.placed, clips.placing = mode == "Track Mixer", nil;
        clips.before = clips.before or lastMode;
        clips.follow();
        return;
    end
    local ours = mode == clips.placing or lastMode == nil and clips.placed;
    clips.placing = nil;
    clips.placed = ours and mode == "Track Mixer";
    if not ours then
        clips.shown, clips.before = mode == "Clip Matrix", nil;
    end
    kompleteKontrolS61.ShowMixer(mode == "Track Mixer" and options.mixerPage == setup.mixerFollows and not ours and not panel.isOpen());
end

function clips.followPage(mode)
    kompleteKontrolS61.SetView(clips.shown and "clips" or mode == "Step Sequencer" and "steps" or nil);
    local aperture = kompleteKontrolS61Controls.clipMatrixAperture;
    if clips.shown ~= apertureShown then
        apertureShown = clips.shown;
        if clips.shown then
            aperture.MoveTo(firstTrack(), rowsBefore);
            aperture.Show();
        else
            aperture.Hide();
        end
    elseif clips.shown and aperture.OriginX.value ~= firstTrack() then
        aperture.MoveToColumn(firstTrack());
    end
end

-- What a slot shows, by the MPC's number for its state: see S_CLIP in helper/screens.h.
local letters = { "e", "r", "q", "p", "p", "w", "x", "x", "w", "o", "o" };

-- The row after the last one is empty too: F1-F8 add it.
local function letterOf(clip, column, row)
    local letter = letters[clip.State.value];
    if letter == nil and rowsBefore + row > 0 and rowsBefore + row == mpc.clipMatrix.GetRows() then
        letter = "e";
    end
    if letter == "e" and not recordsIntoSlots() or kompleteKontrolS61.GetStrip(column) == nil then
        return nil;
    end
    return letter;
end

function clips.cell(column, row)
    local clip = clipAt(column, row);
    local letter = letterOf(clip, column, row);
    if letter == nil then
        return "";
    end
    return (clip.Selected.value and string.upper(letter) or letter) .. hexColor(clip.Colour.value) .. (letter ~= "e" and clip.Name.value or "");
end

-- F1-F8: the clip in the outlined row. White = an empty slot, bright where the next take goes; red = it records,
-- blinking while it waits for the bar.
function clips.light(column)
    local clip = clipAt(column, clipRow);
    local letter = letterOf(clip, column, clipRow);
    if letter == nil then
        return off;
    elseif letter == "e" then
        return colorLight(white, clip.Selected.value);
    elseif letter == "q" then
        return colorLight(yellow, true);
    elseif letter == "w" or letter == "x" or letter == "o" then
        return colorLight(red, letter ~= "w" or blinkTick < blinkTicks // 2);
    end
    return colorLight(buttonColor(clip.Colour.value), letter == "p");
end

-- How many rows the encoder can go through.
function clips.rows()
    return kompleteKontrolS61Controls.clipMatrixAperture.GetGlobalRows() + (recordsIntoSlots() and 1 or 0);
end

-- Rec records into what is selected on the MPC: a track's arrangement, row 0, or one of its slots. With starts, a
-- Rec that waits already begins at once.
local function aim(column, row, starts)
    if row > 0 and row == mpc.clipMatrix.GetRows() then
        -- The MPC's own functions for new rows do nothing. A copy adds the rows that it needs, and the copy of
        -- a slot that is not there is an empty one.
        mpc.clipMatrix.CopyClip(column, row + 1, column, row);
    end
    kompleteKontrolS61.SelectTrack(column);
    clips.wanted = { column = column, row = row, ticks = askedTicks, starts = starts };
end

-- For the current track. As a clip: the outlined row, or the first empty one if that is the arrangement.
function clips.recordTo(clip)
    local track, column = currentNormalTrack();
    if effects.isRecording() then
        show("Record to", "not while recording");
    elseif clip and not recordsIntoSlots() then
        show("Record to", "needs the MPC's Clip Workflow");
    elseif track ~= nil then
        local matrix, row = mpc.clipMatrix, clip and rowsBefore + clipRow or 0;
        if clip and row == 0 then
            row = 1;
            while row < matrix.GetRows() and matrix.HasClip(column, row) do
                row = row + 1;
            end
        end
        aim(column, row, false);
    end
end

-- Where Rec and Play record: "Bass, row 2".
local function placeName(column, row)
    local track = column >= 0 and column < mpc.tracks.normalTracks.Count.value and mpc.tracks.normalTracks[column] or nil;
    return track ~= nil and track.Name.value .. (row > 0 and ", row " .. row or ", arrangement") or "";
end

function clips.targetText()
    return placeName(mpc.clipMatrix.GetSelectedClipColumn(), mpc.clipMatrix.GetSelectedClipRow());
end

-- Whether Rec goes into a clip. Song mode records into the arrangement of each sequence.
function clips.takesTake()
    return recordsIntoSlots() and mpc.clipMatrix.GetSelectedClipRow() > 0 and mpc.engineMode.CurrentMode.value ~= "Song";
end

-- For a message, where a long name of the track must not hide the place: "row 2, Bass".
function clips.shortTarget()
    local column, row = mpc.clipMatrix.GetSelectedClipColumn(), mpc.clipMatrix.GetSelectedClipRow();
    return (row > 0 and "row " .. row or "arrangement") .. ", " .. placeName(column, row):gsub(", [^,]*$", "");
end

-- The Rec button was pressed: tell where the take goes, if there is a choice.
function clips.tellTarget()
    if recordsIntoSlots() and mpc.sequencer.RecordState.value == 0 and mpc.sequencer.OverdubState.value == 0 then
        show("Rec", clips.shortTarget());
    end
end

-- F1-F8. A clip starts or stops, or stops recording. An empty slot stops the track's clip, as on the MPC, and
-- becomes the place where the next take goes. If Rec waits already, the take starts at once. In the row of the
-- arrangement, the track plays that, and the next take goes there.
function clips.press(position)
    local clip, row = clipAt(position, clipRow), rowsBefore + clipRow;
    local _, index = kompleteKontrolS61.GetStrip(position);
    local letter = letterOf(clip, position, clipRow);
    local empty = letter == "e";
    -- While stopped, a track that plays the arrangement anyway has nothing to start.
    local onlyAims = row == 0 and letter == "p" and recordsIntoSlots() and not mpc.sequencer.Playing.value;
    if not empty and not onlyAims or empty and clip.State.value > 0 and mpc.sequencer.Playing.value then
        kompleteKontrolS61Controls.clipMatrixAperture.TriggerClip(position, clipRow);
    end
    if empty or row == 0 and index ~= nil and recordsIntoSlots() and not effects.isRecording() then
        aim(index, row, empty);
    end
end

-- The MPC needs a moment for a new row and for the track: ask until the slot is selected.
function clips.tick()
    clips.undoTicks = math.max(0, clips.undoTicks - 1);
    local wanted = clips.wanted;
    if wanted == nil then
        return;
    end
    local matrix = mpc.clipMatrix;
    if matrix.GetSelectedClipColumn() == wanted.column and matrix.GetSelectedClipRow() == wanted.row then
        clips.wanted = nil;
        local recordState = mpc.sequencer.RecordState.value;
        if wanted.starts and recordState == 1 and not mpc.sequencer.Playing.value then
            mpc.controlSurface.play.Press();
        elseif recordState == 0 or not wanted.starts then
            show("Rec goes to", clips.shortTarget());
        end
        return;
    end
    wanted.ticks = wanted.ticks - 1;
    if wanted.ticks <= 0 then
        clips.wanted = nil;
        show(wanted.row > 0 and "Row " .. wanted.row or "Arrangement", "not selected");
    else
        matrix.SelectClip(wanted.column, wanted.row);
    end
end

-- The user's screen now, for something that opens another one for a while, and back to it.
local keptBefore;
function clips.home()
    keptBefore = clips.before;
    return clips.shown and "Clip Matrix" or clips.placed and clips.before or mpc.engineMode.CurrentMode.value;
end

function clips.back(screen)
    if screen == "Clip Matrix" then
        clips.show();
        clips.before = keptBefore;
    elseif mpc.engineMode.CurrentMode.value ~= screen then
        mpc.engineMode.RequestModeChange(screen);
    end
end

function clips.show()
    clips.shown = true;
    clips.follow();
end

-- Scene, or another button that opens Clip Launch: show the page, or go back to what was there before.
function clips.pressed()
    if setup.open and clips.shown then
        return;                                          -- it only closes the Setup page
    elseif not clips.shown then
        clips.show();
        return;
    end
    local mode, to = mpc.engineMode.CurrentMode.value, clips.before;
    clips.shown = false;
    if to == "Clip Matrix" or to == nil and mode == "Clip Matrix" then
        to = "Main Mode";
    end
    if to ~= nil then
        askFor(to);
    end
end

-- A page button: from the clip page to the knob page that was there before, or from one of those to the next.
function clips.pageStepped()
    clips.shown = false;
    clips.follow();
end

-- The Mixer button while the MPC shows its Track Mixer already, but the S61 another page. Returns true then.
function clips.toMixer()
    local follows = options.mixerPage == setup.mixerFollows;
    if mpc.engineMode.CurrentMode.value ~= "Track Mixer" or kompleteKontrolS61 == nil or not clips.shown and not clips.placed and
        (not follows or knobPages[(kompleteKontrolS61.GetPage())] == "mixer") then
        return false;
    end
    if clips.shown or clips.placed then
        modeBefore, modeOpened = clips.shown and "Clip Matrix" or clips.before, "Track Mixer";
    end
    clips.shown, clips.placed, clips.before = false, false, nil;
    kompleteKontrolS61.ShowMixer(follows);
    return true;
end

-- Whether a screen is there for the user.
function clips.shows(screen)
    if screen == "Clip Matrix" then
        return clips.shown;
    end
    return mpc.engineMode.CurrentMode.value == screen and not (screen == "Track Mixer" and (clips.shown or clips.placed));
end

end)();

-- Switch Mute or Solo of a track on or off.
local function toggleTrack(track, what, label)
    if track == nil then
        show(label or what, "select a track");
        return;
    elseif what == "Solo" and masterTypes[track.Type.value] then
        show(track.Name.value, "no solo");               -- as on the MPC
        return;
    end
    local on = not track[what].value;
    track[what].value = on;
    show(track.Name.value, (label or what) .. (on and " on" or " off"));
end

-- F1-F8, position 0-7.
local function pressTrack(position, note)
    if kompleteKontrolS61 == nil then
        return;
    end
    local currentView = buttonView();
    local muteOrSolo = held[muteNote] and "Mute" or held[soloNote] and "Solo" or nil;
    if muteOrSolo ~= nil then
        usedHeld[held[muteNote] and muteNote or soloNote] = true;
    end
    if currentView == "settings" then
        panel.pressKey(position);
        return;
    elseif currentView == "popup" then
        if popupPresses[position + 1] ~= nil then
            popupPresses[position + 1]();
        end
        return;
    elseif currentView == "setup" then
        setup.showTab(position + 1);
        return;
    elseif currentView == "fxlist" then
        effects.showGroup(position);
        return;
    elseif currentView == "tools" and tools.pressKey(position) then
        return;
    elseif isList[currentView] then
        instruments.showTab(position);
        return;
    elseif currentView == "plugin" and muteOrSolo == nil and not held[shiftNote] then
        mirror.pressKey(position + 1);
        return;
    elseif currentView == "screen" and muteOrSolo == nil then
        mirror.screen.press(position, note);
        return;
    elseif currentView == "notes" and muteOrSolo == nil and not held[shiftNote] then
        notes.pressed(position);
        return;
    elseif currentView ~= nil and currentView == sequences.open and muteOrSolo == nil and not held[shiftNote] then
        sequences.pressed(position);
        return;
    elseif currentView == "steps" and muteOrSolo == nil then
        mpc.controlSurface.stepSequencer.Tap(kompleteKontrolS61.GetStepPage() * 8 + position + 1);
        return;
    end

    local track, index, isMaster = kompleteKontrolS61.GetStrip(position);
    if track == nil then
        index = firstTrack() + position;
        if kompleteKontrolS61.MastersShown() then
            show("Mixer", "nothing here");
        elseif addsTrack(position, currentView) then
            addingTrack = true;
            addTrackWait = 6;
        else
            show("Track " .. (index + 1), "no track");
        end
        return;
    end
    if muteOrSolo ~= nil then
        toggleTrack(track, muteOrSolo);
    elseif currentView == "clips" then
        if held[shiftNote] then
            -- The MPC's functions that stop a track do nothing while a clip plays.
            mpc.clipMatrix.TriggerArrangeTrack(index);
        else
            clips.press(position);
        end
    elseif held[shiftNote] then
        if arrange.pressTrack(index, track.Name.value) then
            return;
        elseif options.shiftKeys == setup.shiftMonitor then
            setup.stepMonitor(track);
        else
            toggleTrack(track, table.unpack(setup.shiftJobs[options.shiftKeys]));
        end
    else
        kompleteKontrolS61.SelectTrack(index);
        show(isMaster and "Mixer" or "Track " .. (index + 1), track.Name.value);
    end
end

-- Move the outlined clip row. The window moves with it at its edges.
local function stepClipRow(count)
    local aperture = kompleteKontrolS61Controls.clipMatrixAperture;
    local row = math.max(0, math.min(rowsBefore + clipRow + count, clips.rows() - 1));
    local first = math.max(row - clipRows + 1, math.min(rowsBefore, row));
    if first ~= rowsBefore then
        rowsBefore = first;
        aperture.MoveToRow(first);
    end
    clipRow = row - rowsBefore;
end

-- Rows were deleted, or an Undo took new ones back: the outline stays on a row that is there.
function clips.keepRow()
    if rowsBefore + clipRow > math.max(0, clips.rows() - 1) then
        stepClipRow(0);
    end
end

-- The Timing Correct window: what the encoder does in each of its fields.
local divisions = { "4/4", "1/4", "1/8", "1/16", "1/32", "1/64" };                          -- the ones scripts can set
local correct = {};
correct.division = function(count)
    local quantiser = mpc.sequencer.quantiser;
    local now, triplet = string.match(quantiser.GetTimeDivision(), "^(%d+/%d+) ?(T?)$");
    local at = now == "1/2" and (count > 0 and 1 or 2) or 1;
    for i, division in ipairs(divisions) do
        at = division == now and i or at;
    end
    at = math.max(1, math.min(at + count, #divisions));
    quantiser.SetTimeDivision(divisions[at] .. (at > 1 and triplet or ""));
    slow.division = quantiser.GetTimeDivision();
end;
correct.triplet = function(count)
    local quantiser = mpc.sequencer.quantiser;
    local now, triplet = string.match(quantiser.GetTimeDivision(), "^(%d+/%d+) ?(T?)$");
    local on = count == nil and triplet == "" or count ~= nil and count > 0;
    if now == "4/4" or now == "1/2" then
        show(now, "no triplets");
    elseif on ~= (triplet == "T") then
        quantiser.SetTimeDivision(now .. (on and "T" or ""));
        slow.division = quantiser.GetTimeDivision();
    end
end;
correct.enabled = function(count)
    local enabled = mpc.sequencer.quantiser.Enabled;
    local on = count == nil and not enabled.value or count ~= nil and count > 0;
    if on ~= enabled.value then
        enabled.value = on;
    end
end;
correct.swing = function(count)                          -- 0 to 1, which the MPC shows as 50 to 75
    local quantiser = mpc.sequencer.quantiser;
    quantiser.SetSwing(math.max(0, math.min(math.floor(quantiser.GetSwing() * 25 + 0.5) + count, 25)) / 25);
    slow.swing = quantiser.GetSwing();
end;
correct.strength = function(count)
    local quantiser = mpc.sequencer.quantiser;
    quantiser.SetStrength(math.max(0, math.min(math.floor(quantiser.GetStrength() + 0.5) + count, 100)));
    slow.strength = quantiser.GetStrength();
end;
local correctFields = { correct.division, correct.triplet, correct.enabled, correct.swing, correct.strength };

----------------------------------------- SEQUENCES -------------------------------------------

-- The Sequences page and the Song page, on the MPC's screens Next Sequence and Song. The S61 shows one of them
-- while the MPC is on that screen, until a page button or another screen button leaves it.
-- Scripts cannot read which sequence is the current one, nor names, lengths of others, or the steps of a song.
-- The colors of the MPC's pads tell which sequences are used, which one plays and which one is next. The rest the
-- helper reads off the MPC's screen (helper/sequences.c), and a number that it cannot read stays empty here. Names
-- stay pictures: "\1" and two characters in a text stand for one, see name below.
-- The MPC app crashes when it is asked for a sequence or a song that does not exist, so every number is checked.
-- In a function of its own, because Lua allows 200 local names in each.
(function()

sequences.answer = 15;                                   -- of the helper: the file is there
sequences.file = "/tmp/s61fx/sequences.lua";
sequences.screens = { sequences = "Next Sequence", song = "Song" };
local pageOf = { ["Next Sequence"] = "sequences", ["Song"] = "song" };
-- The S61 has a page of its own for these.
local hasPage = { ["Arrange"] = true, ["Clip Matrix"] = true, ["Track Mixer"] = true, ["Step Sequencer"] = true };
local most, songs, perBank = 128, 32, 16;                -- sequences, songs, and the sequences of one of the MPC's pad banks
local songName = most;                                   -- the picture of the song's name comes after those of the sequences
local longest = 999;                                     -- bars
local clicksPerStep = 6;

-- All counted from 0, as the MPC does it for scripts. nil = not known.
local known = {};                                        -- sequence -> { bars, tempo (in hundredths), name: a number that equal names share }
local used = {};                                         -- sequence -> whether there is something in it
local now, queued;                                       -- the current one, and the one that comes next while the MPC plays
local frame;                                             -- where the encoder's frame is while the MPC plays
local first = 0;                                         -- of the 8 sequences on F1-F8
local settled = 0;                                       -- ticks since the current one changed
local begin = 0;                                         -- the playhead's place when it began: that counts on over all of them
local expected;                                          -- the one just picked: the pads follow a few ticks later
local last;                                              -- { bars, tempo, sequence } of the last used one that was current, for a new one
local startsEmpty = false;                               -- an empty sequence just began to play
local sure = false;                                      -- whether "now" is right: other screens of the MPC can change it unseen
local colors = {};                                       -- of the MPC's pads, from 0. nil = not known
local given = {};                                        -- sequence -> the name that the S61 gave it
local seen = { screen = "none", rows = {}, pads = {} };  -- what the helper read last
local looks = 0;                                         -- how often it did
local number = 0;                                        -- another one for each project, so that the helper forgets the old names
local bank;                                              -- the pad bank that the MPC shows
local starts = 1;                                        -- when the next one starts: the choice of the knob
local startTexts = { "At the end", "Next bar", "Sudden" };
local startKeys = { nil, "fKey2", "fKey4" };             -- the MPC's switches for that
local waits = false;                                     -- the Song page is there, but the MPC opens its song only when it stops
local clicks = {};
local job;                                               -- something that takes several ticks: see start
local replay;                                            -- a button to press once the song has stopped

local steps = {};                                        -- of the song, from 1: { sequence, repeats (0 = Hold) }
local count;                                             -- how many. nil = not known yet
local step = 1;                                          -- the one with the encoder's frame, count + 1 = the end
local song;                                              -- its number, from 1
local ownNames = {};                                     -- number of the song -> the name that the S61 gave it
local quiet = 0;                                         -- ticks until the MPC's screen shows what was changed here
local reading;                                           -- the steps are read, group by group: { home, from, ticks }
local still = 0;                                         -- the same after the frame moved
local patience = 70;                                     -- how long the MPC's screen may show something else than this page
local marked;                                            -- the step that the MPC marked last
local added = {};                                        -- what F1-F8 added while the MPC could not show the song

local function mode()
    return mpc.engineMode.CurrentMode.value;
end

local function playing()
    return mpc.sequencer.Playing.value;
end

local function clamp(value, low, high)
    return math.max(low, math.min(value, high));
end

local function isPrimed()                                -- Rec waits for Play, or it records
    return engine.records(1);
end

local function tell(text)                                -- only on the S61: the MPC has no pictures of names
    kompleteKontrolS61Controls.ShowMessage(text);
end

-- A sequence in a text.
local function picture(sequence)
    return "\1" .. string.char(48 + sequence // 64, 48 + sequence % 64);
end
local function name(sequence)
    if used[sequence] ~= false and known[sequence] ~= nil and (known[sequence].name or 0) > 0 then
        return picture(sequence);
    end
    return "Sequence " .. sequence + 1;
end
-- The same with its number, for the title of a list.
local function title(sequence)
    local its = name(sequence);
    return string.find(its, "^\1") and sequence + 1 .. " " .. its or its;
end

-- Whether the MPC shows what the page is about.
local function isThere()
    return sequences.open ~= nil and mode() == sequences.screens[sequences.open];
end
sequences.isThere = isThere;

function sequences.isBusy()
    return job ~= nil or replay ~= nil;
end

local function barsOf(sequence)
    return known[sequence] ~= nil and known[sequence].bars or nil;
end

local function tempoText(sequence)
    local tempo = known[sequence] ~= nil and known[sequence].tempo or nil;
    return tempo ~= nil and (string.format("%.2f", tempo / 100):gsub("0$", "")) or "-";
end

-- One of the MPC's Q-Links on these screens, or nil when they are in another mode.
local places = {};
local function link(title)
    for i = 0, 15 do
        local place = ((places[title] or 0) + i) % 16;
        local qlink = mpc.controlSurface.qlinks[place];
        if qlink ~= nil and qlink.TargetName.value == title then
            places[title] = place;
            return qlink;
        end
    end
    return nil;
end
local function linkNumber(title)
    local qlink = link(title);
    return qlink ~= nil and tonumber(string.match(qlink.ValueString.value, "%d+")) or nil;
end

local function showBank()
    if isThere() and bank ~= first // perBank then
        bank = first // perBank;
        mpc.controlSurface.pads.CurrentBank.value = bank;
    end
end

------------------------------ What the MPC shows ------------------------------

local function forget()
    known, used, given, steps, clicks, added, ownNames = {}, {}, {}, {}, {}, {}, {};
    colors, sure, startsEmpty, sequences.changed = {}, false, false, nil;
    now, queued, frame, expected, last, count, song, reading, job, replay, bank = nil, nil, nil, nil, nil, nil, nil, nil, nil, nil, nil;
    first, step, settled, begin, quiet = 0, 1, 0, 0, 0;
    seen = { screen = "none", rows = {}, pads = {} };
    number = number + 1;
end

function sequences.reset()
    if number == 0 then
        number = math.floor(kompleteKontrolS61Controls.timer.Now()) % 9000;
    end
    forget();
    sequences.open, waits = nil, false;
end

local function setNow(sequence)
    sure = true;
    if sequence == now then
        return;
    end
    now, settled, frame = sequence, 0, nil;
    queued = queued ~= sequence and queued or nil;
    if sequences.open == "sequences" then
        first = sequence // tracksPerGroup * tracksPerGroup;
        showBank();
    end
end

-- Whether the Q-Links are there for the length and the loop. If not, the MPC goes to their Screen mode first.
local function linked(after)
    if link("SEQUENCE LENGTH") ~= nil then
        return true;
    end
    display.toScreenMode(function() return link("SEQUENCE LENGTH") ~= nil; end, after);
    return false;
end

-- An empty one has 2 bars and 128 BPM on the MPC. For a take it gets those of the last one.
local function takeOver()
    if last == nil or not sure then                      -- it would go to another sequence
        return;
    end
    local length = link("SEQUENCE LENGTH");
    if length ~= nil and last.bars ~= nil and (settled < 10 or linkNumber("SEQUENCE LENGTH") ~= last.bars) then
        length.SetValue(clamp(last.bars, 1, longest));
    end
    if settled < 10 or math.abs(mpc.project.BPM.value - last.tempo / 100) > 0.004 then
        mpc.project.BPM.value = clamp(last.tempo / 100, 20, 999);
    end
    used[now] = true;
end

-- The MPC's pads on Next Sequence: dark yellow = empty, yellow = used, green = plays, green that goes up and down =
-- the current one, or while it plays the next one. The pads of a bank are black until the MPC has shown it.
local steady = {};                                       -- sequence -> for how many looks it was all green
local function readBank(which)
    local virtual = mpc.controlSurface.pads.virtual;
    local from, new, drawn = which * perBank, {}, false;
    for i = from, from + perBank - 1 do
        local color = virtual[i].Colour.value & 0xFFFFFF;
        local red = color >> 16;
        if color & 255 > 0 or red > 0 and color ~= 0xFFFF00 and color ~= 0x333300 then
            return false;                                -- the pads of another screen
        end
        new[i], drawn = color, drawn or red > 0;
    end
    for i = from, from + perBank - 1 do
        colors[i] = drawn and new[i] or nil;
        steady[i] = new[i] == 0x00FF00 and (steady[i] or 0) + 1 or 0;
    end
    return true;
end

local turn = 0;                                          -- one of the other banks at a time
local function readPads()
    turn = (turn + 1) % (most // perBank);
    local wanted = { [turn] = true, [clamp(engine.get("bank", 2), 0, most // perBank - 1)] = true };
    if now ~= nil then
        wanted[now // perBank] = true;
    end
    if queued ~= nil then
        wanted[queued // perBank] = true;
    end
    for which in pairs(wanted) do
        if not readBank(which) then
            return;
        end
    end
    local greens = {};
    for i = 0, most - 1 do
        if colors[i] ~= nil and colors[i] >> 16 > 0 then
            used[i] = colors[i] == 0xFFFF00;
        elseif colors[i] ~= nil then
            greens[#greens + 1] = i;
        end
    end
    if #greens == 0 or #greens > 2 then
        return;
    end
    local current, other = greens[1], greens[2];
    if other ~= nil and (now == other or now ~= current and steady[other] > steady[current]) then
        current, other = other, current;
    end
    if expected ~= nil then
        expected.ticks = expected.ticks - 1;
        if expected.now ~= nil and current ~= expected.now or expected.queued ~= nil and other ~= (expected.queued or nil) then
            if expected.ticks > 0 then
                return;
            end
        end
        expected = nil;
    end
    settled = sure and settled or 0;                     -- the MPC's Q-Links and tempo follow a little later
    local changed = now ~= nil and current ~= now and playing();
    setNow(current);
    queued, sure = other, true;
    if changed then
        begin = (slow.pulse or 0) // pulsesPerBar * pulsesPerBar;
        startsEmpty = used[now] == false;
    end
end

-- Whether the current sequence is an empty one: its pad is green all the same, but it has no name.
local cleared = {};                                      -- the one cleared last, and the name that it had
local function lookAtName()
    local its = known[now] ~= nil and known[now].name or -1;
    if now == cleared.sequence and its == cleared.name and settled < 100 then
        its = -1;                                        -- a picture from before that
    end
    if its >= 0 and settled >= 10 then
        used[now] = its > 0;
    end
end

local function know(sequence, bars, tempo)
    local entry = known[sequence] or {};
    known[sequence] = entry;
    entry.bars = bars ~= nil and bars >= 0 and bars or entry.bars;
    entry.tempo = tempo ~= nil and tempo >= 0 and tempo or entry.tempo;
    return entry;
end

-- How long a step of the song is, in bars, and where it begins. nil = not known. The MPC plays a held one until
-- something else is picked.
local function barsOfStep(n)
    local bars = steps[n] ~= nil and barsOf(steps[n].sequence) or nil;
    return bars ~= nil and bars * math.max(1, steps[n].repeats) or nil;
end
local function placeOfStep(n)
    local bars = 0;
    for i = 1, n - 1 do
        local more = barsOfStep(i);
        if more == nil then
            return nil;
        end
        bars = bars + more;
    end
    return bars;
end

-- The rows of the MPC's song. Another step where one was known means that the song was changed on the MPC.
local function readSteps()
    local rows, change, lastRow = seen.rows, false, 0;
    for i = 1, #rows, 5 do
        local n, sequence, repeats = rows[i], rows[i + 1], rows[i + 2];
        if n >= 1 and sequence >= 1 and sequence <= most and repeats >= 0 then
            know(sequence - 1, rows[i + 3]);
            local old = steps[n];
            change = change or old ~= nil and (old.sequence ~= sequence - 1 or old.repeats ~= repeats);
            steps[n] = { sequence = sequence - 1, repeats = repeats };
            lastRow = math.max(lastRow, n);
        end
    end
    local ends = seen.finish > 0 and seen.finish - 1 or nil;
    if ends == nil and count ~= nil and lastRow > count or ends ~= nil and count ~= nil and ends ~= count or change then
        for n = lastRow + 1, #steps + 64 do
            steps[n] = nil;
        end
        count = nil;
    end
    if ends ~= nil then
        for n = ends + 1, ends + 64 do
            steps[n] = nil;
        end
        count = ends;
    end
    song = seen.song > 0 and seen.song or song;
    if seen.current > 0 and seen.current ~= marked and not playing() and reading == nil and still == 0 then
        marked, step = seen.current, seen.current;       -- picked on the MPC, or the page just came
    end
end

local function merge()
    if seen.screen ~= "next" and seen.screen ~= "song" then
        return;
    end
    local pads = seen.pads;
    for i = 1, #pads, 4 do
        local sequence = pads[i] - 1;
        if sequence >= 0 and sequence < most then
            local entry = know(sequence, pads[i + 2], pads[i + 3]);
            entry.name = pads[i + 1];
            if seen.screen == "song" and pads[i + 1] >= 0 then
                used[sequence] = pads[i + 1] > 0 or used[sequence] or false;      -- a new one shows there later
            end
        end
    end
    if seen.screen == "next" then
        for i = 1, #seen.rows, 5 do
            if seen.rows[i] >= 1 and seen.rows[i] <= most then
                -- After Undo, the MPC's list keeps old numbers. What the S61 read when it was there is better.
                local entry, bars, tempo = know(seen.rows[i] - 1), seen.rows[i + 3], seen.rows[i + 4];
                know(seen.rows[i] - 1, bars ~= entry.listBars and bars or nil, tempo ~= entry.listTempo and tempo or nil);
                entry.listBars, entry.listTempo = bars >= 0 and bars or entry.listBars, tempo >= 0 and tempo or entry.listTempo;
            end
        end
        lookAtName();
    elseif quiet == 0 then
        readSteps();
    end
end

-- The helper has read the MPC's screen.
function sequences.answered()
    local ok, new = pcall(dofile, sequences.file);
    if ok and type(new) == "table" and type(new.rows) == "table" and type(new.pads) == "table" then
        seen, looks = new, looks + 1;
        merge();
    end
end

-- Whether the helper has to read the MPC's screen, and which project it is.
function sequences.source()
    return (sequences.open ~= nil or job ~= nil) and "sequences " .. number or nil;
end

-- Where the current sequence is: the pulse in it, its end, the loop's start and end.
local function placeNow()
    local from, to = slow.first or 0, slow.length or 0;
    begin = (slow.pulse or 0) >= begin and begin or 0;
    local pulse = (slow.pulse or 0) - begin;
    if to > from and pulse >= to then
        pulse = from + (pulse - from) % (to - from);
    end
    return pulse, to;
end

---------------------------- Things that take a while ----------------------------

-- parts: functions that are called once a tick, with how often that was, until they return true. The MPC opens and
-- closes its windows meanwhile, and the S61 keeps its page.
local partTicks = 100;
local function start(title, good, parts)
    job = { title = title, good = good, parts = parts, at = 1, ticks = 0 };
end

local function closeWindow()
    if effects.mpcPopup() ~= "No Popup" and mpc.engineMode.CurrentPopup.value ~= "Progress" then
        mpc.ui.popups.CloseCurrentPopup();
    end
end

local function goOn()
    local this = job;
    local part = job.parts[job.at];
    if part ~= nil then
        job.ticks = job.ticks + 1;
        local ok, done = pcall(part, job.ticks);
        if job ~= this then
            return;                                      -- the MPC ran our timer meanwhile, and that ended it
        elseif ok and done then
            job.at, job.ticks = job.at + 1, 0;
        elseif not ok or job.ticks >= partTicks then
            tell(job.title .. ": not done");
            job = nil;
            closeWindow();
            if not ok then
                print("kompleteKontrolS61Controls ERROR: " .. tostring(done));
            end
        end
        return;
    end
    local now = job;
    job = nil;
    if not now.keeps then
        closeWindow();
    end
    if sequences.open ~= nil and not isThere() and not waits then
        askFor(sequences.screens[sequences.open]);       -- the MPC left it on the way
    end
    if now.good ~= nil then
        tell(type(now.good) == "function" and now.good() or now.good);
    end
end

-- Parts for them: open a window, tap a place of it, and wait for it to be gone.
local function opens(window)
    return function(ticks)
        if ticks == 1 then
            mpc.engineMode.RequestModeChange(window);
        end
        return ticks > 3 and mpc.engineMode.CurrentPopup.value == window;
    end;
end
local function tap(x, y)
    display.finger.down(x, y);
    display.finger.up(x, y);
end
local function closes()
    return function(ticks)
        if ticks % 10 == 1 then
            closeWindow();
        end
        return effects.mpcPopup() == "No Popup";
    end;
end
local function pause(ticksToWait)
    return function(ticks) return ticks >= ticksToWait; end;
end

------------------------------ Called by the buttons and knobs --------------------------

-- Whether the page covers what F1-F8, the encoder and the knobs do elsewhere.
local function open(page)
    sequences.open, waits, bank = page, page == "song" and mode() ~= "Song", nil;
    clicks, frame, expected, reading, marked, still, colors = {}, nil, nil, nil, nil, 0, {};
    if page == "sequences" then
        first = (now or 0) // tracksPerGroup * tracksPerGroup;
        begin = 0;
    else
        added, count, steps, step = {}, nil, {}, 1;
    end
    if not waits then
        showBank();
    end
    if seen.screen == (page == "song" and "song" or "next") then
        merge();
    end
end

-- For the pages that need to know which sequence they show. nil = the S61 cannot tell.
function sequences.current()
    return sure and now or nil;
end

-- The MPC went to another screen.
function sequences.followMode(screen)
    local page = pageOf[screen];
    sequences.changed = nil;
    if screen == "Main Mode" or screen == "Song" or screen == "Track View" then
        sure = false;                                    -- there it can go to another sequence
    end
    if page ~= nil then
        if sequences.open ~= page or waits then
            open(page);
        end
        bank = nil;
    elseif sequences.open ~= nil and not waits and clips.undoTicks > 0 and lastMode == sequences.screens[sequences.open] then
        askFor(lastMode);                                -- Undo also brings back the screen where the undone thing was done
    elseif hasPage[screen] and job == nil and not waits then
        sequences.open = nil;
    end
end

-- Show one of the pages, and bring the MPC to its screen.
local function go(page)
    local screen = sequences.screens[page];
    if mode() == screen then
        open(page);
    elseif page == "song" and playing() then
        open(page);
    elseif sequences.open == page and not waits then
        askFor(screen);                                  -- back to it
    else
        toggleMode(screen);
    end
end

local function close()
    local waited = waits;
    sequences.open, waits = nil, false;
    return waited;
end

-- A button that opens a screen of the MPC. Returns whether it was one of these, or whether that is dealt with.
function sequences.button(screen)
    local page = pageOf[screen];
    if page == nil then
        sequences.leave();
        return false;
    elseif setup.open and sequences.open == page then
        return true;                                     -- it only closes the Setup page
    elseif sequences.open ~= page or not isThere() and not waits then
        go(page);
        return true;
    elseif close() then
        return true;                                     -- the MPC shows another screen anyway
    end
    toggleMode(screen);                                  -- back to the screen before it
    return true;
end

-- Another button that opens something of the MPC.
function sequences.leave()
    if sequences.open == "sequences" and isThere() and not playing() and used[now] == false then
        takeOver();                                      -- the new one is for something: a sound, or notes by hand
    end
    close();
end

-- Leaving the song's screen ends the song after the sequence that plays. So a button that would do that asks
-- first. The S61's own mixer does without the MPC's.
local screenTitles = { [11] = "the menu", [28] = "Main", [33] = "the settings", [34] = "the Browser" };
function sequences.asksFirst(note)
    local button, shift = modeButtons[note], held[shiftNote] or false;
    if mode() ~= "Song" or not playing() or button == nil and screenTitles[note] == nil or kompleteKontrolS61 == nil or
        currentPopup() ~= "No Popup" then
        return false;
    elseif note == mixer.note and not shift then
        local shown = knobPages[(kompleteKontrolS61.GetPage())] == "mixer" and sequences.open == nil;
        kompleteKontrolS61.ShowMixer(not shown);
        sequences.open = shown and "song" or nil;
        return true;
    end
    local screen = button ~= nil and setup.screenOf(button, shift) or nil;
    if screen == "Song" and sequences.open ~= "song" then
        return false;                                    -- only the S61 had left it
    elseif tools.open then
        tools.close();
        return true;
    end
    local title = screen == "Song" and "close the song" or "open " .. (screen ~= nil and setup.nameOf(screen) or screenTitles[note]);
    tools.openList({ title = "The song is playing", name = "Song", whilePlaying = true, lines = {
        { "Let the song play", "STAY HERE", "Another screen of the MPC ends the song", "after the sequence that plays.", run = tools.close },
        { "Stop it and " .. title, "STOP", "The song stops at once.", "", run = function()
            tools.close();
            mpc.sequencer.Stop();
            replay = { note = note, shift = shift, ticks = 0 };
        end },
    } });
    return true;
end

-- Rec or Play: an empty sequence takes over the bars and tempo of the last one. In a song, the MPC records into the
-- arrangement of each sequence while that one plays.
function sequences.beforeTake(records)
    if mode() == "Next Sequence" and not playing() and now ~= nil and used[now] == false then
        takeOver();
    elseif records and mode() == "Song" and not isPrimed() and mpc.clipMatrix.GetSelectedClipRow() > 0 then
        clips.recordTo(false);
    end
    if mode() == "Song" and sequences.open == "song" and not playing() then
        sequences.startsSong();
    end
end
function sequences.tellsTake()
    if mode() == "Song" and not isPrimed() then
        tell("Rec: into each sequence as it plays");
    end
    return mode() == "Song";
end

-- Whether the MPC is at work on the current sequence, which has to stay the current one for that.
local function isBusy()
    if job ~= nil then
        tell(job.title .. ": one moment");
    end
    return job ~= nil;
end

-- Pick a sequence while the MPC stands still.
local function pick(sequence)
    if isBusy() then
        return;
    end
    expected = { now = sequence, ticks = 6 };
    mpc.controlSurface.pads.TapVirtual(clamp(sequence, 0, most - 1) + 1);
    setNow(sequence);
    if used[sequence] == false and mpc.clipMatrix.GetSelectedClipRow() > 0 then
        clips.recordTo(false);                           -- a new part goes into the sequence, not into a clip
    end
    if used[sequence] == false and last ~= nil then
        linked();                                        -- it gets the length of the last one
    end
end

-- Queue one while it plays, or take that back: the last tap counts.
local function queue(sequence)
    local pads, key = mpc.controlSurface.pads, startKeys[starts];
    if isBusy() then
        return;
    end
    if sequence == now then
        if queued == nil then
            return;
        end
        key = nil;
    end
    if key ~= nil then
        mpc.controlSurface[key].Press();
    end
    pads.TapVirtual(clamp(sequence, 0, most - 1) + 1);
    if key ~= nil then
        mpc.controlSurface[key].Press();                 -- for this one only
    end
    queued = sequence ~= now and sequence or nil;
    expected = { queued = queued or false, ticks = 6 };
end

local function choose(sequence)
    if not isThere() then
        go("sequences");
    elseif playing() then
        frame = sequence;
        queue(sequence == queued and now or sequence);
    elseif sequence ~= now then
        pick(sequence);
    end
end

function sequences.showOthers(direction)
    first = clamp(first + direction * tracksPerGroup, 0, most - tracksPerGroup);
    showBank();
end

-- The last sequence that the encoder goes to: the first empty one after those that are used.
local function lastPlace()
    local place = now or 0;
    for i = place, most - 1 do
        place = used[i] and math.min(i + 1, most - 1) or place;
    end
    return place;
end

local addStep, turnStep, pushStep, stepJobs, turnSongKnob, updateSong;             -- see SONG below

-- F1-F8.
function sequences.pressed(position)
    if sequences.open == "song" then
        addStep(first + position);
    else
        choose(first + position);
    end
end

function sequences.light(position)
    local sequence = first + position;
    if sequences.open == "song" then
        return used[sequence] and colorLight(white, false) or off;
    elseif sequence == queued then
        return colorLight(yellow, blinkTick < blinkTicks // 2);
    elseif sequence == now and playing() then
        return colorLight(effects.isRecording() and red or green, true);
    end
    return (used[sequence] or sequence == now) and colorLight(white, sequence == now) or off;
end

local function framed()
    return playing() and frame or now;
end

function sequences.turn(places)
    if sequences.open == "song" then
        turnStep(places);
    elseif now == nil or not isThere() then
        return;
    else
        local to = clamp(framed() + places, 0, lastPlace());
        if playing() then
            frame = to;
            if to // tracksPerGroup ~= first // tracksPerGroup then
                first = to // tracksPerGroup * tracksPerGroup;
                showBank();
            end
        elseif to ~= now then
            pick(to);
        end
    end
end

function sequences.push()
    if sequences.open == "song" then
        pushStep();
    elseif not isThere() then
        go("sequences");
    elseif playing() and framed() ~= now then
        queue(framed() == queued and now or framed());
    elseif now ~= nil then
        sequences.openTools();
    end
end

-- Tilted: up and down for the 8 before and after, left and right for the other page.
function sequences.tilt(upOrDown, direction)
    if upOrDown and sequences.open == "song" then
        if isThere() then
            sequences.moveStep(direction * tracksPerGroup);
        end
    elseif upOrDown then
        sequences.showOthers(direction);
    elseif sequences.open == "sequences" and direction > 0 then
        go("song");
    elseif sequences.open == "song" and direction < 0 then
        if waits then
            sequences.open, waits = nil, false;
            go("sequences");
        elseif not playing() then
            go("sequences");
        else
            tell("The song is playing: stop it first");
        end
    end
end

-- What the encoder does, for the screens and lights.
function sequences.jobs()
    if sequences.open == "song" then
        return stepJobs();
    elseif not isThere() then
        return { "", "BACK TO THE SEQUENCES", "", "" };
    elseif now == nil then
        return { "", "", "8 others", "Song" };
    elseif playing() then
        local at = framed();
        return { "Pick the next one", at == now and "Tools of " .. name(now) or at == queued and "Take " .. name(at) .. " back" or
            name(at) .. " comes next", "8 others", "Song" };
    end
    return { "Go to a sequence", "Tools of " .. name(now), "8 others", "Song" };
end

-- Another page of 8, for the lights of the page buttons.
function sequences.pages()
    return first // tracksPerGroup + 1, most // tracksPerGroup;
end

local function setLink(title, value)
    local qlink = link(title);
    if qlink ~= nil then
        qlink.SetValue(value);
    end
end

-- What the knobs do with the current sequence. A loop that would turn around stops.
local function turnBars(places)
    local bars = linkNumber("SEQUENCE LENGTH");
    if bars ~= nil then
        setLink("SEQUENCE LENGTH", clamp(bars + places, 1, longest));
        settled, used[now] = 0, true;
    end
end
local function turnLoop(title, places)
    local from, to = linkNumber("SEQUENCE LOOP START"), linkNumber("SEQUENCE LOOP END");
    if from == nil or to == nil then
        return;
    elseif title == "SEQUENCE LOOP START" then
        setLink(title, clamp(from + places, 1, to) - 1);              -- counted from 0
    else
        setLink(title, clamp(to + places, from, linkNumber("SEQUENCE LENGTH") or to));
    end
end
local function turnTempo(places)
    local by = held[shiftNote] and 0.1 or 1;
    mpc.project.BPM.value = clamp(math.floor(mpc.project.BPM.value / by + 0.5) * by + places * by, 20, 999);
    settled = 0;
    if mode() == "Next Sequence" and now ~= nil then
        used[now] = true;
    end
end
local turns = { turnBars,
    function(places) turnLoop("SEQUENCE LOOP START", places); end,
    function(places) turnLoop("SEQUENCE LOOP END", places); end,
    turnTempo,
    function(places) starts = clamp(starts + places, 1, #startTexts); end,
    function(places)
        local qlink = link("METRONOME ENABLE");
        if qlink ~= nil then
            qlink.SetValue(math.max(0, math.floor(qlink.GetValue() + 0.5) + places));
        end
    end,
    function(places) correct.division(places); end,
    function(places) correct.swing(places); end,
};

function sequences.knobTurned(knob, countNow)
    clicks[knob] = (clicks[knob] or 0) + countNow;
    local places = clicks[knob] >= 0 and clicks[knob] // clicksPerStep or -(-clicks[knob] // clicksPerStep);
    clicks[knob] = clicks[knob] - places * clicksPerStep;
    if places == 0 or job ~= nil then
        return;
    elseif sequences.open == "song" then
        turnSongKnob(knob, places);
    elseif not isThere() and knob < 6 and knob ~= 3 then
        tell("Push the encoder: back to the sequences");
    elseif (knob < 3 or knob == 5) and not linked() then
        return;                                          -- the next turn counts: until then the page shows no number
    elseif now ~= nil and used[now] == false and knob < 4 and isThere() and last ~= nil and not playing() then
        -- It gets what the page shows, and the turn on top of that.
        if knob == 0 then
            last.bars = clamp((last.bars or linkNumber("SEQUENCE LENGTH") or 2) + places, 1, longest);
        elseif knob == 3 then
            local by = held[shiftNote] and 10 or 100;
            last.tempo = clamp(last.tempo // by * by + places * by, 2000, 99900);
        end
        takeOver();
        settled = 0;
    elseif now ~= nil or knob > 2 then
        turns[knob + 1](places);
    end
end

--------------------------------- The Sequences page ----------------------------------

local function word(value)
    return value ~= nil and tostring(value) or "-";
end

local function lettersOf(sequence)
    local letters = ((used[sequence] or used[sequence] == nil and sequence == now) and "u" or "") .. (sequence == now and "c" or "") .. (sequence == framed() and isThere() and "f" or "") ..
        (sequence == queued and "n" or "") .. (sequence == now and playing() and isThere() and (effects.isRecording() and "r" or "p") or "");
    return letters ~= "" and letters or "x";
end

local function inBars(bars)
    return bars .. (bars == 1 and " bar" or " bars");
end

-- Where a take goes. Clips belong to all sequences.
local function targetText()
    local row = mpc.clipMatrix.GetSelectedClipRow();
    if row > 0 and mpc.features.UseClipWorkflow.value ~= false then
        return nil, clips.shortTarget();
    end
    local track, index = currentNormalTrack();
    return track ~= nil and "track " .. index + 1 .. " " .. track.Name.value or "no track";
end

local keyboardText = "The MPC's keyboard is open. Type, then DO IT";
-- The two lines under the sequences.
local function lines()
    local track, clip = targetText();
    local shared = "All sequences share the clips";
    if not isThere() then
        return "The MPC shows another screen", "Names and lengths are from the last look";
    elseif seen.screen == "keys" then
        return job ~= nil and "Typing the name. One moment..." or keyboardText, "";
    elseif now == nil then
        return "", "";
    elseif playing() then
        local pulse, to = placeNow();
        local bar, bars = pulse // pulsesPerBar + 1, math.ceil(to / pulsesPerBar);
        local left = bars - bar + 1;
        local next = queued ~= nil and name(queued) .. " is next, in " .. inBars(left) or "";
        if effects.isRecording() then
            return "*Recording into " .. (clip ~= nil and "a clip: " .. clip or name(now) .. ", " .. track), next ~= "" and next or
                clip ~= nil and shared or "F1-F8: go on recording in another one";
        end
        return name(now) .. " plays: bar " .. bar .. " of " .. bars, next;
    elseif clip ~= nil then
        return "*Rec records into a clip: " .. clip, shared;
    elseif used[now] == false then
        return "*New sequence " .. now + 1 .. ". Rec and Play records into it", last ~= nil and
            (last.bars ~= nil and inBars(last.bars) .. " at " or "") .. string.format("%.1f", last.tempo / 100) .. " BPM, like " .. name(last.sequence) or "";
    end
    local other = first % perBank == 0 and first + tracksPerGroup or first - tracksPerGroup;
    return "*Rec: " .. name(now) .. ", " .. track, "Shift + Page: sequences " .. other + 1 .. "-" .. other + tracksPerGroup;
end

local function setKnobs(names, values)
    for knob = 0, 7 do
        setText(slots.knobName + knob, values[knob + 1] ~= nil and names[knob + 1] or "");
        setText(slots.knobValue + knob, values[knob + 1] or "");
        setText(slots.knobBar + knob, "");
        shownQLinks[knob], barKnobs[knob] = nil, nil;
    end
    setText(slots.knobPage, "");
    setText(slots.focus, focus or "");
end

local function linkText(title)
    local value = linkNumber(title);
    return value ~= nil and tostring(value) or "-";
end

local knobNames = { "BARS", "LOOP START", "LOOP END", "TEMPO", "NEXT STARTS", "METRONOME", "TIME CORRECT", "SWING" };

local function updateSequences()
    local there = isThere();
    for i = 0, tracksPerGroup - 1 do
        local sequence, other = first + i, (first // tracksPerGroup ~ 1) * tracksPerGroup + i;
        local entry = (used[sequence] or used[sequence] == nil and sequence == now) and known[sequence] or {};
        setText(slots.sequenceCard + i, sequence + 1 .. " " .. lettersOf(sequence) .. " " .. word(entry.bars) .. " " ..
            (entry.tempo ~= nil and tempoText(sequence) or "-"));
        setText(slots.sequenceOther + i, other + 1 .. " " .. lettersOf(other):gsub("f", "") .. "-");
    end
    local left, right = lines();
    setText(slots.sequenceSay, left);
    setText(slots.sequenceSay + 1, right);
    setText(slots.sequenceAway, there and "" or "1");
    local pulse, to = placeNow();
    setText(slots.sequenceProgress, to > 0 and clamp(pulse * 1000 // to, 0, 1000) or 0);
    setText(slots.position, string.format("%d %d %s", pulse // pulsesPerBar + 1, pulse % pulsesPerBar // pulsesPerBeat + 1,
        display.ticksText(pulse % pulsesPerBeat)));
    local metronome = there and link("METRONOME ENABLE") or nil;
    local bars, from, to = there and linkText("SEQUENCE LENGTH") or "-", there and linkText("SEQUENCE LOOP START") or "-",
        there and linkText("SEQUENCE LOOP END") or "-";
    local tempo = string.format("%.1f", (engine.get("tempo", 2)));
    if there and now ~= nil and used[now] == false and last ~= nil and not playing() then
        -- What it gets when Rec or a knob takes it, in gray. \003 is the helper's mark for that.
        bars = last.bars ~= nil and "\003" .. last.bars or bars;
        from, to = "\0031", last.bars ~= nil and bars or to;
        tempo = "\003" .. string.format("%.1f", last.tempo / 100);
    end
    setKnobs(knobNames, { bars, from, to, tempo, startTexts[starts],
        metronome ~= nil and metronome.ValueString.value or "-", slow.division or "", kompleteKontrolS61.SwingText(slow.swing or 0) .. "%" });
end

function sequences.update()
    if sequences.open == "song" then
        updateSong();
    else
        updateSequences();
    end
end

----------------------------------------- Tools ----------------------------------------

-- The MPC's touch keyboard. Its places are tapped only while the helper sees it on the screen: elsewhere the same
-- taps would play pads or pick sequences.
local nameField = { 640, 330 };                          -- in the MPC's window Sequence Settings
local keyPlaces = { [" "] = { 640, 741 }, [","] = { 267, 742 }, ["."] = { 1011, 742 }, ["123"] = { 112, 742 }, shift = { 113, 647 },
    ["do it"] = { 1166, 742 } };
for _, row in ipairs({ { "1234567890", 82, 460 }, { "@#$_&-+()/", 82, 553 }, { "*\"':;!?", 267, 647 },
        { "qwertyuiop", 82, 460 }, { "asdfghjkl", 144, 553 }, { "zxcvbnm", 267, 647 } }) do
    for i = 1, #row[1] do
        keyPlaces[string.sub(row[1], i, i)] = { row[2] + (i - 1) * 124, row[3] };
    end
end
local letterTicks = 2;
local names = { "Intro", "Verse", "Pre-Chorus", "Chorus", "Bridge", "Break", "Build", "Drop", "Fill", "Outro" };
local barCounts = { 1, 2, 4, 8 };

-- The keys for a text. The first letter is a capital by itself, also after digits, and so is one after Shift. Digits and signs are on
-- a page of their own, spaces, commas and points on both.
local function keysFor(text)
    local keys, signs, capital = {}, false, true;
    for i = 1, #text do
        local letter = string.sub(text, i, i);
        local isLetter = string.find(letter, "%a") ~= nil;
        if isLetter == signs and not string.find(letter, "[ ,.]") then
            signs = not signs;
            keys[#keys + 1] = "123";
        end
        if isLetter and (string.find(letter, "%u") ~= nil) ~= capital then
            keys[#keys + 1] = "shift";
        end
        capital = capital and not isLetter;
        keys[#keys + 1] = string.lower(letter);
    end
    return keys;
end

local function hasKeyboard()
    return seen.screen == "keys";
end

local function types(text)
    local keys, at, waited = keysFor(text), 0, 0;
    return function(ticks)
        if at == #keys then
            waited = waited + 1;
            return waited > 2 * letterTicks;
        elseif not hasKeyboard() then
            waited = waited + 1;                         -- no letter without it. It can be drawn just now
            if waited > 20 then
                job.ticks = partTicks;                   -- not done
            end
        elseif ticks % letterTicks == 0 then
            at, waited = at + 1, 0;
            tap(table.unpack(keyPlaces[keys[at]]));
        end
        return false;
    end;
end

local function toolsOn(sequence)
    if effects.isRecording() then
        tell("Sequence tools: not while recording");
        return false;
    elseif playing() and queued ~= nil then
        tell("Sequence tools: wait until " .. name(queued) .. " plays");
        return false;                                    -- the MPC would do it to that one if it starts meanwhile
    end
    return now == sequence and isThere();
end

-- The same once more right before the MPC does it: another sequence can have started since. The job ends if so.
local function isStill(sequence)
    if now ~= sequence then
        job.ticks = partTicks;                           -- not done
    end
    return now == sequence;
end

-- The names that others have, as far as the S61 knows: it gave them, or the pictures are alike.
local function isTaken(text, sequence)
    for other, its in pairs(given) do
        if its == text and other ~= sequence then
            return true;
        end
    end
    return false;
end
local function looksTaken(sequence)
    local own = known[sequence] ~= nil and known[sequence].name or 0;
    for other = 0, own > 0 and most - 1 or -1 do
        if other ~= sequence and used[other] and known[other] ~= nil and known[other].name == own then
            return true;
        end
    end
    return false;
end

local function numbered(text, n)
    return n > 1 and text .. " " .. n or text;
end

local function freeName(base, sequence, from)
    local n = from or 1;
    while isTaken(numbered(base, n), sequence) do
        n = n + 1;
    end
    return numbered(base, n), n;
end

local nameTicks = 50;                                    -- it stays the same if that was its name already
local function giveName(sequence, base, from)
    local text, n = freeName(base, sequence, from);
    local before = known[sequence] ~= nil and known[sequence].name or nil;
    if used[sequence] == false and sequence == now then
        takeOver();
    end
    start("Name", "Sequence " .. sequence + 1 .. " is " .. text, {
        opens("Sequence Settings"),
        function(ticks)
            if ticks == 4 then
                tap(table.unpack(nameField));
            end
            return ticks > 4 and hasKeyboard();
        end,
        types(text),
        function(ticks)
            if ticks == 1 and isStill(sequence) then
                tap(table.unpack(keyPlaces["do it"]));
            end
            return not hasKeyboard();
        end,
        closes(),
        function(ticks)                                  -- the helper reads the new name, once the MPC has drawn it
            given[sequence], used[sequence] = text, true;
            return known[sequence] ~= nil and known[sequence].name ~= before or ticks > nameTicks;
        end,
        function()
            if n < 9 and looksTaken(sequence) and sequence == now then
                -- Another one has that name: once more, with a number.
                giveName(sequence, base, n + 1);         -- a job of its own
            end
            return true;
        end,
    });
end

local function nameList()
    local sequence, lines = now, {};
    for i, base in ipairs(names) do
        local text = freeName(base, sequence);
        lines[i] = { text, "NAME IT", text ~= base and base .. " is taken, so this one gets a number." or
            "The MPC's keyboard opens for a moment.", "Undo brings the old name back.",
            run = function()
                tools.close();
                if toolsOn(sequence) then
                    giveName(sequence, base);
                end
            end };
    end
    lines[#lines + 1] = { "Another name...", "OPEN", "Letter by letter, with the encoder.", "Undo brings the old name back.", into = function()
        return tools.letters("Name of the sequence", title(sequence), given[sequence] or "", function(text)
            tools.close();
            if toolsOn(sequence) then
                giveName(sequence, text);
            end
        end, "The MPC's keyboard opens for a moment.");
    end };
    return { title = "Name", name = title(sequence), lines = lines };
end

-- Work of one of the MPC's windows. button: what to press there, asked: the one of the question that follows.
local function presses(window, button, asked)
    local sequence = now;
    local function pushes(which)
        return function()
            if isStill(sequence) then
                mpc.ui.popups.PushButton(which);
                return true;
            end
        end;
    end
    local parts = { opens(window), pause(3), pushes(button) };
    if asked ~= nil then
        parts[#parts + 1] = function(ticks) return ticks > 3 and mpc.engineMode.CurrentPopup.value == "MPC Question"; end;
        parts[#parts + 1] = pushes(asked);
    end
    return parts;
end

local function isEmpty(sequence)
    for i = sequence or 0, most - 1 do
        if used[i] == false then
            return i;
        end
    end
    return nil;
end

local function copy(sequence)
    if isEmpty() == nil then
        tell("All " .. most .. " sequences are used");
        return;
    end
    local its = name(sequence);
    start("Copy", function()
        if now ~= sequence then
            used[now] = true;
        end
        return its .. ": copied to sequence " .. now + 1;
    end, { opens("Sequence Edit Copy Sequence"), pause(4), function()
        if isStill(sequence) then
            mpc.controlSurface.fKey5.Press();            -- Do It: over the first empty one, and goes there
            return true;
        end
    end, function() return now ~= sequence; end });
end

-- Insert or delete, in the MPC's window: its two fields are tapped and set with the data wheel, from 1 up, because
-- no script can read them. The right one comes first: Last Bar takes First Bar along when it goes down. One turn of
-- the wheel can be up to 127. If the length is not what it has to be then, Undo takes it back.
local leftField, rightField = { 454, 534 }, { 824, 534 };
local function barsWindow(title, window, left, right, bars, wanted, good)
    local sequence = now;
    local function sets(place, value)
        local toGo, up = -longest, value - 1;
        return function(ticks)
            if ticks == 1 then
                tap(table.unpack(place));
            elseif ticks >= 4 and toGo ~= 0 then
                local turn = clamp(toGo, -100, 100);
                mpc.controlSurface.dataDial.Twist(turn);
                toGo = toGo - turn;
                if toGo == 0 then
                    toGo, up = up, 0;
                end
            end
            return ticks >= 5 and toGo == 0;
        end;
    end
    start(title, good, { opens(window), pause(3), sets(rightField, right), sets(leftField, left), pause(2), function()
        if isStill(sequence) then
            mpc.controlSurface.fKey5.Press();
            return true;
        end
    end, function(ticks)
        local length = linkNumber("SEQUENCE LENGTH");
        if ticks > 20 and length ~= bars and length ~= wanted and isStill(sequence) then
            mpc.commandManager.Undo();
            sequences.undone = true;
            job.ticks = partTicks;                       -- not done
        end
        return length == wanted;
    end });
end

local function barList()
    local sequence, bars = now, linkNumber("SEQUENCE LENGTH");
    local from, to = linkNumber("SEQUENCE LOOP START"), linkNumber("SEQUENCE LOOP END");
    if bars == nil or from == nil or to == nil then
        return { title = "Bars", name = title(sequence), lines = { { "Not now", "BACK", "Set the MPC's Q-Links to Screen", "", run = tools.back } } };
    end
    local pulse, lines = placeNow(), {};
    local at = clamp(pulse // pulsesPerBar + 1, 1, bars);
    for i, more in ipairs(barCounts) do
        lines[i] = { "Insert " .. inBars(more), "INSERT", "Empty, before bar " .. at .. ". The playhead is there.", "The sequence is " .. inBars(bars + more) .. " then.",
            run = function()
                tools.close();
                if toolsOn(sequence) and bars + more <= longest then
                    barsWindow("Insert", "Sequence Edit Insert Blank Bars", more, at, bars, bars + more, inBars(more) .. " inserted before bar " .. at);
                end
            end };
    end
    local less = to - from + 1;
    if less >= bars then
        lines[#lines + 1] = { "Delete bars", "", "Set LOOP START and LOOP END to the bars", "that you want to delete, then come back." };
    else
        local text = less == 1 and "bar " .. from or "bars " .. from .. " to " .. to;
        lines[#lines + 1] = { "Delete " .. text .. "...", "OPEN", "What the loop has: LOOP START, LOOP END.", "It asks first.", into = function()
            return { title = "Delete " .. text .. "?", name = title(sequence), lines = {
                { "Keep them", "BACK", "Nothing changes.", run = tools.back },
                { "Delete " .. text, "DELETE", "On all tracks. " .. inBars(bars - less) .. " stay.", "Undo brings them back.", run = function()
                    tools.close();
                    if toolsOn(sequence) then
                        barsWindow("Delete", "Sequence Edit Delete Bars", from, to, bars, bars - less, "Deleted " .. text);
                    end
                end } } };
        end };
    end
    return { title = "Bars", name = title(sequence), lines = lines };
end

local function clearList()
    local sequence = now;
    local function clears(button, asked, text, all)
        return function()
            tools.close();
            if toolsOn(sequence) then
                local parts, its = presses("Sequence Edit", button, asked), name(sequence);
                parts[#parts + 1] = function(ticks) return ticks > 2 and mpc.engineMode.CurrentPopup.value ~= "MPC Question"; end;
                parts[#parts + 1] = function()
                    if all then
                        cleared = { sequence = sequence, name = known[sequence] ~= nil and known[sequence].name or 0 };
                        used[sequence], given[sequence], settled = false, nil, 0;
                    end
                    return true;
                end;
                start("Clear", (all and "Sequence " .. sequence + 1 or its) .. text, parts);
            end
        end;
    end
    return { title = "Clear this sequence?", name = title(sequence), lines = {
        { "Keep it", "BACK", "Nothing changes.", "", run = tools.back },
        { "Clear its notes", "CLEAR", "Name, length and tempo stay, and so do the", "clips. Undo brings the notes back.",
            run = clears("Clear events", "Clear Events", ": notes cleared") },
        { "Clear all, set to unused", "CLEAR", "Name, length and tempo too. In a song it", "is silent then. Undo brings it back.",
            run = clears("Clear all", "Clear All", " is empty", true) },
    } };
end

-- What Shift + Clear or a push on the current sequence opens. forArrange: what the Arrange page has of it.
function sequences.tools(forArrange)
    local sequence, lines, its = now, {}, name(now);
    local bars = linkNumber("SEQUENCE LENGTH");
    lines[1] = { "Name...", "OPEN", "Now: " .. its, "", into = nameList };
    if used[sequence] ~= false then
        local function changes(button, wanted, text)
            return function()
                tools.close();
                if toolsOn(sequence) then
                    local parts = presses("Sequence Edit", button);
                    parts[#parts + 1] = function() return linkNumber("SEQUENCE LENGTH") == wanted; end;
                    start("Length", its .. ": " .. text, parts);
                end
            end;
        end
        local empty = isEmpty();
        lines[2] = { "Copy to a new sequence", "COPY", empty ~= nil and "To sequence " .. empty + 1 .. ", and goes there." or "All of them are used.", "Undo takes the copy back.", run = function()
            tools.close();
            if toolsOn(sequence) then
                copy(sequence);
            end
        end };
        lines[3] = { "Add to the song", "ADD", "At its end, once. Shift + Instance opens it.", "", run = function()
            tools.close();
            mpc.song.PushStep(clamp(sequence, 0, most - 1), 1);
            tell(its .. ": added to the song");
        end };
        if bars ~= nil then
            lines[#lines + 1] = { "Double the length", "DO IT", inBars(bars) .. " become " .. bars * 2 .. ", the notes play twice.", "",
                run = bars * 2 <= longest and changes("Double length", bars * 2, inBars(bars * 2)) or nil };
            lines[#lines + 1] = bars > 1 and { "Half the length", "DO IT", inBars(bars) .. " become " .. bars // 2 .. ". The end goes away.", "Undo brings it back.",
                run = changes("Half length", bars // 2, inBars(bars // 2)) } or nil;
            lines[#lines + 1] = { "Insert or delete bars...", "OPEN", "Before the playhead, or what the loop has.", "", into = barList };
        end
        lines[#lines + 1] = { "Clear...", "OPEN", "Only its notes, or everything. It asks first.", "", into = clearList };
    end
    if forArrange then
        local wanted = {};
        for _, start in ipairs({ "Insert or delete", "Double", "Half", "Copy to", "Clear" }) do
            for _, line in ipairs(lines) do
                wanted[#wanted + 1] = string.sub(line[1], 1, #start) == start and line or nil;
            end
        end
        wanted[#wanted + 1] = { "Project...", "OPEN", "New, open, save a version, export.", "", into = tools.forProject };
        return { title = "Arrange tools", name = title(sequence), lines = wanted };
    end
    return { title = "Sequence tools", name = title(sequence), lines = lines };
end

-- Shift + Clear on the Arrange page: the same for the sequence there. The MPC tells its length, and does the work,
-- only on its screen of the sequences: it goes there meanwhile, and comes back at the end.
local visit;                                             -- { step, ticks }: "opens", "open" or "back", or nil
local visitTicks = 60;
local withoutTicks = 25;                                 -- in the wrong mode for sure
function sequences.arrangeTools()
    if job ~= nil or visit ~= nil then
        return;
    elseif effects.isRecording() then
        tell("Arrange tools: not while recording");
        return;
    end
    visit = { step = "opens", ticks = visitTicks };
    tools.openList({ title = "Arrange tools", lines = { { "One moment...", "", "", "" } } });
    askFor(sequences.screens.sequences);
end

-- Another button took the user somewhere else.
function sequences.endVisit()
    visit = nil;
end

local function followVisit()
    visit.ticks = visit.ticks - 1;
    if notes.open then
        visit = nil;                                     -- picked in the list: they have a screen of their own
    elseif visit.step ~= "back" and not tools.open then
        visit = { step = "back", ticks = visitTicks, quiet = 0 };
    elseif visit.step == "opens" and isThere() and link("SEQUENCE LENGTH") == nil and not visit.linked then
        visit.without = (visit.without or 0) + 1;        -- the MPC takes a while to give its Q-Links this page's names
        if visit.without >= withoutTicks then
            visit.linked, visit.ticks = true, visitTicks;
            linked();                                    -- once: without the length, only the project's tools are there
        end
    elseif visit.step == "opens" and isThere() and now ~= nil and sure and settled >= 8 and linkNumber("SEQUENCE LENGTH") ~= nil and
        (used[now] == false or known[now] ~= nil or given[now] ~= nil or visit.ticks < 20) then
        visit.step = "open";
        tools.openList(used[now] == false and tools.forProject() or sequences.tools(true));
    elseif visit.step == "opens" and visit.ticks <= 0 then
        visit.step = "open";
        tools.openList(tools.forProject());
    elseif visit.step == "back" then
        -- A window of the MPC can be open, for an export: it goes back once that is closed.
        local free = job == nil and effects.mpcPopup() == "No Popup";
        visit.ticks = free and visit.ticks or visitTicks;
        visit.quiet = free and isThere() and visit.quiet + 1 or 0;
        if visit.quiet >= 4 then
            visit = nil;
            sequences.leave();
            askFor("Arrange");
        elseif free and visit.ticks <= 0 then
            visit = nil;
        end
    end
end

-- The tools of the current sequence. Some of them need its length.
function sequences.openTools()
    local function open()
        if now ~= nil and isThere() then
            tools.openList(sequences.tools());
        end
    end
    if used[now] == false or linked(open) then
        open();
    end
end

-- Shift + Clear. Returns whether one of the pages is there.
function sequences.opensTools()
    if sequences.open == nil or buttonView() ~= sequences.open then
        return false;
    elseif job ~= nil then
        return true;
    end
    if sequences.open == "song" then
        sequences.songTools();
    elseif now ~= nil and isThere() then
        sequences.openTools();
    else
        go("sequences");
    end
    return true;
end

------------------------------------------ SONG ----------------------------------------

local quietTicks = 24;                                   -- the MPC draws a change, and the helper reads it twice
local changeTicks = 6;                                   -- until the MPC can go to a step that was changed
local looksThen = 0;                                     -- "looks" at the last change
local waited = 0;                                        -- how long the MPC's screen has shown another song since
local jumps;                                             -- the MPC still has to go to the framed step
local ran = 0;                                           -- the song played just now
local stepsShown = 16;
local songNames = { "STEP", "SEQUENCE", "REPEATS", "MOVE STEP TO", "", "", "TEMPO", "SONG" };
local playsStep, pass, through;                          -- the step that plays, which time, and how far (0 to 1000)
local follows;                                           -- the one that played before

local function canChange()
    if effects.isRecording() then
        tell("The song: not while recording");
        return false;
    elseif isThere() and hasKeyboard() then
        tell("First close the MPC's keyboard");
        return false;
    end
    return true;
end

-- Change the song. The MPC gives an error for a step that is not there, and the S61 then reads it again.
local function change(run, ...)
    local ok = pcall(run, ...);
    quiet, looksThen, waited = quietTicks, looks, 0;
    if not ok then
        steps, count = {}, nil;
        tell("The song: not changed");
    end
    return ok;
end

local function hasStep(n)
    return count ~= nil and n >= 1 and n <= count and steps[n] ~= nil;
end

-- Put the frame on a step. While the MPC stands still, it goes there, so that Play starts with it.
local function jumpToStep()
    local bars = not playing() and isThere() and hasStep(step) and placeOfStep(step) or nil;
    if bars ~= nil then
        mpc.sequencer.JumpToPulse(bars * pulsesPerBar);
        slow.pulse = bars * pulsesPerBar;
        slowTurn = 3;                                    -- read the position in the next tick
    end
    still = patience;
end
local function goToStep(n)
    step = clamp(n, 1, count ~= nil and count + 1 or math.max(#steps, 1));
    if playing() then
        return;
    end
    reading, jumps = nil, quiet > quietTicks - changeTicks or nil;
    still = patience;
    if not jumps then
        jumpToStep();
    end
end

-- Play begins with the framed step, wherever the sequences left the playhead.
function sequences.startsSong()
    local place, bars = placeOfStep(step), barsOfStep(step);
    local bar = mpc.sequencer.PlayheadPosition() / pulsesPerBar;
    if isThere() and hasStep(step) and place ~= nil and bars ~= nil and (jumps or bar < place or bar >= place + bars) then
        jumps = nil;
        jumpToStep();
    end
end

function sequences.moveStep(places)
    goToStep(step + places);
end

-- F1-F8: the sequence goes in after the framed step, or at the end.
addStep = function(sequence)
    if sequence >= most or not canChange() then
        return;
    elseif not used[sequence] then
        tell("Sequence " .. sequence + 1 .. " is empty");
    elseif waits or not isThere() then
        if change(mpc.song.PushStep, sequence, 1) then
            added[#added + 1] = sequence;
        end
    elseif count == nil then
        tell(playing() and "Reads the song when it stops" or "Reading the song...");
    elseif count >= longest then
        tell("The song is full");
    else
        local at = math.min(step, count);
        local ok;
        if at == count then
            ok = change(mpc.song.PushStep, sequence, 1);
        else
            ok = change(mpc.song.InsertStep, at, sequence, 1);
        end
        if ok then
            table.insert(steps, at + 1, { sequence = sequence, repeats = 1 });
            count = count + 1;
            goToStep(at + 1);
        end
    end
end

turnStep = function(places)
    if not waits then
        goToStep(step + places);
    end
end

pushStep = function()
    if waits then
        waits = true;                                    -- ask again
        mpc.sequencer.Stop();                            -- sequences.tick goes on when it has stopped
    elseif not isThere() then
        go("song");
    elseif hasKeyboard() then
        tap(table.unpack(keyPlaces["!"]));               -- the song's name is typed
    else
        sequences.songTools();
    end
end

stepJobs = function()
    if waits then
        return { "", "STOP, SHOW THE SONG", "", "Sequences" };
    elseif not isThere() then
        return { "", "BACK TO THE SONG", "", "Sequences" };
    elseif hasKeyboard() then
        return { "", "DO IT on the MPC's keyboard", "", "Sequences" };
    end
    return { count ~= nil and count > 0 and "Go to a step" or "", hasStep(step) and "Tools of step " .. step or "Tools of the song", "8 steps", "Sequences" };
end

-- The next used sequence, up or down.
local function nextUsed(from, places)
    local at, direction = from, places > 0 and 1 or -1;
    for _ = 1, math.abs(places) do
        local try = at + direction;
        while try >= 0 and try < most and not used[try] do
            try = try + direction;
        end
        at = try >= 0 and try < most and try or at;
    end
    return at;
end

-- For the MPC, moving a step is two changes: it goes, and it comes back elsewhere. Undo and Redo have to do both,
-- or the step would be gone. The MPC only tells how many changes there are, also the ones undone, so the S61 counts
-- the way back itself.
local moves = {};                                        -- how many changes there were after a move -> true
local size, undone = 0, 0;                               -- changes at the last look, and how many of them are undone
local undoWait = 0;                                      -- ticks until the MPC has done an Undo or a Redo
local historyMax = 512;                                  -- the MPC forgets older changes, and its count stands still
local function forgetMoves()
    undoWait = math.max(0, undoWait - 1);
    if next(moves) == nil or undoWait > 0 then
        return;
    end
    local history = mpc.commandManager;
    local all, redo = history.NumCommands(), history.CanRedo();
    if all >= historyMax or redo and undone == 0 then
        moves = {};                                      -- undone on the MPC: nobody knows how much
    elseif not redo and undone > 0 then
        for at in pairs(moves) do
            moves[at] = at <= size - undone or nil;      -- a new change has taken the place of the ones undone
        end
        undone = 0;
    end
    size = all;
end
local function changeStart()
    undoWait = 0;
    forgetMoves();
    if undone > 0 then
        for at in pairs(moves) do
            moves[at] = at <= size - undone or nil;
        end
    end
end
local function changeWasMove()
    size, undone = mpc.commandManager.NumCommands(), 0;
    moves[size] = true;
end
-- Undo or Redo is pressed, and the MPC does one change by itself.
function sequences.undoesMove(redo)
    local history = mpc.commandManager;
    forgetMoves();
    if next(moves) == nil then
        return;
    end
    local at, more = history.NumCommands() - undone, 1;
    if redo and undone > 0 then
        if moves[at + 2] and undone > 1 then
            history.Redo();
            more = 2;
        end
        undone, undoWait = undone - more, 4;
    elseif not redo and at > 0 then
        if moves[at] then
            history.Undo();
            more = 2;
        end
        undone, undoWait = undone + more, 4;
    end
end

turnSongKnob = function(knob, places)
    if knob == 6 then
        turnTempo(places);
        return;
    elseif waits then
        tell("Push the encoder: stop and show the song");
        return;
    elseif not isThere() then
        tell("Push the encoder: back to the song");
        return;
    elseif knob == 0 then
        goToStep(step + places);
        return;
    elseif not canChange() then
        return;
    elseif knob == 7 then
        if playing() then
            tell("Another song: stop first");
        elseif song ~= nil and quiet == 0 then
            local to = clamp(song + places, 1, songs);
            if to ~= song then
                mpc.song.SetCurrentSong(to - 1);
                song, steps, count, step, reading, quiet, looksThen, waited = to, {}, nil, 1, nil, quietTicks, looks, 0;
            end
        end
        return;
    elseif not hasStep(step) then
        return;
    end
    local one = steps[step];
    if knob == 1 then
        local to = nextUsed(one.sequence, places);
        if to ~= one.sequence and change(mpc.song.ModifySequence, step - 1, to) then
            steps[step] = { sequence = to, repeats = one.repeats };
        end
    elseif knob == 2 then
        local to = clamp(one.repeats + places, 0, longest);
        if to ~= one.repeats and change(mpc.song.ModifyRepeats, step - 1, to) then
            steps[step] = { sequence = one.sequence, repeats = to };
        end
    elseif knob == 3 then
        local to = clamp(step + places, 1, count);
        if to == step then
            return;
        end
        changeStart();
        if change(mpc.song.DeleteStep, step - 1) then
            table.remove(steps, step);
            local ok;
            if to == count then
                ok = change(mpc.song.PushStep, one.sequence, one.repeats);
            else
                ok = change(mpc.song.InsertStep, to - 1, one.sequence, one.repeats);
            end
            if ok then
                table.insert(steps, to, one);
                changeWasMove();
                goToStep(to);
            end
        end
    end
end

---------------------------------------- Its tools --------------------------------------

function sequences.songTools()
    if waits or not isThere() or hasKeyboard() then
        pushStep();
        return;
    end
    local n, lines = step, {};
    local one = hasStep(n) and steps[n] or nil;
    local many = count == nil and "" or count == 1 and "1 step" or count .. " steps";
    if one ~= nil then
        local place = placeOfStep(n);
        lines[1] = { "Play from here", "PLAY", place ~= nil and "Bar " .. place + 1 .. " of the song." or "", "", run = function()
            tools.close();
            if not playing() then
                goToStep(n);
                sequences.startsSong();
                mpc.sequencer.Play();
            elseif place ~= nil and not effects.isRecording() then
                mpc.sequencer.JumpToPulse(place * pulsesPerBar);
            end
        end };
        lines[2] = { "Copy this step", "COPY", "Right after it, with its repeats.", "", run = function()
            tools.close();
            if canChange() and count < longest and hasStep(n) then
                local ok;
                if n == count then
                    ok = change(mpc.song.PushStep, one.sequence, one.repeats);
                else
                    ok = change(mpc.song.InsertStep, n, one.sequence, one.repeats);
                end
                if ok then
                    table.insert(steps, n + 1, { sequence = one.sequence, repeats = one.repeats });
                    count = count + 1;
                    goToStep(n + 1);
                end
            end
        end };
    end
    lines[#lines + 1] = { "Song name...", "OPEN", "Letter by letter, with the encoder.", "", into = function()
        return tools.letters("Name of the song", "Song", song ~= nil and ownNames[song] or "", function(text)
            tools.close();
            mpc.song.SetName(text);
            ownNames[song or 0] = text;
            tell("The song is " .. text);
        end, "Undo does not take it back.");
    end };
    if count ~= nil and count > 0 then
        local function whenStopped(run)
            return function()
                tools.close();
                if playing() then
                    tell("Stop the song first");
                elseif isEmpty() == nil and run ~= nil then
                    tell("All " .. most .. " sequences are used");
                else
                    run();
                end
            end;
        end
        lines[#lines + 1] = { "Song into one sequence...", "OPEN", "One long sequence, to go on with in Arrange.", "It asks first.", into = function()
            local to = isEmpty();
            return { title = "Song into one sequence?", name = "Song", lines = {
                { "Not now", "BACK", "Nothing changes.", "", run = tools.back },
                { "Make the sequence", "DO IT", to ~= nil and "It becomes sequence " .. to + 1 .. ". The song stays." or "", "Undo takes it back.", run = whenStopped(function()
                    start("Song into one sequence", to ~= nil and "Sequence " .. to + 1 .. " has the song" or nil,
                        { opens("Convert To Sequence"), pause(4), function()
                            mpc.controlSurface.fKey5.Press();
                            return true;
                        end, function(ticks) return ticks > 4 and effects.mpcPopup() == "No Popup"; end, function()
                            used[to or most] = true;
                            return true;
                        end });
                end) },
            } };
        end };
        lines[#lines + 1] = { "Export...", "OPEN", "The MPC's window: length and format,", "then EXPORT.", run = function()
            tools.close();
            mpc.engineMode.RequestModeChange("Audio Mixdown Export");
        end };
        lines[#lines + 1] = { "Clear the song...", "OPEN", "It asks first.", "", into = function()
            return { title = "Clear the song?", name = "Song", lines = {
                { "Keep it", "BACK", "Nothing changes.", "", run = tools.back },
                { "Clear the song", "CLEAR", "All " .. many .. ". The sequences stay.", "Undo brings it back.", run = function()
                    tools.close();
                    if canChange() and change(mpc.song.Clear) then
                        steps, count, step = {}, 0, 1;
                    end
                end },
            } };
        end };
    end
    if one ~= nil then
        local what = name(one.sequence) .. (one.repeats == 0 and ", Hold" or " x " .. one.repeats);
        lines[#lines + 1] = { "Remove this step...", "OPEN", "It asks first.", "", into = function()
            return { title = "Remove step " .. n .. "?", name = what, lines = {
                { "Keep it", "BACK", "Nothing changes.", "", run = tools.back },
                { "Remove step " .. n, "REMOVE", "The sequence itself stays.", "Undo brings the step back.", run = function()
                    tools.close();
                    if canChange() and hasStep(n) and change(mpc.song.DeleteStep, n - 1) then
                        table.remove(steps, n);
                        count = count - 1;
                        goToStep(clamp(n, 1, math.max(count, 1)));
                    end
                end },
            } };
        end };
        tools.openList({ title = "Step " .. n .. " of " .. count, name = what, lines = lines });
    else
        tools.openList({ title = many, name = "Song", lines = lines });
    end
end

----------------------------------------- Its page --------------------------------------

-- Where the song is. While it stands still, the MPC marks the step.
local function followPlay()
    playsStep, pass, through = nil, nil, nil;
    if not playing() then
        return;
    end
    local at = 0;
    for n = 1, count or 0 do
        local bars = barsOfStep(n);
        if bars == nil then
            break;
        end
        local bar = (slow.pulse or 0) / pulsesPerBar - at;
        if bar < bars then
            local once = bars / math.max(1, steps[n].repeats);
            playsStep, pass, through = n, math.floor(bar / once) + 1, clamp(math.floor(bar % once * 1000 / once), 0, 1000);
            return;
        end
        at = at + bars;
    end
    playsStep = seen.screen == "song" and seen.current > 0 and seen.current or nil;
end

-- The MPC's list shows 8 steps, from the current one on. While it stands still, the S61 goes through the song once
-- and back again.
local function readOn()
    local hole;
    for n = 1, count or #steps + 1 do
        if steps[n] == nil then
            hole = n;
            break;
        end
    end
    hole = hole or count == nil and #steps + 1 or nil;
    if hole == nil then
        if reading ~= nil then
            if reading.moved then
                mpc.sequencer.JumpToPulse(reading.home);
                slow.pulse, still = reading.home, patience;
            end
            reading = nil;
        end
        return;
    elseif seen.screen ~= "song" then
        return;
    end
    reading = reading or { home = math.max(0, mpc.sequencer.PlayheadPosition()), tries = 0, ticks = 0 };
    reading.ticks = reading.ticks - 1;
    if reading.from == hole and reading.ticks > 0 or reading.tries > 40 then
        return;
    end
    local bars = placeOfStep(hole);
    if reading.from == hole and bars ~= nil and count == nil and mpc.sequencer.PlayheadPosition() < bars * pulsesPerBar then
        count = hole - 1;                                -- the MPC does not go there: the song ends before it
        return;
    end
    if bars ~= nil and hole > 1 then
        mpc.sequencer.JumpToPulse(bars * pulsesPerBar);  -- so that the MPC's list shows it
        reading.moved = true;
    end
    reading.from, reading.ticks, reading.tries = hole, 20, reading.tries + 1;
end

-- Whether the MPC's list shows the song as it is here.
local function agrees()
    if count == nil then
        return true;
    elseif seen.screen ~= "song" or seen.finish > 0 and seen.finish - 1 ~= count then
        return false;
    end
    for i = 1, #seen.rows, 5 do
        local n, one = seen.rows[i], steps[seen.rows[i]];
        if n >= 1 and seen.rows[i + 1] >= 1 and (n > count or one == nil or one.sequence ~= seen.rows[i + 1] - 1 or one.repeats ~= seen.rows[i + 2]) then
            return false;
        end
    end
    return true;
end

function sequences.songTick()
    quiet, still = math.max(0, quiet - 1), math.max(0, still - 1);
    if still > 0 and still < patience - 6 and seen.current == step or still == 1 then
        marked, still = seen.current == step and step or hasStep(step) and 0 or seen.current, 0;      -- there, or it went elsewhere
        merge();
    end
    if playing() then
        ran, still = 10, 0;
    elseif ran > 0 then
        ran = ran - 1;
        if ran == 0 then
            marked = nil;                                -- it stopped: the frame goes where the MPC is
            merge();
        end
    end
    if jumps and quiet <= quietTicks - changeTicks then
        jumps = nil;
        jumpToStep();
    end
    if quiet == 1 then
        waited = waited + 1;
        if count ~= nil and waited < patience and not agrees() or count == nil and waited < 20 and looks == looksThen then
            quiet = 2;                                   -- the MPC's screen is still an old one
        else
            quiet = 0;
            merge();                                     -- what the MPC shows by now is right
        end
    end
    if not playing() and quiet == 0 and mpc.engineMode.CurrentPopup.value == "No Popup" then
        readOn();
    end
    if sequences.undone then
        sequences.undone = nil;
        steps, count, quiet, looksThen, reading, jumps, waited = {}, nil, quietTicks, looks, nil, nil, 0;
    end
    step = clamp(step, 1, count ~= nil and count + 1 or math.max(step, 1));
end

updateSong = function()
    local there = isThere();
    followPlay();
    for i = 0, tracksPerGroup - 1 do
        local sequence = first + i;
        setText(slots.sequenceCard + i, sequence + 1 .. " " .. (used[sequence] and "u" or "x") .. " - -");
        setText(slots.sequenceOther + i, "");
    end
    local from = (step - 1) // stepsShown * stepsShown;
    if not playing() then
        follows = step;
    elseif playsStep ~= nil and follows ~= playsStep then
        follows, step = playsStep, step == follows and playsStep or step;                 -- the frame goes along
        from = (step - 1) // stepsShown * stepsShown;
    end
    for i = 0, stepsShown - 1 do
        local n = from + i + 1;
        local one, text = steps[n], "";
        if count ~= nil and n == count + 1 and not waits then
            text = n .. " 0 0 e" .. (n == step and there and "f" or "") .. " 0";
        elseif one ~= nil and (count == nil or n <= count) then
            text = n .. " " .. one.sequence + 1 .. " " .. one.repeats .. " " .. (n == step and there and "f" or "") .. (n == playsStep and "p" or "") .. "- " ..
                (n == playsStep and pass or 0);
        end
        setText(slots.sequenceStep + i, text);
    end
    setText(slots.sequenceSay, hasKeyboard() and there and keyboardText or "Song " .. (song or "") .. "   " .. (waits and "" or picture(songName)));
    local all = count ~= nil and placeOfStep(count + 1) or nil;
    setText(slots.sequenceSay + 1, waits and "" or isPrimed() and "Rec: into each sequence as it plays" or count == nil and "Reading the steps..." or count == 0 and "Empty" or
        (count == 1 and "1 step" or count .. " steps") .. (all ~= nil and ", " .. inBars(all) or ""));
    if waits then
        local text = "F1-F8 already add to its end.";
        if #added > 0 then
            text = "Added now:";
            for i = math.max(1, #added - 4), #added do
                text = text .. (i > math.max(1, #added - 4) and ", " or " ") .. name(added[i]);
            end
        end
        setText(slots.sequenceSay + 2, "Sequences play. The song opens when you stop.");
        setText(slots.sequenceSay + 3, text);
    elseif count == 0 then
        setText(slots.sequenceSay + 2, "This song has no steps yet.");
        setText(slots.sequenceSay + 3, "F1-F8 add a sequence. Then turn REPEATS.");
    else
        setText(slots.sequenceSay + 2, "");
        setText(slots.sequenceSay + 3, "");
    end
    setText(slots.sequenceAway, there and "" or "1");
    setText(slots.sequenceProgress, through or 0);
    local one = there and hasStep(step) and steps[step] or nil;
    setKnobs(songNames, { one ~= nil and step .. " of " .. count or there and count ~= nil and count > 0 and "End" or nil,
        one ~= nil and title(one.sequence) or nil, one ~= nil and (one.repeats == 0 and "Hold" or tostring(one.repeats)) or nil,
        one ~= nil and tostring(step) or nil, nil, nil, string.format("%.1f", (engine.get("tempo", 2))), there and song ~= nil and tostring(song) or nil });
end

-------------------------------------- Each tick ---------------------------------------

-- The next one starts while the MPC shows another screen: its length or tempo tells. Arrange has to know, since the
-- MPC's own Q-Link for the length does not follow there.
local function followQueue()
    local from, to = known[now] or {}, known[queued] or {};
    if from.bars == nil or to.bars == nil or from.bars == to.bars and from.tempo == to.tempo then
        sure = false;
    elseif slow.length == to.bars * pulsesPerBar and math.abs(engine.get("tempo", 1) * 100 - to.tempo) < 1 then
        now, queued, settled, frame = queued, nil, 0, nil;
        sequences.changed = { bars = to.bars };
    end
end

local tickCount = 0;
local read, same = {}, 0;                                -- bars and tempo on the MPC, and for how many looks
function sequences.tick()
    tickCount = tickCount + 1;
    if visit ~= nil then
        followVisit();
    end
    forgetMoves();
    settled = settled + 1;
    if tools.isOver() then
        tools.close();
    end
    if replay ~= nil then
        replay.ticks = replay.ticks + 1;
        if not playing() and replay.ticks > 4 or replay.ticks > 40 then
            local again, shift = replay, held[shiftNote];
            replay = nil;
            if not playing() then
                held[shiftNote] = again.shift or nil;
                kompleteKontrolS61Controls.HandleMIDINoteOn(0, again.note, 127);
                kompleteKontrolS61Controls.HandleMIDINoteOff(0, again.note, 0);
                held[shiftNote] = shift;
            end
        end
        return;
    end
    local screen = mode();
    if screen == "Next Sequence" and tickCount % 2 == 0 and (sequences.open ~= nil or job ~= nil) then
        readPads();
        local shown = mpc.controlSurface.pads.CurrentBank.value;
        if isThere() and bank ~= nil and shown ~= bank and shown >= 0 and shown < most // perBank then
            bank, first = shown, shown * perBank + first % perBank;               -- picked on the MPC
        end
        if now ~= nil and settled // 2 == 6 then
            lookAtName();
        end
        if startsEmpty and settled > 6 then
            startsEmpty = false;
            if used[now] == false then
                takeOver();
                settled = 0;
            end
        end
        -- The Q-Links' texts and the tempo follow a little later than the pads.
        local bars, tempo = linkNumber("SEQUENCE LENGTH"), math.floor(engine.get("tempo", 2) * 100 + 0.5);
        same = bars == read.bars and tempo == read.tempo and same + 1 or 0;
        read.bars, read.tempo = bars, tempo;
        if now ~= nil and sure and settled > 6 and expected == nil and same > 3 and job == nil and not (playing() and queued ~= nil) then
            local entry = know(now, bars, tempo);
            if effects.isRecording() and mpc.clipMatrix.GetSelectedClipRow() <= 0 then
                used[now] = true;
            end
            if used[now] ~= false then
                last = { bars = entry.bars, tempo = entry.tempo, sequence = now };
            end
        end
    end
    if screen ~= "Next Sequence" and queued ~= nil and sure and playing() then
        followQueue();
    end
    if sequences.undone and sequences.open ~= "song" then
        sequences.undone, settled, cleared = nil, 0, {};
        sure = sure and screen == "Next Sequence";       -- Undo can go back to another sequence
        if now ~= nil then
            given[now] = nil;                            -- it may have its old name again
        end
    end
    if job ~= nil then
        goOn();
    elseif waits == true and not playing() and sequences.open == "song" then
        waits = "asked";
        toggleMode("Song");
    elseif sequences.open == "song" and isThere() then
        sequences.songTick();
    end
end

end)();

local function turnEncoder(count)
    local place = encoder.place();
    if grammar.jobs[place] ~= nil then
        grammar.turn(place, count);
    elseif place == "setup" then
        setup.turn(count);
    elseif place == "settings" then
        panel.turn(count);
    elseif place == "tools" then
        tools.turn(count);
    elseif place == "correct" then
        correctFields[encoder.field(place)](count);
    elseif place ~= nil and place == instruments.open then
        instruments.turn(count);
    elseif place == "notes" then
        notes.turn(count);
    elseif place == "fxlist" or place == "effects" and effects.possible() then
        effects.turn(count);
    elseif place == "arrange" then
        arrange.turn(count);
    elseif place ~= nil and place == sequences.open then
        sequences.turn(count);
    elseif place == "clips" then
        stepClipRow(count);
    elseif place == "steps" then
        for _ = 1, math.min(math.abs(count), 4) do
            mpc.controlSurface[count > 0 and "fKey6" or "fKey5"].Press();
        end
    elseif place == "track" and encoder.field(place) == 2 then
        instruments.openTypes(count);
    elseif place == "track" and encoder.field(place) == 3 then
        if instruments.possible() == "plugins" and instruments.hasPresets() then
            for _ = 1, math.abs(count) do
                mpc.tracks.currentTrack[count > 0 and "NextPluginPreset" or "PrevPluginPreset"]();
            end
        end
    elseif place == "mixer" or place == "track" or place == "qlinks" then
        encoder.stepTrack(count);
    elseif place == nil or place == "touch" then
        mpc.controlSurface.dataDial.Twist(count);
    end
end

local function pushEncoder()
    local place = encoder.place();
    if grammar.jobs[place] ~= nil then
        grammar.push(place);
    elseif place == "setup" then
        setup.push();
    elseif place == "touch" then
        mirror.touch(true);
    elseif place == "tools" then
        tools.push();
    elseif place == "correct" then
        local at = encoder.field(place);
        if at == 2 or at == 3 then
            correctFields[at]();
        elseif popupPresses[5] ~= nil then
            popupPresses[5]();                           -- Do It
        end
    elseif place == "qlinks" or place == "track" and encoder.field(place) == 1 then
        instruments.openTracks();
    elseif place == "track" and encoder.field(place) == 2 then
        instruments.openTypes(0);                        -- turning opens it too, on the next type
    elseif place == "track" and encoder.field(place) == 3 or place ~= nil and place == instruments.open then
        instruments.push();
    elseif place == "notes" then
        notes.push();
    elseif place == "fxlist" or place == "effects" and effects.possible() then
        effects.push();
    elseif place == "settings" then
        panel.push();
    elseif place == "arrange" then
        arrange.push();
    elseif place ~= nil and place == sequences.open then
        sequences.push();
    elseif (place == "clips" or place == nil and buttonView() == "clips") and mpc.sequencer.RecordState.value == 1 and
        not mpc.sequencer.Playing.value then
        show("Clips", "Rec waits: press Play");  -- the MPC can crash when a row starts then
    elseif place == "clips" then
        kompleteKontrolS61Controls.clipMatrixAperture.TriggerRow(clipRow);
    elseif place == "mixer" then
        kompleteKontrolS61.StepRow(nil);
    elseif place == nil and buttonView() == "clips" then
        -- StopAllClips() starts the third row if it has clips (3.11). An empty row stops every track.
        mpc.clipMatrix.TriggerRow(mpc.clipMatrix.GetRows());
        show("Clips", "all stopped");
    elseif place == nil or place == "steps" then
        pushHeld = true;
        mpc.controlSurface.dataDial.Hold();
    end
end

local function tiltEncoder(note)
    local place, step = encoder.place(), (note == cursorLeftNote or note == cursorUpNote) and -1 or 1;
    local upOrDown = note == cursorUpNote or note == cursorDownNote;
    if grammar.jobs[place] ~= nil then
        return;                                          -- only turned and pushed there
    elseif place == "setup" then
        setup.step(note);
    elseif place == "settings" then
        if upOrDown then
            panel.tilt(step);
        else
            panel.step(step);
        end
    elseif place == "touch" then
        mirror.step(note);
    elseif place == "tools" then
        tools.step(note);
    elseif place ~= nil and place == instruments.open then
        instruments.step(note);
    elseif place == "notes" then
        notes.step(note);
    elseif place == "arrange" then
        arrange.tilt(upOrDown, step);
    elseif place ~= nil and place == sequences.open then
        sequences.tilt(upOrDown, step);
    elseif place == "correct" then
        if not upOrDown then
            encoder.stepField(place, step);
        end
    elseif place == "fxlist" then
        effects.step(note);
    elseif place == nil or place == "steps" and upOrDown then
        mpc.controlSurface[cursorNotes[note]].Press();
    elseif place == "steps" then
        mpc.controlSurface[step < 0 and "fKey2" or "fKey3"].Press();
    elseif upOrDown then
        if place == "clips" or place == "mixer" then
            kompleteKontrolS61.StepRow(step);
        elseif place == "track" or place == "qlinks" then
            encoder.stepTrack(step, true);
        end
    elseif place == "track" then
        encoder.stepField(place, step);
    elseif place == "mixer" then
        encoder.stepTrack(step, true);
    elseif place == "effects" then
        encoder.stepTrack(step);
    elseif effects.loading then
        return;                                          -- the MPC loads into the current track
    elseif step < 0 then
        mpc.tracks.currentTrack.Previous();
    else
        mpc.tracks.currentTrack.Next();
    end
end

-- The knob touched last, for the touch strip.
local function rememberKnob(knob)
    lastKnob = knob;
    lastTarget = kompleteKontrolS61 ~= nil and kompleteKontrolS61.GetTarget(knob) or nil;
end

-- A finger came to a knob or left it. The screens mark the one touched last.
local function touchKnob(knob, on)
    touched[knob] = on or nil;
    if on then
        focus = knob;
        rememberKnob(knob);
    elseif focus == knob then
        focus = next(touched);
    end
end

local function stepPreset(direction)
    local current = mpc.tracks.currentTrack;
    if current.Type.value ~= "Plugin" then
        show(kompleteKontrolS61Controls.NoPresets());
        return;
    end
    if held[shiftNote] then
        local now = current.PluginPresetIndex.value;
        local index = math.max(0, now + direction * presetJump);
        -- Scripts cannot ask how many there are, but past the end the MPC gives the last one's name.
        while index > now and current.GetPluginPresetNamePreview(index) == current.GetPluginPresetNamePreview(index - 1) do
            index = index - 1;
        end
        if index ~= now then
            current.PluginPresetIndex.value = index;
        end
    elseif direction > 0 then
        current.NextPluginPreset();
    else
        current.PrevPluginPreset();
    end
    show(current.Name.value, kompleteKontrolS61Controls.PresetText());
end

local function setAutomation(automation)
    mpc.project.GlobalAutomationFilterType.value = automation;
    show("Automation", automation);
end

-- Switch Mute or Solo off on all tracks, submixes, returns and outputs.
local function clearAll(what)
    local cleared = 0;
    for _, tracks in ipairs({ mpc.tracks.normalTracks, mpc.tracks.masterTracks }) do
        for index = 0, tracks.Count.value - 1 do
            if tracks[index][what].value then
                tracks[index][what].value = false;
                cleared = cleared + 1;
            end
        end
    end
    show(what, cleared == 0 and "none was on" or cleared .. " switched off");
end

-- What buttons do while Shift is held, where that is not the MPC's own Shift combination.
local shiftPresses = {
    [playNote] = function() withoutShift(mpc.controlSurface.playStart.Press); end,
    [metroNote] = function()
        local on = not mpc.sequencer.GetCountInEnable();
        mpc.sequencer.SetCountInEnable(on);
        show("Count-in", on and "on" or "off");
    end,
    [arpNote] = function()
        if mpc.engineMode.CurrentPopup.value == "Arpeggiator" then
            mpc.ui.popups.CloseCurrentPopup();
        else
            askFor("Arpeggiator");
        end
    end,
    [autoNote] = function() setAutomation("Off"); end,
    [tools.note] = function() tools.pressed(); end,
    [muteNote] = function()
        usedHeld[muteNote] = true;                       -- letting go must not mute the current track
        clearAll("Mute");
    end,
    [soloNote] = function()
        usedHeld[soloNote] = true;
        clearAll("Solo");
    end,
    [keyModeNote] = function()
        if mpc.tracks.normalTracks.Count.value == 0 then
            show("Add Track", "add the first one on the MPC");       -- the screens stand still
        elseif effects.mpcPopup() ~= "No Popup" then
            show("Add Track", "close the MPC's window first");
        else
            addingTrack = not addingTrack;
        end
    end,
    [loopNote] = arrange.markLoop,
};

-- Rec or Overdub: the option says which one is Rec alone.
local function pressRecord()
    if not sequences.tellsTake() then
        clips.tellTarget();
    end
    if (options.rec == setup.recOverdubs) ~= (held[shiftNote] or false) then
        withoutShift(mpc.controlSurface.overdub.Press);
    elseif held[shiftNote] then
        withoutShift(mpc.controlSurface.record.Press);
    else
        pressing[recordNote] = "record";
        mpc.controlSurface.record.Hold();
    end
end

local function releaseAll()
    if pushHeld then
        pushHeld = false;
        mpc.controlSurface.dataDial.Release();
    end
    for _, button in pairs(pressing) do
        mpc.controlSurface[button].Release();
    end
    pressing = {};
    held = {};
    legendWait = nil;
    if kompleteKontrolS61 ~= nil then
        kompleteKontrolS61.SetFine(false);
    end
end

-- The helper sends turns as 1-63 for that many counts one way and 65-127 for the other way.
------------------------------------------ GRAMMAR --------------------------------------------

-- Jobs of the encoder that belong to a held button, not to a page: the frame leaves the page, the lights
-- stay white. Hold Tempo and turn for an exact tempo, Undo for the history, Quantize for the swing.
--
-- Knobs of the Mixer and Track pages write automation like the MPC's own, while it is on Write and plays:
-- they set the track's Volume, Pan and Send properties (tried in the emulated 3.11; mpc.tracks.SetTrackVolume
-- would not).
--
-- And INPUT and MONITOR of an audio track, on knobs 1 and 4 of the Track page. Scripts have no call for them
-- (SetTrackMonitorState is the MIDI monitor, and changes nothing on an audio track), but the MPC puts both on
-- Q-Links of these names while it shows its Main page with the Q-Links in Screen mode, which is how they
-- start. So a turn asks the MPC for its Main page first, if it shows another one.
-- In a function of its own, because Lua allows 200 local names in each.
(function()

local clearNote = 29;
local lowestTempo, highestTempo = 20, 999;         -- the MPC's own limits
local tempo = {};                          -- from: the tempo before Tempo went down; now: the one set since;
                                           -- fine: steps of 0.1

-- Quantize while it is held: { now = the swing set since, 50-75 }, or nil. The MPC gets the press when it goes up, and only
-- if the encoder was not turned: its window would open at once.
local quantize = nil;
local lowestSwing, highestSwing = 50, 75;
function grammar.holdQuantize()
    quantize = {};
end

local function turnSwing(count)
    local quantiser = mpc.sequencer.quantiser;
    local spread = highestSwing - lowestSwing;
    local now = quantize.now or math.floor(lowestSwing + quantiser.GetSwing() * spread + 0.5);
    quantize.now = math.max(lowestSwing, math.min(now + count, highestSwing));
    slow.swing = (quantize.now - lowestSwing) / spread;
    quantiser.SetSwing(slow.swing);
    show("Swing", quantize.now .. "%");
end

-- The MPC's list of what was done, by name. Undo held and the encoder turned opens it and goes back and forth in it.
local undoWindow = "Undo History";
local history = { ours = false, closing = nil };    -- ours: this opened it; closing: ticks left to close it
local historyTicks = 40;

-- Where the encoder is while one of these buttons is held, or nil.
function grammar.place()
    if kompleteKontrolS61 == nil or mpc.tracks.normalTracks.Count.value == 0 then
        return nil;
    end
    return held[tempoNote] and "tempo" or held[undoNote] and "undo" or held[quantizeNote] and quantize ~= nil and "swing" or nil;
end

-- place -> what the encoder does there: turned, pushed, tilted up or down, tilted left or right.
grammar.jobs = {
    tempo = function() return { "Tempo", tempo.fine and "Steps 1" or "Steps 0.1", "", "" }; end,
    undo = function() return { "Back and forth in the history", "", "", "" }; end,
    swing = function() return { "Swing", "", "", "" }; end,
};

-- What the S61 has to know before the MPC undoes or redoes something.
function grammar.undoes(redo)
    effects.stale, panel.sound.old, sequences.undone = true, true, true;
    instruments.doubt();
    notes.changedElsewhere();
    sequences.undoesMove(redo);
end

-- Undo or Redo goes to the MPC: tell what it does, since the MPC tells it only on its own screen.
function grammar.tellUndo(redo)
    local commands = mpc.commandManager;
    if redo then
        kompleteKontrolS61Controls.ShowMessage("Redo", commands.CanRedo() and "1 step again" or "nothing to redo");
    else
        kompleteKontrolS61Controls.ShowMessage("Undo", commands.CanUndo() and "1 step back" or "nothing to take back");
    end
end

local function turnHistory(count)
    local commands, popup = mpc.commandManager, effects.mpcPopup();
    if effects.isRecording() then
        kompleteKontrolS61Controls.ShowMessage(undoWindow, "not while recording");
        return;
    elseif popup ~= undoWindow then
        if popup ~= "No Popup" then
            kompleteKontrolS61Controls.ShowMessage(undoWindow, "close the MPC's window first");
        elseif history.asked == nil then
            history.ours, history.asked, history.closing = true, historyTicks, nil;
            mpc.engineMode.RequestModeChange(undoWindow);
        end
        return;                                      -- the first click opens it
    end
    for _ = 1, math.min(math.abs(count), 4) do
        local redo = count > 0;
        if redo and not commands.CanRedo() or not redo and not commands.CanUndo() then
            kompleteKontrolS61Controls.ShowMessage(undoWindow, redo and "nothing more to redo" or "nothing more to take back");
            return;
        elseif not redo and instruments.asksUndo() then
            return;                                  -- the MPC can crash on this one: another click means it
        end
        grammar.undoes(redo);
        effects.run(redo and commands.Redo or commands.Undo);
    end
end

function grammar.released(note)
    if note == undoNote and history.ours then
        history.closing = historyTicks;
    elseif note == quantizeNote and quantize ~= nil then
        if quantize.now == nil then
            mpc.controlSurface.tc.Press();
        end
        quantize = nil;
    end
end

local function closeHistory()
    history.asked = history.asked ~= nil and history.asked > 1 and effects.mpcPopup() ~= undoWindow and history.asked - 1 or nil;
    if history.closing == nil then
        return;
    end
    history.closing = history.closing - 1;
    if effects.mpcPopup() == undoWindow then
        if history.closing % 5 == 0 then
            mpc.ui.popups.CloseCurrentPopup();
            history.seen = true;
        end
    elseif history.seen or history.asked == nil then
        if history.seen then
            kompleteKontrolS61Controls.ShowMessage(undoWindow, "closed");
        end
        history = { ours = false };
        return;
    end
    if history.closing <= 0 then
        history = { ours = false };
    end
end

function grammar.pressed(note)
    if note == tempoNote then
        tempo.from, tempo.now = mpc.project.BPM.value, nil;
    end
end

-- Each tick. Clear holds the MPC's Erase, and while the sequence plays that takes the notes of every pad
-- pressed: say so for as long as it is held.
function grammar.tick()
    closeHistory();
    if pressing[clearNote] ~= nil and mpc.sequencer.Playing.value then
        message.text, message.ticks = "Erase is on while Clear is held", 2;
    end
end

function grammar.turn(place, count)
    if place == "undo" then
        turnHistory(count);
        return;
    elseif place == "swing" then
        turnSwing(count);
        return;
    end
    -- The press was also a tap, and with the one before it that can have set a tempo: go on from the tempo
    -- before the press.
    local step = tempo.fine and 0.1 or 1;
    local steps = math.floor((tempo.now or tempo.from or mpc.project.BPM.value) / step + 0.5) + count;
    tempo.now = math.max(lowestTempo, math.min(steps * step, highestTempo));
    mpc.project.BPM.value = tempo.now;
    show("Tempo", string.format("%.1f", tempo.now));
end

-- What to tell after a step to the next or last preset: its name. Scripts cannot step through the presets
-- of the MPC's own synths, so there it says where they are.
function kompleteKontrolS61Controls.PresetText()
    local current = mpc.tracks.currentTrack;
    return instruments.possible() == "plugins" and not instruments.hasPresets() and "presets are in the list"
        or current.PluginPresetName.value;
end

-- What to tell on a track that has none.
function kompleteKontrolS61Controls.NoPresets()
    local kind = mpc.tracks.currentTrack.Type.value;
    if kind == "Drum" or kind == "Keygroup" then
        return kind == "Drum" and "Kits" or "Keygroups", "press Browser";
    end
    return kind == "Send" and "Return" or masterTypes[kind] and kind or kind .. " track", "no presets";
end

local audio = {
    names = { "INPUT", "MONITOR" },
    places = { 10, 11 },                   -- the Q-Links that had them last
    shown = {},                            -- track name -> { INPUT = text, MONITOR = text }, as last read
    lastMonitor = 3,                       -- OFF, IN, AUTO, MERGE: never set another
    waitTicks = 20,                        -- the Main page is there within a few
    tellTicks = 4,
};

-- The Q-Link of that name, or nil while the MPC shows none.
local function audioQLink(which)
    local name = audio.names[which];
    for _, place in ipairs({ audio.places[which], 10, 11, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 13, 14, 15 }) do
        local qlink = mpc.controlSurface.qlinks[place];
        if qlink ~= nil and qlink.TargetName.value == name then
            audio.places[which] = place;
            return qlink;
        end
    end
    return nil;
end

local function audioTrack()
    local track = mpc.tracks.currentTrack;
    return track.Type.value == "Audio" and track.Name.value or nil;
end

local function turnAudio(which, places)
    local qlink, name = audioQLink(which), audioTrack();
    if qlink == nil or name == nil then
        return false;
    end
    local now = math.floor(qlink.GetValue() + 0.5);
    local to = math.max(0, now + places);
    if which == 2 then
        to = math.min(to, audio.lastMonitor);
    end
    if to ~= now then
        qlink.SetValue(to);                              -- past the last input the MPC keeps the last one
    end
    -- The MPC names the new value a moment later: followAudio tells it then.
    audio.tell = { which = which, was = to ~= now and qlink.ValueString.value or nil, ticks = audio.tellTicks };
    return true;
end

-- Knob 1 or 4 of the Track page turned on an audio track. which: 1 = INPUT, 2 = MONITOR.
function kompleteKontrolS61Controls.TurnAudio(which, places)
    local name = audioTrack();
    if name == nil or turnAudio(which, places) then
        audio.waiting = nil;
    elseif audio.waiting ~= nil and audio.waiting.name == name and audio.waiting.which == which then
        return;                                          -- the first turn goes on when the Main page is there
    else
        -- A value that the screens have not shown yet is only read: nobody changes what he cannot see.
        local known = audio.shown[name] ~= nil and audio.shown[name][audio.names[which]] ~= nil;
        audio.waiting = { name = name, which = which, places = known and places or 0, ticks = audio.waitTicks };
        if mpc.engineMode.CurrentMode.value ~= "Main Mode" then
            askFor("Main Mode");
        end
    end
end

-- INPUT or MONITOR of the current track for the screens: its name and value, or nothing if it is no audio
-- track. The value is empty until the MPC has shown it once.
function kompleteKontrolS61Controls.AudioKnob(which)
    local name = audioTrack();
    if name == nil or not effects.connected then
        return "", "";
    end
    local text = audio.shown[name] ~= nil and audio.shown[name][audio.names[which]] or "";
    return audio.names[which], which == 1 and (string.gsub(text, "^Input ", "")) or string.upper(text);
end

function grammar.renamed(was, now)
    audio.shown[now], audio.shown[was] = audio.shown[was], nil;
    if audio.waiting ~= nil and audio.waiting.name == was then
        audio.waiting.name = now;
    end
end

-- What was read of tracks that are gone.
function grammar.forgetOld()
    if next(audio.shown) == nil then
        return;
    end
    local kept = {};
    for i = 0, mpc.tracks.normalTracks.Count.value - 1 do
        local name = mpc.tracks.normalTracks[i].Name.value;
        kept[name] = audio.shown[name];
    end
    audio.shown = kept;
end

-- Each tick while the Track page shows an audio track: read both, and make a turn that had to wait.
function grammar.followAudio()
    local name = audioTrack();
    local waiting = audio.waiting;
    if name == nil then
        audio.waiting, audio.tell = nil, nil;
        return;
    end
    for which = 1, 2 do
        local qlink = audioQLink(which);
        if qlink == nil then
            break;                                       -- another screen, or the Q-Links are in another mode
        end
        audio.shown[name] = audio.shown[name] or {};
        audio.shown[name][audio.names[which]] = qlink.ValueString.value;
        local tell = audio.tell;
        if tell ~= nil and tell.which == which then
            tell.ticks = tell.ticks - 1;
            if qlink.ValueString.value ~= tell.was or tell.ticks <= 0 then
                audio.tell = nil;
                show(name, (which == 1 and "" or "Monitor ") .. qlink.ValueString.value);
            end
        end
    end
    if waiting == nil then
        return;
    elseif waiting.name ~= name or turnAudio(waiting.which, waiting.places) then
        audio.waiting = nil;
    elseif display.isSwitching() then
        return;
    elseif waiting.ticks == audio.waitTicks // 2 and mpc.engineMode.CurrentMode.value == "Main Mode" then
        waiting.ticks = waiting.ticks - 1;
        display.toScreenMode(function() return audioQLink(waiting.which) ~= nil; end);
    else
        waiting.ticks = waiting.ticks - 1;
        if waiting.ticks <= 0 then
            audio.waiting = nil;
            show(name, mpc.engineMode.CurrentMode.value == "Main Mode" and "set the Q-Links to Screen mode" or "needs the MPC's Main page");
        end
    end
end

function grammar.push(place)
    if place ~= "tempo" then
        return;
    end
    tempo.fine = not tempo.fine;
    show("Tempo", tempo.fine and "steps of 0.1" or "steps of 1");
end

end)();

local function countsFrom(value)
    return value >= 64 and value - 128 or value;
end

local wakesFirst = { setup = true, notes = true, fxlist = true, plugins = true, keygroups = true, kits = true, types = true, remove = true, tracks = true, tools = true, correct = true,
    track = true, qlinks = true, effects = true, settings = true, arrange = true, sequences = true, song = true };
local legendTicks = 10;                                  -- half a second

--------------------- Called from kompleteKontrolS61 -------------------

-- Ask the helper to take over the keyboard's controls, or to give them back.
function kompleteKontrolS61Controls.TakeControls(on)
    kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. (on and "\1" or "\2"), helperPortIndex);
end

-- The keyboard sends its keys as played, and Full Level is for pads only. So while Fixed Velocity is on,
-- the keys' own notes come to a script instead of the track, and the helper plays them again at one velocity.
-- It asks for them (swallowCC) once no key is down, and plays when it hears that they are taken.
function fullLevel.send()
    local velocity = fullLevel.full and 127 or fullLevel.half and 64 or 0;
    kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. "\8" .. string.char(velocity), helperPortIndex);
end

function fullLevel.swallow(on)
    if kompleteKontrolS61 == nil or kompleteKontrolS61.SwallowKeys == nil then return; end
    kompleteKontrolS61.SwallowKeys(on);
    if on then
        kompleteKontrolS61Controls.midiOut.SendMIDISysex(helperId .. "\8\2", helperPortIndex);
    end
end

--------------------------- REQUIRED FUNCTIONS -------------------------
---------------------------- Called from MPC ---------------------------

function kompleteKontrolS61Controls.HandleMIDINoteOn(channel, note, velocity)
    local place = encoder.place();
    local onlyWakes = idle and wakesFirst[place];        -- the encoder must not change what is not on screen
    display.wake();
    display.wakeMpc();
    legendWait = note == shiftNote and next(held) == nil and next(touched) == nil and strip == nil and legendTicks or nil;
    if note >= firstTouchNote and note <= lastTouchNote then
        touchKnob(lastTouchNote - note, true);
        return;
    end
    held[note] = true;
    grammar.pressed(note);
    clips.undoTicks = note == undoNote and 2 * askedTicks or clips.undoTicks;
    if note == shiftNote and kompleteKontrolS61 ~= nil then
        kompleteKontrolS61.SetFine(true);
    end
    if instruments.blocks(note) then
        usedHeld[note] = true;                           -- so that letting go of M or S does nothing
        updateLights();
        return;
    end
    if onlyWakes and (note == pushNote or cursorNotes[note] ~= nil) or sequences.asksFirst(note) then
        updateLights();
        return;
    end
    sequences.undone = sequences.undone or note == undoNote;
    if note == recordNote or note == playNote then
        sequences.beforeTake(note == recordNote);
    end
    if addingTrack and trackNotes[note] == nil and note ~= shiftNote and note ~= keyModeNote and note ~= encoderTouchNote then
        addingTrack = false;                             -- the encoder and the other buttons close it
        if place == "adding" and (note == pushNote or cursorNotes[note] ~= nil) then
            updateLights();
            return;
        end
    end
    if panel.isOpen() and (screenButtons[note] and note ~= panel.note or modeButtons[note] ~= nil or note == setup.note) then
        -- They open something else. Setup and the Browser's list are the S61's own, so the MPC goes back.
        local own = note == setup.note or note == instruments.browserNote and not held[shiftNote];
        instruments.settling = own and 60 or 0;          -- it takes the MPC a while
        panel.leave(own);
    elseif panel.isOpen() and held[shiftNote] and (note == tools.note or note == keyModeNote) then
        panel.leave(note == tools.note);                 -- another screen would close Add Track
    end
    if tools.open and (screenButtons[note] or modeButtons[note] ~= nil or pageNotes[note] ~= nil) then
        tools.close();                                   -- it would cover what they open
        sequences.endVisit();
    end
    local notesWereOpen = notes.open;
    if notes.open and (screenButtons[note] or modeButtons[note] ~= nil or note == instruments.browserNote or
        note == keyModeNote and held[shiftNote]) then
        notes.show(false);
    end
    if held[shiftNote] and note == keyModeNote and effects.open then
        effects.close();
    end
    if note == instruments.browserNote and held[shiftNote] or note == 28 or note == 11 then
        sequences.leave();                               -- a screen of the MPC
    end
    if note == mixer.note and mixer.press() or note == panel.note and mixer.pressPlugIn() then
        usedHeld[muteNote], usedHeld[soloNote] = true, true;               -- letting go must not mute the new track
    elseif note == panel.note and not held[shiftNote] and panel.pressed() then
        setup.open = false;
    elseif held[shiftNote] and shiftPresses[note] ~= nil then
        shiftPresses[note]();
    elseif note == undoNote and not held[shiftNote] and panel.sound.undoPad() then
        effects.stale = true;
    elseif note == undoNote and not held[shiftNote] and notes.undo() then
        effects.stale = true;
    elseif note == undoNote and not held[shiftNote] and instruments.undo() then
        effects.stale = true;
    elseif note == undoNote and not held[shiftNote] and instruments.asksUndo() then
        effects.stale = true;
    elseif note == recordNote then
        pressRecord();
    elseif note == pushNote then
        pushEncoder();
    elseif cursorNotes[note] ~= nil then
        tiltEncoder(note);
    elseif note == fullLevelNote then
        -- Not held: that would open the MPC's setting for a level of your own.
        local which = pressing[shiftNote] ~= nil and "half" or "full";
        fullLevel[which] = not fullLevel[which];
        mpc.controlSurface.fullLevel.Press();
        fullLevel.send();
    elseif note == instruments.browserNote and not held[shiftNote] and kompleteKontrolS61 ~= nil and
        mpc.tracks.normalTracks.Count.value > 0 then
        if not instruments.browse() then
            setup.open = false;
            toggleMode("Browser");
        end
    elseif mpcButtons[note] ~= nil then
        if note == undoNote then                         -- Undo of something else, or Redo
            grammar.tellUndo(held[shiftNote]);
            grammar.undoes(held[shiftNote]);
        end
        if note == 28 and not held[shiftNote] and mpc.engineMode.CurrentMode.value == "Main Mode" and buttonView() == nil then
            kompleteKontrolS61.GoToPage(1);              -- the MPC is there already: the S61 comes along
        end
        setup.open = setup.open and not screenButtons[note];
        asked = not screenButtons[note] and asked or nil;
        if note == quantizeNote and not held[shiftNote] then
            grammar.holdQuantize();
        elseif note ~= shiftNote or shiftWait == 0 or not shiftByTimer then
            pressing[note] = mpcButtons[note][1];
            mpc.controlSurface[pressing[note]].Hold();
            if note == shiftNote then
                shiftWait = shiftWaitTicks;
                shiftByTimer = false;
            end
        end                                              -- else the timer presses it soon
    elseif modeButtons[note] ~= nil then
        local screen = setup.screenOf(modeButtons[note], held[shiftNote]);
        if sequences.button(screen) then
            setup.open = false;                          -- one of its pages came or went
        elseif screen == "Clip Matrix" then
            clips.pressed();
        elseif screen == "Grid View" then
            -- The S61's own page of the same notes comes and goes with it.
            local isIt = mpc.engineMode.CurrentMode.value == screen;
            if isIt == (notesWereOpen == true) then
                toggleMode(screen);
            end
            notes.show(not notesWereOpen);
        elseif screen == "Arrange" and mpc.engineMode.CurrentMode.value == screen and not clips.shown and not setup.open and
            kompleteKontrolS61 ~= nil and knobPages[(kompleteKontrolS61.GetPage())] ~= "arrange" then
            kompleteKontrolS61.ShowArrange(true);        -- a page button had left it
        elseif (screen ~= "Track Mixer" or not clips.toMixer()) and (not setup.open or not clips.shows(screen)) then
            toggleMode(screen);
        end
        setup.open = false;
    elseif note == setup.note then
        setup.pressed();
    elseif trackNotes[note] ~= nil then
        pressTrack(trackNotes[note], note);
    elseif presetNotes[note] ~= nil then
        stepPreset(presetNotes[note]);
    elseif pageNotes[note] ~= nil then
        if buttonView() ~= nil and buttonView() == sequences.open then
            if held[shiftNote] then
                sequences.showOthers(pageNotes[note]);
            else
                sequences.open = nil;                    -- back to the page before it
            end
        elseif kompleteKontrolS61 ~= nil and held[shiftNote] then
            kompleteKontrolS61.StepTrackGroup(pageNotes[note]);
        elseif buttonView() == "setup" then
            setup.showTab(setup.tab + pageNotes[note]);
        elseif buttonView() == "notes" then
            notes.show(false);                           -- back to the page before it
        elseif mirror.shown() then
            mirror.stepPage(pageNotes[note]);
        elseif mirror.screen.isOpen() then
            mirror.screen.stepPage(pageNotes[note]);
        elseif panel.isOpen() then
            panel.pageStepped(pageNotes[note]);
        elseif kompleteKontrolS61 ~= nil then
            kompleteKontrolS61.PageStepped(pageNotes[note]);
            clips.pageStepped();
        end
    elseif note == muteNote or note == soloNote then
        usedHeld[note] = nil;                            -- see HandleMIDINoteOff
    elseif note == loopNote then
        mpc.sequencer.Loop.value = not mpc.sequencer.Loop.value;
    elseif note == metroNote then
        mpc.sequencer.MetronomeEnabled.value = not mpc.sequencer.MetronomeEnabled.value;
    elseif note == arpNote then
        slow.arp = not touchStrip.arpeggiatorOn();
        touchStrip.setArpeggiatorOn(slow.arp);
    elseif note == autoNote then
        setAutomation(mpc.project.GlobalAutomationFilterType.value == "Read" and "Write" or "Read");
    elseif note == keyModeNote then
        keyLights.toggle();
    end
    updateLights();
end

function kompleteKontrolS61Controls.HandleMIDINoteOff(channel, note, velocity)
    if note >= firstTouchNote and note <= lastTouchNote then
        touchKnob(lastTouchNote - note, false);
        return;
    end
    if note == shiftNote then
        legendWait = nil;
        if kompleteKontrolS61 ~= nil then
            kompleteKontrolS61.SetFine(false);
        end
    end
    if (note == muteNote or note == soloNote) and held[note] and not usedHeld[note] then
        -- M or S alone is for the current track. With F1-F8 it was for another one.
        toggleTrack(kompleteKontrolS61 ~= nil and kompleteKontrolS61.CurrentTrack() or nil, note == muteNote and "Mute" or "Solo");
    end
    if note == pushNote then
        mirror.touch(false);
        if pushHeld then
            pushHeld = false;
            mpc.controlSurface.dataDial.Release();
        end
    elseif pressing[note] ~= nil then
        mpc.controlSurface[pressing[note]].Release();
        pressing[note] = nil;
    end
    held[note] = nil;
    grammar.released(note);
    updateLights();
end

function kompleteKontrolS61Controls.HandleMIDICC(channel, cc, value)
    if cc == keyCC then
        display.wake();
        keyLights.keyPressed(value);
        if kompleteKontrolS61 ~= nil and kompleteKontrolS61.KeyHeard ~= nil then kompleteKontrolS61.KeyHeard(); end
        notes.keyPressed(value);
        return;
    elseif cc >= firstOptionCC and cc <= lastOptionCC then
        setup.load(cc - firstOptionCC + 1, value);
        return;
    elseif cc == optionsSentCC then
        setup.allSent(value);
        return;
    elseif cc == fullLevel.swallowCC then
        fullLevel.swallow(value > 0);
        return;
    elseif cc == effectsCC then
        if value == keyLights.firstAnswer or value == keyLights.firstAnswer + 1 then
            keyLights.scaleAnswered(value);
        elseif value == display.resolution or value == display.resolution + 1 then
            display.pulsesPerTick = value == display.resolution and pulsesPerTick or 1;
        elseif value >= mirror.firstAnswer then
            mirror.answered(value - mirror.firstAnswer);
        elseif panel.answered(value) then
            return;
        elseif value >= tools.firstAnswer then
            tools.answered(value);
        elseif value >= 75 and value <= 77 then
            tools.folderAnswered(value);
        elseif value == sequences.answer then
            sequences.answered();
        elseif value >= notes.firstAnswer then
            notes.answered(value);
        elseif value >= firstInstrumentsAnswer then
            instruments.answered(value);
        else
            effects.answered(value);
        end
        return;
    end
    local onlyWakes = idle and wakesFirst[encoder.place()];
    display.wake();
    display.wakeMpc();
    legendWait = nil;
    if cc == encoderCC and onlyWakes then
        return;
    elseif cc == encoderCC then
        turnEncoder(countsFrom(value));
    elseif kompleteKontrolS61 == nil then
        return;
    elseif cc == takenOverCC then
        kompleteKontrolS61.SetTakenOver(value > 0);
        fullLevel.swallow(false);                        -- a helper that just started plays no notes yet
        fullLevel.send();
        effects.reset();
        instruments.reset();
        panel.reset();
        notes.reset();
        tools.reset();
        sequences.reset();
        effects.connected = value > 0;
        engine.startRest();
        kompleteKontrolS61.SetSpeed(setup.speed());
        addingTrack = false;
        display.resolutionFor = nil;
        keyLights.askSoon();
        display.sendTextsAgain();
        sentLights = {};
        keyLights.sendAgain();
        sentStrip = nil;
        touchStrip.finish();
        lastMode = nil;                                  -- a script that just started has no view
        if value == 0 then
            -- Unplugged: the releases that follow are not taps on M or S.
            usedHeld[muteNote], usedHeld[soloNote] = true, true;
        end
    elseif cc >= firstKnobCC and cc <= lastKnobCC and
        (instruments.open or tools.open or panel.isOpen() and (not panel.isThere() or panel.isSettling())) then
        return;                                          -- the screens do not show what it would change
    elseif cc >= firstKnobCC and cc <= lastKnobCC and mirror.takesKnob(cc - firstKnobCC) then
        mirror.turn(cc - firstKnobCC, countsFrom(value));
    elseif cc >= firstKnobCC and cc <= lastKnobCC and buttonView() == "notes" then
        notes.knobTurned(cc - firstKnobCC, countsFrom(value));
    elseif cc >= firstKnobCC and cc <= lastKnobCC and buttonView() ~= nil and buttonView() == sequences.open then
        sequences.knobTurned(cc - firstKnobCC, countsFrom(value));
    elseif cc >= firstKnobCC and cc <= lastKnobCC and panel.ownKnobs() ~= nil then
        lastKnob = nil;                                  -- the touch strip moves Q-Links only
        panel.sound[panel.ownKnobs() .. "Turned"](cc - firstKnobCC, countsFrom(value));
    elseif cc >= firstKnobCC and cc <= lastKnobCC and panel.isSound() and
        panel.sound.turnKept(cc - firstKnobCC, (kompleteKontrolS61.GetKnob(cc - firstKnobCC)), countsFrom(value)) then
        lastKnob = nil;
    elseif cc >= firstKnobCC and cc <= lastKnobCC then
        rememberKnob(cc - firstKnobCC);
        kompleteKontrolS61.KnobTurned(lastKnob, countsFrom(value));
    elseif cc == stripCC then
        touchStrip.touched(value);
    end
end

function kompleteKontrolS61Controls.HandleMIDISysex(sysexChars)
end

-- Each part of a tick by itself, so that an error in one does not stop the others. The MPC's log gets it once.
function grammar.safely(run)
    local ok, problem = pcall(run);
    if not ok and problem ~= grammar.problem then
        grammar.problem = problem;
        print("kompleteKontrolS61Controls ERROR: " .. tostring(problem));
    end
end

function kompleteKontrolS61Controls.HandleTimer()
    engine.tick, engine.inTick = engine.tick + 1, true;
    message.ticks = math.max(0, message.ticks - 1);
    display.sinceProgress = math.max(0, display.sinceProgress - 1);
    if mpc.engineMode.CurrentPopup.value == "Progress" then
        display.sinceProgress = 3;
        keyLights.askSoon();
        grammar.safely(display.updateProgress);
        tools.sawProgress();
        if effects.mpcPopup() == "Progress" and instruments.calm == 0 then
            if mpc.commandManager.NumCommands() == 0 then
                instruments.known = {};                  -- it can be another project
            else
                instruments.doubt();                     -- not one of our own
            end
        end
        engine.inTick = false;
        return;
    end
    tools.progress = 0;                                  -- ticks that the MPC has shown "Progress"
    if engine.rests(effects.connected) then
        engine.inTick = false;
        return;
    end
    grammar.safely(grammar.tick);
    grammar.safely(display.followSwitch);
    if legendWait ~= nil then
        legendWait = math.max(0, legendWait - 1);
    end
    grammar.safely(checkAsked);
    grammar.safely(clips.tick);
    grammar.safely(instruments.followNames);
    if tools.opening() ~= nil and (mpc.tracks.normalTracks.Count.value == 0 or mpc.engineMode.CurrentPopup.value == "No Popup") then
        grammar.safely(display.updateStart);
    elseif kompleteKontrolS61 ~= nil and mpc.tracks.normalTracks.Count.value > 0 then
        grammar.safely(display.followMode);
        if strip ~= nil then
            grammar.safely(function() touchStrip.move(false); end);
        end
        grammar.safely(display.readSlowValues);
        grammar.safely(display.update);
        grammar.safely(keyLights.follow);
        display.sendTexts(messagesPerTick - (keyLights.update() and 1 or 0) - (touchStrip.updateLights() and 1 or 0));
    else
        setup.open = false;
        addingTrack = false;
        grammar.safely(tools.tickAtStart);
        if tools.atStart or tools.isAsked() then
            grammar.safely(display.updateStart);
        end
    end
    holdShiftAgain();
    grammar.safely(effects.tick);
    grammar.safely(instruments.tick);
    if kompleteKontrolS61 ~= nil and mpc.tracks.normalTracks.Count.value > 0 then
        grammar.safely(instruments.tickNames);
    end
    if kompleteKontrolS61 ~= nil then
        grammar.safely(panel.tick);
    end
    grammar.safely(notes.tick);
    grammar.safely(tools.tick);
    if kompleteKontrolS61 ~= nil and mpc.tracks.normalTracks.Count.value > 0 then
        grammar.safely(sequences.tick);
    end
    addTrackWait = math.max(0, addTrackWait - 1);
    readRecording();
    setup.saveAgain();
    updateLights();
    engine.inTick = false;
end

function kompleteKontrolS61Controls.OnLoad()
    releaseAll();
    usedHeld = {};
    addingTrack = false;
    modeBefore = nil;
    modeOpened = nil;
    sentLights = {};
    texts, sentTexts, newTexts = {}, {}, {};
    slow = {};
    barKnobs = {};
    shownQLinks = {};
    presetsFor = nil;
    popupFor = nil;
    lastMode = nil;
    touched = {};
    focus = nil;
    lastKnob = nil;
    message.ticks = 0;
    asked = nil;
    fullLevel.full, fullLevel.half = nil, nil;
    pulsesPerBeat = pulsesPerQuarter;
    pulsesPerBar = 4 * pulsesPerBeat;
    clipRow = 0;
    rowsBefore = 0;
    keyLights.reset();
    strip = nil;
    sentStrip = nil;
    setup.reset();
    effects.reset();
    instruments.reset();
    panel.reset();
    clips.reset();
    notes.reset();
    arrange.reset();
    tools.reset();
    sequences.reset();
    display.resetSwitch();
    display.wake();

    local aperture = kompleteKontrolS61Controls.clipMatrixAperture;
    aperture.SetFollowsTUI(false);
    aperture.SetFollowsTUIActiveMatrix(false);
    aperture.SetColumns(clipColumns);
    aperture.SetRows(clipRows);
    aperture.SetLabel("S61");

    for cc = encoderCC, fullLevel.swallowCC do
        kompleteKontrolS61Controls.mappings.script.AddCCToScript(channel, cc);
    end
    for cc = firstOptionCC, optionsSentCC do
        kompleteKontrolS61Controls.mappings.script.AddCCToScript(channel, cc);
    end
    for note = firstNote, lastNote do
        kompleteKontrolS61Controls.mappings.script.AddNoteToScript(channel, note);
    end

    updateLights();
    engine.kept, engine.readAt, engine.run = {}, {}, {};
    engine.startHearing();
    engine.startRest();
    kompleteKontrolS61Controls.timer.Start(timerMs);
    show("Buttons and encoder connected");

    if kompleteKontrolS61 ~= nil and kompleteKontrolS61.HelperConnected ~= nil then
        kompleteKontrolS61.HelperConnected();
    end
end

function kompleteKontrolS61Controls.OnUnload()
    kompleteKontrolS61Controls.timer.Stop();
    engine.stopHearing();
    kompleteKontrolS61Controls.clipMatrixAperture.Hide();
    touchStrip.finish();
    panel.reset();
    releaseAll();
    kompleteKontrolS61Controls.TakeControls(false);      -- also turns the lights off

    for note = firstNote, lastNote do
        kompleteKontrolS61Controls.mappings.script.RemoveNoteToScript(channel, note);
    end
    for cc = encoderCC, fullLevel.swallowCC do
        kompleteKontrolS61Controls.mappings.script.RemoveCCToScript(channel, cc);
    end
    for cc = firstOptionCC, optionsSentCC do
        kompleteKontrolS61Controls.mappings.script.RemoveCCToScript(channel, cc);
    end
end
