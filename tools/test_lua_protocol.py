"""Verification suite for Lua Phase 1 protocol, transport, and MPC adapter.

Cross-checks Lua 5.4 wire output byte-for-byte against an independent Python
reference implementation, checks C header enum alignment with helper/protocol.h,
runs positive and negative-space Lua runtime tests, and enforces TigerStyle /
MPC OS 3.11 static constraints.
"""

from __future__ import annotations

import json
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Final

REPO_ROOT: Final[Path] = Path(__file__).resolve().parent.parent
LUA_DIR: Final[Path] = REPO_ROOT / "lua"
C_PROTOCOL_HEADER: Final[Path] = REPO_ROOT / "helper" / "protocol.h"
LUA_FILES: Final[tuple[Path, ...]] = (
    LUA_DIR / "protocol.lua",
    LUA_DIR / "layouts.lua",
    LUA_DIR / "transport_midi.lua",
    LUA_DIR / "mpc_adapter.lua",
    REPO_ROOT / "kompleteKontrolS61.lua",
)

SYSEX_START: Final[int] = 0xF0
SYSEX_END: Final[int] = 0xF7
HEADER_PREFIX: Final[bytes] = bytes((0xF0, 0x7D, 0x53, 0x36, 0x31))
PROTOCOL_VERSION: Final[int] = 0x01
PAYLOAD_BYTES_MAX: Final[int] = 512
PACKED_BYTES_MAX: Final[int] = 586
SYSEX_BYTES_MIN: Final[int] = 8
SYSEX_BYTES_MAX: Final[int] = 594
CC_FRAME_START: Final[int] = 114
CC_FRAME_DATA: Final[int] = 115
CC_FRAME_END: Final[int] = 116
CC_CHANNEL: Final[int] = 0
LINE_COLS_MAX: Final[int] = 100
FUNCTION_LINES_MAX: Final[int] = 70
SUBPROCESS_TIMEOUT_SECONDS: Final[int] = 15

MSG_TYPES: Final[dict[str, int]] = {
    "MSG_HELLO": 0x10,
    "MSG_PING": 0x11,
    "MSG_PONG": 0x12,
    "MSG_STATE_TRACK": 0x13,
    "MSG_STATE_TRANSPORT": 0x14,
    "MSG_STATE_MIXER": 0x15,
    "MSG_STATE_QLINK": 0x16,
    "MSG_CMD_TRACK_PARAM": 0x17,
    "MSG_CMD_LAUNCH_CLIP": 0x18,
    "MSG_CMD_PRESS_BUTTON": 0x19,
    "MSG_CMD_ROTATE_QLINK": 0x1A,
    "MSG_SETUP_OPTION_SET": 0x1B,
    "MSG_SETUP_OPTIONS_SYNC": 0x1C,
    "MSG_STATE_FX_SLOT": 0x20,
    "MSG_STATE_FX_PRESETS": 0x21,
    "MSG_STATE_LIST": 0x22,
    "MSG_STATE_SOUND_KNOB": 0x23,
    "MSG_STATE_TIMELINE": 0x24,
    "MSG_STATE_NOTE": 0x25,
    "MSG_STATE_SEQUENCE": 0x26,
    "MSG_STATE_SONG": 0x27,
    "MSG_STATE_CLIP": 0x28,
    "MSG_STATE_KEY_LIGHTS": 0x29,
    "MSG_CMD_STRIP_ACTION": 0x2A,
    "MSG_CMD_EFFECTS_RPC": 0x2B,
    "MSG_CMD_WINDOW_ACTION": 0x2C,
    "MSG_CMD_SELECT_TRACK": 0x2D,
    "MSG_STATE_TRACK_META": 0x2E,
    "MSG_CMD_NAV_DIAL": 0x2F,
    "MSG_CMD_NAV_BUTTON": 0x30,
    "MSG_STATE_POPUP_BUTTONS": 0x31,
    "MSG_CMD_POPUP_BUTTON": 0x32,
    "MSG_STATE_ENGINE_MODE": 0x33,
    "MSG_CMD_SWALLOW_KEYS": 0x34,
    "MSG_STATE_SWALLOW_KEYS": 0x35,
    "MSG_CMD_CLIP_TOOL": 0x36,
    "MSG_STATE_TIME_SIGNATURE": 0x37,
}

LUA_TEST_HELPERS: Final[str] = """
local function from_hex(hex_str)
    return (hex_str:gsub("..", function(cc)
        return string.char(tonumber(cc, 16))
    end))
end

local function to_hex(raw)
    local out = {}
    for i = 1, #raw do
        out[i] = string.format("%02x", string.byte(raw, i))
    end
    return table.concat(out)
end
"""

# Strict allowlist of every legitimate `mpc.*` path, derived from the mpc-sdk skill's
# api-reference.md (MPC 3.11, SDK 1.0):
#   <skill>/references/sdk/features/code/midi-controller-scripts/docs/api-reference.md
#
# Each mock `mpc` table built below is wrapped with mpc_strict(...) right after it is
# built. Wrapping does two things: it immediately rejects any field name already baked
# into the table literal that is not in MPC_STRICT_SCHEMA (construction-time scan), and
# it attaches a metatable so that *reading* any further unknown field also raises
# instead of silently returning nil. Legitimate fields that a given mock simply does not
# define still read as nil, exactly as before -- only names absent from the real API are
# rejected. To extend the allowlist for a newly documented mpc.* member, add it to the
# matching list below; do not add a name here to silence a failure without first
# confirming it against api-reference.md.
LUA_STRICT_MPC_LIB: Final[str] = """
local MPC_STRICT_SCHEMA = {
    root = {
        "IsStandalone", "IsDesktop", "Help",
        "sequencer", "project", "tracks", "engineMode", "commandManager", "ui",
        "features", "clipMatrixAperture", "clipMatrix", "masterClipMatrix",
        "currentSequence", "song", "controlSurface", "force", "samples", "exporter",
        "filesystem", "engine", "tui", "stepSequencerControl", "modeMenu",
    },
    sequencer = {
        "Playing", "RecordState", "OverdubState", "Loop", "MetronomeEnabled", "GetBPM",
        "Help", "PlayheadPosition", "SetCountInEnable", "GetCountInEnable",
        "GetLoopStart", "GetEndOrLoop", "GetTCPeriod", "JumpToPulse", "JumpToSample",
        "JumpToBeginning", "JumpToEnd", "JumpByBar", "JumpByBeat", "JumpByPulse",
        "JumpByEvent", "IsPlaying", "IsRecording", "Play", "PlayStart", "TogglePlay",
        "TogglePlayStart", "Stop", "Record", "Overdub", "RecordOff", "Locate",
        "StepBack", "StepForward", "BarBack", "BarForward", "EventBack", "EventForward",
        "SequenceStart", "SequenceEnd", "SetBPM", "quantiser", "arpeggiator",
        "recorderProperties",
    },
    quantiser = {
        "Enabled", "GetSwing", "SetSwing", "GetShift", "SetShift", "GetWindow",
        "SetWindow", "GetStrength", "SetStrength", "SetTimeDivision", "GetTimeDivision",
        "Help",
    },
    arpeggiator = {
        "GetEnabled", "SetEnabled", "GetAction", "SetAction", "GetLatch", "SetLatch",
        "GetArpIndex", "SetArpIndex", "GetRhythmIndex", "SetRhythmIndex",
        "GetPatternIndex", "SetPatternIndex", "GetVelocity", "SetVelocity",
        "GetAftertouchAction", "SetAftertouchAction", "GetNoteLength", "SetNoteLength",
        "GetAccentVelocity", "SetAccentVelocity", "GetNonAccentVelocity",
        "SetNonAccentVelocity", "GetSwing", "SetSwing", "GetVariation", "SetVariation",
        "GetOctaves", "SetOctaves", "GetAccentProbability", "SetAccentProbability",
        "GetNonAccentProbability", "SetNonAccentProbability", "GetSustainPedalLatches",
        "SetSustainPedalLatches", "GetLatchMode", "SetLatchMode", "Help",
    },
    recorderProperties = { "EnablePunchIn", "SetPunchInStartBBP", "SetPunchInEndBBP", "Help" },
    project = {
        "GlobalAutomationFilterType", "BPM", "New", "Load", "LoadTrack", "LoadSequence",
        "Save", "ImportMpc2ProjectToClips", "ImportMpc2ProjectToSequences", "SaveTrack",
        "SaveTrackFXRack", "AdvanceGlobalAutomationFilterType", "Help",
    },
    tracksRoot = {
        "Count", "CreateTrack", "RemoveAll", "Remove", "Size", "SizeNormalTracks",
        "SizeMasterTracks", "SizeMidiTracks", "SizeNonMidiTracks", "SetCurrentTrack",
        "GetCurrentTrackName", "IsTrackAudio", "IsTrackInstrument", "IsTrackMaster",
        "IsTrackPadBased", "IsTrackMidiTriggered", "IsTrackMixable",
        "TrackSupportsSampleEditProgram", "TrackSupportsLayers",
        "TrackSupportsSixteenLevels", "TrackAllNotesOff", "SetTrackMuteGroupIndex",
        "GetTrackMuteGroupIndex", "SetTrackCVPort", "GetTrackCVPort",
        "SetTrackGatePort", "GetTrackGatePort", "SetTrackVelocityScale",
        "GetTrackVelocityScale", "SetTrackColour", "GetTrackColour",
        "SetTrackPadsFollowTrackColour", "GetTrackPadsFollowTrackColour",
        "SetTrackSkipFromRowLaunch", "GetTrackSkipFromRowLaunch",
        "SetTrackMidiBankEnable", "GetTrackMidiBankEnable", "SetTrackMidiBankMsb",
        "GetTrackMidiBankMsb", "SetTrackMidiBankLsb", "GetTrackMidiBankLsb",
        "SetTrackMidiProgramNumberEnable", "GetTrackMidiProgramNumberEnable",
        "SetTrackMidiProgramNumber", "GetTrackMidiProgramNumber", "SetTrackVolume",
        "GetTrackVolume", "SetTrackPan", "GetTrackPan", "SetTrackInputPort",
        "GetTrackInputPort", "SetTrackInputChannel", "GetTrackInputChannel",
        "SetTrackOutputPort", "GetTrackOutputPort", "SetTrackOutputChannel",
        "GetTrackOutputChannel", "SetTrackMonitorState", "GetTrackMonitorState",
        "SetTrackRecordArmed", "GetTrackRecordArmed", "SetTrackTransposition",
        "GetTrackTransposition", "SetSendLevel", "GetSendLevel", "SetMute", "GetMute",
        "SetSolo", "GetSolo", "GetSoloMute", "GetHasAutomation",
        "SetAutomationFilterType", "GetAutomationFilterType", "GetTrackLengthType",
        "GetTrackIndependentLength", "SetTrackIndependentLength",
        "SetGlobalInsertEnabled", "GetGlobalInsertEnabled", "SetInsertEnabled",
        "GetInsertEnabled", "ResetTrackChannelStrip", "currentTrack", "normalTracks",
        "masterTracks", "Help",
    },
    -- Union of mpc.tracks.currentTrack members and normalTracks[i]/masterTracks[i]
    -- entry members. The test suite reuses one Lua table as both views of "a track",
    -- so the two real, slightly different schemas are merged rather than tracked
    -- separately (which the tests could never jointly satisfy).
    track = {
        "Name", "Colour", "Type", "Volume", "VolumeDB", "PluginPresetName",
        "PluginPresetIndex", "Index", "Next", "Previous", "NextPluginPreset",
        "PrevPluginPreset", "GetPluginPresetNamePreview", "currentInstrument", "Pan",
        "Mute", "Solo", "RecArm", "Send1", "Send2", "Send3", "Send4", "Help",
    },
    currentInstrument = { "Volume", "VolumeDB", "Pan", "Index", "Help" },
    engineMode = { "CurrentMode", "CurrentPopup", "RequestModeChange", "Help" },
    commandManager = {
        "Undo", "Redo", "CanUndo", "CanRedo", "UndoToIndex", "NumCommands", "Reset",
        "Help",
    },
    ui = { "ShowTUIFeedback", "popups", "Help" },
    popups = { "GetButtons", "PushButton", "ShowInfoPopup", "CloseCurrentPopup", "Help" },
    features = {
        "EnvelopeFollowersFeatureEnabled", "EnhancedKeygroupsFeatureEnabled",
        "CVModulationFeatureEnabled", "SuperWarpFeatureEnabled", "UseClipWorkflow",
        "Help",
    },
    clipMatrixAperture = {
        "OriginX", "OriginY", "CanMoveLeft", "CanMoveRight", "CanMoveUp", "CanMoveDown",
        "GetColumns", "GetRows", "GetGlobalColumns", "GetGlobalRows", "SetGlobalColumns",
        "SetGlobalRows", "SetMinX", "SetMinY", "GetFollowOffsetX", "GetFollowOffsetY",
        "SetFollowOffsetX", "SetFollowOffsetY", "MoveTo", "MoveToColumn", "MoveToRow",
        "MoveLeft", "MoveRight", "MoveUp", "MoveDown", "BankLeft", "BankRight",
        "BankUp", "BankDown", "IsVisibleColumn", "IsVisibleRow", "IsVisible",
        "ToLocalColumn", "ToLocalRow", "ToGlobalColumn", "ToGlobalRow", "Help",
    },
    clipMatrix = {
        "CreateClip", "HasClip", "SelectClip", "DeleteClip", "EditClip", "CopyClip",
        "TriggerClip", "FlattenClip", "FlattenClipElastique", "GetClipColour",
        "GetClipName", "SetClipName", "SetClipStart", "SetClipEnd", "SetClipLoopStart",
        "SetClipLoopEnd", "ClipIsPlaying", "ClipIsRecording", "ClipIsStopped",
        "AllClipsStopped", "StopAllClips", "CreateDrumTrack", "CreateAudioTrack",
        "CreatePluginTrack", "CreateKeygroupTrack", "CreateMidiTrack", "CreateCVTrack",
        "SelectTrack", "DeleteTrack", "EditTrack", "CopyTrack", "StopTrackClips",
        "GetTrackColour", "GetTrackName", "SetTrackName", "TrackIsPlaying",
        "TrackIsRecording", "TrackIsStopped", "SelectRow", "ClearRow", "DeleteRow",
        "InsertRows", "InsertRowAndCapture", "CopyRow", "TriggerRow",
        "TriggerArrangeTrack", "SetRowColour", "SetRowTempoTrigger",
        "GetSelectedClipColumn", "GetSelectedClipRow", "GetColumns", "GetRows",
        "selectedClip", "Help",
    },
    clipSelected = { "events", "Help" },
    events = {
        "CreateNoteEvent", "CreateAudioEvent", "CreateTrackAutomationEvent",
        "CreateProgramAutomationEvent", "CreateInstrumentAutomationEvent",
        "CreateSequenceTempoChangeEvent", "DeleteEvent", "GetSize",
        "GetAudioEventAtTime", "MoveEvent", "SetEventStart", "SetEventEnd",
        "SplitEvents", "SetAudioMute", "SetAudioVolume", "SetAudioReverse",
        "SetAudioFadeIn", "SetAudioFadeOut", "SetAudioWarpEnabled", "SetEventTempo",
        "SetAudioCoarseTune", "SetAudioFineTune", "SetNote", "SetNoteVelocity",
        "SetNoteOnModifier", "SetNoteRatchet", "SetAutomationValue", "Help",
    },
    currentSequence = { "GetBPM", "SetBPM", "SetCurrentSequence", "events", "Help" },
    song = {
        "SetCurrentSong", "SetName", "PushStep", "InsertStep", "DeleteStep",
        "ModifySequence", "ModifyRepeats", "Clear", "Help",
    },
    controlSurface = {
        "pads", "qlinks", "stepSequencer", "touchStrip", "dataDial",
        "GetAttachedDevice", "Help",
        "main", "menu", "sampler", "programEdit", "programMixer", "seqEdit",
        "sampleEdit", "song", "stepSeq", "nextSeq", "trackMute", "padAssign",
        "project", "noFilter", "sequence", "program", "sample", "fullLevel",
        "browser", "save", "undo", "copy", "noteRepeat", "window", "sixteenLevel",
        "padMixer", "trackMixer", "xyfx", "padPerform", "shift", "tapTempo", "inc",
        "dec", "cursorLeft", "cursorRight", "cursorUp", "cursorDown", "cursorCentre",
        "record", "overdub", "stop", "play", "playStart", "stepBack", "stepForward",
        "locate", "barBack", "barForward", "erase", "emulation", "plusMinus", "enter",
        "fKey1", "fKey2", "fKey3", "fKey4", "fKey5", "fKey6", "bank1", "bank2",
        "bank3", "bank4", "keypad1", "keypad2", "keypad3", "keypad4", "keypad5",
        "keypad6", "keypad7", "keypad8", "keypad9", "keypad10", "tc", "mix", "mute",
        "tracks", "outputs", "returns", "submixes", "trackDec", "trackInc", "qlink",
        "trackFx", "usbSelect", "prePost", "favourites", "matrix", "stem", "chop",
        "stepSeqAudition", "padMute", "trackSelect", "programSelect", "sampleSelect",
        "sampleStart", "sampleEnd", "tune", "mode", "quantizeApply", "tcOnOff",
        "zoom", "acvfStrip", "arrange", "loopOn", "micSpeaker", "recordToArrange",
        "metronome", "arp", "arpLatch", "octDown", "octUp", "chord", "acvmMute",
        "acvmMix", "strip", "touchFX", "sounds", "grid", "keyboardControl",
        "stepSeqSet", "stepSeqPrev", "stepSeqNext",
    },
    button = { "Hold", "Release", "Press", "DoublePress", "Help" },
    pads = {
        "CurrentBank", "Tap", "Press", "Release", "TapVirtual", "PressVirtual",
        "ReleaseVirtual", "ReleaseAll", "IsPadVisible", "EnsurePadVisible",
        "IsPressed", "Velocity", "LastHitPad", "IsPressedVirtual", "VelocityVirtual",
        "LightRGBColor", "LightBrightness", "virtual", "Help",
    },
    padEntry = { "Colour", "Help" },
    qlinksRoot = { "GetNumQLinks", "Help" },
    qlinkEntry = {
        "TargetName", "ValueString", "Touch", "Twist", "SetPosition", "GetPosition",
        "SetValue", "GetValue", "Help",
    },
    stepSequencer = {
        "GetCurrentMode", "Tap", "Press", "Release", "IsPressed", "LightRGBColour",
        "LightBrightness", "Help",
    },
    touchStrip = { "Hold", "Move", "Release", "Help" },
    dataDial = { "Hold", "Release", "Press", "DoublePress", "Twist", "Help" },
    force = {
        "pads", "qlinks", "dataDial", "crossfader", "Help",
        "menu", "play", "stop", "record", "undo", "load", "save", "matrix", "clip",
        "mixer", "shift", "navigate", "inc", "dec", "assignA", "assignB", "master",
        "stopAll", "qlink", "launch", "note", "stepSeq", "select", "edit", "copy",
        "delete", "arp", "tap", "mute", "solo", "recArm", "clipStop", "cursorLeft",
        "cursorRight", "cursorUp", "cursorDown",
        "trackSelect1", "trackSelect2", "trackSelect3", "trackSelect4",
        "trackSelect5", "trackSelect6", "trackSelect7", "trackSelect8",
        "trackAssign1", "trackAssign2", "trackAssign3", "trackAssign4",
        "trackAssign5", "trackAssign6", "trackAssign7", "trackAssign8",
        "rowLaunch1", "rowLaunch2", "rowLaunch3", "rowLaunch4", "rowLaunch5",
        "rowLaunch6", "rowLaunch7", "rowLaunch8",
    },
    forcePads = {
        "Tap", "Press", "Release", "ReleaseAll", "IsPressed", "Velocity",
        "LastHitPad", "Help",
    },
    crossfader = { "Move", "Help" },
    samples = {
        "AddSample", "RemoveSample", "RemoveAll", "GetSampleNames",
        "GetSampleMetadata", "Help",
    },
    exporter = { "ExportClip", "ExportSequence", "ExportSong", "Help" },
    filesystem = { "Delete", "Write", "Read", "FileSizeMB", "Help" },
    engine = {
        "Version", "GetProduct", "GetHardwareProduct", "SetUserSetting",
        "SyncThreads", "Quit", "Help",
    },
    tui = { "MouseDown", "MouseUp", "MouseDrag", "Open", "Help" },
    -- Generic "Name.value" property object: used for every leaf property (Playing,
    -- Loop, Volume, Mute, Index, ...) that is not itself one of the named objects
    -- above. See api-reference.md "How to read this reference".
    property = { "value", "listen", "listenOldNew", "stopListening" },
}

-- For a (parent kind, key) pair not listed here, a table-valued key defaults to the
-- generic "property" kind. "#" matches any numeric (array/collection-index) key.
local MPC_STRICT_CHILD = {
    root = {
        sequencer = "sequencer", project = "project", tracks = "tracksRoot",
        engineMode = "engineMode", commandManager = "commandManager", ui = "ui",
        features = "features", clipMatrixAperture = "clipMatrixAperture",
        clipMatrix = "clipMatrix", masterClipMatrix = "clipMatrix",
        currentSequence = "currentSequence", song = "song",
        controlSurface = "controlSurface", force = "force", samples = "samples",
        exporter = "exporter", filesystem = "filesystem", engine = "engine",
        tui = "tui",
    },
    sequencer = {
        quantiser = "quantiser", arpeggiator = "arpeggiator",
        recorderProperties = "recorderProperties",
    },
    tracksRoot = {
        currentTrack = "track", normalTracks = "trackCollection",
        masterTracks = "trackCollection",
    },
    trackCollection = { ["#"] = "track" },
    track = { currentInstrument = "currentInstrument" },
    ui = { popups = "popups" },
    clipMatrix = { selectedClip = "clipSelected" },
    clipSelected = { events = "events" },
    currentSequence = { events = "events" },
    controlSurface = {
        pads = "pads", qlinks = "qlinksRoot", stepSequencer = "stepSequencer",
        touchStrip = "touchStrip", dataDial = "dataDial",
        main = "button", menu = "button", sampler = "button",
        programEdit = "button", programMixer = "button", seqEdit = "button",
        sampleEdit = "button", song = "button", stepSeq = "button",
        nextSeq = "button", trackMute = "button", padAssign = "button",
        project = "button", noFilter = "button", sequence = "button",
        program = "button", sample = "button", fullLevel = "button",
        browser = "button", save = "button", undo = "button", copy = "button",
        noteRepeat = "button", window = "button", sixteenLevel = "button",
        padMixer = "button", trackMixer = "button", xyfx = "button",
        padPerform = "button", shift = "button", tapTempo = "button",
        inc = "button", dec = "button", cursorLeft = "button",
        cursorRight = "button", cursorUp = "button", cursorDown = "button",
        cursorCentre = "button", record = "button", overdub = "button",
        stop = "button", play = "button", playStart = "button",
        stepBack = "button", stepForward = "button", locate = "button",
        barBack = "button", barForward = "button", erase = "button",
        emulation = "button", plusMinus = "button", enter = "button",
        fKey1 = "button", fKey2 = "button", fKey3 = "button", fKey4 = "button",
        fKey5 = "button", fKey6 = "button", bank1 = "button", bank2 = "button",
        bank3 = "button", bank4 = "button", keypad1 = "button", keypad2 = "button",
        keypad3 = "button", keypad4 = "button", keypad5 = "button",
        keypad6 = "button", keypad7 = "button", keypad8 = "button",
        keypad9 = "button", keypad10 = "button", tc = "button", mix = "button",
        mute = "button", tracks = "button", outputs = "button", returns = "button",
        submixes = "button", trackDec = "button", trackInc = "button",
        qlink = "button", trackFx = "button", usbSelect = "button",
        prePost = "button", favourites = "button", matrix = "button",
        stem = "button", chop = "button", stepSeqAudition = "button",
        padMute = "button", trackSelect = "button", programSelect = "button",
        sampleSelect = "button", sampleStart = "button", sampleEnd = "button",
        tune = "button", mode = "button", quantizeApply = "button",
        tcOnOff = "button", zoom = "button", acvfStrip = "button",
        arrange = "button", loopOn = "button", micSpeaker = "button",
        recordToArrange = "button", metronome = "button", arp = "button",
        arpLatch = "button", octDown = "button", octUp = "button",
        chord = "button", acvmMute = "button", acvmMix = "button",
        strip = "button", touchFX = "button", sounds = "button", grid = "button",
        keyboardControl = "button", stepSeqSet = "button", stepSeqPrev = "button",
        stepSeqNext = "button",
    },
    pads = { virtual = "padsVirtual", ["#"] = "padEntry" },
    padsVirtual = { ["#"] = "padEntry" },
    qlinksRoot = { ["#"] = "qlinkEntry" },
    force = {
        pads = "forcePads", qlinks = "qlinksRoot", dataDial = "dataDial",
        crossfader = "crossfader",
        menu = "button", play = "button", stop = "button", record = "button",
        undo = "button", load = "button", save = "button", matrix = "button",
        clip = "button", mixer = "button", shift = "button", navigate = "button",
        inc = "button", dec = "button", assignA = "button", assignB = "button",
        master = "button", stopAll = "button", qlink = "button",
        launch = "button", note = "button", stepSeq = "button",
        select = "button", edit = "button", copy = "button", delete = "button",
        arp = "button", tap = "button", mute = "button", solo = "button",
        recArm = "button", clipStop = "button", cursorLeft = "button",
        cursorRight = "button", cursorUp = "button", cursorDown = "button",
        trackSelect1 = "button", trackSelect2 = "button", trackSelect3 = "button",
        trackSelect4 = "button", trackSelect5 = "button", trackSelect6 = "button",
        trackSelect7 = "button", trackSelect8 = "button",
        trackAssign1 = "button", trackAssign2 = "button", trackAssign3 = "button",
        trackAssign4 = "button", trackAssign5 = "button", trackAssign6 = "button",
        trackAssign7 = "button", trackAssign8 = "button",
        rowLaunch1 = "button", rowLaunch2 = "button", rowLaunch3 = "button",
        rowLaunch4 = "button", rowLaunch5 = "button", rowLaunch6 = "button",
        rowLaunch7 = "button", rowLaunch8 = "button",
    },
    forcePads = {},
}

local MPC_STRICT_SET_CACHE = {}
local function mpc_strict_allowed(kind)
    local cached = MPC_STRICT_SET_CACHE[kind]
    if cached ~= nil then
        return cached
    end
    local list = MPC_STRICT_SCHEMA[kind]
    if list == nil then
        return nil
    end
    local set = {}
    for _, name in ipairs(list) do
        set[name] = true
    end
    MPC_STRICT_SET_CACHE[kind] = set
    return set
end

local function mpc_strict_child_kind(kind, key)
    local children = MPC_STRICT_CHILD[kind]
    if children == nil then
        return "property"
    end
    if type(key) == "number" then
        return children["#"] or "property"
    end
    return children[key] or "property"
end

local function mpc_strict_wrap(node, kind, label)
    if type(node) ~= "table" then
        return node
    end
    local allowed = mpc_strict_allowed(kind)
    if allowed ~= nil then
        for k in pairs(node) do
            if type(k) == "string" and not allowed[k] then
                error(string.format(
                    "STRICT_MPC: unknown field '%s' at %s (kind=%s) -- not in "
                        .. "mpc-sdk skill api-reference.md; fix the Lua code under "
                        .. "test, do not allowlist a hallucinated name",
                    k, label, kind
                ), 0)
            end
        end
    end
    for k, v in pairs(node) do
        if type(v) == "table" then
            local child_kind = mpc_strict_child_kind(kind, k)
            node[k] = mpc_strict_wrap(v, child_kind, label .. "." .. tostring(k))
        end
    end
    local mt = getmetatable(node)
    if mt == nil then
        mt = {}
        setmetatable(node, mt)
    end
    mt.__index = function(_, k)
        if allowed ~= nil and type(k) == "string" and not allowed[k] then
            error(string.format(
                "STRICT_MPC: read of unknown field '%s' at %s (kind=%s)", k, label, kind
            ), 2)
        end
        return nil
    end
    return node
end

-- Wrap a mock `mpc` root table so that any mpc.* field name outside the allowlist
-- above raises immediately, either when the mock literal is built or the first time
-- adapter code reads it.
local function mpc_strict(node)
    return mpc_strict_wrap(node, "root", "mpc")
end
"""

