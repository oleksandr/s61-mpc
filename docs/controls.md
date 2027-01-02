# Controls

Every page, button, knob, and option of the S61 MK2 and S49 MK2 on the MPC. This guide says S61 for both. For the overview and the install steps, see the [README](../README.md).

**Pages:** [Knobs](#knobs) · [Track](#track-page) · [Instruments, keygroups, and kits](#instruments-keygroups-and-kits) · [Plugin and sound settings](#plugin-and-sound-settings) · [Effects](#effects) · [Mixer](#mixer) · [Clips](#clips) · [Arrange](#arrange) · [Sequences](#sequences) · [Song](#song) · [Notes and automation](#notes-and-automation) · [Projects](#projects)

**The MPC on the S61:** [The MPC's own pages](#the-mpcs-own-pages) · [Windows](#windows-on-the-mpc) · [Quantize window](#quantize-window)

**Controls:** [F1–F8](#f1f8) · [Buttons](#buttons) · [4-D encoder](#4-d-encoder) · [Touch strip](#touch-strip) · [Key lights](#key-lights) · [Status line](#status-line) · [Options](#options)

## Knobs

Switch pages with the **Page** buttons. The right screen names all four, with the current one in white.

| Page | Knobs 1–4 | Knobs 5–8 |
| --- | --- | --- |
| Track | Preset, Volume, Pan, Monitor | Send 1–4 |
| Effects | Effects 1 and 2: preset, on or off | Effects 3 and 4: preset, on or off |
| Q-Links 1-8 | Bank 1, top to bottom | Bank 2, top to bottom |
| Q-Links 9-16 | Bank 3, top to bottom | Bank 4, top to bottom |

- Hold **Shift** to move a value in small steps.
- On the clip page the knobs work as on the Mixer page.
- In the Step Sequencer they set the velocities of eight steps.
- While automation is on Write and the MPC plays, the knobs of the Track and Mixer pages write automation.
- On an audio track, knob 1 of the Track page picks the input. While the MPC shows another screen, the S61 opens Main for the input and Monitor.

## Q-Link mode

Some controls on the S61 need the MPC's Q-Links in **Screen** mode: the loop and length of the arrangement and of sequences, the input and Monitor of an audio track, and the settings of plugins, effects, drum tracks, and keygroup tracks.

The S61 switches the mode when you use one of them. The MPC's Q-Links window opens for a moment, and the Q-Links stay in **Screen** mode afterward. On the Arrange and Sequences pages the first turn of a knob switches the mode, and the next turn changes the value.

To pick another mode, press **Shift** + **Plug-in**. **F2** is Screen, **F3** Track, **F4** Project, and **F5** Pad Scene.

## Track page

![The Mixer page with eight channel strips, and the Track page with one track's settings on the knobs](s61-mix.png)

The Track page shows the current track, with a live meter while the MPC shows its Main page or its Track Mixer. Tilt the encoder left or right to move the white frame between the fields at the top:

| Field | Turn | Push |
| --- | --- | --- |
| Track | Select a track | Open the list of tracks |
| Type | Open the list of types and pick one | Open the list of types |
| Preset (plugin track) | Pick a preset of your own VST instrument | Open the list of instruments |
| Keygroup (keygroup track) | | Open the list of keygroups |
| Kit (drum track) | | Open the list of kits |

On a plugin track, the small heading above the preset is the name of the instrument. It appears about a second after you first select the track.

Tilt up or down to show the 8 tracks before or after.

The column of knob 1 names the buttons that lead to the track's sound: **Browser** for its kits, keygroups, or presets, and **Plug-in** for its settings. Press **Track** while the MPC shows Main to come back to this page.

### Change the type

In the list of types, the right screen shows what stays and what goes. Push to change the track, or tilt left to cancel.

- Your notes and the track's name, color, mute, and solo stay.
- Volume, pan, sends, and effects stay between drum, keygroup, plugin, and audio tracks.
- An audio track holds no notes, so a change to Audio removes them.
- A track that becomes a plugin or keygroup track starts empty, and the frame moves on to the field where you pick its sound.

Press **Undo** right after the change to bring everything back. If the track has clips, save your project before the change: the MPC can crash on that Undo, so the S61 warns you and waits for a second press.

### Select, name, set up, copy, or remove a track

The list of tracks shows the type of each track, its mute, solo, and record arm, and **CLIP** if it left the arrangement. The right screen tells more about the framed one: its sound, volume, pan, and what it plays. Push to select it.

**Name a track.** Tilt right on it in the list. Names that suit its type come first; push to use one. A name already in use gets a number. **Another name...** opens a page of letters:

| Control | Action |
| --- | --- |
| Turn, push | Go to a letter and add it |
| Tilt left | Delete a letter |
| Tilt right | Add a space |
| Tilt up or down | Capitals, small letters, and numbers |
| F8 | **DONE** |

**Undo** brings the old name back. Stop recording first.

To name a return, submix, or output, push on its name on the Track page. You name clips, sequences, and songs with the same letters. Clip names take letters, numbers, spaces, - and #.

**Settings of a track.** Select the track, then push on its **Settings** line below the list of tracks:

| Line | Action |
| --- | --- |
| Transpose | Play the track up to two octaves higher or lower. The notes stay as they are. For plugin, keygroup, MIDI, and CV tracks |
| Velocity | Play all its notes softer or louder, from 10% to 200%. For all tracks except audio |
| Length | Give the track a length of its own, from 1 to 32 bars. It repeats inside the sequence |
| Color | Pick one of nine colors |
| MIDI ports, position | Open the MPC's Track Settings window |

**Undo** takes back a new length. Change the other settings back in the same list.

**Duplicate a track.** **Duplicate** copies the current track with its notes, automation, and clips, or without them. The copy has the same sound, mixer settings, and effects, and becomes the current track. **Undo** takes it away.

**Remove a track.** **Remove** is the last line of the list. It asks first and starts on **Keep it**: turn to **Remove** and push. **Undo** brings the track back. The last track stays, and so does a track with clips. Remove that one on the MPC.

## Instruments, keygroups, and kits

Press **Browser** on any page to open the list for the current track. On the Track page you can also move the frame to **Preset**, **Keygroup**, or **Kit** and push the encoder. Press **Browser** again for the MPC's own Browser. A new plugin or keygroup track opens its list by itself.

| Control | Plugin track | Keygroup or drum track |
| --- | --- | --- |
| F1 | The MPC's synths | Expansions |
| F2 | DrumSynths | The files in `MPC Documents` |
| F3 | Your own VST instruments | All drives, folder by folder |
| Turn | Move through the list | Move through the list |
| Tilt up or down | Move faster | Move faster |
| Push | Load the marked instrument | Open the folder, or load the keygroup or kit |
| Tilt right | Pick a preset before you load | Open the folder |
| Tilt left | Go back, or close the list | Go back, or close the list |

Your notes, volume, pan, sends, and effects stay. A keygroup or kit gives the track its name, and a keygroup brings its own effects to a track that has none.

Press **Undo** right after you load to bring the old sound back. If the track has clips, save your project first: the MPC can crash on that Undo, so the S61 warns you and waits for a second press.

One of your own VST instruments starts with its first preset, and knob 1 picks another. For the MPC's own synths, pick the preset from the list.

## Plugin and sound settings

![The list of instruments, the settings of a plugin, and the sample page of a drum pad](s61-sounds.png)

Press **Plug-in** to open the settings of the current track's instrument:

| Press | Plugin track | Drum or keygroup track |
| --- | --- | --- |
| 1 | The plugin's pages, with their settings on the knobs | The sound's pages, with their settings on the knobs |
| 2 | A copy of the plugin's own screen | Close |
| 3 | Close | |

On a track without an instrument, **Plug-in** opens its effects. A MIDI or CV track has nothing to set.

F1–F8 pick a page, and **Page** goes to the next one. The right screen names the pages. Turn the encoder to frame a setting. If it has words for values, such as a filter type, push for the next one. Tilt left to go back, and tilt right for the next track that has a sound.

### The copy of a plugin's screen

The left screen shows the whole plugin screen, and the right screen enlarges the control you work on. The encoder is the MPC's here: tilt to a control, turn to change it, and push for its switch or list.

| Control | Action |
| --- | --- |
| F1–F6 | Open the plugin's tabs |
| F7 | Close the copy |
| F8 | Turn knobs 1 and 2 into a finger that reaches every control |

### Drum tracks

Each pad has its own set of pages: samples, envelopes, velocity, sends, Drum FX, LFOs, utilities, and the mod matrix. Play a pad or tilt up or down to pick it. The title shows the pad, what it plays, and which of its eight layers hold a sound. The first time you open a kit it starts on the sample page. The pages for layers 5–8 appear once one of those layers holds a sound.

**SAMPLES** shows the waveform of a layer above the knobs for its start, end, loop, and zoom. Knob 5 picks the layer, and **Page** brings the knob that scrolls. **ENVELOPES** shows the curve above the knobs that shape it. The boxes on the right are for the encoder: tilt to one, turn to change it, and push for its list or next value.

- **Pick a sample:** push on **SAMPLE**, or turn knob 6. Each turn puts another sample of the project on the pad. Push to keep it, or tilt left to get the old one back with its start, end, and loop. **Undo** right after does the same. If the old loop has no exact way back, the list shows names only, and the push puts the sample on the pad.
- **Load a sample from a drive:** push on **SAMPLE** and choose **FROM DRIVE**. Turn and push to open folders, and tilt left to go back. A push on a file puts it on the pad so you can play it. Push again to keep it, or press F8 to get the old sound back. Samples you only tried leave the project again.
- **Take a sample off the pad:** use the last line of that list. It asks first.
- **Play an oscillator:** set **SOUND** to Oscillator, then pick its type from the list.
- **Loop a sample:** set **PAD LOOP**. It needs Slice on Pad and Sample Play on Note On, and the page tells you what is missing.
- **Change a Drum FX:** on the Drum FX page, push on one of the eight effects to pick another from a list.

**EFFECTS** (F5) has a third page for drum pads, **INSERTS**: the four insert effects of the pad. Turn to a slot and push for the list of effects, presets, and racks. The knobs change the preset and switch the effect on or off, and **Plug-in** opens its settings. A new effect takes some seconds, because the MPC opens its own Load window for it. **Undo** takes it back.

### Keygroup tracks

Keygroup tracks have pages of the same kinds, and tilt up or down picks the keygroup. **SAMPLES** starts with the same page as a pad's. It also shows the keys of the keygroup and its root note, which you set on the MPC. If the Keygroup field on the MPC is on All, tilt down to pick one keygroup before you change its sample.

Each keygroup has four insert effects of its own on the **INSERTS** page, and they work like those of a pad. Press **EFFECTS** (F5) again to open it. While an effect loads, the MPC goes to its Pad Mixer and comes back by itself.

### Mod matrix

The mod matrix lists its points on the left. Turn to a point, or to **+ Add a point**, and push. Then tilt left or right through its fields, and push to open a list of sources, targets, or shapers. **Clear** empties the point. The MPC clears it in several steps, so **Undo** takes one press for each field.

### Effect settings

On the Effects page, frame a slot and press **Plug-in**. Tilt left goes back, and tilt right goes to the next effect.

## Effects

The Effects page shows the four effects of the current track. That can be a return, a submix, or an output, too. The first knob of each pair picks a preset, which loads when you stop turning. The second knob switches the effect on or off.

Turn the encoder to pick a slot, and push it to open the list of effects. Press **Plug-in** for the settings of the effect in the slot. In the list:

| Control | Action |
| --- | --- |
| F1–F6 | The MPC's types of effects, with the ones you added later |
| F7 | Your own VST effects, and MPC effects that fit no type |
| F8 | Racks: ready-made sets of four effects |
| Turn | Move through the list. Tilt up or down to move faster |
| Push | Load the marked effect or rack, or open a folder of racks |
| Tilt right | Pick a preset before you load the effect |
| Tilt left | Go back, or close the list |

**None**, at the top of each type, empties the slot. A rack replaces all four effects. Press **Undo** to bring the old ones back. If slot 1 was empty, the MPC's Undo loses or moves the others, so load them again from the list.

The MPC loads all four effects of the track again for each change, so make big changes while the track is quiet. It shows a Progress window for a moment when the page reads or loads effects.

## Mixer

Press **Mixer** to open the MPC's Track Mixer and the Mixer page together. Press it again to go back. A **Page** button leaves the Mixer page while the Track Mixer stays open.

The Mixer page shows the group of eight tracks that holds the current track. Tracks have live meters while the MPC shows the Volume tab of its Track Mixer.

- **Knob rows:** tilt the encoder up or down to choose what the knobs move: Volume, Pan, Monitor, or Send 1–4. The Send rows show all four sends of each track. Monitor goes through Off, In, Auto, and Merge. For audio tracks, set it on the Track page.
- **Returns, outputs, and submixes:** two more groups follow the last tracks: Returns 1–4 with the first four outputs, and the submixes. Go there with the encoder or with **Shift** + **Page**. F1–F8 select them, and mute and record arm work as on tracks.
- **Main output:** **Shift** + **Mixer** jumps to Out 1/2 and back to your track.
- **Effects:** **Plug-in** opens the four effects of the selected track, return, submix, or output.

## Clips

**Shift** + **Scene** opens the clip page. The MPC shows its Track Mixer meanwhile, which gives the page live meters. To see Clip Launch on the MPC, change **Screens > The MPC, for clips** in Setup.

F1–F8 launch the clips of the outlined row. Turn the encoder to pick a row, and push to launch all of it. **Shift** and a push stop all clips.

**Record a clip.** With the MPC's Clip Workflow on, a **+** marks the empty slots of the row. Press F1–F8 on one, then **Rec** and **Play**. If you press **Rec** first, the take starts at once. The line under the clips tells where Rec records, and so does a press of **Rec** on any page.

**Clip or arrangement.** Press F1–F8 in the **ARR** row to record that track into the arrangement again. For the current track you can also choose in Setup: **Track > Record to**. **Clip** takes the outlined row, or the first empty one.

**Clip tools.** Press **Shift** + **Clear** for the clip in the outlined row:

| Line | Action |
| --- | --- |
| Duplicate clip | Copy it to the next empty slot of the track |
| Name, Length of the loop, Clip settings | Change the clip |
| Delete clip, Delete row | Ask first, and start on **Keep it** |
| Duplicate row | Copy all clips of the row to the next empty row |
| New row from what plays | Put the clips that play into a new row. The line shows while the MPC plays |
| Row into the arrangement, Color of the row | Work on the whole row |
| Project | Open the [project tools](#projects) |

**Undo** takes back a copy, a new row, a delete, or a name.

## Arrange

![The Arrange page with a lane for each track, and the Notes page with a piano roll](s61-song.png)

**Scene** opens the arrangement with its loop, punch points, and playhead. In Setup you can swap Scene and Shift + Scene.

| Knob | Setting | Knob | Setting |
| --- | --- | --- | --- |
| 1 | Position | 5 | Punch in |
| 2 | Loop start | 6 | Punch out |
| 3 | Loop end | 7 | Song length |
| 4 | Move the loop | 8 | Tempo |

| Encoder | Action |
| --- | --- |
| Turn | Move the playhead through the song |
| Tilt up or down | Set the step of a turn: 1 beat, 1 bar, 4 bars, or 8 bars |
| Tilt left or right | Jump to the ends of the song, the loop, and the punch points |
| Push | Start the loop here. Push again where it ends. **Shift** + **Loop** does the same |

Knob 1 moves the playhead by bars, and by beats with **Shift**. **Shift** + knob 8 sets the tempo in steps of 0.1.

A track that still plays a clip says so under its name. Push the encoder to bring all tracks back to the arrangement, or press **Shift** + F1–F8 for one of them.

With **Loop** on, recording stays in the loop. With Loop off, the song grows as you record.

**Arrange tools.** Press **Shift** + **Clear** to insert, delete, or copy bars, double or halve the length, transpose, switch the tempo, set the time signature, copy the arrangement to a new sequence, clear it, or open the [project tools](#projects). The first seven work like the [sequence tools](#sequences). The MPC shows its Next Sequence screen meanwhile and comes back at the end.

The loop and the song length use the MPC's Q-Links. See [Q-Link mode](#q-link-mode).

## Sequences

**Instance** opens your sequences together with the MPC's Next Sequence screen. Press it again to go back. Each card shows the number, name, bars, and tempo of a sequence, and **+** marks an empty one.

| Control | With the MPC stopped | While it plays |
| --- | --- | --- |
| F1–F8 | Go to the sequence | Play it next. Press again to take it back |
| Turn | Go to the sequence before or after | Move the frame |
| Push | Open the tools of the sequence | Play the framed sequence next, or take it back |
| Tilt up or down, **Shift** + **Page** | The 8 sequences before or after | The same |
| Tilt right | Open the song | The same |

**Record a new part.** Press F1–F8 on a **+**, then **Rec** and **Play**. The new sequence takes the bars and tempo of the last one, and the take goes into its arrangement. While you record, F1–F8 go on in another sequence.

**Clips belong to all sequences.** If the MPC has a clip selected, Rec records into that clip, and the line under the cards says so.

The knobs work on the current sequence:

| Knob | Setting | Knob | Setting |
| --- | --- | --- | --- |
| 1 | Bars | 5 | When the next one starts |
| 2 | Loop start | 6 | Metronome |
| 3 | Loop end | 7 | Timing Correct |
| 4 | Tempo | 8 | Swing |

Knob 5 picks **At the end** of the sequence, **Next bar**, or **Sudden**. Knobs 1–3 and 6 use the MPC's Q-Links. See [Q-Link mode](#q-link-mode).

**Sequence tools.** Push the encoder on the current sequence, or press **Shift** + **Clear**:

| Line | Action |
| --- | --- |
| Name | Pick a name from the list, or spell your own. A name already in use gets a number |
| Copy to a new sequence | Copy it to the first empty one and go there |
| Add to the song | Put it at the end of the song |
| Double the length, Half the length | Play the notes twice, or drop the second half |
| Insert or delete bars | Insert empty bars before the playhead, or delete the bars of the loop. Delete asks first |
| Copy bars | Open the MPC's Copy Bars window to copy bars to another place or another sequence |
| Transpose | Play the whole sequence up to two octaves higher or lower. The notes stay as they are |
| Transpose notes | Open the MPC's Transpose window to change the notes of one track |
| Tempo | Let the sequence play at its own tempo or at the global one |
| Time signature | Open the MPC's Time Signature window |
| Clear | Clear the notes, or everything. It asks first, and starts on **Keep it** |

**Undo** takes back each of them. When the next sequence is queued, use the tools after it starts.

## Song

**Shift** + **Instance** opens the song together with the MPC's Song screen. Each step plays a sequence as often as its number says.

| Control | Action |
| --- | --- |
| F1–F8 | Add the sequence after the framed step |
| Turn, knob 1 | Go from step to step |
| Push, **Shift** + **Clear** | Open the tools of the step |
| Knob 2 | Pick another sequence for the step |
| Knob 3 | How often the step plays. **Hold**, below 1, repeats it until you go on |
| Knob 4 | Move the step |
| Knob 7, knob 8 | Tempo, and which of the 32 songs |
| Tilt up or down | 8 steps before or after |
| Tilt left | Back to the sequences |

**Play** starts at the framed step. **Rec** records into the arrangement of each sequence while it plays.

**Song tools** play from the step, copy it, or remove it. They also name, export, or clear the song, and turn it into one long sequence.

Another screen of the MPC would end the song. So while a song plays, a button that opens one asks first and starts on **Let the song play**. The Mixer page opens without a question.

If you open the song while a sequence plays, F1–F8 already add to its end. Push the encoder to stop and see the steps.

## Notes and automation

**Pattern** opens the notes of the selected clip, or of the arrangement, together with the MPC's Grid View. Press it again to close both.

| Control | Action |
| --- | --- |
| Turn | Go from note to note |
| Push, or F1–F4 | Pick what you change: a note, a chord, the bars shown, or all |
| Tilt left or right | Show the bars before or after |
| Tilt up or down | Change the step |
| Knobs 1–4 | Pitch, place, length, and velocity |
| Knob 5, knob 8 | Step, and how many bars the page shows |
| Knob 6 | Playhead of the arrangement, beat by beat. With **Shift**, step by step |
| F5 ADD | Put a note at the marked place when you play a key |
| F6 DELETE | Delete the note or chord. For bars or all, it asks first |
| F7 COPY BARS | Repeat the bars shown |
| F8 AUTOMATION | Show the points of one parameter. Knob 1 picks the parameter, and knob 4 sets the value |

**Undo** takes back a whole change. Notes keep their modifiers and ratchets when you move, change, or copy them. Edit muted notes and notes with a Sample Slice modifier on the MPC. The page changes nothing while you record.

## Projects

**At power-on.** When the MPC asks for a project, the S61 lists **Empty project** (one drum track, no sounds), **Demos** and **Templates** from your expansions, and your newest projects. Turn the encoder and push it to open one. **Look on the drives** at the end goes through all folders. A tap on the MPC works at any time, too. To turn the list off, press **Setup** and pick **Screens**.

**Project tools.** Press **Shift** + **Clear** outside the clip, arrange, sequence, and song pages, or pick **Project** in the clip or arrange tools:

| Line | Action |
| --- | --- |
| Save new version | Save a copy with the next number. It never replaces a file |
| Open a project | List the demos, the templates, and the newest projects on all drives. Projects in expansions come after your own, with the name of the expansion on the right screen. **Look on the drives** goes through all folders |
| New project | Start a project with one drum track and no sounds. It asks first, because this discards unsaved work |
| Export mix | Open the MPC's export window |
| Notes and automation | Open the notes |

When you open a project, the MPC asks first if you have unsaved work. The S61 refuses a damaged file, because the MPC can crash on it. For a project from MPC 2, the MPC may ask what to import. The S61 shows that question: turn the encoder to change it, and press F4 (**DO IT**).

The S61 adds up the memory that the samples of a project need before it opens one. If they may not fit, it shows both numbers, and you choose **Go back** or **Open it anyway**.

## The MPC's own pages

The MPC's Browser, Sampler, Sample Edit, List Edit, and Looper appear on the S61's screens while they are open on the MPC. You see the parts you work with, large enough to read. The encoder is the MPC's data wheel, push, and cursor here.

| Control | Action |
| --- | --- |
| F1–F6 | The six buttons of the MPC's page, with their captions above them, also with **Shift**. Hold one to hold it on the MPC, such as Play in the Browser |
| F7 | **CLOSE**, or **BACK** from a list, number pad, or keyboard |
| F8 | **TOUCH**: knobs 1 and 2 or a tilt move a finger over the MPC's screen, and a push touches. It turns on by itself for the MPC's keyboard |
| Knobs | Q-Links 1–8 of the page, and 9–16 after **Page** right. They show while you touch them |
| Page beyond either end | The S61's own pages. Press the button of the MPC's page to return |

In the Sampler, F6 is **REC**: press once to arm and again to start. While it records, F5 stops and F6 adds a slice. After a take, **DISCARD** asks first.

**A dimmed MPC screen.** When the MPC dims its screen, press a button or turn a knob on the S61 to wake it.

## Windows on the MPC

When the MPC opens a window, the S61 shows a copy of it under the window's buttons on F1–F8. The encoder works it as on the MPC. If a window is wide, the right screen enlarges the field with the cursor.

## Quantize window

Press **Quantize** to open the MPC's Timing Correct window. The encoder works it from the S61. Tilt left or right to move the frame:

| Field | Turn | Push |
| --- | --- | --- |
| Division | 4/4 to 1/64 | Do It |
| Triplet | On or off | On or off |
| On or off | Timing Correct on or off | Timing Correct on or off |
| Swing | 50 to 75% | Do It |
| Strength | 0 to 100 | Do It |

**Do It** quantizes the notes. **Undo** takes it back.

## F1–F8

| Where | F1–F8 | With Shift |
| --- | --- | --- |
| Most pages | Select a track. The white button after the last track adds one. After 8, 16, or 24 tracks, use **Shift** + **Key Mode** | Record arm |
| Clips | Launch the track's clip in the outlined row, or pick an empty slot to record into | End the clip and play the track's arrangement |
| Sequences | Go to a sequence, or play it next | Record arm |
| Song | Add a sequence | Record arm |
| Arrange | Select a track | Bring a track that plays a clip back to the arrangement. For the others, record arm |
| Step Sequencer | Switch steps 1–8 or 9–16 on and off | The same |
| A window on the MPC | Press the window's buttons | The same |
| Lists, settings, tools, and Setup | Pick a tab or a page, as the top line of the screens shows | The same |

Hold **M** or **S** and press F1–F8 to mute or solo that track, on every page where F1–F8 select tracks. In the Step Sequencer, the **Page** buttons show steps 1–8 or 9–16.

## Buttons

Hold only **Shift** for half a second, and the screens list what each button does with Shift.

| S61 button | MPC function | With Shift |
| --- | --- | --- |
| Scale | Pad Perform | Grid View |
| Arp | Arpeggiator on and off | Arpeggiator window |
| Undo | Undo. Hold it and turn the encoder to go back and forth in the Undo History | Redo |
| Quantize | Timing Correct window. Hold it and turn the encoder to set the swing | Timing Correct on and off |
| Auto | Automation Read or Write | Automation off |
| Loop | Loop on and off | On the Arrange page: start or end the loop |
| Metro | Metronome on and off | Count-in on and off |
| Tempo | Tap tempo. Hold it and turn the encoder to set the tempo by 1, and push for steps of 0.1 | |
| Play | Play | Play from the start |
| Rec | Record | Overdub |
| Stop | Stop | Go to the start |
| M, S | Mute or solo the current track | Unmute or unsolo all tracks |
| Preset up / down | Next or previous plugin preset | Steps of 10 |
| Page left / right | Knob page | The 8 tracks before or after. On the Sequences and Song pages: 8 sequences |
| Scene | Arrange | Clips |
| Pattern | Notes, with Grid View | Step Sequencer |
| Track | Main, with the Track page. Hold it for the MPC's list of tracks, submixes, returns, and outputs | Track View |
| Key Mode | Key lights on and off | Add a track |
| Clear | Erase. While the MPC plays, hold it and hold pads to erase their notes | Clip, arrange, sequence, or song tools, or project tools |
| Browser | The list for the current track. Press it again for the MPC's Browser | Save the project |
| Plug-in | See [Plugin and sound settings](#plugin-and-sound-settings) | Q-Links window |
| Mixer | Track Mixer | On the Mixer page: Out 1/2 and back. On others: Pad Mixer |
| Instance | Sequences | Song |
| MIDI | Sampler | Sample Edit |
| Setup | Options on the S61 | MPC Menu |
| Fixed Vel | Full Level, and all keys play at 127 | Half Level, and all keys play at 64 |

Press Scene, Pattern, Mixer, Instance, or MIDI again to return to the previous screen. Setup has more screens for these buttons, such as MIDI Learn and List Edit.

The button lights follow the MPC. Rec blinks while the MPC overdubs, and Tempo blinks on the beat.

## 4-D encoder

The encoder works either the S61's screens or the MPC:

- **White frame, white lights:** it moves the frame. A bright light marks a direction you can tilt, and a dim one does nothing.
- **No frame, red lights:** it is the MPC's data wheel, and a tilt moves the cursor.

Rest a finger on the encoder, and the right screen tells what turn, push, and tilt do. Hold **Shift** to work the MPC from any page.

| Where | Turn | Push | Tilt up / down | Tilt left / right |
| --- | --- | --- | --- | --- |
| Track page | Change the framed field | See [Track page](#track-page) | The 8 tracks before or after | Move between the fields |
| Q-Links pages | Select a track | Open the list of tracks | The 8 tracks before or after | |
| Effects page | Pick a slot | Open the list of effects | | Select a track |
| Mixer page | Select a track | Knobs back to Volume | Pick what the knobs move | The 8 tracks before or after |
| Clips | Pick a row | Launch the row | Pick what the knobs move | Select a track |
| Arrange | Move through the song | Start or end the loop, or bring all tracks back | Size of the steps | Next loop, punch, or song end |
| Sequences | Go to a sequence, or frame the next one | Tools, or play the framed one next | 8 sequences before or after | Song |
| Song | Go from step to step | Tools of the step | 8 steps before or after | Sequences |
| Notes | Go from note to note | Note, chord, bars, or all | Change the step | The bars before or after |
| Plugin and sound settings | Frame a setting | Next value | Pad or keygroup | Back, or the next effect or track |
| Samples and envelopes of a drum pad | Change the framed box | Its list or next value | Pad | Move between the boxes |
| Step Sequencer | Pick a pad | Data wheel push | Cursor keys | Pick the bar |
| Setup | Pick an option | Change it | Pick an option | Switch tabs |
| Quantize window | Change the framed field | See [Quantize window](#quantize-window) | | Move between the fields |
| Everywhere else | Data wheel | Data wheel push | Cursor keys | Cursor keys |

A page with a white frame keeps the encoder whatever the MPC shows. On the MPC's Browser and Sounds screens, and in a window or the copy of a plugin's screen, the encoder is the MPC's.

## Touch strip

- **On a drum track** it repeats the pads you hold, from 1/8 on the left to 1/64 on the right. A triplet setting in Timing Correct makes the repeats triplets.
- **On other tracks** it is a fader for the knob you touched last. It starts from the knob's value, so nothing jumps. After you change the track or the page, touch a knob again.
- **With Shift** it moves the playhead through the sequence, or through the loop while Loop is on.

Its lights show what it does. With no finger on it, they show the position while the sequence plays.

## Key lights

The keys show the notes that the current track plays, from the arrangement or from a clip:

- **On a drum track** each key has the color of its pad. The colors are dim, and a key lights up brightly when its pad plays, when you hit the pad, or when you press the key.
- **On other tracks** the notes light up green. The scale of your project is yellow, with the root in red.

To change the scale, press **Scale**. Pad Perform opens on both screens: tilt the encoder to pick the root or the scale, and turn it to change it. The keys follow at once.

**Key Mode** switches the key lights on and off.

The keyboard reads the notes of a track about a second after you select it, and again after you change them. The MPC shows a Progress window for a moment while it does. Notes you record light up after you stop recording.

For a calmer look, press **Setup** and set **Lights > Keys show** to **Blue**. All keys are dim blue, the notes you play are violet, and the notes the track plays are green. On a drum track, the keys that have a pad keep its color.

## Status line

Each page tells what your last button did for two seconds. It also shows:

- the name of the MPC's screen, except Main and the screens that the S61's own page opens
- **REC** or **OVERDUB**
- **WRITE** while automation is on Write
- **TC OFF** while Timing Correct is off

Bars and beats follow the time signature while the Q-Links are in **Project** mode. In the other modes the last time signature stays, starting from 4/4. Ticks follow **Display Resolution** in the MPC's Preferences.

## Options

Press **Setup**. The top right shows the version. F1–F7 pick a tab, and the encoder picks and changes an option. The Track tab changes the current track. For the other tabs, the first choice of each list below is the one the S61 starts with, unless the line names another.

| Tab | Option | Choices |
| --- | --- | --- |
| Track | Monitor | Off, In, Auto, Merge, for the current track |
| | Record arm | Off, On |
| | Automation | Read, Write, Off |
| | Record to | Arrangement, Clip |
| Buttons | Rec | Record, Overdub. **Shift** + **Rec** does the other one |
| | Scene | Arrange, or another screen from the list |
| | Pattern | Grid View, or another screen |
| | Instance | Sequences, or another screen |
| | MIDI | Sampler, or another screen |
| Buttons with Shift | Shift + F1–F8 | Record arm, Monitor, Mute, Solo |
| | Shift + Scene | The partner of Scene (Clip Launch), or another screen |
| | Shift + Pattern | The partner of Pattern (Step Sequencer), or another screen |
| | Shift + Instance | Song, or another screen |
| | Shift + MIDI | Sample Edit, or another screen |
| Knobs | Speed | Slow, Normal, Fast. Starts on Normal |
| | First page | Track, Effects, Q-Links 1-8, Q-Links 9-16 |
| Touch strip | Drum tracks | Roll, Fader, Off |
| | Other tracks | Roll, Fader, Off. Starts on Fader |
| Lights | Keys show | Scale, Notes only, Off, Blue |
| | Key brightness | Low, Medium, High |
| | Button brightness | Low, Medium |
| Screens | Idle screen after | 1 min, 3 min, 10 min, Never. Starts on 3 min |
| | In the Track Mixer | Mixer page, Knob page |
| | The MPC, for clips | Track Mixer, Clip Launch |
| | Projects at start | On, Off |

**Screens for Scene, Pattern, and Instance:** Arrange, Grid View, Sequences, MIDI Learn, Clip Launch, Step Sequencer, List Edit, Track View, Track Mute, Pad Mixer, Sample Edit, and Sounds.

**Screens for the same buttons with Shift:** Arrange, Grid View, Song, List Edit, Sampler, Looper, Track View, Track Mute, Pad Mute, Sample Edit, Next Sequence, and XYFX.

**Screens for MIDI:** Sampler, Sample Edit, Arrange, Grid View, Sequences, MIDI Learn, Clip Launch, Step Sequencer, List Edit, Track Mute, Pad Mixer, and Sounds.

**Screens for Shift + MIDI:** Sample Edit, Sampler, Arrange, Grid View, Song, List Edit, Looper, Track View, Track Mute, Pad Mute, Next Sequence, and XYFX.

The idle screen shows a large tempo and position. The S61 keeps your options in `options.txt`, next to the scripts.