LUA_TEST_PROTOCOL_BODY: Final[str] = """
for idx, vec in ipairs(vectors) do
    local payload = from_hex(vec.payload_hex)
    local expected_frame = from_hex(vec.frame_hex)
    local frame, err = protocol.sysex_encode(vec.msg_type, payload)
    assert(err == nil, "encode failed at vector " .. idx .. ": " .. tostring(err))
    assert(
        frame == expected_frame,
        "wire mismatch at vector " .. idx .. ": got " .. to_hex(frame)
    )
    local dec_type, dec_payload, dec_err = protocol.sysex_decode(frame)
    assert(dec_err == nil, "decode failed at vector " .. idx .. ": " .. tostring(dec_err))
    assert(dec_type == vec.msg_type, "msg_type mismatch at vector " .. idx)
    assert(dec_payload == payload, "payload mismatch at vector " .. idx)
end

local f, e = protocol.sysex_encode(protocol.MSG_HELLO, string.rep("A", 513))
assert(f == nil and e == protocol.ERR_PAYLOAD_TOO_LARGE, "expected payload_too_large")

for _, bad_type in ipairs({-1, 0x80, 255, "x", 1.5}) do
    local rf, re = protocol.sysex_encode(bad_type, "")
    assert(rf == nil and re == protocol.ERR_BAD_MSG_TYPE, "expected bad_msg_type")
end

local rf2, re2 = protocol.sysex_encode(protocol.MSG_HELLO, 123)
assert(rf2 == nil and re2 == protocol.ERR_BAD_TYPE, "expected bad_type")

for short_len = 0, 7 do
    local mt, pl, de = protocol.sysex_decode(string.rep("\\x00", short_len))
    assert(mt == nil and pl == nil and de == protocol.ERR_FRAME_TOO_SHORT, "expected short")
end

local mt_big, pl_big, de_big = protocol.sysex_decode(string.rep("\\x00", 595))
assert(mt_big == nil and pl_big == nil and de_big == protocol.ERR_FRAME_TOO_LARGE, "expected big")

local valid_empty = assert(protocol.sysex_encode(protocol.MSG_HELLO, ""))
local bad_hdr = "\\xF0\\x7D\\x53\\x36\\x32\\x01\\x10\\xF7"
local _, _, e_hdr = protocol.sysex_decode(bad_hdr)
assert(e_hdr == protocol.ERR_BAD_HEADER, "expected bad_header")

local bad_ver = "\\xF0\\x7D\\x53\\x36\\x31\\x02\\x10\\xF7"
local _, _, e_ver = protocol.sysex_decode(bad_ver)
assert(e_ver == protocol.ERR_BAD_VERSION, "expected bad_version")

local bad_end = "\\xF0\\x7D\\x53\\x36\\x31\\x01\\x10\\xF6"
local _, _, e_end = protocol.sysex_decode(bad_end)
assert(e_end == protocol.ERR_BAD_FOOTER, "expected bad_footer")

local high_msg = "\\xF0\\x7D\\x53\\x36\\x31\\x01\\x80\\xF7"
local _, _, e_hm = protocol.sysex_decode(high_msg)
assert(e_hm == protocol.ERR_HIGH_BIT_DATA, "expected high_bit_data on msg_type")

local high_data = "\\xF0\\x7D\\x53\\x36\\x31\\x01\\x10\\x00\\x80\\xF7"
local _, _, e_hd = protocol.sysex_decode(high_data)
assert(e_hd == protocol.ERR_HIGH_BIT_DATA, "expected high_bit_data on data")

local high_flags = "\\xF0\\x7D\\x53\\x36\\x31\\x01\\x10\\x80\\x00\\xF7"
local _, _, e_hf = protocol.sysex_decode(high_flags)
assert(e_hf == protocol.ERR_HIGH_BIT_DATA, "expected high_bit_data on flags")

local trunc_grp = "\\xF0\\x7D\\x53\\x36\\x31\\x01\\x10\\x00\\xF7"
local _, _, e_tg = protocol.sysex_decode(trunc_grp)
assert(e_tg == protocol.ERR_TRUNCATED_GROUP, "expected truncated_group")

local unused_flag = "\\xF0\\x7D\\x53\\x36\\x31\\x01\\x10\\x02\\x00\\xF7"
local _, _, e_uf = protocol.sysex_decode(unused_flag)
assert(e_uf == protocol.ERR_UNUSED_FLAG_BIT, "expected unused_flag_bit")
"""

LUA_TEST_TRANSPORT_BODY: Final[str] = """
local sent_frames = {}
local tr = transport.new(function(raw)
    sent_frames[#sent_frames + 1] = raw
end)
local received = {}
local ok_reg, err_reg = tr:on_message(function(mtype, pl)
    received[#received + 1] = { mtype = mtype, payload = pl }
end)
assert(ok_reg and err_reg == nil, "handler registration failed")

local ok_send, err_send = tr:send(protocol.MSG_PING, "\\x01\\xFF\\x7F")
assert(ok_send and err_send == nil and #sent_frames == 1, "transport send failed")
assert(tr.frames_sent_count == 1, "frames_sent_count mismatch")

local ok_rx, err_rx = tr:handle_sysex(sent_frames[1])
assert(ok_rx and err_rx == nil and #received == 1, "transport handle_sysex failed")
assert(received[1].mtype == protocol.MSG_PING, "received msg_type mismatch")
assert(received[1].payload == "\\x01\\xFF\\x7F", "received payload mismatch")

local ok_bad, err_bad = tr:handle_sysex(bad_hdr)
assert(not ok_bad and err_bad == protocol.ERR_BAD_HEADER, "expected transport decode error")
assert(tr.decode_error_count == 1, "decode_error_count mismatch")

local mpc_sent_body = nil
local mpc_sent_port = nil
local mock_midi_out = {
    SendMIDISysex = function(body, port)
        mpc_sent_body = body
        mpc_sent_port = port
    end
}
local mpc_sender = transport.mpc_sysex_sender(mock_midi_out, 3)
mpc_sender(valid_empty)
assert(mpc_sent_port == 3, "mpc_sender port mismatch")
assert(mpc_sent_body == string.sub(valid_empty, 2, #valid_empty - 1), "mpc_sender strip mismatch")

for _ = 2, transport.HANDLERS_COUNT_MAX do
    local ok_fill = tr:on_message(function() end)
    assert(ok_fill, "expected handler slot available")
end
local ok_full, err_full = tr:on_message(function() end)
assert(not ok_full and err_full == transport.ERR_HANDLERS_FULL, "expected handlers_full")
"""

LUA_TEST_ADAPTER_BODY: Final[str] = """
local calls = {}
local mock_track0 = {
    Index = { value = 0 },
    Name = { value = string.rep("X", 40) },
    Volume = { value = 0.5 },
    Pan = { value = 0.25 },
    Mute = { value = false },
    Solo = { value = true },
    RecArm = { value = true },
}
local mock_mpc = {
    sequencer = {
        Playing = { value = true },
        RecordState = { value = 0 },
        OverdubState = { value = 1 },
        Loop = { value = true },
        MetronomeEnabled = { value = false },
        GetBPM = function() return 123.45 end,
        PlayheadPosition = function() return 9600 end,
        Play = function() calls[#calls + 1] = "Play" end,
        Stop = function() calls[#calls + 1] = "Stop" end,
        Record = function() calls[#calls + 1] = "Record" end,
        Overdub = function() calls[#calls + 1] = "Overdub" end,
    },
    commandManager = {
        Undo = function() calls[#calls + 1] = "Undo" end,
        Redo = function() calls[#calls + 1] = "Redo" end,
    },
    tracks = {
        currentTrack = mock_track0,
        normalTracks = { Count = { value = 1 }, [0] = mock_track0 },
        masterTracks = { Count = { value = 0 } },
    },
    clipMatrix = {
        TriggerArrangeTrack = function(col) calls[#calls + 1] = "Arrange:" .. col end,
    },
    controlSurface = {
        qlinks = {
            [2] = {
                Twist = function(delta, fine)
                    calls[#calls + 1] = string.format("QLink2:%d:%s", delta, tostring(fine))
                end,
            },
        },
    },
}
local mock_aperture = {
    TriggerClip = function(col, row) calls[#calls + 1] = "Clip:" .. col .. ":" .. row end,
}
mpc_strict(mock_mpc)

local wire_out = {}
local tr2 = transport.new(function(raw) wire_out[#wire_out + 1] = raw end)
local adapter = mpc_adapter.new(tr2, mock_mpc, mock_aperture)

assert(adapter:send_hello(1, 0), "send_hello failed")
local t1, p1 = protocol.sysex_decode(wire_out[1])
assert(t1 == protocol.MSG_HELLO and p1 == "\\x01\\x01\\x00", "MSG_HELLO payload mismatch")

assert(adapter:send_transport_state(), "send_transport_state failed")
local t2, p2 = protocol.sysex_decode(wire_out[2])
assert(t2 == protocol.MSG_STATE_TRANSPORT and #p2 == 7, "MSG_STATE_TRANSPORT len mismatch")
assert(string.byte(p2, 1) == (0x01 | 0x04 | 0x08), "transport flags mismatch")

assert(adapter:send_track_state(), "send_track_state failed")
local t3, p3 = protocol.sysex_decode(wire_out[3])
assert(t3 == protocol.MSG_STATE_TRACK, "MSG_STATE_TRACK type mismatch")
assert(string.byte(p3, 5) == 32 and #p3 == 37, "track name truncation mismatch")

local ping_frame = assert(protocol.sysex_encode(protocol.MSG_PING, "hi"))
assert(tr2:handle_sysex(ping_frame), "ping handle failed")
local t4, p4 = protocol.sysex_decode(wire_out[4])
assert(t4 == protocol.MSG_PONG and p4 == "hi", "pong echo mismatch")

assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_PLAY, 1)
))))
assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_UNDO, 1)
))))
assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_LOOP, 1)
))))
assert(mock_mpc.sequencer.Loop.value == false, "loop toggle failed")

assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_LAUNCH_CLIP, string.char(1, 0)
))))
assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_LAUNCH_CLIP, string.char(2, 3)
))))
assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_TRACK_PARAM, string.char(0, mpc_adapter.PARAM_MUTE, 1)
))))
assert(mock_track0.Mute.value == true, "track mute set failed")
assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_TRACK_PARAM, string.char(0, mpc_adapter.PARAM_VOLUME, 127)
))))
assert(math.abs(mock_track0.Volume.value - 1.0) < 0.001, "track volume set failed")
assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_TRACK_PARAM, string.char(0, mpc_adapter.PARAM_PAN, 0)
))))
assert(math.abs(mock_track0.Pan.value - 0.0) < 0.001, "track pan set failed")
assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_TRACK_PARAM, string.char(0, mpc_adapter.PARAM_SOLO, 1)
))))
assert(mock_track0.Solo.value == true, "track solo set failed")
-- Negative space: button release is ignored, out-of-range track/qlink returns false.
assert(adapter:handle_message(protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_PLAY, 0)))
assert(not adapter:handle_message(
    protocol.MSG_CMD_TRACK_PARAM, string.char(99, mpc_adapter.PARAM_VOLUME, 64)
))
assert(not adapter:handle_message(protocol.MSG_CMD_ROTATE_QLINK, string.char(16, 1, 0)))
assert(not adapter:handle_message(0x7F, ""))

assert(tr2:handle_sysex(assert(protocol.sysex_encode(
    protocol.MSG_CMD_ROTATE_QLINK, string.char(2, 253, 1)
))))

assert(calls[1] == "Play", "expected Play")
assert(calls[2] == "Undo", "expected Undo")
assert(calls[3] == "Arrange:1", "expected Arrange:1")
assert(calls[4] == "Clip:2:3", "expected Clip:2:3")
assert(calls[5] == "QLink2:-3:true", "expected QLink2:-3:true")

assert(tr2:handle_sysex(assert(protocol.sysex_encode(protocol.MSG_CMD_ROTATE_QLINK, "\\x02"))))

-- Lifecycle hooks (attach_mpc_hooks) positive and negative space.
local hook_sent = {}
local hook_timer_ms = nil
local hook_timer_stopped = false
local mock_globals = {
    mpc = mock_mpc,
    midiOut = {
        SendMIDISysex = function(body, port)
            hook_sent[#hook_sent + 1] = { body = body, port = port }
        end,
    },
    timer = {
        Start = function(ms) hook_timer_ms = ms end,
        Stop = function() hook_timer_stopped = true end,
    },
}
local hook_state = mpc_adapter.attach_mpc_hooks(mock_globals, "0.9.3")
local mock_ctrl = mock_globals.kompleteKontrolS61Controls
assert(mock_ctrl.version == "0.9.3", "hook version mismatch")
local ok_not_loaded, err_not_loaded = mock_ctrl.HandleMIDISysex(0, "abc")
assert(not ok_not_loaded and err_not_loaded == "not_loaded", "expected not_loaded before OnLoad")
local ok_cc_nl, err_cc_nl = mock_ctrl.HandleMIDICC(0, 114, protocol.MSG_PING)
assert(not ok_cc_nl and err_cc_nl == "not_loaded", "expected not_loaded for CC before OnLoad")

local ok_hook_load, err_hook_load = mock_ctrl.OnLoad()
assert(ok_hook_load and err_hook_load == nil, "hook OnLoad failed")
assert(hook_timer_ms == 40, "hook timer interval mismatch")
assert(#hook_sent == 1 and hook_sent[1].port == 0, "hook MSG_HELLO mismatch")
assert(hook_state.helper_seen == false and hook_state.tick_count == 0, "initial idle state")

-- Tick 0 polls immediately, ticks 1..9 are throttled while helper_seen == false.
assert(mock_ctrl.HandleTimer() == 3 and #hook_sent == 4, "hook tick 0 poll mismatch")
mock_track0.Mute.value = false
for idle_tick = 1, 9 do
    assert(mock_ctrl.HandleTimer() == 0, "expected throttled idle tick " .. idle_tick)
end
assert(#hook_sent == 4, "no frames should be sent during throttled idle ticks")
-- Tick 10 polls and picks up the pending track+mixer mutation.
assert(mock_ctrl.HandleTimer() == 2 and #hook_sent == 6, "hook tick 10 poll mismatch")

-- First inbound SysEx sets helper_seen = true and disables 1-in-10 throttling immediately.
local stripped_ping = string.sub(ping_frame, 2, #ping_frame - 1)
assert(mock_ctrl.HandleMIDISysex(stripped_ping), "1-arg stripped HandleMIDISysex failed")
assert(hook_state.helper_seen == true, "expected helper_seen after inbound sysex")
assert(#hook_sent == 7, "expected pong for 1-arg stripped sysex")
assert(mock_ctrl.HandleMIDISysex(0, ping_frame), "2-arg framed HandleMIDISysex failed")
assert(#hook_sent == 8, "expected pong for 2-arg framed sysex")

-- With helper_seen == true, every consecutive tick polls immediately.
mock_track0.Mute.value = true
assert(mock_ctrl.HandleTimer() == 2 and #hook_sent == 10, "expected unthrottled tick 1")
mock_track0.Mute.value = false
assert(mock_ctrl.HandleTimer() == 2 and #hook_sent == 12, "expected unthrottled tick 2")

mock_ctrl.OnUnload()
assert(hook_timer_stopped == true, "hook OnUnload did not stop timer")
assert(hook_state.helper_seen == false and hook_state.tick_count == 0, "unload reset mismatch")
"""

LUA_TEST_CC_FRAME_BODY: Final[str] = """
-- Cross-check protocol.cc_checksum, protocol.unpack_7bit, and transport:handle_cc
-- against Python reference vectors (empty, small, high-bit, max 512-byte payloads).
assert(protocol.CC_FRAME_START == 114, "CC_FRAME_START mismatch")
assert(protocol.CC_FRAME_DATA == 115, "CC_FRAME_DATA mismatch")
assert(protocol.CC_FRAME_END == 116, "CC_FRAME_END mismatch")
assert(protocol.CC_CHANNEL == 0, "CC_CHANNEL mismatch")

local cc_received = {}
local cc_tr = transport.new(function() end)
assert(cc_tr:on_message(function(mtype, pl)
    cc_received[#cc_received + 1] = { mtype = mtype, payload = pl }
end))

for idx, vec in ipairs(vectors) do
    local payload = from_hex(vec.payload_hex)
    local packed = from_hex(vec.packed_hex)
    local cksum = protocol.cc_checksum(vec.msg_type, packed)
    assert(cksum == vec.cc_checksum, "cc_checksum mismatch at vector " .. idx)

    local unpacked, up_err = protocol.unpack_7bit(packed)
    assert(up_err == nil and unpacked == payload, "unpack_7bit mismatch at vector " .. idx)

    local before_count = #cc_received
    local ok_s, err_s = cc_tr:handle_cc(protocol.CC_CHANNEL, protocol.CC_FRAME_START, vec.msg_type)
    assert(ok_s and err_s == nil, "CC_FRAME_START failed at vector " .. idx)
    for b_idx = 1, #packed do
        local ok_d, err_d = cc_tr:handle_cc(
            protocol.CC_CHANNEL, protocol.CC_FRAME_DATA, string.byte(packed, b_idx)
        )
        assert(ok_d and err_d == nil, "CC_FRAME_DATA failed at vector " .. idx)
    end
    local ok_e, err_e = cc_tr:handle_cc(protocol.CC_CHANNEL, protocol.CC_FRAME_END, cksum)
    assert(ok_e and err_e == nil, "CC_FRAME_END failed at vector " .. idx)
    assert(#cc_received == before_count + 1, "CC dispatch missing at vector " .. idx)
    assert(cc_received[#cc_received].mtype == vec.msg_type, "CC msg_type mismatch")
    assert(cc_received[#cc_received].payload == payload, "CC payload mismatch")
end
assert(cc_tr.frames_recv_count == #vectors, "CC frames_recv_count mismatch")
assert(cc_tr.decode_error_count == 0, "unexpected CC decode errors on valid vectors")

-- Unrelated CCs return false, nil without error and do not corrupt an active CC frame.
local ok_ign, err_ign = cc_tr:handle_cc(0, 7, 64)
assert(not ok_ign and err_ign == nil, "unrelated CC 7 should be ignored")
assert(cc_tr.decode_error_count == 0, "unrelated CC must not count as decode error")

assert(cc_tr:handle_cc(0, protocol.CC_FRAME_START, protocol.MSG_PING))
local ok_mid_ign, err_mid_ign = cc_tr:handle_cc(0, 113, 99)
assert(not ok_mid_ign and err_mid_ign == nil, "CC 113 mid-frame must be ignored")
local ok_mid_ign2, err_mid_ign2 = cc_tr:handle_cc(0, 117, 12)
assert(not ok_mid_ign2 and err_mid_ign2 == nil, "CC 117 mid-frame must be ignored")
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_END, protocol.MSG_PING))
assert(cc_received[#cc_received].mtype == protocol.MSG_PING, "mid-frame unrelated CC broke frame")
assert(cc_received[#cc_received].payload == "", "expected empty payload after ignored CCs")

-- Negative space: stray DATA and stray END when inactive.
local errs = cc_tr.decode_error_count
local ok_sd, err_sd = cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x05)
assert(not ok_sd and err_sd == protocol.ERR_TOO_SHORT, "expected ERR_TOO_SHORT on stray DATA")
errs = errs + 1
assert(cc_tr.decode_error_count == errs, "decode_error_count mismatch after stray DATA")

local ok_se, err_se = cc_tr:handle_cc(0, protocol.CC_FRAME_END, 0x05)
assert(not ok_se and err_se == protocol.ERR_TOO_SHORT, "expected ERR_TOO_SHORT on stray END")
errs = errs + 1
assert(cc_tr.decode_error_count == errs, "decode_error_count mismatch after stray END")

-- Negative space: bad checksum rejection.
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_START, protocol.MSG_PING))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x00))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x41))
local bad_ck = (protocol.MSG_PING ~ 0x00 ~ 0x41 ~ 0x01) & 0x7F
local ok_ck, err_ck = cc_tr:handle_cc(0, protocol.CC_FRAME_END, bad_ck)
assert(not ok_ck and err_ck == protocol.ERR_BAD_DATA_BYTE, "expected ERR_BAD_DATA_BYTE on checksum")
assert(cc_tr.cc_active == false, "cc_active must reset after bad checksum")
errs = errs + 1
assert(cc_tr.decode_error_count == errs, "decode_error_count mismatch after bad checksum")

-- Negative space: invalid byte value on START / DATA / END.
local ok_bs, err_bs = cc_tr:handle_cc(0, protocol.CC_FRAME_START, 128)
assert(not ok_bs and err_bs == protocol.ERR_BAD_MSG_TYPE, "expected ERR_BAD_MSG_TYPE on 128")
errs = errs + 1
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_START, protocol.MSG_PING))
local ok_bd, err_bd = cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, -1)
assert(not ok_bd and err_bd == protocol.ERR_BAD_DATA_BYTE, "expected ERR_BAD_DATA_BYTE on -1")
assert(cc_tr.cc_active == false, "cc_active must reset after bad data byte")
errs = errs + 1
assert(cc_tr.decode_error_count == errs, "decode_error_count mismatch after bad data")

-- Negative space: overflow beyond PACKED_BYTES_MAX (586 bytes).
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_START, protocol.MSG_STATE_SONG))
for _ = 1, protocol.PACKED_BYTES_MAX do
    assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0))
end
local ok_ov, err_ov = cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0)
assert(not ok_ov and err_ov == protocol.ERR_FRAME_TOO_LARGE, "expected ERR_FRAME_TOO_LARGE")
assert(cc_tr.cc_active == false, "cc_active must reset on overflow")
errs = errs + 1
assert(cc_tr.decode_error_count == errs, "decode_error_count mismatch after overflow")

-- Negative space: truncated 7-bit group (single packed byte) with valid checksum.
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_START, protocol.MSG_PING))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x00))
local ok_tr, err_tr = cc_tr:handle_cc(0, protocol.CC_FRAME_END, protocol.MSG_PING)
assert(not ok_tr and err_tr == protocol.ERR_TRUNCATED_GROUP, "expected ERR_TRUNCATED_GROUP")
errs = errs + 1
assert(cc_tr.decode_error_count == errs, "decode_error_count mismatch after truncated group")

-- Positive space: mid-frame restart on new CC 114 cleanly replaces abandoned frame.
local recv_before_restart = #cc_received
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_START, protocol.MSG_STATE_TRACK))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x00))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x55))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_START, protocol.MSG_PONG))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x00))
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_DATA, 0x42))
local restart_ck = protocol.cc_checksum(protocol.MSG_PONG, "\\x00\\x42")
assert(cc_tr:handle_cc(0, protocol.CC_FRAME_END, restart_ck))
assert(#cc_received == recv_before_restart + 1, "restarted frame should dispatch once")
assert(cc_received[#cc_received].mtype == protocol.MSG_PONG, "restarted msg_type mismatch")
assert(cc_received[#cc_received].payload == "B", "restarted payload mismatch")
assert(cc_tr.decode_error_count == errs, "mid-frame restart must not count as error")

-- End-to-end HandleMIDICC dispatch to mpc.controlSurface.play.Hold()/Release()
-- covering both (channel, cc, value) and (self, channel, cc, value) call shapes,
-- plus helper_seen wake-up from idle 1-in-10 throttling.
local surface_events = {}
local cc_mock_mpc = {
    sequencer = {
        Playing = { value = false },
        RecordState = { value = 0 },
        OverdubState = { value = 0 },
        Loop = { value = false },
        MetronomeEnabled = { value = false },
        GetBPM = function() return 120.0 end,
        PlayheadPosition = function() return 0 end,
    },
    tracks = {
        currentTrack = mock_track0,
        normalTracks = { Count = { value = 1 }, [0] = mock_track0 },
        masterTracks = { Count = { value = 0 } },
    },
    controlSurface = {
        play = {
            Hold = function() surface_events[#surface_events + 1] = "play.Hold" end,
            Release = function() surface_events[#surface_events + 1] = "play.Release" end,
        },
    },
}
mpc_strict(cc_mock_mpc)
local cc_hook_sent = {}
local cc_globals = {
    mpc = cc_mock_mpc,
    midiOut = {
        SendMIDISysex = function(body, port)
            cc_hook_sent[#cc_hook_sent + 1] = { body = body, port = port }
        end,
    },
    timer = { Start = function() end, Stop = function() end },
}
local cc_state = mpc_adapter.attach_mpc_hooks(cc_globals, "0.9.3")
local cc_ctrl = cc_globals.kompleteKontrolS61Controls
assert(cc_ctrl.OnLoad(), "cc_globals OnLoad failed")
assert(cc_ctrl.HandleTimer() == 3, "cc_globals tick 0 poll failed")
cc_mock_mpc.sequencer.Playing.value = true
assert(cc_ctrl.HandleTimer() == 0, "cc_globals tick 1 should be throttled before helper_seen")

local function send_cc_frame(call_fn, msg_type, payload)
    local frame = assert(protocol.sysex_encode(msg_type, payload))
    local packed = string.sub(frame, protocol.HEADER_BYTES + 1, #frame - protocol.FOOTER_BYTES)
    local ck = protocol.cc_checksum(msg_type, packed)
    assert(call_fn(protocol.CC_CHANNEL, protocol.CC_FRAME_START, msg_type))
    for i = 1, #packed do
        assert(call_fn(protocol.CC_CHANNEL, protocol.CC_FRAME_DATA, string.byte(packed, i)))
    end
    assert(call_fn(protocol.CC_CHANNEL, protocol.CC_FRAME_END, ck))
end

-- 3-arg call shape: HandleMIDICC(channel, cc, value) -> play.Hold()
send_cc_frame(
    cc_ctrl.HandleMIDICC,
    protocol.MSG_CMD_PRESS_BUTTON,
    string.char(mpc_adapter.BTN_PLAY, 1)
)
assert(cc_state.helper_seen == true, "HandleMIDICC must set helper_seen = true")
assert(surface_events[1] == "play.Hold", "expected controlSurface.play.Hold()")

-- Immediate unthrottled timer tick right after HandleMIDICC wake-up.
assert(cc_ctrl.HandleTimer() == 1, "expected immediate unthrottled poll after HandleMIDICC")

-- 4-arg method call shape: ctrl:HandleMIDICC(channel, cc, value) -> play.Release()
send_cc_frame(
    function(ch, cc, val)
        return cc_ctrl:HandleMIDICC(ch, cc, val)
    end,
    protocol.MSG_CMD_PRESS_BUTTON,
    string.char(mpc_adapter.BTN_PLAY, 0)
)
assert(surface_events[2] == "play.Release", "expected controlSurface.play.Release()")
cc_ctrl.OnUnload()
"""

LUA_TEST_TIER2C_BODY: Final[str] = """
local function read_u16_le(raw, pos)
    local lo, hi = string.byte(raw, pos, pos + 1)
    return lo + (hi << 8)
end

-- 1. Track param: SEND_1..4 (PARAM_MONITOR / SetTrackMonitorState covered in section 7 below).
local track_a = {
    Index = { value = 0 },
    Name = { value = "Drums" },
    Volume = { value = 0.5 },
    Pan = { value = 0.5 },
    Mute = { value = false },
    Solo = { value = false },
    RecArm = { value = true },
    Send1 = { value = 0.0 },
    Send2 = { value = 0.0 },
    Send3 = { value = 0.0 },
    Send4 = { value = 0.0 },
}
local track_b = {
    Index = { value = 1 },
    Name = { value = "Bass" },
    Volume = { value = 1.0 },
    Pan = { value = 0.0 },
    Mute = { value = true },
    Solo = { value = false },
    RecArm = { value = false },
    Send1 = { value = 0.0 },
    Send2 = { value = 0.0 },
    Send3 = { value = 0.0 },
    Send4 = { value = 0.0 },
}
local master_0 = {
    Index = { value = 2 },
    Name = { value = "Master" },
    Volume = { value = 0.75 },
    Pan = { value = 0.5 },
    Mute = { value = false },
    Solo = { value = true },
    RecArm = { value = false },
}

-- Only GetEndOrLoop (real: end-of-loop-or-sequence, in pulses) is a documented way
-- to recover a bar-granularity song length; there is no real API for bar-granularity
-- playhead/loop/punch positions at all (see Part A report), so those stay at their
-- clamp-default values below. ql0_val backs qlinks[0].GetValue() and
-- end_of_loop_pulses backs GetEndOrLoop(), so each can be mutated independently to
-- trigger a single, isolated incremental delta later (Loop.value is avoided for
-- that because it also feeds MSG_STATE_TRANSPORT, not just the timeline).
local ql0_val = 99
local end_of_loop_pulses = 3840 * 32
local tier2c_mpc = {
    sequencer = {
        Playing = { value = true },
        RecordState = { value = 0 },
        OverdubState = { value = 0 },
        Loop = { value = true },
        MetronomeEnabled = { value = false },
        GetBPM = function() return 120.0 end,
        PlayheadPosition = function() return 0 end,
        GetEndOrLoop = function() return end_of_loop_pulses end,
    },
    tracks = {
        currentTrack = track_a,
        normalTracks = { Count = { value = 2 }, [0] = track_a, [1] = track_b },
        masterTracks = { Count = { value = 1 }, [0] = master_0 },
        -- Read-path only (no SetTrackMonitorState): exercises build_mixer_payload's
        -- monitor field while keeping PARAM_MONITOR's write path failing closed
        -- below, since that checks for SetTrackMonitorState specifically.
        GetTrackMonitorState = function(name)
            if name == "Drums" then
                return 2
            end
            if name == "Bass" then
                return 1
            end
            return 0
        end,
    },
    controlSurface = {
        qlinks = {
            [0] = {
                GetValue = function() return ql0_val end,
                TargetName = { value = string.rep("Q", 40) },
            },
            [15] = {
                GetValue = function() return 64 end,
                TargetName = { value = "Cutoff" },
            },
        },
    },
}
mpc_strict(tier2c_mpc)

local t2_out = {}
local t2_tr = transport.new(function(raw) t2_out[#t2_out + 1] = raw end)
local t2_adapter = mpc_adapter.new(t2_tr, tier2c_mpc, nil)

-- No SetTrackMonitorState on this mock: PARAM_MONITOR must fail closed, not guess a property.
assert(not t2_adapter:handle_message(
    protocol.MSG_CMD_TRACK_PARAM, string.char(0, mpc_adapter.PARAM_MONITOR, 9)
), "PARAM_MONITOR must not succeed without SetTrackMonitorState")

for s = 1, 4 do
    local pid = mpc_adapter.PARAM_SEND_1 + (s - 1)
    assert(t2_adapter:handle_message(protocol.MSG_CMD_TRACK_PARAM, string.char(0, pid, 127)))
    assert(
        math.abs(track_a["Send" .. s].value - 1.0) < 0.001, "Send" .. s .. " (track_a) failed"
    )
    assert(t2_adapter:handle_message(protocol.MSG_CMD_TRACK_PARAM, string.char(1, pid, 64)))
    assert(math.abs(track_b["Send" .. s].value - (64 / 127.0)) < 0.001, "Send" .. s .. " failed")
end
assert(not t2_adapter:handle_message(
    protocol.MSG_CMD_TRACK_PARAM, string.char(2, mpc_adapter.PARAM_SEND_1, 64)
))
assert(not t2_adapter:handle_message(
    protocol.MSG_CMD_TRACK_PARAM, string.char(2, mpc_adapter.PARAM_MONITOR, 1)
))

-- 2. Mixer bank payload (normalTracks + masterTracks): flags/vol/pan plus the new
--    monitor + send_1..4 fields (record_bytes=8). track_a/track_b's sends were set
--    to 127/64 by section 1's SEND_1..4 writes above; GetTrackMonitorState (added
--    to this mock's tracks table) backs the monitor byte.
local mx_pl, mx_err = t2_adapter:build_mixer_payload(0)
assert(mx_err == nil and #mx_pl == 2 + 3 * 8, "mixer payload len mismatch")
assert(string.byte(mx_pl, 1) == 0 and string.byte(mx_pl, 2) == 3, "mixer header mismatch")
-- track0 (track_a / "Drums"): flags, vol=64, pan=64, monitor=2, sends=127 x4.
assert(string.byte(mx_pl, 3) == mpc_adapter.TRACK_FLAG_ARMED, "mixer track0 flags mismatch")
assert(string.byte(mx_pl, 4) == 64 and string.byte(mx_pl, 5) == 64, "mixer track0 vol/pan")
assert(string.byte(mx_pl, 6) == 2, "mixer track0 monitor mismatch")
assert(
    string.byte(mx_pl, 7) == 127 and string.byte(mx_pl, 8) == 127
        and string.byte(mx_pl, 9) == 127 and string.byte(mx_pl, 10) == 127,
    "mixer track0 sends mismatch"
)
-- track1 (track_b / "Bass"): flags, vol=127, pan=0, monitor=1, sends=64 x4.
assert(string.byte(mx_pl, 11) == mpc_adapter.TRACK_FLAG_MUTE, "mixer track1 flags mismatch")
assert(string.byte(mx_pl, 12) == 127 and string.byte(mx_pl, 13) == 0, "mixer track1 vol/pan")
assert(string.byte(mx_pl, 14) == 1, "mixer track1 monitor mismatch")
assert(
    string.byte(mx_pl, 15) == 64 and string.byte(mx_pl, 16) == 64
        and string.byte(mx_pl, 17) == 64 and string.byte(mx_pl, 18) == 64,
    "mixer track1 sends mismatch"
)
-- track2 (master_0 / "Master"): flags, monitor=0, no Send fields at all -> 0s.
assert(string.byte(mx_pl, 19) == mpc_adapter.TRACK_FLAG_SOLO, "mixer master0 flags mismatch")
assert(string.byte(mx_pl, 22) == 0, "mixer master0 monitor mismatch")
assert(
    string.byte(mx_pl, 23) == 0 and string.byte(mx_pl, 24) == 0
        and string.byte(mx_pl, 25) == 0 and string.byte(mx_pl, 26) == 0,
    "mixer master0 sends mismatch"
)

local ok_mx = t2_adapter:send_mixer_state(1)
assert(ok_mx, "send_mixer_state failed")
local mx_mt, mx_dec = protocol.sysex_decode(t2_out[#t2_out])
assert(mx_mt == protocol.MSG_STATE_MIXER, "MSG_STATE_MIXER type mismatch")
assert(string.byte(mx_dec, 1) == 1 and string.byte(mx_dec, 2) == 2, "mixer offset=1 mismatch")

-- 3. Q-Link payload encoding & truncation.
local ql0, ql0_err = t2_adapter:build_qlink_payload(0)
assert(ql0_err == nil and #ql0 == 3 + 32, "qlink0 len mismatch")
assert(string.byte(ql0, 1) == 0 and string.byte(ql0, 2) == 99 and string.byte(ql0, 3) == 32)
local ql15, ql15_err = t2_adapter:build_qlink_payload(15)
assert(ql15_err == nil and string.byte(ql15, 1) == 15 and string.byte(ql15, 2) == 64)
assert(string.byte(ql15, 3) == 6 and string.sub(ql15, 4) == "Cutoff")
local ql_bad, ql_bad_err = t2_adapter:build_qlink_payload(16)
assert(ql_bad == nil and ql_bad_err == "bad_qlink_index")

-- 4. Timeline payload: song length comes from the real GetEndOrLoop() fallback;
--    there is no real mpc.* source for bar-granularity playhead/loop/punch, so
--    those stay at their clamp-default values (see Part A report).
local tl_pl, tl_err = t2_adapter:build_timeline_payload()
assert(tl_err == nil and #tl_pl == 13, "timeline payload len mismatch")
assert(string.byte(tl_pl, 1) == mpc_adapter.TIMELINE_FLAG_LOOP, "timeline flags mismatch")
assert(read_u16_le(tl_pl, 2) == 32, "song_length_bars mismatch")
assert(read_u16_le(tl_pl, 4) == 1, "playhead_bar must default to 1")
assert(read_u16_le(tl_pl, 6) == 1 and read_u16_le(tl_pl, 8) == 32, "loop bars must default")
assert(read_u16_le(tl_pl, 10) == 1 and read_u16_le(tl_pl, 12) == 32, "punch bars must default")

-- 5. Sequence payload: mpc.currentSequence exposes no Index/Name/BarCount/Used/Active
--    member at all (see Part A report), so this must always fail closed.
local sq_pl, sq_err = t2_adapter:build_sequence_payload()
assert(
    sq_pl == nil and sq_err == "missing_sequence",
    "sequence payload must be unavailable: no real mpc.currentSequence reader exists"
)

-- 6. Poll state deltas across all state types + delta suppression.
local t2_poll_out = {}
local t2_poll_tr = transport.new(function(raw) t2_poll_out[#t2_poll_out + 1] = raw end)
local t2_poll = mpc_adapter.new(t2_poll_tr, tier2c_mpc, nil)
-- transport + track + mixer + 2 qlinks + timeline = 6 (sequence is always unavailable)
assert(t2_poll:poll_state_deltas() == 6 and #t2_poll_out == 6, "initial full poll count mismatch")
assert(t2_poll:poll_state_deltas() == 0 and #t2_poll_out == 6, "delta suppression failed")

ql0_val = 100
end_of_loop_pulses = 3840 * 40
assert(t2_poll:poll_state_deltas() == 2 and #t2_poll_out == 8, "incremental delta count mismatch")
assert(t2_poll:poll_state_deltas() == 0 and #t2_poll_out == 8, "post-delta suppression failed")

-- 7. Setup option sync handling & send_setup_option.
assert(t2_poll:handle_message(protocol.MSG_SETUP_OPTION_SET, string.char(6, 2)))
assert(t2_poll.options[6] == 2, "MSG_SETUP_OPTION_SET store failed")
assert(not t2_poll:handle_message(protocol.MSG_SETUP_OPTION_SET, string.char(20, 1)))
assert(not t2_poll:handle_message(protocol.MSG_SETUP_OPTION_SET, string.char(0)))

local sync_payload = string.char(1, 3, 2, 5, 1)
assert(t2_poll:handle_message(protocol.MSG_SETUP_OPTIONS_SYNC, sync_payload))
assert(t2_poll.options[0] == 2 and t2_poll.options[1] == 5 and t2_poll.options[2] == 1)
assert(not t2_poll:handle_message(protocol.MSG_SETUP_OPTIONS_SYNC, string.char(2, 1, 0)))
assert(not t2_poll:handle_message(protocol.MSG_SETUP_OPTIONS_SYNC, string.char(1, 0)))
local too_many_opts = string.char(1, 21) .. string.rep("\\x00", 21)
assert(not t2_poll:handle_message(protocol.MSG_SETUP_OPTIONS_SYNC, too_many_opts))
assert(not t2_poll:handle_message(protocol.MSG_SETUP_OPTIONS_SYNC, string.char(1, 3, 0, 1)))

local ok_opt, err_opt = t2_poll:send_setup_option(4, 7)
assert(ok_opt and err_opt == nil and t2_poll.options[4] == 7, "send_setup_option failed")
local opt_mt, opt_dec = protocol.sysex_decode(t2_poll_out[#t2_poll_out])
assert(opt_mt == protocol.MSG_SETUP_OPTION_SET and opt_dec == string.char(4, 7))
local bad_opt, bad_opt_err = t2_poll:send_setup_option(20, 1)
assert(not bad_opt and bad_opt_err == "bad_option_index")

-- 8. Negative-space safety with empty / partial mpc.* tables.
local empty_out = {}
local empty_tr = transport.new(function(raw) empty_out[#empty_out + 1] = raw end)
local empty_adapter = mpc_adapter.new(empty_tr, mpc_strict({}), nil)
assert(empty_adapter:poll_state_deltas() == 0 and #empty_out == 0, "empty mpc poll must be 0")
assert(not empty_adapter:handle_message(protocol.MSG_CMD_TRACK_PARAM, string.char(0, 1, 64)))
assert(not empty_adapter:handle_message(protocol.MSG_CMD_PRESS_BUTTON, string.char(1, 1)))
assert(not empty_adapter:handle_message(protocol.MSG_CMD_LAUNCH_CLIP, string.char(0, 0)))
assert(not empty_adapter:handle_message(protocol.MSG_CMD_ROTATE_QLINK, string.char(0, 1, 0)))

-- mpc.sequences does not exist in the real API (see Part A report): there is no
-- legitimate mock for the old "fallback sequences table lookup" path, so
-- build_sequence_payload must fail closed here too.
local seq_fallback_adapter = mpc_adapter.new(empty_tr, mpc_strict({}), nil)
local fb_pl, fb_err = seq_fallback_adapter:build_sequence_payload()
assert(fb_pl == nil and fb_err == "missing_sequence",
    "missing mpc.currentSequence must fail closed")
"""

LUA_TEST_MILESTONE2E_BODY: Final[str] = """
-- Milestone 2E: Full-Parity MPC OS 3.11 Bridge tests.
;(function()
local m2e_events = {}
local function make_btn(name)
    return {
        Hold = function() m2e_events[#m2e_events + 1] = name .. ":H" end,
        Release = function() m2e_events[#m2e_events + 1] = name .. ":R" end,
    }
end

local expected_surface_buttons = {
    { mpc_adapter.BTN_TEMPO, "tapTempo" },
    { mpc_adapter.BTN_SCALE, "padPerform" },
    { mpc_adapter.BTN_SHIFT, "shift" },
    { mpc_adapter.BTN_BROWSER, "browser" },
    { mpc_adapter.BTN_PROGRAM_EDIT, "programEdit" },
    { mpc_adapter.BTN_MAIN, "main" },
    { mpc_adapter.BTN_ERASE, "erase" },
}

local m2e_surface = { pads = {} }
for _, pair in ipairs(expected_surface_buttons) do
    m2e_surface[pair[2]] = make_btn(pair[2])
end
for pad_i = 0, 15 do
    m2e_surface.pads[pad_i] = { Colour = { value = (pad_i * 0x10000) + (pad_i * 0x100) + pad_i } }
end
m2e_surface.pads[0].Colour.value = 0xFF8040

local m2e_track0 = {
    Index = { value = 0 },
    Name = { value = "Kit 808" },
    Volume = { value = 0.5 },
    Pan = { value = 0.5 },
    Mute = { value = false },
    Solo = { value = false },
    RecArm = { value = false },
    Colour = { value = 0x12ABEF },
    Type = { value = "Drum" },
    PluginPresetName = { value = string.rep("P", 40) },
}
local m2e_track1 = {
    Index = { value = 1 },
    Name = { value = "Synth" },
    Volume = { value = 0.7 },
    Pan = { value = 0.5 },
    Mute = { value = false },
    Solo = { value = false },
    RecArm = { value = false },
    Colour = { value = 0x334455 },
    Type = { value = "Plugin" },
    PluginPresetName = { value = "Juno Pad" },
}

local arp_enabled = nil
local last_time_div = nil
local last_jump_pulse = nil
local rpc_calls = {}

local m2e_engine_mode = { CurrentMode = { value = "Main Mode" } }
m2e_engine_mode.RequestModeChange = function(mode)
    m2e_engine_mode.CurrentMode.value = mode
end
local m2e_mpc = {
    controlSurface = m2e_surface,
    engineMode = m2e_engine_mode,
    project = {
        New = function(default_tracks)
            rpc_calls[#rpc_calls + 1] = "New:" .. tostring(default_tracks)
        end,
    },
    sequencer = {
        Playing = { value = false },
        RecordState = { value = 0 },
        OverdubState = { value = 0 },
        Loop = { value = false },
        MetronomeEnabled = { value = false },
        GetBPM = function() return 120.0 end,
        PlayheadPosition = function() return 0 end,
        GetEndOrLoop = function() return 3840 end,
        JumpToPulse = function(pulse) last_jump_pulse = pulse end,
        arpeggiator = {
            SetEnabled = function(en) arp_enabled = en end,
        },
        quantiser = {
            SetTimeDivision = function(div) last_time_div = div end,
        },
    },
    tracks = {
        currentTrack = m2e_track0,
        normalTracks = { Count = { value = 2 }, [0] = m2e_track0, [1] = m2e_track1 },
        masterTracks = { Count = { value = 1 }, [0] = master_0 },
    },
}
mpc_strict(m2e_mpc)

local m2e_aperture = {
    clipProperties = {
        [0] = {
            [0] = {
                State = { value = "P" },
                Colour = { value = 0x00FF22 },
                Name = { value = string.rep("C", 40) },
            },
            [2] = {
                State = { value = 81 }, -- 'Q'
                Colour = { value = 0xAABBCC },
                Name = { value = "Intro" },
            },
        },
        [5] = {
            [7] = {
                State = { value = "S" },
                Colour = { value = 0x112233 },
                Name = { value = "Outro" },
            },
        },
    },
}

local m2e_out = {}
local m2e_tr = transport.new(function(raw) m2e_out[#m2e_out + 1] = raw end)
local m2e = mpc_adapter.new(m2e_tr, m2e_mpc, m2e_aperture)

-- 1. All 17 new SURFACE_BUTTON_MAP buttons (Hold + Release).
for _, pair in ipairs(expected_surface_buttons) do
    local btn_id, btn_name = pair[1], pair[2]
    local before = #m2e_events
    assert(m2e:handle_message(protocol.MSG_CMD_PRESS_BUTTON, string.char(btn_id, 1)))
    assert(m2e:handle_message(protocol.MSG_CMD_PRESS_BUTTON, string.char(btn_id, 0)))
    assert(m2e_events[before + 1] == btn_name .. ":H", "Hold mismatch for " .. btn_name)
    assert(m2e_events[before + 2] == btn_name .. ":R", "Release mismatch for " .. btn_name)
end

-- 2. CMD_SELECT_TRACK (0x2D) + clamping.
assert(m2e:handle_message(protocol.MSG_CMD_SELECT_TRACK, string.char(1)))
assert(m2e_track0.Index.value == 1, "CMD_SELECT_TRACK index=1 failed")
assert(m2e:handle_message(protocol.MSG_CMD_SELECT_TRACK, string.char(99)))
assert(m2e_track0.Index.value == 2, "CMD_SELECT_TRACK clamp to total_tracks-1 failed")
assert(m2e:handle_message(protocol.MSG_CMD_SELECT_TRACK, string.char(0)))
assert(m2e_track0.Index.value == 0, "CMD_SELECT_TRACK reset to 0 failed")
assert(not m2e:handle_message(protocol.MSG_CMD_SELECT_TRACK, ""))

-- 3. CMD_STRIP_ACTION (0x2A): ROLL, OFF, FADER, SCRUB + invalid.
assert(m2e:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_ROLL, 127, 1)
))
assert(arp_enabled == true and last_time_div == 7, "STRIP_MODE_ROLL press failed")
assert(m2e:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_OFF, 0, 0)
))
assert(arp_enabled == false, "STRIP_MODE_OFF must disable active roll arpeggiator")
assert(m2e:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_ROLL, 0, 0)
))
assert(arp_enabled == false and last_time_div == 0, "STRIP_MODE_ROLL release failed")
assert(m2e:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_FADER, 64, 1)
))
assert(math.abs(m2e_track0.Volume.value - (64 / 127.0)) < 0.001, "STRIP_MODE_FADER failed")
assert(m2e:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_SCRUB, 127, 1)
))
assert(last_jump_pulse == 3840, "STRIP_MODE_SCRUB full end failed")
assert(m2e:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_SCRUB, 0, 1)
))
assert(last_jump_pulse == 0, "STRIP_MODE_SCRUB zero failed")
assert(not m2e:handle_message(protocol.MSG_CMD_STRIP_ACTION, string.char(9, 0, 0)))
assert(not m2e:handle_message(protocol.MSG_CMD_STRIP_ACTION, string.char(1, 0)))

-- 4. CMD_WINDOW_ACTION (0x2C): codes 1, 3-10 + malformed. Code 2 (MPC_MENU) has no mode
-- name -- it presses the real controlSurface "menu" button instead; see its
-- menu.Press()-only test in the MPC311 parity block below.
local expected_modes = {
    [1] = "Q-Links",
    [3] = "Track Select",
    [4] = "Pad Mixer",
    [5] = "Looper",
    [6] = "Track Mixer",
    [7] = "Main Mode",
    [8] = "Grid View",
    [9] = "Next Sequence",
    [10] = "Song",
}
for action_id, mode_name in pairs(expected_modes) do
    local payload = string.char(action_id, 0, 0, 0, 0)
    assert(m2e:handle_message(protocol.MSG_CMD_WINDOW_ACTION, payload))
    assert(m2e_mpc.engineMode.CurrentMode.value == mode_name, "window mode mismatch: " .. mode_name)
end
assert(not m2e:handle_message(protocol.MSG_CMD_WINDOW_ACTION, string.char(0, 0, 0, 0, 0)))
assert(not m2e:handle_message(protocol.MSG_CMD_WINDOW_ACTION, string.char(11, 0, 0, 0, 0)))
assert(not m2e:handle_message(protocol.MSG_CMD_WINDOW_ACTION, string.char(1, 0, 0)))

-- 5. CMD_EFFECTS_RPC (0x2B): valid op range + malformed.
assert(m2e:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(1, 2, 3)))
assert(rpc_calls[1] == "New:true", "CMD_EFFECTS_RPC dispatch failed")
assert(m2e.last_effects_rpc.op == 1 and m2e.last_effects_rpc.arg_b == 3)
assert(not m2e:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(0, 0, 0)))
-- 20 is one past RPC_OP_SONG_CLEAR (19, Song Tools' own last op); see docs/controls.md,
-- "Song", "Song tools".
assert(not m2e:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(20, 0, 0)))
assert(not m2e:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(1, 2)))

-- 6. build_track_meta_payload (0x2E) + pstring truncation + Preset fallback, plus
--    the new bank_kind/bank_index/total_track_count fields (both m2e tracks are
--    normal tracks: bank_kind NORMAL, bank_index == their own index; total is
--    normalTracks.Count(2) + masterTracks.Count(1) = 3).
local tm0, tm0_err = m2e:build_track_meta_payload(0)
assert(tm0_err == nil, "build_track_meta_payload(0) failed")
assert(string.byte(tm0, 1) == 0 and string.byte(tm0, 2) == 0x12)
assert(string.byte(tm0, 3) == 0xAB and string.byte(tm0, 4) == 0xEF)
-- track_bank_kind.NORMAL == 0 (protocol/layouts.toml, [enums.track_bank_kind]).
assert(
    string.byte(tm0, 5) == 0 and string.byte(tm0, 6) == 0 and string.byte(tm0, 7) == 3,
    "track_meta bank fields mismatch"
)
local tlen0 = string.byte(tm0, 8)
assert(tlen0 == 4 and string.sub(tm0, 9, 12) == "Drum", "track_meta type pstring mismatch")
local plen0 = string.byte(tm0, 13)
assert(plen0 == 32 and #tm0 == 7 + 1 + 4 + 1 + 32, "track_meta preset truncation mismatch")

local tm1, tm1_err = m2e:build_track_meta_payload(1)
assert(tm1_err == nil and string.byte(tm1, 1) == 1 and string.byte(tm1, 2) == 0x33)
assert(
    string.byte(tm1, 5) == 0 and string.byte(tm1, 6) == 1 and string.byte(tm1, 7) == 3,
    "track_meta bank fields mismatch (tm1)"
)
assert(string.sub(tm1, 9, 14) == "Plugin" and string.sub(tm1, 16, 23) == "Juno Pad")
local tm_bad, tm_bad_err = m2e:build_track_meta_payload(300)
assert(tm_bad == nil and tm_bad_err == "bad_track_index")

-- 7. build_clip_payload (0x28) + truncation + bounds.
local cl00, cl00_err = m2e:build_clip_payload(0, 0)
assert(cl00_err == nil and #cl00 == 7 + 32, "clip(0,0) len mismatch")
assert(string.byte(cl00, 1) == 0 and string.byte(cl00, 2) == 0)
assert(string.byte(cl00, 3) == string.byte("P") and string.byte(cl00, 5) == 0xFF)
assert(string.byte(cl00, 7) == 32, "clip(0,0) name truncation mismatch")
local cl02, cl02_err = m2e:build_clip_payload(0, 2)
assert(cl02_err == nil and string.byte(cl02, 3) == 81 and string.sub(cl02, 8) == "Intro")
local cl_oob, cl_oob_err = m2e:build_clip_payload(6, 0)
assert(cl_oob == nil and cl_oob_err == "bad_clip_coord")
local cl_oob2, cl_oob2_err = m2e:build_clip_payload(0, 8)
assert(cl_oob2 == nil and cl_oob2_err == "bad_clip_coord")

-- 8. build_key_lights_payload (0x29) on Drum vs non-Drum track (strictly 7-bit NI palette).
local kl, kl_err = m2e:build_key_lights_payload()
assert(kl_err == nil and #kl == 3 + 16, "key_lights drum payload len mismatch")
assert(string.byte(kl, 1) == 36 and string.byte(kl, 2) == 1 and string.byte(kl, 3) == 16)
for i = 4, #kl do
    local b = string.byte(kl, i)
    assert(b >= 0 and b <= 127, "drum key_lights byte out of 7-bit range: " .. b)
end
assert(string.byte(kl, 4) >= 73 and string.byte(kl, 4) <= 121, "pad 0 lit palette range")

m2e_track0.Index.value = 1 -- switches resolved track to m2e_track1 (Plugin)
local kl_scale, kl_sc_err = m2e:build_key_lights_payload()
assert(kl_sc_err == nil and #kl_scale == 3 + 49, "key_lights scale payload len mismatch")
assert(string.byte(kl_scale, 1) == 36 and string.byte(kl_scale, 2) == 0)
assert(string.byte(kl_scale, 3) == 49, "key_lights scale count mismatch")
for i = 4, #kl_scale do
    local b = string.byte(kl_scale, i)
    assert(b >= 0 and b <= 127, "scale key_lights byte out of 7-bit range: " .. b)
end
assert(string.byte(kl_scale, 4) == 5, "C root key must be red (5)")
m2e_track0.Index.value = 0

-- 9. poll_state_deltas() covers track_meta + timeline + 3 clips + key_lights + delta suppression.
-- transport(1) + track(1) + track_meta(1) + mixer(1) + timeline(1) + clips(3) + key_lights(1) = 9
assert(m2e:poll_state_deltas() == 9 and #m2e_out == 9, "m2e initial poll count mismatch")
assert(m2e:poll_state_deltas() == 0 and #m2e_out == 9, "m2e delta suppression failed")

m2e_track0.Colour.value = 0xCAFE01
m2e_aperture.clipProperties[5][7].State.value = "P"
m2e_surface.pads[0].Colour.value = 0x0000FF
assert(m2e:poll_state_deltas() == 3 and #m2e_out == 12, "m2e incremental delta count mismatch")
assert(m2e:poll_state_deltas() == 0 and #m2e_out == 12, "m2e post-delta suppression failed")

-- 10. Negative-space safety on empty/partial mpc.* tables for all new commands & builders.
assert(not empty_adapter:handle_message(protocol.MSG_CMD_SELECT_TRACK, string.char(0)))
assert(not empty_adapter:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_ROLL, 64, 1)
))
assert(not empty_adapter:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_FADER, 64, 1)
))
assert(not empty_adapter:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_SCRUB, 64, 1)
))
assert(empty_adapter:handle_message(
    protocol.MSG_CMD_STRIP_ACTION, string.char(mpc_adapter.STRIP_MODE_OFF, 0, 0)
))
assert(not empty_adapter:handle_message(
    protocol.MSG_CMD_WINDOW_ACTION, string.char(1, 0, 0, 0, 0)
))
assert(empty_adapter:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(2, 0, 0)))
assert(not empty_adapter:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(0, 0, 0)))
assert(empty_adapter:build_track_meta_payload(0) == nil)
assert(empty_adapter:build_clip_payload(0, 0) == nil)
assert(empty_adapter:build_key_lights_payload() == nil)
assert(empty_adapter:build_song_payload() == nil)
assert(empty_adapter:build_sound_knob_payload(0) == nil)
end)()
"""

LUA_TEST_MILESTONE3C_BODY: Final[str] = """
-- Milestone 3C: Startup Project Detection, Project RPCs, Song & Sound Knob Polling.
;(function()
-- 1. Select Project detection: normalTracks.Count == 0 emits MSG_STATE_MIXER (0, 0),
--    while empty {} still returns nil, "missing_tracks".
local empty_mx, empty_mx_err = empty_adapter:build_mixer_payload(0)
assert(empty_mx == nil and empty_mx_err == "missing_tracks", "empty {} must fail missing_tracks")

local proj_sel_out = {}
local proj_sel_tr = transport.new(function(raw) proj_sel_out[#proj_sel_out + 1] = raw end)
local proj_sel_mpc = mpc_strict({
    tracks = {
        normalTracks = { Count = { value = 0 } },
        masterTracks = { Count = { value = 0 } },
    },
})
local proj_sel_adapter = mpc_adapter.new(proj_sel_tr, proj_sel_mpc, nil)
local ps_mx, ps_mx_err = proj_sel_adapter:build_mixer_payload(0)
assert(ps_mx_err == nil and ps_mx == string.char(0, 0), "0 tracks must emit (0, 0) mixer payload")
assert(proj_sel_adapter:poll_state_deltas() == 1 and #proj_sel_out == 1, "select project poll")
local ps_mt, ps_dec = protocol.sysex_decode(proj_sel_out[1])
assert(ps_mt == protocol.MSG_STATE_MIXER and ps_dec == string.char(0, 0), "select project wire")
assert(proj_sel_adapter:poll_state_deltas() == 0, "select project delta suppression")

-- Absent masterTracks with normalTracks.Count == 0 also emits (0, 0).
local proj_sel_no_master = mpc_adapter.new(proj_sel_tr, mpc_strict({
    tracks = { normalTracks = { Count = { value = 0 } } },
}), nil)
local ps_nm, ps_nm_err = proj_sel_no_master:build_mixer_payload(0)
assert(ps_nm_err == nil and ps_nm == string.char(0, 0), "absent masterTracks must emit (0, 0)")
end)()

;(function()
-- 2. CMD_EFFECTS_RPC: op 1 (New), op 4 (Save); op 3 (SELECT_ITEM) has no
--    documented mpc.* mechanism at all and must fail closed rather than guess one.
--    op 8 (SELECT_KEYGROUP, app_controller_encoder_sound) has a real, defined
--    meaning: record the keygroup row for dispatch_pad_mixer_column, with no
--    mpc.* call of its own.
local proj_events = {}
local proj_tr = transport.new(function() end)
local proj_adapter = mpc_adapter.new(proj_tr, mpc_strict({
    project = {
        New = function() proj_events[#proj_events + 1] = "project.New" end,
        Save = function() proj_events[#proj_events + 1] = "project.Save" end,
    },
}), nil)
assert(proj_adapter:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(1, 0, 0)))
assert(proj_adapter.last_effects_rpc.op == 1, "op 1 last_effects_rpc")
-- In-range op 3 with no documented handler is acknowledged (valid frame) but does nothing.
assert(proj_adapter:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(3, 0, 0)))
assert(proj_adapter:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(4, 0, 0)))
assert(#proj_events == 2, "op 3 SELECT_ITEM must not call anything")
assert(proj_events[1] == "project.New", "expected project.New")
assert(proj_events[2] == "project.Save", "expected project.Save for op 4")

-- op 8 SELECT_KEYGROUP: no mpc.* call, just records the target column.
assert(proj_adapter:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(8, 5, 0)))
assert(#proj_events == 2, "op 8 SELECT_KEYGROUP must not call project.New/Save")
assert(proj_adapter.last_effects_rpc.op == 8, "op 8 last_effects_rpc")
assert(
    proj_adapter.pad_mixer_target_keygroup == 5,
    "op 8 must set pad_mixer_target_keygroup to arg_a"
)
end)()

;(function()
-- 3. STATE_SONG (0x27) & STATE_SOUND_KNOB (0x23): mpc.song exposes only mutation
-- functions (PushStep/InsertStep/DeleteStep/ModifySequence/ModifyRepeats/Clear),
-- with no member to read the step list back, and mpc.sound does not exist at all
-- in the real API (see Part A report). Both builders must therefore fail closed
-- against any strictly SDK-compliant mock; there is no legitimate way to mock a
-- "found" path for either.
local s3c_out = {}
local s3c_tr = transport.new(function(raw) s3c_out[#s3c_out + 1] = raw end)
local s3c_mpc = mpc_strict({
    song = {
        Clear = function() end,
    },
})
local s3c = mpc_adapter.new(s3c_tr, s3c_mpc, nil)

local song_pl, song_err = s3c:build_song_payload()
assert(song_pl == nil and song_err == "missing_song", "song must be unavailable: no readback API")

local sk0, sk0_err = s3c:build_sound_knob_payload(0)
assert(
    sk0 == nil and sk0_err == "missing_sound_knobs",
    "sound knobs must be unavailable: mpc.sound does not exist"
)
local sk_bad, sk_bad_err = s3c:build_sound_knob_payload(8)
assert(sk_bad == nil and sk_bad_err == "bad_sound_knob_index", "expected bad_sound_knob_index")

-- Poll deltas: neither song nor sound-knob state can ever be populated, so 0.
assert(s3c:poll_state_deltas() == 0 and #s3c_out == 0, "s3c poll count mismatch")
assert(s3c:poll_state_deltas() == 0 and #s3c_out == 0, "s3c delta suppression failed")
end)()
"""

LUA_TEST_USERDATA_PROJECT_BODY: Final[str] = """
-- MPC OS 3.11 C++ userdata compatibility + deferred HandleTimer project loading
-- + resolve_project_path across projects / demos / templates.
;(function()
local real_type = type
local real_loadfile = loadfile
local function ud_obj(tbl)
    return setmetatable(tbl, { __ud = true })
end
local function ud_fn(fn)
    return setmetatable({}, {
        __ud = true,
        __call = function(_, ...) return fn(...) end,
    })
end

local ok_ud, ud_err = pcall(function()
    _G.type = function(v)
        if real_type(v) == "table" then
            local mt = getmetatable(v)
            if mt and mt.__ud then
                return "userdata"
            end
        end
        return real_type(v)
    end
    _G.loadfile = function(path, mode, env)
        if path == "/tmp/s61fx/projects.lua" then
            return function()
                return {
                    { "Song1", "/media/Song1.xpj" },
                    demos = { { "Demo1", "/media/Demo1.xpj" } },
                    templates = { { "Tpl1", "/media/Tpl1.xpj" } },
                    next_version = "/media/Song1_v2.xpj",
                }
            end
        end
        return real_loadfile(path, mode, env)
    end

    local ud_events = {}
    local ud_sent = {}
    local ud_cc_regs = {}
    local ud_aperture_calls = {}
    local ud_timer_ms = nil
    local ud_count_in_enabled = false
    local ud_track0 = ud_obj({
        Index = ud_obj({ value = 0 }),
        Name = ud_obj({ value = "UD Track" }),
        Volume = ud_obj({ value = 0.5 }),
        Pan = ud_obj({ value = 0.5 }),
        Mute = ud_obj({ value = false }),
        Solo = ud_obj({ value = false }),
        RecArm = ud_obj({ value = true }),
    })
    local ud_mpc = ud_obj({
        controlSurface = ud_obj({
            playStart = ud_obj({
                Hold = ud_fn(function() ud_events[#ud_events + 1] = "playStart.Hold" end),
                Release = ud_fn(function() ud_events[#ud_events + 1] = "playStart.Release" end),
            }),
        }),
        sequencer = ud_obj({
            Playing = ud_obj({ value = false }),
            RecordState = ud_obj({ value = 0 }),
            OverdubState = ud_obj({ value = 0 }),
            Loop = ud_obj({ value = false }),
            MetronomeEnabled = ud_obj({ value = false }),
            GetBPM = ud_fn(function() return 128.0 end),
            PlayheadPosition = ud_fn(function() return 480 end),
            GetCountInEnable = ud_fn(function() return ud_count_in_enabled end),
            SetCountInEnable = ud_fn(function(en)
                ud_count_in_enabled = en
                ud_events[#ud_events + 1] = "CountIn:" .. tostring(en)
            end),
        }),
        tracks = ud_obj({
            currentTrack = ud_track0,
            normalTracks = ud_obj({ Count = ud_obj({ value = 1 }), [0] = ud_track0 }),
            masterTracks = ud_obj({ Count = ud_obj({ value = 0 }) }),
            SetInsertEnabled = ud_fn(function(tname, slot, en)
                ud_events[#ud_events + 1] = string.format(
                    "SetInsertEnabled:%s:%d:%s", tname, slot, tostring(en)
                )
            end),
            SetGlobalInsertEnabled = ud_fn(function(tname, en)
                ud_events[#ud_events + 1] = string.format(
                    "SetGlobalInsertEnabled:%s:%s", tname, tostring(en)
                )
            end),
        }),
        engineMode = ud_obj({
            CurrentMode = ud_obj({ value = "Startup Wizard" }),
            CurrentPopup = ud_obj({ value = "New Project" }),
            RequestModeChange = ud_fn(function(mode)
                ud_events[#ud_events + 1] = "mode:" .. tostring(mode)
            end),
        }),
        ui = ud_obj({
            popups = ud_obj({
                CloseCurrentPopup = ud_fn(function()
                    ud_events[#ud_events + 1] = "close_popup"
                end),
            }),
        }),
        project = ud_obj({
            New = ud_fn(function(arg)
                ud_events[#ud_events + 1] = "New:" .. tostring(arg)
            end),
            Load = ud_fn(function(path)
                ud_events[#ud_events + 1] = "Load:" .. tostring(path)
            end),
            Save = ud_fn(function(path)
                ud_events[#ud_events + 1] = "Save:" .. tostring(path)
            end),
            SaveTrackFXRack = ud_fn(function(tname, path)
                ud_events[#ud_events + 1] = "SaveRack:" .. tostring(tname) .. ":" .. tostring(path)
            end),
        }),
    })
    local ud_midi_out = ud_obj({
        SendMIDISysex = ud_fn(function(body, port)
            ud_sent[#ud_sent + 1] = { body = body, port = port }
        end),
    })
    local ud_timer = ud_obj({
        Start = ud_fn(function(ms) ud_timer_ms = ms end),
        Stop = ud_fn(function() ud_events[#ud_events + 1] = "timer.Stop" end),
    })
    local ud_aperture = ud_obj({
        SetFollowsTUI = ud_fn(function(v)
            ud_aperture_calls[#ud_aperture_calls + 1] = "SetFollowsTUI:" .. tostring(v)
        end),
        SetFollowsTUIActiveMatrix = ud_fn(function(v)
            ud_aperture_calls[#ud_aperture_calls + 1] = "SetFollowsTUIActiveMatrix:" .. tostring(v)
        end),
        SetColumns = ud_fn(function(v)
            ud_aperture_calls[#ud_aperture_calls + 1] = "SetColumns:" .. tostring(v)
        end),
        SetRows = ud_fn(function(v)
            ud_aperture_calls[#ud_aperture_calls + 1] = "SetRows:" .. tostring(v)
        end),
        SetLabel = ud_fn(function(v)
            ud_aperture_calls[#ud_aperture_calls + 1] = "SetLabel:" .. tostring(v)
        end),
        Hide = ud_fn(function()
            ud_events[#ud_events + 1] = "aperture.Hide"
        end),
    })
    local ud_ctrl = {
        midiOut = ud_midi_out,
        timer = ud_timer,
        clipMatrixAperture = ud_aperture,
        mappings = ud_obj({
            script = ud_obj({
                AddCCToScript = ud_fn(function(ch, cc)
                    ud_cc_regs[#ud_cc_regs + 1] = string.format("%d:%d", ch, cc)
                end),
            }),
        }),
    }

    -- Verify transport.mpc_sysex_sender accepts userdata midi_out & SendMIDISysex.
    local ud_sender = transport.mpc_sysex_sender(ud_midi_out, 0)
    ud_sender(assert(protocol.sysex_encode(protocol.MSG_HELLO, "")))
    assert(#ud_sent == 1, "userdata mpc_sysex_sender failed")

    local ud_globals = { mpc = ud_mpc, kompleteKontrolS61Controls = ud_ctrl }
    mpc_adapter.attach_mpc_hooks(ud_globals, "0.9.3")
    local ud_ctrl_hooks = ud_globals.kompleteKontrolS61Controls
    local ok_l, err_l = ud_ctrl_hooks.OnLoad()
    assert(ok_l and err_l == nil, "userdata OnLoad failed: " .. tostring(err_l))
    assert(ud_timer_ms == 40, "userdata timer.Start not called")
    -- Verify AddCCToScript(0, 114/115/116) registration.
    assert(#ud_cc_regs == 3, "expected 3 AddCCToScript calls")
    assert(ud_cc_regs[1] == "0:114" and ud_cc_regs[2] == "0:115" and ud_cc_regs[3] == "0:116")
    -- Verify clipMatrixAperture configuration in OnLoad.
    assert(ud_aperture_calls[1] == "SetFollowsTUI:false", "SetFollowsTUI mismatch")
    assert(ud_aperture_calls[2] == "SetFollowsTUIActiveMatrix:false", "SetFollowsTUIActiveMatrix")
    assert(ud_aperture_calls[3] == "SetColumns:6", "SetColumns mismatch")
    assert(ud_aperture_calls[4] == "SetRows:8", "SetRows mismatch")
    assert(ud_aperture_calls[5] == "SetLabel:S61", "SetLabel mismatch")
    -- +1 vs. the pre-STATE_ENGINE_MODE baseline: engineMode here has both
    -- CurrentMode and CurrentPopup, so build_engine_mode_payload succeeds too.
    assert(ud_ctrl_hooks.HandleTimer() == 4, "userdata initial HandleTimer poll mismatch")

    local function send_ud_cc(msg_type, payload)
        local frame = assert(protocol.sysex_encode(msg_type, payload))
        local packed = string.sub(frame, protocol.HEADER_BYTES + 1, #frame - protocol.FOOTER_BYTES)
        local ck = protocol.cc_checksum(msg_type, packed)
        assert(ud_ctrl_hooks.HandleMIDICC(0, protocol.CC_FRAME_START, msg_type))
        for i = 1, #packed do
            assert(ud_ctrl_hooks.HandleMIDICC(0, protocol.CC_FRAME_DATA, string.byte(packed, i)))
        end
        assert(ud_ctrl_hooks.HandleMIDICC(0, protocol.CC_FRAME_END, ck))
    end

    -- op 1 (New Project): must NOT execute inside HandleMIDICC, MUST run on HandleTimer.
    send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(1, 0, 0))
    assert(#ud_events == 0, "project.New must be deferred until HandleTimer")
    ud_ctrl_hooks.HandleTimer()
    assert(ud_events[1] == "New:true", "expected project.New(true), got " .. tostring(ud_events[1]))
    assert(ud_events[2] == "close_popup", "expected CloseCurrentPopup")
    assert(ud_events[3] == "mode:Main Mode", "expected RequestModeChange('Main Mode')")

    -- op 2 (Load): projects[1], demos[1], templates[1] via resolve_project_path on HandleTimer.
    local expected_paths = {
        { 1, "/media/Song1.xpj" },
        { 2, "/media/Demo1.xpj" },
        { 3, "/media/Tpl1.xpj" },
    }
    for _, case in ipairs(expected_paths) do
        local before = #ud_events
        send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(2, case[1], 0))
        assert(#ud_events == before, "project.Load must be deferred until HandleTimer")
        ud_ctrl_hooks.HandleTimer()
        assert(
            ud_events[before + 1] == "Load:" .. case[2],
            "expected Load:" .. case[2] .. ", got " .. tostring(ud_events[before + 1])
        )
        assert(ud_events[before + 2] == "close_popup", "expected CloseCurrentPopup after Load")
        assert(ud_events[before + 3] == "mode:Main Mode", "expected Main Mode after Load")
    end

    -- op 4 (SAVE_VERSION): deferred until HandleTimer, uses next_version path.
    local before_sv = #ud_events
    send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(4, 0, 0))
    assert(#ud_events == before_sv, "SAVE_VERSION must be deferred until HandleTimer")
    ud_ctrl_hooks.HandleTimer()
    assert(
        ud_events[before_sv + 1] == "Save:/media/Song1_v2.xpj",
        "expected Save:/media/Song1_v2.xpj, got " .. tostring(ud_events[before_sv + 1])
    )

    -- op 6 (FX_BYPASS): slot 2 off and global (arg_a == 4) on.
    local before_fx = #ud_events
    send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(6, 2, 0))
    assert(
        ud_events[before_fx + 1] == "SetInsertEnabled:UD Track:2:false",
        "expected SetInsertEnabled:UD Track:2:false"
    )
    send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(6, 4, 1))
    assert(
        ud_events[before_fx + 2] == "SetGlobalInsertEnabled:UD Track:true",
        "expected SetGlobalInsertEnabled:UD Track:true"
    )

    -- op 7 (FX_PRESET) phase 0 (SAVE_NOW): calls SaveTrackFXRack on now.xfx, not deferred.
    local before_pr = #ud_events
    send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(7, 0, 0))
    assert(
        ud_events[before_pr + 1] == "SaveRack:UD Track:/tmp/s61fx/now.xfx",
        "expected SaveTrackFXRack call on now.xfx"
    )

    -- op 7 phase 1 (LOAD_NEXT): mpc.project.Load must be deferred until HandleTimer, as
    -- the project RPC ops above.
    local before_ln = #ud_events
    send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(7, 1, 0))
    assert(#ud_events == before_ln, "FX_PRESET LOAD_NEXT must be deferred until HandleTimer")
    ud_ctrl_hooks.HandleTimer()
    assert(
        ud_events[before_ln + 1] == "Load:/tmp/s61fx/next.xfx",
        "expected Load:/tmp/s61fx/next.xfx, got " .. tostring(ud_events[before_ln + 1])
    )

    -- op 7 phase 0 again, but mid-recording: helper/effects.c waits up to ~8s for a save,
    -- so a save must never start while the MPC is recording.
    ud_mpc.sequencer.RecordState.value = 1
    local before_rec = #ud_events
    send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(7, 0, 0))
    assert(#ud_events == before_rec, "FX_PRESET SAVE_NOW must not run while recording")
    ud_mpc.sequencer.RecordState.value = 0

    -- op 7 phase 2 (SAVE_KEEP): calls SaveTrackFXRack on keep.xfx, not deferred.
    local before_sk = #ud_events
    send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(7, 2, 0))
    assert(
        ud_events[before_sk + 1] == "SaveRack:UD Track:/tmp/s61fx/keep.xfx",
        "expected SaveTrackFXRack call on keep.xfx"
    )

    -- op 7 phase 3 (LOAD_KEEP): also deferred until HandleTimer.
    local before_lk = #ud_events
    send_ud_cc(protocol.MSG_CMD_EFFECTS_RPC, string.char(7, 3, 0))
    assert(#ud_events == before_lk, "FX_PRESET LOAD_KEEP must be deferred until HandleTimer")
    ud_ctrl_hooks.HandleTimer()
    assert(
        ud_events[before_lk + 1] == "Load:/tmp/s61fx/keep.xfx",
        "expected Load:/tmp/s61fx/keep.xfx, got " .. tostring(ud_events[before_lk + 1])
    )

    -- PLAY_START (26): controlSurface.playStart.Hold()/Release()
    local before_ps = #ud_events
    send_ud_cc(protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_PLAY_START, 1))
    send_ud_cc(protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_PLAY_START, 0))
    assert(ud_events[before_ps + 1] == "playStart.Hold", "expected playStart.Hold")
    assert(ud_events[before_ps + 2] == "playStart.Release", "expected playStart.Release")

    -- COUNT_IN (27): toggles GetCountInEnable/SetCountInEnable
    local before_ci = #ud_events
    send_ud_cc(protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_COUNT_IN, 1))
    assert(ud_events[before_ci + 1] == "CountIn:true", "expected CountIn:true")
    send_ud_cc(protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_COUNT_IN, 1))
    assert(ud_events[before_ci + 2] == "CountIn:false", "expected CountIn:false")

    -- Fallback on userdata, no controlSurface.playStart object: sequencer.PlayStart().
    local fb_events = {}
    local fb_mpc = ud_obj({
        sequencer = ud_obj({
            PlayStart = ud_fn(function() fb_events[#fb_events + 1] = "PlayStart" end),
        }),
    })
    local fb_tr = transport.new(function() end)
    local fb_adp = mpc_adapter.new(fb_tr, fb_mpc, nil)
    assert(fb_adp:handle_message(
        protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_PLAY_START, 1)
    ))
    assert(fb_events[1] == "PlayStart", "expected sequencer.PlayStart fallback")
    -- No controlSurface and no Get/SetCountInEnable: must fail closed, not guess a property.
    assert(not fb_adp:handle_message(
        protocol.MSG_CMD_PRESS_BUTTON, string.char(mpc_adapter.BTN_COUNT_IN, 1)
    ), "COUNT_IN must not succeed without GetCountInEnable/SetCountInEnable")

    ud_ctrl_hooks.OnUnload()
    assert(ud_events[#ud_events - 1] == "timer.Stop", "expected userdata timer.Stop on OnUnload")
    assert(ud_events[#ud_events] == "aperture.Hide", "expected aperture.Hide on OnUnload")
end)
_G.type = real_type
_G.loadfile = real_loadfile
assert(ok_ud, tostring(ud_err))
end)()
"""

LUA_TEST_MPC311_PARITY_BODY: Final[str] = """
-- MPC OS 3.11 Exact-Parity Regression Tests (P0 audit fixes).
;(function()
local ev = {}
local real_loadfile = loadfile
local ok_p, err_p = pcall(function()
    _G.loadfile = function(path, mode, env)
        if path == "/tmp/s61fx/scale.lua" then
            return function() return { "D", "Natural Minor" } end
        elseif path == "/tmp/s61fx/scalenow.lua" then
            return function() return { "F#", "Lydian" } end
        elseif path == "/tmp/s61fx/projects.lua" then
            return function()
                return {
                    { "Beat", "/media/Beat.xpj", 0, 0, "/media/Beat_v3.xpj" },
                }
            end
        end
        return real_loadfile(path, mode, env)
    end

    local function forbid_hold(name)
        return {
            Hold = function() error("FORBIDDEN Hold() called on " .. name) end,
            Release = function() error("FORBIDDEN Release() called on " .. name) end,
            Press = function() ev[#ev + 1] = name .. ".Press" end,
        }
    end

    local cur_mode = "Main Mode"
    local cur_popup = "No Popup"
    local cur_auto = "Read"
    local arp_state = false
    -- MSG_CMD_CLIP_TOOL: col0 has clips at rows 0-1, col1 only at row 0; rows 2-3
    -- are empty in both columns (4 rows x 2 columns total).
    local clip_occupied = {
        [0] = { [0] = true, [1] = true },
        [1] = { [0] = true },
    }
    local drum_track = {
        Index = { value = 0 },
        Name = { value = "Kit 1" },
        Type = { value = "Drum" },
        Colour = { value = 0xFF0000 },
        PluginPresetName = { value = "MPC311 Preset" },
        NextPluginPreset = function() ev[#ev + 1] = "NextPluginPreset" end,
        PrevPluginPreset = function() ev[#ev + 1] = "PrevPluginPreset" end,
    }
    local audio_track = {
        Index = { value = 1 },
        Name = { value = "Vocal" },
        Type = { value = "Audio" },
    }
    local plugin_track = {
        Index = { value = 2 },
        Name = { value = "Lead" },
        Type = { value = "Plugin" },
        PluginPresetName = { value = "Saw Lead" },
    }
    local v_pads = {}
    for i = 0, 15 do
        v_pads[i] = { Colour = { value = (i == 0) and 0xFF0000 or 0 } }
    end

    local p_mpc = {
        controlSurface = {
            -- Negative-space guards: fullLevel/tc/arp/menu are real controlSurface
            -- button names, so these assert the adapter never Hold()s/Release()s
            -- them when a more specific real mechanism (project.*, sequencer.*,
            -- engineMode.*) is available instead.
            fullLevel = forbid_hold("fullLevel"),
            tc = forbid_hold("tc"),
            arp = forbid_hold("arp"),
            menu = forbid_hold("menu"),
            shift = { Hold = function() end, Release = function() end },
            pads = { virtual = v_pads },
            -- TargetName is real; there is no real qlink member that exposes
            -- display text (DisplayValue/ValueText are not documented -- see Part A
            -- report), so these cannot drive build_timeline_payload's Q-Link
            -- fallback at all against a strictly SDK-compliant mock.
            qlinks = {
                [0] = { TargetName = { value = "SEQUENCE LENGTH" } },
                [1] = { TargetName = { value = "SEQUENCE LOOP START" } },
                [2] = { TargetName = { value = "SEQUENCE LOOP END" } },
            },
        },
        project = {
            GlobalAutomationFilterType = {
                value = "Read",
            },
            Save = function(path) ev[#ev + 1] = "Save:" .. tostring(path) end,
            Load = function(path) ev[#ev + 1] = "Load:" .. tostring(path) end,
        },
        sequencer = {
            arpeggiator = {
                SetEnabled = function(en)
                    arp_state = en
                    ev[#ev + 1] = "arp:" .. tostring(en)
                end,
            },
            quantiser = { Enabled = { value = false } },
            JumpToPulse = function(pulse) ev[#ev + 1] = "JumpToPulse:" .. tostring(pulse) end,
            Loop = { value = true },
        },
        engineMode = {
            CurrentMode = { value = cur_mode },
            CurrentPopup = { value = cur_popup },
            RequestModeChange = function(m)
                cur_mode = m
                p_mpc_ref.engineMode.CurrentMode.value = m
                ev[#ev + 1] = "mode:" .. m
            end,
        },
        ui = {
            popups = {
                CloseCurrentPopup = function() ev[#ev + 1] = "CloseCurrentPopup" end,
            },
        },
        tracks = {
            currentTrack = drum_track,
            normalTracks = {
                Count = { value = 3 },
                [0] = drum_track,
                [1] = audio_track,
                [2] = plugin_track,
            },
            masterTracks = { Count = { value = 0 } },
            SetTrackMonitorState = function(name, mode)
                ev[#ev + 1] = string.format("SetTrackMonitorState:%s:%d", name, mode)
            end,
        },
        clipMatrix = {
            GetRows = function() return 4 end,
            GetColumns = function() return 2 end,
            HasClip = function(col, row)
                return clip_occupied[col] ~= nil and clip_occupied[col][row] == true
            end,
            CopyClip = function(fc, fr, tc, tr)
                ev[#ev + 1] = string.format("CopyClip:%d:%d:%d:%d", fc, fr, tc, tr)
            end,
            CopyRow = function(fr, tr)
                ev[#ev + 1] = string.format("CopyRow:%d:%d", fr, tr)
            end,
            SetClipName = function(c, r, name)
                ev[#ev + 1] = string.format("SetClipName:%d:%d:%s", c, r, name)
            end,
            SetClipLoopEnd = function(c, r, ticks)
                ev[#ev + 1] = string.format("SetClipLoopEnd:%d:%d:%d", c, r, ticks)
            end,
            SelectClip = function(c, r)
                ev[#ev + 1] = string.format("SelectClip:%d:%d", c, r)
            end,
            DeleteClip = function(c, r)
                ev[#ev + 1] = string.format("DeleteClip:%d:%d", c, r)
            end,
            DeleteRow = function(r)
                ev[#ev + 1] = string.format("DeleteRow:%d", r)
            end,
            InsertRowAndCapture = function(r)
                ev[#ev + 1] = string.format("InsertRowAndCapture:%d", r)
            end,
            SelectRow = function(r)
                ev[#ev + 1] = string.format("SelectRow:%d", r)
            end,
            TriggerArrangeTrack = function(c)
                ev[#ev + 1] = string.format("TriggerArrangeTrack:%d", c)
            end,
            SetRowColour = function(r, argb)
                ev[#ev + 1] = string.format("SetRowColour:%d:%d", r, argb)
            end,
        },
    }
    mpc_strict(p_mpc)
    p_mpc_ref = p_mpc
    local p_tr = transport.new(function() end)
    local p_adp = mpc_adapter.new(p_tr, p_mpc, nil)

    local function press_btn(bid, st)
        return p_adp:handle_message(protocol.MSG_CMD_PRESS_BUTTON, string.char(bid, st))
    end

    -- 1. BTN_FIXED_VEL calls Press() on press only (NEVER Hold/Release).
    assert(press_btn(mpc_adapter.BTN_FIXED_VEL, 1))
    assert(press_btn(mpc_adapter.BTN_FIXED_VEL, 0))
    assert(ev[#ev] == "fullLevel.Press", "BTN_FIXED_VEL must call fullLevel.Press()")

    -- 2. BTN_QUANTIZE calls tc.Press() on release only (NEVER Hold on press).
    local n_before_tc = #ev
    assert(press_btn(mpc_adapter.BTN_QUANTIZE, 1))
    assert(#ev == n_before_tc, "BTN_QUANTIZE must do nothing on press")
    assert(press_btn(mpc_adapter.BTN_QUANTIZE, 0))
    assert(ev[#ev] == "tc.Press", "BTN_QUANTIZE must call tc.Press() on release")

    -- 3. BTN_AUTO toggles GlobalAutomationFilterType (NEVER automation.Hold()).
    assert(press_btn(mpc_adapter.BTN_AUTO, 1))
    assert(p_mpc.project.GlobalAutomationFilterType.value == "Write", "BTN_AUTO Read->Write failed")
    assert(press_btn(mpc_adapter.BTN_AUTO, 1))
    assert(p_mpc.project.GlobalAutomationFilterType.value == "Read", "BTN_AUTO Write->Read failed")
    assert(press_btn(mpc_adapter.BTN_SHIFT, 1))
    assert(press_btn(mpc_adapter.BTN_AUTO, 1))
    assert(p_mpc.project.GlobalAutomationFilterType.value == "Off", "Shift+BTN_AUTO -> Off failed")
    assert(press_btn(mpc_adapter.BTN_SHIFT, 0))

    -- 4. BTN_ARP toggles arpeggiator.SetEnabled (NEVER arp.Hold()).
    assert(press_btn(mpc_adapter.BTN_ARP, 1))
    assert(arp_state == true and ev[#ev] == "arp:true", "BTN_ARP enable failed")
    assert(press_btn(mpc_adapter.BTN_ARP, 1))
    assert(arp_state == false and ev[#ev] == "arp:false", "BTN_ARP disable failed")

    -- 5. Mode toggle buttons (Scene/Pattern/Mixer/Instance/MIDI) + Setup no-op + Preset Up/Down.
    local mode_cases = {
        { mpc_adapter.BTN_SCENE, "Clip Matrix" },
        { mpc_adapter.BTN_PATTERN, "Grid View" },
        { mpc_adapter.BTN_MIXER, "Track Mixer" },
        { mpc_adapter.BTN_INSTANCE, "Next Sequence" },
        { mpc_adapter.BTN_MIDI, "Sampler" },
    }
    for _, mc in ipairs(mode_cases) do
        assert(press_btn(mc[1], 1))
        assert(p_mpc.engineMode.CurrentMode.value == mc[2], "mode enter failed: " .. mc[2])
        assert(press_btn(mc[1], 1))
        assert(p_mpc.engineMode.CurrentMode.value == "Main Mode", "mode toggle back failed")
    end
    assert(press_btn(mpc_adapter.BTN_SETUP, 1))
    assert(press_btn(mpc_adapter.BTN_PRESET_UP, 1))
    assert(ev[#ev] == "NextPluginPreset", "BTN_PRESET_UP failed")
    assert(press_btn(mpc_adapter.BTN_PRESET_DOWN, 1))
    assert(ev[#ev] == "PrevPluginPreset", "BTN_PRESET_DOWN failed")

    -- 6. finish_project_open skips RequestModeChange when CurrentPopup == "MPC Question".
    p_mpc.engineMode.CurrentMode.value = "Startup Wizard"
    p_mpc.engineMode.CurrentPopup.value = "MPC Question"
    local before_q = #ev
    assert(p_adp:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(2, 1, 0)))
    assert(ev[before_q + 1] == "Load:/media/Beat.xpj" and #ev == before_q + 1,
        "finish_project_open must NOT switch mode during MPC Question popup")

    -- 7. PARAM_MONITOR calls SetTrackMonitorState and skips Audio tracks.
    local mon_ok = p_adp:handle_message(
        protocol.MSG_CMD_TRACK_PARAM, string.char(0, mpc_adapter.PARAM_MONITOR, 2))
    assert(mon_ok)
    assert(ev[#ev] == "SetTrackMonitorState:Kit 1:2", "PARAM_MONITOR SetTrackMonitorState failed")
    local mon_audio = p_adp:handle_message(
        protocol.MSG_CMD_TRACK_PARAM, string.char(1, mpc_adapter.PARAM_MONITOR, 1))
    assert(not mon_audio)

    -- 8. build_track_meta_payload prefers PluginPresetName over PresetName.
    local tm, tm_err = p_adp:build_track_meta_payload(0)
    assert(tm_err == nil and string.find(tm, "MPC311 Preset", 1, true) ~= nil,
        "build_track_meta_payload must prefer PluginPresetName")

    -- 9. build_timeline_payload's Q-Link fallback reads TargetName + DisplayValue /
    -- ValueText, but only TargetName is a real qlink member (see Part A report), so
    -- with no song-length fallback (GetEndOrLoop) mocked either, it must fail closed.
    local tl, tl_err = p_adp:build_timeline_payload()
    assert(
        tl == nil and tl_err == "missing_timeline",
        "timeline must be unavailable: Q-Link display text is not a real mpc.* member"
    )

    -- 10. build_key_lights_payload: Drum (pads.virtual) + Scale (/tmp/s61fx/scale.lua), all <= 127.
    local dkl, dkl_err = p_adp:build_key_lights_payload()
    assert(dkl_err == nil and #dkl == 3 + 16, "virtual pads key lights len mismatch")
    assert(string.byte(dkl, 4) == 73 and string.byte(dkl, 5) == 1, "pad 0 red=73, pad 1 off=1")
    drum_track.Index.value = 2 -- plugin_track
    local skl, skl_err = p_adp:build_key_lights_payload()
    assert(skl_err == nil and #skl == 3 + 49, "scale key lights len mismatch")
    -- D Natural Minor: note 36=C (10 semitones from D -> in-scale=21), note 38=D (root=5)
    assert(string.byte(skl, 4) == 21 and string.byte(skl, 6) == 5, "D Natural Minor scale mismatch")

    -- 10b. Pad Perform open: scalenow.lua (F# Lydian) overrides the cached
    -- project scale.lua (D Natural Minor), read fresh every call (no caching).
    p_mpc.engineMode.CurrentPopup.value = "Pad Perform"
    local nkl, nkl_err = p_adp:build_key_lights_payload()
    assert(nkl_err == nil and #nkl == 3 + 49, "scalenow key lights len mismatch")
    -- F# Lydian: note 38 (8 semitones from F# -> out-of-scale=1), note 42 (root=5).
    assert(
        string.byte(nkl, 6) == 1 and string.byte(nkl, 10) == 5,
        "Pad Perform must use scalenow.lua (F# Lydian), not the cached scale.lua"
    )
    p_mpc.engineMode.CurrentPopup.value = "MPC Question"

    -- 11. CMD_EFFECTS_RPC op=3 does NOT save; op=4 saves project[5] from projects.lua.
    local before_op3 = #ev
    assert(p_adp:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(3, 1, 0)))
    assert(#ev == before_op3, "CMD_EFFECTS_RPC op=3 must NOT call project.Save()")
    assert(p_adp:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(4, 1, 0)))
    assert(ev[#ev] == "Save:/media/Beat_v3.xpj", "CMD_EFFECTS_RPC op=4 must save project[5]")

    -- 12. BTN_GO_TO_START jumps the playhead to pulse 0 (docs/controls.md Shift+Stop).
    assert(press_btn(mpc_adapter.BTN_GO_TO_START, 1))
    assert(ev[#ev] == "JumpToPulse:0", "BTN_GO_TO_START must call sequencer.JumpToPulse(0)")

    -- 13. BTN_TIMING_CORRECT_TOGGLE flips sequencer.quantiser.Enabled directly.
    assert(press_btn(mpc_adapter.BTN_TIMING_CORRECT_TOGGLE, 1))
    assert(p_mpc.sequencer.quantiser.Enabled.value == true, "BTN_TIMING_CORRECT_TOGGLE on failed")
    assert(press_btn(mpc_adapter.BTN_TIMING_CORRECT_TOGGLE, 1))
    assert(p_mpc.sequencer.quantiser.Enabled.value == false, "BTN_TIMING_CORRECT_TOGGLE off failed")

    -- 14. BTN_SAMPLE_EDIT requests the real "Sample Edit" mode.
    assert(press_btn(mpc_adapter.BTN_SAMPLE_EDIT, 1))
    assert(p_mpc.engineMode.CurrentMode.value == "Sample Edit", "BTN_SAMPLE_EDIT mode mismatch")

    -- 15. BTN_SAVE_PROJECT calls project.Save() with no path (in-place save).
    assert(press_btn(mpc_adapter.BTN_SAVE_PROJECT, 1))
    assert(ev[#ev] == "Save:nil", "BTN_SAVE_PROJECT must call project.Save() with no path")

    -- 16. MSG_CMD_WINDOW_ACTION: QLINK_MODE_PICKER/TRACK_LIST/PAD_MIXER request modes;
    -- MPC_MENU presses the real controlSurface "menu" button (Press only -- forbid_hold
    -- above fails the test if Hold/Release is called instead).
    local function window_action(action)
        return p_adp:handle_message(
            protocol.MSG_CMD_WINDOW_ACTION, string.char(action, 0, 0, 0, 0))
    end
    assert(window_action(mpc_adapter.WINDOW_ACTION_QLINK_MODE_PICKER))
    assert(p_mpc.engineMode.CurrentMode.value == "Q-Links", "QLINK_MODE_PICKER mode mismatch")
    assert(window_action(mpc_adapter.WINDOW_ACTION_TRACK_LIST))
    assert(p_mpc.engineMode.CurrentMode.value == "Track Select", "TRACK_LIST mode mismatch")
    assert(window_action(mpc_adapter.WINDOW_ACTION_PAD_MIXER))
    assert(p_mpc.engineMode.CurrentMode.value == "Pad Mixer", "PAD_MIXER mode mismatch")
    assert(window_action(mpc_adapter.WINDOW_ACTION_MPC_MENU))
    assert(ev[#ev] == "menu.Press", "WINDOW_ACTION_MPC_MENU must call controlSurface.menu.Press()")

    -- 17. MSG_CMD_CLIP_TOOL (0x36): every mpc.clipMatrix-backed op, the RENAME_ROW
    -- no-op (no real row-rename API exists), and a too-short payload.
    local function clip_tool(op, track_idx, row_idx, arg_a, name)
        name = name or ""
        return string.char(op, track_idx, row_idx, arg_a, 0, #name) .. name
    end
    local function send_clip_tool(...)
        return p_adp:handle_message(protocol.MSG_CMD_CLIP_TOOL, clip_tool(...))
    end

    -- DUPLICATE_CLIP: track0 row0 -> next empty row in track0 is row2 (row1 taken).
    assert(send_clip_tool(mpc_adapter.CLIP_TOOL_DUPLICATE_CLIP, 0, 0, 0))
    assert(ev[#ev] == "CopyClip:0:0:0:2", "DUPLICATE_CLIP destination mismatch")

    -- DUPLICATE_ROW: row0 -> next empty row (no column has a clip) is row2.
    assert(send_clip_tool(mpc_adapter.CLIP_TOOL_DUPLICATE_ROW, 0, 0, 0))
    assert(ev[#ev] == "CopyRow:0:2", "DUPLICATE_ROW destination mismatch")

    assert(send_clip_tool(mpc_adapter.CLIP_TOOL_RENAME_CLIP, 1, 3, 0, "Intro"))
    assert(ev[#ev] == "SetClipName:1:3:Intro", "RENAME_CLIP failed")

    -- RENAME_ROW: no real mpc.clipMatrix row-rename API exists; must fail closed
    -- without touching clipMatrix or engineMode at all.
    local before_rename_row = #ev
    assert(not send_clip_tool(mpc_adapter.CLIP_TOOL_RENAME_ROW, 1, 3, 0, "Row"))
    assert(#ev == before_rename_row, "RENAME_ROW must be a pure no-op")

    assert(send_clip_tool(mpc_adapter.CLIP_TOOL_LOOP_LENGTH, 2, 1, 48))
    assert(ev[#ev] == "SetClipLoopEnd:2:1:48", "LOOP_LENGTH failed")

    assert(send_clip_tool(mpc_adapter.CLIP_TOOL_CLIP_SETTINGS, 0, 0, 0))
    assert(ev[#ev - 1] == "SelectClip:0:0", "CLIP_SETTINGS must SelectClip first")
    assert(ev[#ev] == "mode:Clip Settings", "CLIP_SETTINGS must open the real popup")
    assert(p_mpc.engineMode.CurrentMode.value == "Clip Settings", "CLIP_SETTINGS mode mismatch")

    assert(send_clip_tool(mpc_adapter.CLIP_TOOL_DELETE_CLIP, 1, 2, 0))
    assert(ev[#ev] == "DeleteClip:1:2", "DELETE_CLIP failed")

    assert(send_clip_tool(mpc_adapter.CLIP_TOOL_DELETE_ROW, 0, 3, 0))
    assert(ev[#ev] == "DeleteRow:3", "DELETE_ROW failed")

    assert(send_clip_tool(mpc_adapter.CLIP_TOOL_NEW_ROW_FROM_PLAYING, 0, 2, 0))
    assert(ev[#ev] == "InsertRowAndCapture:2", "NEW_ROW_FROM_PLAYING failed")

    -- ROW_INTO_ARRANGEMENT: selects the row, then triggers every column's arrangement.
    local before_arr = #ev
    assert(send_clip_tool(mpc_adapter.CLIP_TOOL_ROW_INTO_ARRANGEMENT, 0, 1, 0))
    assert(ev[before_arr + 1] == "SelectRow:1", "ROW_INTO_ARRANGEMENT must SelectRow first")
    assert(ev[before_arr + 2] == "TriggerArrangeTrack:0", "ROW_INTO_ARRANGEMENT col0 failed")
    assert(ev[before_arr + 3] == "TriggerArrangeTrack:1", "ROW_INTO_ARRANGEMENT col1 failed")

    -- ROW_COLOR: arg_a=2 indexes NI_BUTTON_COLORS[3] = {255, 120, 0}.
    assert(send_clip_tool(mpc_adapter.CLIP_TOOL_ROW_COLOR, 0, 0, 2))
    local expected_argb = (0xFF << 24) | (255 << 16) | (120 << 8) | 0
    assert(
        ev[#ev] == string.format("SetRowColour:0:%d", expected_argb), "ROW_COLOR failed"
    )

    -- Malformed (too-short) payload must fail closed without reaching clipMatrix.
    local before_short = #ev
    assert(not p_adp:handle_message(protocol.MSG_CMD_CLIP_TOOL, string.char(1, 0, 0, 0, 0)))
    assert(#ev == before_short, "truncated MSG_CMD_CLIP_TOOL must not dispatch")
end)
_G.loadfile = real_loadfile
assert(ok_p, tostring(err_p))
end)()

print("LUA_ALL_TESTS_PASSED")
"""

LUA_TEST_EFFECTS_FILE_BRIDGE_BODY: Final[str] = """
-- Instruments/Sound/Inserts file bridge (helper/effects.c, helper/instruments.c):
-- path.lua/sample.lua/inserts.lua consumption (poll_instrument_path_job,
-- poll_instrument_sample_job, poll_pad_insert_nav, poll_effects_files).
;(function()
local ev = {}
local real_loadfile = loadfile
local path_lua_value = nil
local sample_lua_value = nil
local inserts_lua_value = nil
local sound_lua_value = nil
local pages_lua_value = nil
local strips_lua_value = nil
local folder_lua_value = nil
local memory_lua_value = nil
local ok_b, err_b = pcall(function()
    _G.loadfile = function(path, mode, env)
        if path == "/tmp/s61fx/path.lua" then
            return function()
                if path_lua_value == nil then
                    error("no path.lua mock set")
                end
                return table.unpack(path_lua_value)
            end
        elseif path == "/tmp/s61fx/sample.lua" then
            return function()
                if sample_lua_value == nil then
                    error("no sample.lua mock set")
                end
                return table.unpack(sample_lua_value)
            end
        elseif path == "/tmp/s61fx/inserts.lua" then
            return function()
                if inserts_lua_value == nil then
                    error("no inserts.lua mock set")
                end
                return inserts_lua_value
            end
        elseif path == "/tmp/s61fx/sound.lua" then
            return function()
                if sound_lua_value == nil then
                    error("no sound.lua mock set")
                end
                return sound_lua_value
            end
        elseif path == "/tmp/s61fx/pages.lua" then
            return function()
                if pages_lua_value == nil then
                    error("no pages.lua mock set")
                end
                return pages_lua_value
            end
        elseif path == "/tmp/s61fx/strips.lua" then
            return function()
                if strips_lua_value == nil then
                    error("no strips.lua mock set")
                end
                return strips_lua_value
            end
        elseif path == "/tmp/s61fx/folder.lua" then
            return function()
                if folder_lua_value == nil then
                    error("no folder.lua mock set")
                end
                return folder_lua_value
            end
        elseif path == "/tmp/s61fx/memory.lua" then
            return function()
                if memory_lua_value == nil then
                    error("no memory.lua mock set")
                end
                return memory_lua_value
            end
        end
        return real_loadfile(path, mode, env)
    end

    local function btn(name)
        return { Press = function() ev[#ev + 1] = name .. ".Press" end }
    end

    local b_mpc = {
        controlSurface = {
            cursorDown = btn("cursorDown"),
            cursorLeft = btn("cursorLeft"),
            cursorRight = btn("cursorRight"),
        },
        project = { Load = function(path) ev[#ev + 1] = "Load:" .. tostring(path) end },
        ui = {
            popups = {
                GetButtons = function() return { "Cancel", "Load" } end,
                PushButton = function(name) ev[#ev + 1] = "PushButton:" .. tostring(name) end,
            },
        },
    }
    mpc_strict(b_mpc)
    local b_tr = transport.new(function() end)
    local b_adp = mpc_adapter.new(b_tr, b_mpc, nil)

    -- path.lua: "return path, number[, plugin]" -- load once, skip on repeat.
    path_lua_value = { "/media/Drum.xpm", 3, "Drum Kit" }
    assert(b_adp:poll_instrument_path_job() == true, "expected path job to load")
    assert(ev[1] == "Load:/media/Drum.xpm", "expected Load:/media/Drum.xpm, got " .. ev[1])
    assert(b_adp:poll_instrument_path_job() == false, "expected path job dedupe on repeat")
    assert(#ev == 1, "path job must not reload the same pick")
    path_lua_value = { "/media/Drum.xpm", 4, "Drum Kit" }
    assert(b_adp:poll_instrument_path_job() == true, "expected path job reload on new number")
    assert(ev[2] == "Load:/media/Drum.xpm", "expected second Load:/media/Drum.xpm")

    -- sample.lua: "return path, name, frames, number" -- empty path: no load.
    sample_lua_value = { "", "Folder", 0, 1 }
    assert(b_adp:poll_instrument_sample_job() == false, "empty sample path must not load")
    sample_lua_value = { "/media/Kick.wav", "Kick", 4410, 5 }
    assert(b_adp:poll_instrument_sample_job() == true, "expected sample job to load")
    assert(ev[3] == "Load:/media/Kick.wav", "expected Load:/media/Kick.wav, got " .. ev[3])
    assert(b_adp:poll_instrument_sample_job() == false, "expected sample job dedupe on repeat")

    -- inserts.lua window = true: step cursorDown `before` times, then confirm
    -- once `named` is true, by pushing the popup's own "Load" button.
    inserts_lua_value = {
        page = false, on = 0, all = false, window = true, named = false, before = 2, total = 9,
    }
    local before_w = #ev
    assert(b_adp:poll_pad_insert_nav() == true, "expected first cursorDown step")
    assert(ev[before_w + 1] == "cursorDown.Press", "expected cursorDown.Press")
    assert(b_adp:poll_pad_insert_nav() == true, "expected second cursorDown step")
    assert(ev[before_w + 2] == "cursorDown.Press", "expected second cursorDown.Press")
    assert(b_adp:poll_pad_insert_nav() == false, "expected no step once `before` is reached")
    assert(#ev == before_w + 2, "must not overshoot past `before` while not yet named")
    inserts_lua_value.named = true
    assert(b_adp:poll_pad_insert_nav() == true, "expected popup confirm once named")
    assert(
        ev[before_w + 3] == "PushButton:Load",
        "expected PushButton:Load, got " .. tostring(ev[before_w + 3])
    )

    -- inserts.lua column: steps the Pad Mixer's Effects tab toward
    -- self.pad_mixer_target_keygroup one cursorLeft/cursorRight tap at a time.
    inserts_lua_value = { page = false, on = 0, all = false, window = false, column = 3 }
    b_adp.pad_mixer_target_keygroup = 5
    local before_c = #ev
    assert(b_adp:poll_pad_insert_nav() == true, "expected a column step")
    assert(ev[before_c + 1] == "cursorRight.Press", "expected cursorRight.Press toward column 5")
    inserts_lua_value.column = 5
    assert(b_adp:poll_pad_insert_nav() == false, "expected no step once the column matches")
    assert(b_adp.pad_mixer_target_keygroup == nil, "target must clear once reached")

    -- every = true: the Keygroup field is All, so no column needs to match.
    b_adp.pad_mixer_target_keygroup = 1
    inserts_lua_value = {
        page = false, on = 0, all = false, window = false, column = 3, every = true,
    }
    local before_e = #ev
    assert(b_adp:poll_pad_insert_nav() == false, "every=true must skip column stepping")
    assert(#ev == before_e, "every=true must not press any cursor button")

    -- poll_effects_files aggregates all three pollers.
    path_lua_value = { "/media/Drum.xpm", 9, "Drum Kit" }
    sample_lua_value = { "", "", 0, 0 }
    inserts_lua_value = { page = false, on = 0, all = false, window = false }
    assert(b_adp:poll_effects_files() == true, "expected aggregator to report work done")
    assert(b_adp:poll_effects_files() == false, "expected aggregator to settle once stable")

    -- read_sound_state/read_pages_state/read_strips_state: plain dofile
    -- passthrough for the Sound-Settings-page FX view readers; nil when the
    -- helper has not written the file (or it fails to parse).
    assert(b_adp:read_sound_state() == nil, "expected nil with no sound.lua mock set")
    sound_lua_value = { ok = true, legacy = false, [0] = { layers = 1, name = "Kick" } }
    local sound_state = b_adp:read_sound_state()
    assert(sound_state.ok == true, "expected sound.lua passthrough")
    assert(sound_state[0].name == "Kick", "expected sound.lua pad/keygroup entry passthrough")

    assert(b_adp:read_pages_state() == nil, "expected nil with no pages.lua mock set")
    pages_lua_value = { name = "Massive", pages = { { "Osc", 1, 0 } } }
    local pages_state = b_adp:read_pages_state()
    assert(pages_state.name == "Massive", "expected pages.lua passthrough")

    assert(b_adp:read_strips_state() == nil, "expected nil with no strips.lua mock set")
    strips_lua_value = { "Input", "EQ", "Comp" }
    local strips_state = b_adp:read_strips_state()
    assert(strips_state[2] == "EQ", "expected strips.lua passthrough")

    -- poll_folder_file/poll_memory_file: plain dofile passthrough readers for
    -- the "Look on the drives" browse and its low-memory warning.
    assert(b_adp:poll_folder_file() == nil, "expected nil with no folder.lua mock set")
    folder_lua_value = {
        number = 5,
        { "SubDir", "/media/SubDir", 5 },
        { "Track1", "/media/Track1.xpj", "Jan 01 2027, 00:00", 6 },
    }
    local folder_state = b_adp:poll_folder_file()
    assert(folder_state.number == 5, "expected folder.lua passthrough")
    assert(folder_state[2][1] == "Track1", "expected folder.lua row passthrough")

    assert(b_adp:poll_memory_file() == nil, "expected nil with no memory.lua mock set")
    memory_lua_value = { 1024, 512 }
    local memory_state = b_adp:poll_memory_file()
    assert(memory_state[1] == 1024 and memory_state[2] == 512, "expected memory.lua passthrough")

    -- resolve_project_path falls back to folder.lua past the power-on list
    -- (no projects.lua mock here, so it always takes this path): a
    -- sub-folder row (3-element) must not call project.Load, but a
    -- project-file row (4-element) must, by the same RPC_OP_OPEN_PROJECT.
    local before_fo = #ev
    assert(b_adp:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(2, 1, 0)))
    assert(#ev == before_fo, "a folder.lua sub-folder row must not call project.Load")
    assert(b_adp:handle_message(protocol.MSG_CMD_EFFECTS_RPC, string.char(2, 2, 0)))
    assert(
        ev[before_fo + 1] == "Load:/media/Track1.xpj",
        "expected folder.lua fallback Load, got " .. tostring(ev[before_fo + 1])
    )
end)
_G.loadfile = real_loadfile
assert(ok_b, tostring(err_b))
end)()
"""

LUA_TEST_SEQUENCES_NOTES_BRIDGE_BODY: Final[str] = """
-- Sequences/Notes/Play file bridge (helper/sequences.c, helper/notes.c):
-- poll_sequences_file / MSG_STATE_SONG, the sequence-tools RPC (window open,
-- tempo switch, whole-sequence transpose job), and the notes.lua/play.lua/
-- TRACK_FILE readers.
;(function()
local real_loadfile = loadfile
local sequences_lua_value = nil
local notes_lua_value = nil
local play_lua_value = nil
local ok_s, err_s = pcall(function()
    _G.loadfile = function(path, mode, env)
        if path == "/tmp/s61fx/sequences.lua" then
            return function()
                if sequences_lua_value == nil then
                    error("no sequences.lua mock set")
                end
                return sequences_lua_value
            end
        elseif path == "/tmp/s61fx/notes.lua" then
            return function()
                if notes_lua_value == nil then
                    error("no notes.lua mock set")
                end
                return notes_lua_value
            end
        elseif path == "/tmp/s61fx/play.lua" then
            return function()
                if play_lua_value == nil then
                    error("no play.lua mock set")
                end
                return play_lua_value
            end
        end
        return real_loadfile(path, mode, env)
    end

    -- 1. poll_sequences_file / MSG_STATE_SONG: a full Song-screen view, rows
    --    1..finish-1 all present -- must push one MSG_STATE_SONG record per step.
    local s_out = {}
    local s_tr = transport.new(function(raw) s_out[#s_out + 1] = raw end)
    local s_adp = mpc_adapter.new(s_tr, mpc_strict({}), nil)

    sequences_lua_value = {
        screen = "song", current = 1, finish = 3, song = 1,
        rows = { 1, 2, 5, -1, 0, 2, 3, 1, -1, 0 },
        pads = {},
    }
    assert(s_adp:poll_sequences_file() == true, "expected MSG_STATE_SONG push")
    assert(#s_out == 1, "expected exactly one send")
    local s_mt, s_dec = protocol.sysex_decode(s_out[1])
    assert(s_mt == protocol.MSG_STATE_SONG, "expected MSG_STATE_SONG")
    assert(
        s_dec == string.char(2, 1, 5, 2, 1),
        "expected step_count=2, (seq_index=1,reps=5), (seq_index=2,reps=1)"
    )
    assert(s_adp:poll_sequences_file() == false, "expected dedupe on an unchanged view")

    -- A HOLD step (repeats == 0) cannot be represented on the wire: must not send.
    sequences_lua_value = {
        screen = "song", current = 1, finish = 2, song = 1,
        rows = { 1, 2, 0, -1, 0 },
        pads = {},
    }
    assert(s_adp:poll_sequences_file() == false, "HOLD step must suppress the whole send")

    -- A window scrolled past step 1 (row[1].number ~= 1) is ambiguous: must not send.
    sequences_lua_value = {
        screen = "song", current = 9, finish = 11, song = 1,
        rows = { 9, 2, 5, -1, 0, 10, 3, 1, -1, 0 },
        pads = {},
    }
    assert(s_adp:poll_sequences_file() == false, "scrolled-away window must not send")

    -- Next Sequence screen (not Song): no song-step data to send at all.
    sequences_lua_value = {
        screen = "next", current = 1, finish = 0, song = 0, rows = {}, pads = {},
    }
    assert(s_adp:poll_sequences_file() == false, "Next Sequence screen must not push STATE_SONG")

    -- 2. RPC_OP_SEQUENCE_WINDOW: opens the real popup by RequestModeChange.
    local w_events = {}
    local w_adp = mpc_adapter.new(transport.new(function() end), mpc_strict({
        engineMode = {
            RequestModeChange = function(name) w_events[#w_events + 1] = "mode:" .. name end,
        },
    }), nil)
    assert(w_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(mpc_adapter.RPC_OP_SEQUENCE_WINDOW, mpc_adapter.SEQUENCE_WINDOW_COPY_BARS, 0)
    ))
    assert(w_events[1] == "mode:Sequence Edit Copy Bars", "expected Copy Bars popup")
    assert(w_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(
            mpc_adapter.RPC_OP_SEQUENCE_WINDOW, mpc_adapter.SEQUENCE_WINDOW_TRANSPOSE_NOTES, 0
        )
    ))
    assert(w_events[2] == "mode:Sequence Edit Transpose", "expected Transpose popup")
    assert(w_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(
            mpc_adapter.RPC_OP_SEQUENCE_WINDOW, mpc_adapter.SEQUENCE_WINDOW_TIME_SIGNATURE, 0
        )
    ))
    assert(w_events[3] == "mode:Sequence Edit Time Signature", "expected Time Signature popup")

    -- 3. RPC_OP_SEQUENCE_TEMPO: Shift+Tap Tempo, but only when the sequence is
    --    not already at the tempo asked for (own BPM vs. what actually plays).
    local t_events = {}
    local t_adp = mpc_adapter.new(transport.new(function() end), mpc_strict({
        currentSequence = { GetBPM = function() return 120.0 end },
        project = { BPM = { value = 140.0 } },
        controlSurface = {
            shift = {
                Hold = function() t_events[#t_events + 1] = "shift.Hold" end,
                Release = function() t_events[#t_events + 1] = "shift.Release" end,
            },
            tapTempo = { Press = function() t_events[#t_events + 1] = "tapTempo.Press" end },
        },
    }), nil)
    assert(t_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(mpc_adapter.RPC_OP_SEQUENCE_TEMPO, mpc_adapter.SEQUENCE_TEMPO_OWN, 0)
    ))
    assert(#t_events == 0, "already on its own tempo: must not press Shift+Tap Tempo")
    assert(t_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(mpc_adapter.RPC_OP_SEQUENCE_TEMPO, mpc_adapter.SEQUENCE_TEMPO_GLOBAL, 0)
    ))
    assert(t_events[1] == "shift.Hold", "expected shift.Hold")
    assert(t_events[2] == "tapTempo.Press", "expected tapTempo.Press")
    assert(t_events[3] == "shift.Release", "expected shift.Release")

    -- 4. RPC_OP_SEQUENCE_TRANSPOSE: a job advanced by poll_sequences_file, one
    --    stage per tick, reading the narrow/wide layout off sequences.lua.
    local x_events = {}
    local x_adp = mpc_adapter.new(transport.new(function() end), mpc_strict({
        engineMode = {
            RequestModeChange = function(name) x_events[#x_events + 1] = "mode:" .. name end,
        },
        tui = {
            MouseDown = function(mx, my) x_events[#x_events + 1] = "down:" .. mx .. "," .. my end,
            MouseUp = function(mx, my) x_events[#x_events + 1] = "up:" .. mx .. "," .. my end,
        },
        controlSurface = {
            dataDial = { Twist = function(d) x_events[#x_events + 1] = "twist:" .. d end },
        },
    }), nil)
    assert(x_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(
            mpc_adapter.RPC_OP_SEQUENCE_TRANSPOSE, mpc_adapter.SEQUENCE_TRANSPOSE_STEPS_MAX + 5, 0
        )
    ))
    assert(x_adp.sequence_tool_job ~= nil, "expected a transpose job to start")
    assert(#x_events == 0, "starting the job must not call mpc.* yet")
    sequences_lua_value = {
        screen = "main", current = 0, finish = 0, song = 0, rows = {}, pads = {},
    }
    assert(x_adp:poll_sequences_file() == true) -- enter_main: RequestModeChange, sees "main"
    assert(x_events[1] == "mode:Main Mode", "expected RequestModeChange('Main Mode')")
    -- MouseDown/MouseUp hold the tap for two ticks (baseline b1de36e13ac "Hold
    -- the taps on the MPC's screen for two ticks"): MouseUp is deferred, not
    -- fired in the same tick as MouseDown. Both twists fire together in this
    -- same tick, not staged across two (baseline's 76a5cb1c2 fix: a gap
    -- between them would leave the sequence clamped at its minimum transpose
    -- if something interrupted the job in between).
    assert(x_adp:poll_sequences_file() == true) -- tap: MouseDown + both twists; MouseUp deferred
    assert(x_events[2] == "down:1110,253", "expected MouseDown at the TRANSPOSE field")
    assert(x_events[3] == "twist:-100", "expected the dial twisted hard down first")
    assert(x_events[4] == "twist:29", "expected the dial twisted up to +5 (5 + 24 bias), same tick")
    assert(x_adp.sequence_tool_job == nil, "job must clear once done, no widen/restore needed")
    assert(#x_events == 4, "MouseUp must not have fired yet, two ticks after MouseDown")
    x_adp:poll_sequences_file() -- held one tick: not released yet
    assert(#x_events == 4, "still held after only one tick since MouseDown")
    assert(x_adp:poll_sequences_file() == true) -- held two ticks: the deferred MouseUp fires now
    assert(x_events[5] == "up:1110,253", "expected the deferred MouseUp at the TRANSPOSE field")

    -- A wide-layout start: goes narrow, waits, taps, twists, then goes wide again.
    local x2_events = {}
    local x2_adp = mpc_adapter.new(transport.new(function() end), mpc_strict({
        engineMode = { RequestModeChange = function() end },
        tui = {
            MouseDown = function(mx, my) x2_events[#x2_events + 1] = "down:" .. mx .. "," .. my end,
            MouseUp = function(mx, my) x2_events[#x2_events + 1] = "up:" .. mx .. "," .. my end,
        },
        controlSurface = { dataDial = { Twist = function() end } },
    }), nil)
    assert(x2_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(
            mpc_adapter.RPC_OP_SEQUENCE_TRANSPOSE, mpc_adapter.SEQUENCE_TRANSPOSE_STEPS_MAX, 0
        )
    ))
    sequences_lua_value = {
        screen = "wide", current = 0, finish = 0, song = 0, rows = {}, pads = {},
    }
    x2_adp:poll_sequences_file() -- enter_main sees "wide"
    assert(
        x2_adp.sequence_tool_job.stage == "widen_check",
        "expected widen_check after seeing wide"
    )
    x2_adp:poll_sequences_file() -- widen_check: taps the strip icon (MouseDown only)
    assert(x2_events[1] == "down:150,150", "expected the strip-icon tap")
    assert(x2_adp.sequence_tool_job.stage == "wait_narrow", "expected wait_narrow next")
    x2_adp:poll_sequences_file() -- wait_narrow: still wide, must keep waiting
    assert(x2_adp.sequence_tool_job.stage == "wait_narrow", "must keep waiting while still wide")
    assert(#x2_events == 1, "the strip-icon MouseUp must still be held, two ticks not yet up")
    sequences_lua_value.screen = "main"
    -- The strip-icon tap's two-tick hold elapses here: its deferred MouseUp
    -- fires before this tick's own "now main, advance to tap" stage logic.
    x2_adp:poll_sequences_file() -- wait_narrow: now main, advance to tap
    assert(x2_events[2] == "up:150,150", "expected the deferred strip-icon MouseUp")
    assert(x2_adp.sequence_tool_job.stage == "tap", "expected tap once narrow")
    x2_adp:poll_sequences_file() -- tap: MouseDown at the TRANSPOSE field + both twists (same tick)
    assert(x2_events[3] == "down:1110,253", "expected MouseDown at the TRANSPOSE field")
    assert(x2_adp.sequence_tool_job.stage == "await_release", "expected await_release (job started wide)")
    -- await_release holds the job here one tick longer than a narrow start needs, so the
    -- TRANSPOSE-field tap still gets its own full two-tick hold before the strip-icon tap
    -- below forces an early release (same baseline rule, b1de36e13ac, the first job above
    -- already follows once no widen/restore is needed).
    x2_adp:poll_sequences_file() -- await_release: one tick held, not released yet
    assert(x2_adp.sequence_tool_job.stage == "await_release", "must keep waiting for the hold")
    assert(#x2_events == 3, "the TRANSPOSE-field MouseUp must still be held")
    x2_adp:poll_sequences_file() -- await_release: two ticks held, the deferred MouseUp fires now
    assert(x2_events[4] == "up:1110,253", "expected the deferred TRANSPOSE-field MouseUp")
    assert(x2_adp.sequence_tool_job.stage == "restore", "expected restore once the hold is done")
    x2_adp:poll_sequences_file() -- restore: taps the strip icon again, then clears
    assert(x2_events[5] == "down:150,150", "expected the strip-icon tap again, to go back wide")
    assert(x2_adp.sequence_tool_job == nil, "job must clear immediately after restore")
    assert(#x2_events == 5, "the second strip-icon MouseUp must still be held")
    x2_adp:poll_sequences_file() -- held one more tick: no release yet
    assert(#x2_events == 5, "still held after only one tick since the second strip-icon tap")
    x2_adp:poll_sequences_file() -- two ticks held: the deferred MouseUp fires now
    assert(x2_events[6] == "up:150,150", "expected the deferred strip-icon MouseUp to go back wide")

    -- 4b. RPC_OP_SEQUENCE_WINDOW's new arg_a, SEQUENCE_WINDOW_NAME: opens "Sequence
    --     Settings" (mpc.currentSequence has no name getter/setter at all, so this is
    --     only the popup, same as Copy Bars/Transpose/Time Signature above).
    local name_events = {}
    local name_adp = mpc_adapter.new(transport.new(function() end), mpc_strict({
        engineMode = {
            RequestModeChange = function(n) name_events[#name_events + 1] = "mode:" .. n end,
        },
    }), nil)
    assert(name_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(mpc_adapter.RPC_OP_SEQUENCE_WINDOW, mpc_adapter.SEQUENCE_WINDOW_NAME, 0)
    ))
    assert(name_events[1] == "mode:Sequence Settings", "expected Sequence Settings popup")

    -- 4c. RPC_OP_SEQUENCE_ADD_TO_SONG: a single real mpc.song.PushStep(sequenceIndex, 1)
    --     call, no job (docs/controls.md: "Put it at the end of the song", once).
    local song_events = {}
    local song_adp = mpc_adapter.new(transport.new(function() end), mpc_strict({
        song = {
            PushStep = function(seq, reps)
                song_events[#song_events + 1] = "PushStep:" .. seq .. "," .. reps
            end,
        },
    }), nil)
    assert(song_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC, string.char(mpc_adapter.RPC_OP_SEQUENCE_ADD_TO_SONG, 5, 0)
    ))
    assert(song_events[1] == "PushStep:5,1", "expected PushStep(5, 1)")

    -- 4d. RPC_OP_SEQUENCE_ACTION: each item is a job (advance_sequence_action_job,
    --     driven by poll_sequences_file, same as RPC_OP_SEQUENCE_TRANSPOSE's job) that
    --     opens one real popup and presses one of its own buttons by name -- never a
    --     raw screen coordinate.
    local function action_adapter(popup_events, press_events, popup_after_press)
        return mpc_adapter.new(transport.new(function() end), mpc_strict({
            engineMode = {
                RequestModeChange = function(n) popup_events[#popup_events + 1] = n end,
                CurrentPopup = { value = popup_after_press or "No Popup" },
            },
            ui = {
                popups = {
                    GetButtons = function()
                        return { "Cancel", "Half Length", "Double Length", "Do It" }
                    end,
                    PushButton = function(n) press_events[#press_events + 1] = n end,
                },
            },
        }), nil)
    end

    -- Copy to a new sequence: opens "Sequence Edit Copy Sequence", presses "Do It".
    local cn_popups, cn_presses = {}, {}
    local cn_adp = action_adapter(cn_popups, cn_presses)
    assert(cn_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(mpc_adapter.RPC_OP_SEQUENCE_ACTION, mpc_adapter.SEQUENCE_ACTION_COPY_NEW, 0)
    ))
    assert(cn_adp.sequence_action_job ~= nil, "expected a job to start")
    assert(#cn_popups == 0 and #cn_presses == 0, "starting the job must not call mpc.* yet")
    assert(cn_adp:poll_sequences_file() == true) -- open
    assert(cn_popups[1] == "Sequence Edit Copy Sequence", "expected Copy Sequence popup")
    assert(cn_adp:poll_sequences_file() == true) -- press
    assert(cn_presses[1] == "Do It", "expected the popup's own Do It button")
    assert(cn_adp.sequence_action_job == nil, "job must clear once done, no confirm needed")

    -- Double the length / Half the length: both open "Sequence Edit", and press the
    -- button whose name contains "double"/"half" (case-insensitively).
    local dl_popups, dl_presses = {}, {}
    local dl_adp = action_adapter(dl_popups, dl_presses)
    assert(dl_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(
            mpc_adapter.RPC_OP_SEQUENCE_ACTION, mpc_adapter.SEQUENCE_ACTION_DOUBLE_LENGTH, 0
        )
    ))
    dl_adp:poll_sequences_file() -- open
    dl_adp:poll_sequences_file() -- press
    assert(dl_popups[1] == "Sequence Edit", "expected the Sequence Edit popup")
    assert(dl_presses[1] == "Double Length", "expected the Double Length button")

    local hl_popups, hl_presses = {}, {}
    local hl_adp = action_adapter(hl_popups, hl_presses)
    hl_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(mpc_adapter.RPC_OP_SEQUENCE_ACTION, mpc_adapter.SEQUENCE_ACTION_HALF_LENGTH, 0)
    )
    hl_adp:poll_sequences_file() -- open
    hl_adp:poll_sequences_file() -- press
    assert(hl_presses[1] == "Half Length", "expected the Half Length button")

    -- Insert bars / Delete bars: their own popups, pressing the popup's default ("Do It").
    local ib_popups, ib_presses = {}, {}
    local ib_adp = action_adapter(ib_popups, ib_presses)
    ib_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(mpc_adapter.RPC_OP_SEQUENCE_ACTION, mpc_adapter.SEQUENCE_ACTION_INSERT_BARS, 0)
    )
    ib_adp:poll_sequences_file() -- open
    ib_adp:poll_sequences_file() -- press
    assert(ib_popups[1] == "Sequence Edit Insert Blank Bars", "expected Insert Blank Bars popup")
    assert(ib_presses[1] == "Do It", "expected the popup's own Do It button")

    local db_popups, db_presses = {}, {}
    local db_adp = action_adapter(db_popups, db_presses)
    db_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(mpc_adapter.RPC_OP_SEQUENCE_ACTION, mpc_adapter.SEQUENCE_ACTION_DELETE_BARS, 0)
    )
    db_adp:poll_sequences_file() -- open
    db_adp:poll_sequences_file() -- press
    assert(db_popups[1] == "Sequence Edit Delete Bars", "expected Delete Bars popup")
    assert(db_presses[1] == "Do It", "expected the popup's own Do It button")

    -- Clear notes / Clear everything: open "Sequence Edit", press the primary button,
    -- then wait for the MPC's own "MPC Question" confirm popup and press its button too.
    -- GetButtons() lists different buttons once the question is up, exactly as the real
    -- popup would; the mock's CurrentPopup.value is mutated between polls the same way
    -- n_mpc.tracks.currentTrack.Name.value is mutated above.
    local cln_presses = {}
    local cln_mpc -- forward-declared: GetButtons below closes over this local by reference
    cln_mpc = mpc_strict({
        engineMode = {
            RequestModeChange = function() end,
            CurrentPopup = { value = "No Popup" },
        },
        ui = {
            popups = {
                GetButtons = function()
                    if cln_mpc.engineMode.CurrentPopup.value == "MPC Question" then
                        return { "Cancel", "Clear Events", "Clear All" }
                    end
                    return { "Cancel", "Clear events", "Clear all" }
                end,
                PushButton = function(n) cln_presses[#cln_presses + 1] = n end,
            },
        },
    })
    local cln_adp = mpc_adapter.new(transport.new(function() end), cln_mpc, nil)
    cln_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(mpc_adapter.RPC_OP_SEQUENCE_ACTION, mpc_adapter.SEQUENCE_ACTION_CLEAR_NOTES, 0)
    )
    cln_adp:poll_sequences_file() -- open
    cln_adp:poll_sequences_file() -- press: "Clear events" (lowercase e, the popup's own line)
    assert(cln_presses[1] == "Clear events", "expected the popup's own Clear events line")
    assert(
        cln_adp.sequence_action_job.stage == "await_confirm",
        "expected to wait for the question"
    )
    cln_adp:poll_sequences_file() -- still "No Popup": must keep waiting
    assert(#cln_presses == 1, "must not press again before the question appears")
    cln_mpc.engineMode.CurrentPopup.value = "MPC Question"
    cln_adp:poll_sequences_file() -- question now showing: press its own confirm button
    assert(cln_presses[2] == "Clear Events", "expected the question's own Clear Events button")
    assert(cln_adp.sequence_action_job == nil, "job must clear once the question is answered")

    -- 4e. Arrange Tools (docs/controls.md, "Arrange", "Arrange tools"): helper/app/
    --     app_controller.c's Arrange Tools menu sends the exact same RPC_OP_SEQUENCE_* ops as
    --     Sequence Tools, with arg_b == SEQUENCE_RPC_ARG_B_FROM_ARRANGE (1) instead of 0, so the
    --     MPC shows its Next Sequence screen first and comes back to Arrange at the end.
    assert(
        mpc_adapter.SEQUENCE_RPC_ARG_B_FROM_ARRANGE == 1,
        "expected the from-Arrange arg_b constant to be 1"
    )

    -- RPC_OP_SEQUENCE_WINDOW from Arrange: shows Next Sequence, then opens the popup (no
    -- automatic return -- the popup stays open for the player, same as from Sequences).
    local aw_events = {}
    local aw_adp = mpc_adapter.new(transport.new(function() end), mpc_strict({
        engineMode = {
            RequestModeChange = function(name) aw_events[#aw_events + 1] = "mode:" .. name end,
        },
    }), nil)
    assert(aw_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(
            mpc_adapter.RPC_OP_SEQUENCE_WINDOW, mpc_adapter.SEQUENCE_WINDOW_COPY_BARS,
            mpc_adapter.SEQUENCE_RPC_ARG_B_FROM_ARRANGE
        )
    ))
    assert(aw_events[1] == "mode:Next Sequence", "expected Next Sequence shown first")
    assert(aw_events[2] == "mode:Sequence Edit Copy Bars", "expected Copy Bars popup next")

    -- RPC_OP_SEQUENCE_TEMPO from Arrange: Next Sequence, the same Shift+Tap Tempo toggle, then
    -- back to Arrange -- all in the one synchronous call.
    local at_events = {}
    local at_adp = mpc_adapter.new(transport.new(function() end), mpc_strict({
        engineMode = {
            RequestModeChange = function(name) at_events[#at_events + 1] = "mode:" .. name end,
        },
        currentSequence = { GetBPM = function() return 120.0 end },
        project = { BPM = { value = 140.0 } },
        controlSurface = {
            shift = {
                Hold = function() at_events[#at_events + 1] = "shift.Hold" end,
                Release = function() at_events[#at_events + 1] = "shift.Release" end,
            },
            tapTempo = { Press = function() at_events[#at_events + 1] = "tapTempo.Press" end },
        },
    }), nil)
    assert(at_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(
            mpc_adapter.RPC_OP_SEQUENCE_TEMPO, mpc_adapter.SEQUENCE_TEMPO_GLOBAL,
            mpc_adapter.SEQUENCE_RPC_ARG_B_FROM_ARRANGE
        )
    ))
    assert(at_events[1] == "mode:Next Sequence", "expected Next Sequence shown first")
    assert(at_events[2] == "shift.Hold", "expected shift.Hold")
    assert(at_events[3] == "tapTempo.Press", "expected tapTempo.Press")
    assert(at_events[4] == "shift.Release", "expected shift.Release")
    assert(at_events[5] == "mode:Arrange", "expected a return to Arrange at the end")

    -- RPC_OP_SEQUENCE_TRANSPOSE from Arrange: one extra stage (Next Sequence) before
    -- "enter_main", and one extra stage (Arrange) once the job is otherwise done.
    local ax_events = {}
    local ax_adp = mpc_adapter.new(transport.new(function() end), mpc_strict({
        engineMode = {
            RequestModeChange = function(name) ax_events[#ax_events + 1] = "mode:" .. name end,
        },
        tui = {
            MouseDown = function(mx, my) ax_events[#ax_events + 1] = "down:" .. mx .. "," .. my end,
            MouseUp = function(mx, my) ax_events[#ax_events + 1] = "up:" .. mx .. "," .. my end,
        },
        controlSurface = {
            dataDial = { Twist = function(d) ax_events[#ax_events + 1] = "twist:" .. d end },
        },
    }), nil)
    assert(ax_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(
            mpc_adapter.RPC_OP_SEQUENCE_TRANSPOSE, mpc_adapter.SEQUENCE_TRANSPOSE_STEPS_MAX,
            mpc_adapter.SEQUENCE_RPC_ARG_B_FROM_ARRANGE
        )
    ))
    assert(
        ax_adp.sequence_tool_job.from_arrange == true, "expected the job to know it's from Arrange"
    )
    sequences_lua_value = {
        screen = "main", current = 0, finish = 0, song = 0, rows = {}, pads = {},
    }
    assert(ax_adp:poll_sequences_file() == true) -- enter_next_sequence
    assert(ax_events[1] == "mode:Next Sequence", "expected Next Sequence shown first")
    assert(ax_adp:poll_sequences_file() == true) -- enter_main: sees "main"
    assert(ax_events[2] == "mode:Main Mode", "expected Main Mode next")
    ax_adp:poll_sequences_file() -- tap: both twists same tick; no widen, straight to restore_arrange
    assert(ax_adp.sequence_tool_job.stage == "restore_arrange", "expected restore_arrange")
    -- restore_arrange itself now waits for the TRANSPOSE-field tap's own two-tick hold to
    -- release before changing pages out from under it (same rule as await_release above).
    ax_adp:poll_sequences_file() -- restore_arrange: one tick held, waits for the release
    assert(ax_adp.sequence_tool_job ~= nil, "must wait for the tap to release before Arrange")
    ax_adp:poll_sequences_file() -- restore_arrange: two ticks held, releases, then Arrange fires
    assert(ax_events[#ax_events] == "mode:Arrange", "expected a return to Arrange at the end")
    assert(ax_adp.sequence_tool_job == nil, "job must clear once back in Arrange")

    -- RPC_OP_SEQUENCE_ACTION from Arrange: Next Sequence before the popup opens, Arrange once
    -- the job (here Copy the arrangement to a new sequence) is otherwise done.
    local aa_popups, aa_presses = {}, {}
    local aa_adp = action_adapter(aa_popups, aa_presses)
    assert(aa_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(
            mpc_adapter.RPC_OP_SEQUENCE_ACTION, mpc_adapter.SEQUENCE_ACTION_COPY_NEW,
            mpc_adapter.SEQUENCE_RPC_ARG_B_FROM_ARRANGE
        )
    ))
    assert(
        aa_adp.sequence_action_job.from_arrange == true,
        "expected the job to know it's from Arrange"
    )
    assert(aa_adp:poll_sequences_file() == true) -- enter_next_sequence
    assert(aa_popups[1] == "Next Sequence", "expected Next Sequence shown first")
    assert(aa_adp:poll_sequences_file() == true) -- open
    assert(aa_popups[2] == "Sequence Edit Copy Sequence", "expected Copy Sequence popup")
    assert(aa_adp:poll_sequences_file() == true) -- press
    assert(aa_presses[1] == "Do It", "expected the popup's own Do It button")
    assert(aa_adp.sequence_action_job.stage == "restore_arrange", "expected restore_arrange")
    assert(aa_adp:poll_sequences_file() == true) -- restore_arrange
    assert(aa_popups[3] == "Arrange", "expected a return to Arrange at the end")
    assert(aa_adp.sequence_action_job == nil, "job must clear once back in Arrange")

    -- 5. Notes/Play file bridge: poll_notes_track_snapshot, read_notes_state,
    --    read_play_state.
    local n_events = {}
    local n_mpc = mpc_strict({
        tracks = {
            currentTrack = { Name = { value = "Drum 1" }, Index = { value = 0 } },
        },
        sequencer = {
            RecordState = { value = 0 },
            OverdubState = { value = 0 },
        },
        project = {
            SaveTrack = function(name, path)
                n_events[#n_events + 1] = "SaveTrack:" .. name .. ":" .. path
                return true
            end,
        },
    })
    local n_adp = mpc_adapter.new(transport.new(function() end), n_mpc, nil)
    assert(n_adp:poll_notes_files() == true, "expected first track snapshot save")
    assert(n_events[1] == "SaveTrack:Drum 1:/tmp/s61fx/track", "expected SaveTrack to TRACK_FILE")
    assert(n_adp:poll_notes_files() == false, "expected dedupe on an unchanged track")
    n_mpc.tracks.currentTrack.Name.value = "Drum 2"
    assert(n_adp:poll_notes_files() == true, "expected a re-save once the track changed")

    assert(n_adp:read_notes_state() == nil, "expected nil with no notes.lua mock set")
    notes_lua_value = { type = 0, clips = { { key = 1, notes = { 0, 36, 100, 480 } } } }
    local notes_state = n_adp:read_notes_state()
    assert(notes_state.clips[1].key == 1, "expected notes.lua passthrough")

    assert(n_adp:read_play_state() == nil, "expected nil with no play.lua mock set")
    play_lua_value = { drum = true, clips = { { row = 0, sequence = 1, notes = { 0, 36, 480 } } } }
    local play_state = n_adp:read_play_state()
    assert(play_state.drum == true, "expected play.lua passthrough")

    -- 6. RPC_OP_EXPORT_MIX (Project Tools' "Export mix" line, docs/controls.md, "Projects",
    --    "Project tools"): opens the MPC's own Audio Mixdown Export popup, the same
    --    RequestModeChange way RPC_OP_SEQUENCE_WINDOW above does.
    local em_events = {}
    local em_adp = mpc_adapter.new(transport.new(function() end), mpc_strict({
        engineMode = {
            RequestModeChange = function(name) em_events[#em_events + 1] = "mode:" .. name end,
        },
    }), nil)
    assert(em_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(mpc_adapter.RPC_OP_EXPORT_MIX, 0, 0)
    ))
    assert(em_events[1] == "mode:Audio Mixdown Export", "expected Audio Mixdown Export popup")

    -- 7. Song Tools (docs/controls.md, "Song", "Song tools"): helper/app/app_controller.c's
    --    own menu. "Remove the step" is a single real mpc.song.DeleteStep(stepIndex) call.
    local rm_events = {}
    local rm_adp = mpc_adapter.new(transport.new(function() end), mpc_strict({
        song = {
            DeleteStep = function(step) rm_events[#rm_events + 1] = "DeleteStep:" .. step end,
        },
    }), nil)
    assert(rm_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC, string.char(mpc_adapter.RPC_OP_SONG_STEP_REMOVE, 3, 0)
    ))
    assert(rm_events[1] == "DeleteStep:3", "expected DeleteStep(3)")

    -- "Copy the step": mpc.song.InsertStep needs three arguments, one more than the 3-byte
    -- wire payload has room for, so STEP_STAGE stashes the sequence/repeats pair and STEP_COPY
    -- commits the insert with it.
    local cp_events = {}
    local cp_adp = mpc_adapter.new(transport.new(function() end), mpc_strict({
        song = {
            InsertStep = function(step, seq, reps)
                cp_events[#cp_events + 1] = "InsertStep:" .. step .. "," .. seq .. "," .. reps
            end,
        },
    }), nil)
    assert(cp_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC, string.char(mpc_adapter.RPC_OP_SONG_STEP_STAGE, 2, 5)
    ))
    assert(#cp_events == 0, "staging alone must not call mpc.song yet")
    assert(cp_adp.song_step_pending.sequence_index == 2 and cp_adp.song_step_pending.repeats == 5)
    assert(cp_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC, string.char(mpc_adapter.RPC_OP_SONG_STEP_COPY, 4, 0)
    ))
    assert(cp_events[1] == "InsertStep:4,2,5", "expected InsertStep(4, 2, 5)")
    assert(cp_adp.song_step_pending == nil, "pending step data must clear once committed")

    -- STEP_COPY with nothing staged (no prior STEP_STAGE) is a safe no-op.
    local cp2_events = {}
    local cp2_adp = mpc_adapter.new(transport.new(function() end), mpc_strict({
        song = {
            InsertStep = function(step, seq, reps)
                cp2_events[#cp2_events + 1] = "InsertStep:" .. step .. "," .. seq .. "," .. reps
            end,
        },
    }), nil)
    assert(cp2_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC, string.char(mpc_adapter.RPC_OP_SONG_STEP_COPY, 1, 0)
    ))
    assert(#cp2_events == 0, "expected no InsertStep call with nothing staged")

    -- "Name the song": no real dispatch exists (see RPC_OP_SONG_NAME's own comment in
    -- mpc_adapter.lua); handle_message still succeeds (the op is in range), but nothing calls
    -- mpc.song.SetName.
    local nm_events = {}
    local nm_adp = mpc_adapter.new(transport.new(function() end), mpc_strict({
        song = {
            SetName = function(name) nm_events[#nm_events + 1] = "SetName:" .. tostring(name) end,
        },
    }), nil)
    assert(nm_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC, string.char(mpc_adapter.RPC_OP_SONG_NAME, 0, 0)
    ))
    assert(#nm_events == 0, "expected no SetName call: no text entry exists for this line yet")

    -- "Clear": a single real mpc.song.Clear() call, no arguments.
    local cl_events = {}
    local cl_adp = mpc_adapter.new(transport.new(function() end), mpc_strict({
        song = {
            Clear = function() cl_events[#cl_events + 1] = "Clear" end,
        },
    }), nil)
    assert(cl_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC, string.char(mpc_adapter.RPC_OP_SONG_CLEAR, 0, 0)
    ))
    assert(cl_events[1] == "Clear", "expected Clear()")

    -- "Turn into one long sequence": reuses RPC_OP_SEQUENCE_ACTION's own job wholesale, opening
    -- the real "Convert To Sequence" popup and pressing its own "do it" button.
    local fl_popups, fl_presses = {}, {}
    local fl_adp = action_adapter(fl_popups, fl_presses)
    assert(fl_adp:handle_message(
        protocol.MSG_CMD_EFFECTS_RPC,
        string.char(mpc_adapter.RPC_OP_SEQUENCE_ACTION, mpc_adapter.SEQUENCE_ACTION_CONVERT_SONG, 0)
    ))
    fl_adp:poll_sequences_file() -- open
    fl_adp:poll_sequences_file() -- press
    assert(fl_popups[1] == "Convert To Sequence", "expected Convert To Sequence popup")
    assert(fl_presses[1] == "Do It", "expected the popup's own Do It button")
end)
_G.loadfile = real_loadfile
assert(ok_s, tostring(err_s))
end)()
"""


class InvariantError(RuntimeError):
    """Raised on broken internal invariants. Cannot be stripped by python -O."""


def invariant(condition: bool, message: str) -> None:
    """Fail fast on programmer or test-contract invariant violations."""
    if not condition:
        raise InvariantError(f"invariant violation: {message}")


invariant(SYSEX_BYTES_MAX == 7 + PACKED_BYTES_MAX + 1, "SYSEX_BYTES_MAX mismatch")


def reference_sysex_encode(msg_type: int, payload: bytes) -> bytes:
    """Independent reference implementation of the s61-mpc SysEx wire format."""
    invariant(0 <= msg_type <= 0x7F, "msg_type out of 7-bit range")
    invariant(len(payload) <= PAYLOAD_BYTES_MAX, "payload exceeds max")

    out = bytearray(HEADER_PREFIX)
    out.append(PROTOCOL_VERSION)
    out.append(msg_type)

    offset = 0
    total_len = len(payload)
    while offset < total_len:
        group_len = min(7, total_len - offset)
        flags = 0
        group_data = bytearray(group_len)
        for index in range(group_len):
            raw_byte = payload[offset + index]
            if raw_byte & 0x80:
                flags |= 1 << index
            group_data[index] = raw_byte & 0x7F
        out.append(flags)
        out.extend(group_data)
        offset += group_len

    out.append(SYSEX_END)
    result = bytes(out)
    invariant(SYSEX_BYTES_MIN <= len(result) <= SYSEX_BYTES_MAX, "frame size out of bounds")
    return result


def reference_sysex_decode(frame: bytes) -> tuple[int, bytes]:
    """Independent reference decoder matching reference_sysex_encode."""
    invariant(SYSEX_BYTES_MIN <= len(frame) <= SYSEX_BYTES_MAX, "frame size out of bounds")
    invariant(frame[:5] == HEADER_PREFIX, "bad header prefix")
    invariant(frame[5] == PROTOCOL_VERSION, "bad protocol version")
    invariant(frame[-1] == SYSEX_END, "bad footer")

    msg_type = frame[6]
    invariant((msg_type & 0x80) == 0, "high bit set in msg_type")

    packed = frame[7:-1]
    out = bytearray()
    offset = 0
    packed_len = len(packed)
    while offset < packed_len:
        remaining = packed_len - offset
        invariant(remaining >= 2, "truncated 7-bit group")
        group_packed_len = min(8, remaining)
        group_raw_len = group_packed_len - 1
        flags = packed[offset]
        invariant((flags & 0x80) == 0, "high bit set in flags")
        for index in range(group_raw_len):
            data_byte = packed[offset + 1 + index]
            invariant((data_byte & 0x80) == 0, "high bit set in data")
            if flags & (1 << index):
                data_byte |= 0x80
            out.append(data_byte)
        offset += group_packed_len

    return msg_type, bytes(out)


def find_lua_binary() -> str | None:
    """Locate Lua 5.4+ interpreter on the host."""
    for candidate in ("lua5.4", "lua"):
        resolved = shutil.which(candidate)
        if resolved is not None:
            return resolved
    return None


def reference_cc_checksum(msg_type: int, packed: bytes) -> int:
    """Independent reference XOR checksum matching C/Lua CC-frame wire format."""
    invariant(0 <= msg_type <= 0x7F, "msg_type out of 7-bit range")
    checksum = msg_type
    for byte_val in packed:
        invariant((byte_val & 0x80) == 0, "packed byte must be 7-bit")
        checksum ^= byte_val
    return checksum & 0x7F


def build_reference_vectors() -> list[dict[str, object]]:
    """Generate deterministic positive-space test vectors."""
    vectors: list[tuple[int, bytes]] = [
        (MSG_TYPES["MSG_HELLO"], b""),
        (MSG_TYPES["MSG_PING"], b"\x00"),
        (MSG_TYPES["MSG_PONG"], b"\x80"),
        (MSG_TYPES["MSG_STATE_TRACK"], bytes(range(1, 8))),
        (MSG_TYPES["MSG_STATE_TRANSPORT"], bytes(range(1, 9))),
        (MSG_TYPES["MSG_STATE_MIXER"], bytes(range(1, 16))),
        (MSG_TYPES["MSG_STATE_LIST"], bytes(range(256))),
        (MSG_TYPES["MSG_STATE_SONG"], bytes((i * 37) & 0xFF for i in range(PAYLOAD_BYTES_MAX))),
    ]
    for length in range(1, 16):
        payload = bytes(((index * 19) ^ 0xA5) & 0xFF for index in range(length))
        vectors.append((MSG_TYPES["MSG_CMD_TRACK_PARAM"], payload))

    encoded_vectors: list[dict[str, object]] = []
    for msg_type, payload in vectors:
        expected_frame = reference_sysex_encode(msg_type, payload)
        dec_type, dec_payload = reference_sysex_decode(expected_frame)
        invariant(dec_type == msg_type, "python reference msg_type roundtrip failed")
        invariant(dec_payload == payload, "python reference payload roundtrip failed")
        packed = expected_frame[7:-1]
        cc_checksum = reference_cc_checksum(msg_type, packed)
        encoded_vectors.append(
            {
                "msg_type": msg_type,
                "payload_hex": payload.hex(),
                "frame_hex": expected_frame.hex(),
                "packed_hex": packed.hex(),
                "cc_checksum": cc_checksum,
            }
        )
    return encoded_vectors


def check_c_header_alignment() -> bool:
    """Verify MSG_* constants match helper/protocol.h byte-for-byte when present."""
    if not C_PROTOCOL_HEADER.is_file():
        return False
    text = C_PROTOCOL_HEADER.read_text(encoding="utf-8")
    pattern = re.compile(r"\b(MSG_[A-Z0-9_]+)\s*=\s*(0x[0-9A-Fa-f]+|\d+)u?\b")
    c_enums = {name: int(val, 0) for name, val in pattern.findall(text)}
    invariant(len(c_enums) == len(MSG_TYPES), "C/Lua MSG_* count mismatch")
    for name, expected_val in MSG_TYPES.items():
        invariant(name in c_enums, f"missing {name} in helper/protocol.h")
        invariant(
            c_enums[name] == expected_val,
            f"enum mismatch for {name}: C={c_enums[name]:#x} vs Lua={expected_val:#x}",
        )
    return True


def check_lua_tigerstyle_rules() -> None:
    """Enforce <=100 cols, <=70 lines/function, and no io.* in Lua files."""
    fn_start_re = re.compile(r"^\s*(?:local\s+)?function\b")
    fn_end_re = re.compile(r"^end\b")
    io_re = re.compile(r"\bio\.")

    for path in LUA_FILES:
        invariant(path.is_file(), f"missing required Lua file: {path}")
        lines = path.read_text(encoding="utf-8").splitlines()
        fn_start_line: int | None = None

        for line_no, line in enumerate(lines, start=1):
            invariant(
                len(line) <= LINE_COLS_MAX,
                f"{path.name}:{line_no} exceeds {LINE_COLS_MAX} cols ({len(line)})",
            )
            code_part = line.split("--", 1)[0]
            invariant(
                io_re.search(code_part) is None,
                f"{path.name}:{line_no} uses forbidden io.* API",
            )
            if fn_start_line is None and fn_start_re.match(line):
                fn_start_line = line_no
            elif fn_start_line is not None and fn_end_re.match(line):
                fn_lines = line_no - fn_start_line + 1
                invariant(
                    fn_lines <= FUNCTION_LINES_MAX,
                    f"{path.name}:{fn_start_line}-{line_no} exceeds {FUNCTION_LINES_MAX} lines",
                )
                fn_start_line = None


def encode_lua_table(vectors: list[dict[str, object]]) -> str:
    """Serialize vector list as a Lua table literal without external JSON libs."""
    rows: list[str] = []
    for vec in vectors:
        msg_type = vec["msg_type"]
        payload_hex = vec["payload_hex"]
        frame_hex = vec["frame_hex"]
        packed_hex = vec["packed_hex"]
        cc_checksum = vec["cc_checksum"]
        rows.append(
            f'{{ msg_type = {msg_type}, payload_hex = "{payload_hex}", '
            f'frame_hex = "{frame_hex}", packed_hex = "{packed_hex}", '
            f"cc_checksum = {cc_checksum} }}"
        )
    return "{\n" + ",\n".join(rows) + "\n}"


def build_lua_test_script(vectors_lua: str) -> str:
    """Assemble the complete Lua runtime verification script."""
    msg_checks = "\n".join(
        f'assert(protocol.{name} == {val}, "const mismatch: {name}")'
        for name, val in MSG_TYPES.items()
    )
    header = (
        f'package.path = "{LUA_DIR.as_posix()}/?.lua;" .. package.path\n'
        'local protocol = require("protocol")\n'
        'local transport = require("transport_midi")\n'
        'local mpc_adapter = require("mpc_adapter")\n'
        f"{msg_checks}\n"
        f"local vectors = {vectors_lua}\n"
    )
    return (
        header
        + LUA_TEST_HELPERS
        + LUA_STRICT_MPC_LIB
        + LUA_TEST_PROTOCOL_BODY
        + LUA_TEST_TRANSPORT_BODY
        + LUA_TEST_ADAPTER_BODY
        + LUA_TEST_CC_FRAME_BODY
        + LUA_TEST_TIER2C_BODY
        + LUA_TEST_MILESTONE2E_BODY
        + LUA_TEST_MILESTONE3C_BODY
        + LUA_TEST_USERDATA_PROJECT_BODY
        + LUA_TEST_MPC311_PARITY_BODY
        + LUA_TEST_EFFECTS_FILE_BRIDGE_BODY
        + LUA_TEST_SEQUENCES_NOTES_BRIDGE_BODY
    )


def check_layouts_alignment() -> None:
    """Verify every constant in helper/protocol_layouts.h matches lua/layouts.lua."""
    c_header = (REPO_ROOT / "helper" / "protocol_layouts.h").read_text(encoding="utf-8")
    c_consts = {
        name: int(val)
        for name, val in re.findall(r"\bLAYOUT_([A-Z0-9_]+)\s*=\s*(\d+)u\b", c_header)
    }
    invariant(len(c_consts) >= 100, "expected >= 100 generated layout constants")
    lua_text = (LUA_DIR / "layouts.lua").read_text(encoding="utf-8")
    lua_consts: dict[str, int] = {}
    current_table: str | None = None
    for line in lua_text.splitlines():
        m_tbl = re.match(r"^layouts\.([A-Za-z0-9_]+)\s*=\s*\{", line)
        if m_tbl:
            current_table = m_tbl.group(1).upper()
            continue
        if line.strip() == "}":
            current_table = None
            continue
        if current_table is not None:
            m_kv = re.match(r"^\s*([A-Za-z0-9_]+)\s*=\s*(\d+),", line)
            if m_kv:
                lua_consts[f"{current_table}_{m_kv.group(1).upper()}"] = int(m_kv.group(2))
    invariant(c_consts == lua_consts, "C protocol_layouts.h and lua/layouts.lua diverged")


def test_tigerstyle_static_audit() -> None:
    """Verify TigerStyle formatting, C enum alignment, and MPC OS 3.11 constraints."""
    check_lua_tigerstyle_rules()
    check_c_header_alignment()
    check_layouts_alignment()


def test_lua_protocol_and_adapter() -> None:
    """Run Python reference cross-check and Lua 5.4 runtime test suite."""
    vectors = build_reference_vectors()
    invariant(len(vectors) >= 20, "expected at least 20 reference vectors")

    lua_bin = find_lua_binary()
    if lua_bin is None:
        print("WARN: lua interpreter not found; Python reference vectors verified only")
        return

    lua_script = build_lua_test_script(encode_lua_table(vectors))
    result = subprocess.run(
        [lua_bin, "-e", lua_script],
        check=False,
        capture_output=True,
        text=True,
        timeout=SUBPROCESS_TIMEOUT_SECONDS,
    )
    if result.returncode != 0:
        raise AssertionError(
            f"Lua test suite failed (rc={result.returncode}):\n"
            f"STDOUT:\n{result.stdout}\nSTDERR:\n{result.stderr}"
        )
    invariant("LUA_ALL_TESTS_PASSED" in result.stdout, "missing pass sentinel from Lua")


def main() -> int:
    """Entry point for direct CLI execution."""
    c_aligned = check_c_header_alignment()
    check_layouts_alignment()
    check_lua_tigerstyle_rules()
    test_lua_protocol_and_adapter()
    meta = {
        "status": "ok",
        "lua_binary": find_lua_binary(),
        "c_header_aligned": c_aligned,
        "vector_count": len(build_reference_vectors()),
        "lua_files_audited": len(LUA_FILES),
    }
    print(json.dumps(meta))
    return 0


if __name__ == "__main__":
    sys.exit(main())
