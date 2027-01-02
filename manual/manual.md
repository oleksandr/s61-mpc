<!-- The text of the S61 MK2 for MPC user manual. tools/make_manual.py turns it into HTML and PDF.
     Syntax: "# id | Title | Summary" starts a chapter. [[Rec]] draws a button. {p:id} prints the page of a chapter
     or heading. @screen, @fig, @cols, @break and "> TIP |" are described at the top of the script. -->

# meet | Meet the keyboard | Two screens, eight knobs, and every button of the S61 and S49, at work on a standalone MPC.

The keys, wheels, and pedals already play MPC tracks over USB. This project adds the rest of the keyboard: both color screens, the eight knobs, every button, the 4-D encoder, the touch strip, and the key lights.

The Komplete Kontrol S61 MK2 and S49 MK2 have the same controls, screens, and pages. The S49 has 49 keys.

@fig keyboard | The S61 MK2 from above. The numbers match the list below.

@cols
1. **Shift, Scale, Arp, Undo, Quantize, Auto.** Edit and play helpers.
2. **Loop, Metro, Tempo, Play, Rec, Stop.** The transport.
3. **M and S.** Mute and solo.
4. **Preset and Page.** Step through presets and knob pages.
5. **Scene, Pattern, Track, Key Mode, Clear.** Arrangement, notes, tracks.
6. **F1–F8.** Eight buttons that follow the top line of the screens.
7. **The two screens.** One page across both.
8. **Knobs 1–8.** Each one moves the value above it.
9. **Browser, Plug-in, Mixer, Instance, MIDI, Setup.** Sounds, settings, mixer, sequences, options.
10. **4-D encoder.** Turn it, push it, and tilt it four ways.
11. **Fixed Vel and Octave.** Full Level, and the keyboard's octave.
12. **Pitch and mod wheels.** They play the MPC directly.
13. **Touch strip.** Drum rolls, a fader, or the song position.
14. **Keys and key lights.** The notes that play, the scale, and drum pads.
@endcols

## Read the screens {#screens}

Both screens form one page. The top line belongs to F1–F8, and the bottom line belongs to the knobs.

@screen track | The Track page, on the song this manual uses: Night Drive, eight tracks at 92 BPM.
@c 1 208 19 | **Tracks.** Eight tracks in their colors. The F button above a name selects that track. A dot marks record arm, and **M** marks mute.
@c 2 165 68 | **Current track.** Its number, name, type, and sound. The white frame shows where the encoder works.
@c 3 860 52 | **Knob pages.** [[Page]] steps through these four. The current one is white with a red line under it.
@c 4 640 86 | **Position and tempo.** A green triangle shows while the MPC plays. Ticks follow **Display Resolution** in the MPC's Preferences.
@c 5 120 240 | **Knob columns.** Each column shows the name and the value of the knob below it.
@c 6 216 185 | **Meter.** The level of the track.

## What you can do from the keyboard {#what}

{cols: 26 60 14}
| To | Use | Page |
| --- | --- | --- |
| Pick and shape tracks | The Track page, track list, and Add Track | {p:tracks} |
| Choose sounds | Lists of instruments, presets, keygroups, and kits | {p:sounds} |
| Build drum kits | Samples, envelopes, Drum FX, and the mod matrix for each pad | {p:drums} |
| Launch and record clips | Six rows of clips on F1–F8 | {p:clips} |
| Chain sequences into a song | Sequence cards and song steps | {p:sequences} |
| Arrange on a timeline | Loop, punch points, song length, and tempo on the knobs | {p:arrange} |
| Edit notes | A piano roll with automation | {p:notes} |
| Mix | Eight channel strips with live meters, sends, and returns | {p:mixer} |
| Add effects | Four slots for each track, with presets and racks | {p:effects} |

# install | Install | Copy one folder to the MPC, switch on two preferences, and plug in the keyboard.

## What you need

- An Akai MPC with MPC OS 3.11, in standalone mode.
- A Komplete Kontrol S61 MK2 or S49 MK2 and a USB cable to the MPC.
- A USB drive, an SD card, or a computer on the same network, to copy a folder to the MPC.

## Install the scripts {#steps}

@fig folder | The folder on a Gen 1 MPC after step 3. On Gen 2, the last two names end in 64.

1. Download the zip for your MPC: `github.com/anthonytheinventor/s61-mpc/releases`. Its name ends in **armv7** for Gen 1 (One, One+, Live, Live II, X, Key 37, Key 61) and in **aarch64** for Gen 2 (Live III, One G2, Key 37 G2).
2. Unpack it. The folder **Komplete-Kontrol-S61-MK2** holds the eight files, for either keyboard.
3. Copy the folder to a USB drive or SD card and plug it into the MPC. In the MPC's Browser, copy it to `MPC Documents/Devices` on the **User** drive. Create `Devices` if the MPC has none.
4. On the MPC, open **Preferences > Enhancements**. Turn on **Enable Enhancements**, then **Unverified Controller Scripts**.
5. Connect the keyboard to the MPC by USB. The MPC shows **Komplete Kontrol connected**, and the screens light up.

> TIP | If both switches are on already, turn **Unverified Controller Scripts** off and on again. The MPC then finds the new folder.

{cols: 22 78}
| To | Do this |
| --- | --- |
| Update | Save your project. In the folder on the MPC, delete every file except `options.txt` and `samples.txt`. Copy the new files in, then switch the MPC off and on. |
| Check the version | Press [[Setup]]. The top right shows it. |
| Uninstall | Delete the folder, then switch the MPC off and on. |

> NOTE | The helper takes over the controls in the keyboard's memory and returns them when it stops. It leaves the keyboard's settings and firmware alone.

# first | A first song in ten minutes | From power-on to a mixed loop: a project, a track, a sound, a clip, and levels.

1. **Open a project.** Switch on the MPC. The keyboard lists **Empty project** and your newest projects. Turn the encoder and push it.
2. **Select a track.** Press one of [[F1]]–[[F8]]. The white button after the last track adds a new one.
3. **Pick a sound.** Press [[Browser]]. Turn the encoder through the list and push to load.
4. **Play.** The keys play the current track. On a drum track, the key lights show the colors of the pads.
5. **Open the clip page.** Press [[Shift]] + [[Scene]].
6. **Record a clip.** With the MPC's Clip Workflow on, press an F button on a slot with a **+**. Press [[Rec]], then [[Play]].
7. **Stack more clips.** Select the next track, pick its sound, and record into the same row.
8. **Launch.** Turn the encoder to a row and push it. All clips of the row start together.
9. **Mix.** Press [[Mixer]]. The knobs set the volume of the eight tracks. Tilt the encoder down for pan and sends.
10. **Save.** Press [[Shift]] + [[Browser]].

@screen clips | Step 8: the clip page with the Verse row playing.

> TIP | On any page, rest a finger on the encoder. The right screen tells what turn, push, and tilt do there.

From here the chapters follow the same road in detail: tracks, sounds, drum pads, clips, sequences, the arrangement, notes, the mixer, and effects.

@break

# ideas | Five ideas that hold on every page | The encoder's two colors, the finger hint, the Shift legend, the Page buttons, and Setup.

## 1. White lights or red lights {#encoder}

The 4-D encoder has two jobs, and its four lights tell which one it has.

@fig encoder | The two states of the encoder.

A page with a white frame keeps the encoder whatever the MPC shows. Hold [[Shift]] to work the MPC from any page. On the MPC's Browser and Sounds screens, in a window, and in the copy of a plugin's screen, the encoder is the MPC's.

## 2. A finger on the encoder {#finger}

Rest a finger on the encoder. A bar on the right screen names what turn, push, and tilt do on this page. **S61** or **S49** in the bar means the encoder works the keyboard's page, and **MPC** means it works the MPC.

@screen finger | A finger rests on the encoder on the Track page. The bar at the bottom right names its jobs.

## 3. The Shift legend {#legend}

Hold only [[Shift]] for half a second. The screens list what each button does with Shift. Gray words name the job without Shift.

@screen legend | The Shift legend. The top line shows what Shift + F1–F8 do: here, record arm.

## 4. The Page buttons {#pages}

[[Page]] left and right step through four knob pages. The right screen names all four.

{cols: 20 40 40}
| Page | Knobs 1–4 | Knobs 5–8 |
| --- | --- | --- |
| **Track** | Preset, Volume, Pan, Monitor | Send 1–4 |
| **Effects** | Effects 1 and 2: preset, on or off | Effects 3 and 4: preset, on or off |
| **Q-Links 1-8** | Q-Links 1–4 | Q-Links 5–8 |
| **Q-Links 9-16** | Q-Links 9–12 | Q-Links 13–16 |

- The knobs turn endlessly. Hold [[Shift]] and turn for small steps.
- [[Shift]] + [[Page]] shows the 8 tracks before or after.
- While automation is on Write and the MPC plays, the knobs of the Track and Mixer pages write automation.

## 5. Setup {#setupidea}

[[Setup]] opens the options of the keyboard: what buttons and the touch strip do, the speed of the knobs, the lights, and the screens. [[F1]]–[[F7]] pick a tab, the encoder picks an option, and a push changes it. {p:setup} lists every option.

## The status line {#status}

Each page tells what your last button did for two seconds. Small badges show the state of the MPC:

{cols: 24 76}
| Badge | Meaning |
| --- | --- |
| **REC**, **OVERDUB** | The MPC records or overdubs |
| **WRITE** | Automation is on Write |
| **TC OFF** | Timing Correct is off |
| A screen name | The MPC shows a screen other than Main |

## F1–F8 at a glance {#fkeys}

{cols: 28 40 32}
| Where | F1–F8 | With Shift |
| --- | --- | --- |
| Most pages | Select a track. The white button after the last track adds one | Record arm |
| Clips | Launch a clip, or pick an empty slot | End the clip and play the arrangement |
| Sequences | Go to a sequence, or play it next | Record arm |
| Song | Add a sequence | Record arm |
| Arrange | Select a track | Bring a track back from its clip |
| Lists, settings, tools, Setup | Pick a tab or a page, as the top line shows | The same |
| A window on the MPC | Press the window's buttons | The same |

Hold [[M]] or [[S]] and press an F button to mute or solo that track. This works on every page where F1–F8 select tracks.

# tracks | Tracks | Select, add, name, and reshape tracks from the Track page.

## The Track page {#trackpage}

Press [[Track]]. The MPC shows Main, and the keyboard shows the current track with a live meter. Tilt the encoder left or right to move the white frame between the fields at the top.

@screen track-drums | The Track page on a drum track. The column of knob 1 names the two buttons that lead to the kit and its pads.

{cols: 26 37 37}
| Field | Turn | Push |
| --- | --- | --- |
| **Track** | Select a track | Open the list of tracks |
| **Type** | Open the list of types | Open the list of types |
| **Preset** (plugin track) | Pick a preset of your own VST instrument | Open the list of instruments |
| **Keygroup** (keygroup track) | | Open the list of keygroups |
| **Kit** (drum track) | | Open the list of kits |

On a plugin track, the small heading above the preset is the name of the instrument. It appears about a second after you first select the track.

Tilt up or down to show the 8 tracks before or after. On an audio track, knob 1 picks the input.

## Add a track {#add}

Press the white F button after the last track, or [[Shift]] + [[Key Mode]]. Then press [[F1]]–[[F6]] for **Audio**, **Drum**, **Plugin**, **Keygroup**, **MIDI**, or **CV**. A new plugin or keygroup track opens its list of sounds by itself.

## The list of tracks {#tracklist}

Push the encoder on the **Track** field. Hold [[Track]] for the MPC's own list, which adds submixes, returns, and outputs.

@screen tracks | The list of tracks. The right screen describes the framed track.
@c 1 340 85 | **Type** of the track.
@c 2 415 85 | **M**, **S**, and a red dot: mute, solo, and record arm.
@c 3 400 141 | **NOW** marks the current track. **CLIP** marks a track that plays a clip.
@c 4 935 255 | The hint line names what the encoder does in this list.

Turn to a track and push to select it. More lines end the list: **Settings**, **Duplicate**, **Name**, and **Remove**.

## Name a track {#name}

Tilt right on a track in the list. Names that suit its type come first: push to use one. A name already in use gets a number.

@screen names | Names for a plugin track.

**Another name...** opens a page of letters:

{cols: 30 70}
| Control | Action |
| --- | --- |
| Turn, then push | Go to a letter and add it |
| Tilt left | Delete the last letter |
| Tilt right | Add a space |
| Tilt up or down | Capitals, small letters, and numbers |
| [[F8]] | **DONE** |

@screen letters | Spelling a name letter by letter.

[[Undo]] brings the old name back. Stop recording before you name a track. The same letters name clips, sequences, songs, returns, submixes, and outputs.

## Change the type {#type}

Turn the encoder on the **Type** field. The right screen shows what stays and what goes. Push to change the track, or tilt left to cancel.

@screen types | Track 8 changes from a drum track to a keygroup track.

- Notes, name, color, mute, and solo stay.
- Volume, pan, sends, and effects stay between drum, keygroup, plugin, and audio tracks.
- An audio track holds no notes, so a change to **Audio** removes them.
- A track that becomes a plugin or keygroup track starts empty. The frame moves to the field where you pick its sound.

[[Undo]] right after the change brings everything back.

> NOTE | If the track has clips, save your project before you change its type or load another sound. The MPC can crash on that Undo, so the keyboard warns you and waits for a second press.

## Settings of a track {#tracksettings}

Select the track, then push on its **Settings** line below the list of tracks.

{cols: 35 65}
| Line | Action |
| --- | --- |
| Transpose | Play the track up to two octaves higher or lower. The notes stay as they are. For plugin, keygroup, MIDI, and CV tracks |
| Velocity | Play all its notes softer or louder, from 10% to 200%. For all tracks except audio |
| Length | Give the track a length of its own, from 1 to 32 bars. It repeats inside the sequence |
| Color | Pick one of nine colors |
| MIDI ports, position | Open the MPC's Track Settings window |

[[Undo]] takes back a new length. Change the other settings back in the same list.

## Duplicate a track {#duplicate}

**Duplicate** copies the current track with its notes, automation, and clips, or without them. The copy has the same sound, mixer settings, and effects, and becomes the current track.

[[Undo]] takes it away.

## Remove a track {#remove}

**Remove** is the last line of the track list. It asks first and starts on **Keep it**: turn to **Remove** and push. [[Undo]] brings the track back.

The last track stays, and so does a track with clips. Remove a track with clips on the MPC.

# sounds | Sounds and plugins | Lists of instruments, presets, keygroups, and kits, and every setting of a plugin on the knobs.

## Pick a sound {#browser}

Press [[Browser]] on any page. The keyboard opens the list for the current track: instruments on a plugin track, keygroups on a keygroup track, kits on a drum track. Press [[Browser]] again for the MPC's own Browser.

@screen instruments | Instruments for the Keys track. The right screen lists the presets of the framed instrument.

{cols: 22 39 39}
| Control | Plugin track | Keygroup or drum track |
| --- | --- | --- |
| [[F1]] | The MPC's synths | Expansions |
| [[F2]] | DrumSynths | The files in `MPC Documents` |
| [[F3]] | Your own VST instruments | All drives, folder by folder |
| Turn | Move through the list | Move through the list |
| Tilt up or down | Move faster | Move faster |
| Push | Load the framed instrument | Open the folder, or load the keygroup or kit |
| Tilt right | Pick a preset before you load | Open the folder |
| Tilt left | Go back, or close the list | Go back, or close the list |

Your notes, volume, pan, sends, and effects stay. A keygroup or kit gives the track its name. A keygroup brings its own effects to a track that has none.

@screen keygroups | Keygroups for the Pad track, inside an expansion.

> TIP | [[Undo]] right after you load brings the old sound back.

## Presets {#presets}

[[Preset]] up and down step through the presets of a plugin. With [[Shift]] they move in steps of 10.

One of your own VST instruments starts with its first preset, and knob 1 of the Track page picks another. For the MPC's own synths, pick the preset in the list of instruments.

## Plugin settings {#plugin}

Press [[Plug-in]]. The first press opens the pages of the track's instrument, with their settings on the knobs.

@screen plugin | The Envelope page of a synth on the Bass track.
@c 1 480 16 | **Pages** of the plugin on F1–F7. [[F8]] closes the settings.
@c 2 120 232 | **Knobs 1–8** move the lower row. The frame marks the setting the encoder is on.
@c 3 135 121 | **Settings 9–16** wait in the upper row. [[Page]] right brings them to the knobs.

{cols: 30 70}
| Control | Action |
| --- | --- |
| [[F1]]–[[F7]] | Pick a page |
| [[Page]] | The next 8 settings, then the next page |
| Turn | Frame a setting |
| Push | The next value of a setting with words, such as a filter type |
| Tilt left | Go back |
| Tilt right | The next track that has a sound |

Each press of [[Plug-in]] goes one step further:

{cols: 16 42 42}
| Press | Plugin track | Drum or keygroup track |
| --- | --- | --- |
| 1 | The plugin's pages on the knobs | The sound's pages on the knobs |
| 2 | A copy of the plugin's own screen | Close |
| 3 | Close | |

On a track without an instrument, [[Plug-in]] opens its effects. A MIDI or CV track has nothing to set.

## The copy of a plugin's screen {#copy}

The left screen shows the whole plugin screen, and the right screen enlarges the control you work on. The encoder is the MPC's here: tilt to a control, turn to change it, and push for its switch or list.

{cols: 30 70}
| Control | Action |
| --- | --- |
| [[F1]]–[[F6]] | Open the plugin's tabs |
| [[F7]] | Close the copy |
| [[F8]] | Turn knobs 1 and 2 into a finger that reaches every control |

# drums | Drum pads and samples | Each pad has its own pages: samples, envelopes, Drum FX, insert effects, LFOs, and a mod matrix.

On a drum track, press [[Plug-in]]. Play a pad, or tilt the encoder up or down, to pick the pad you work on. The title shows the pad, what it plays, and which of its eight layers hold a sound.

## Samples {#samples}

A kit opens on its **SAMPLES** page: the waveform of a layer above the knobs for its start, end, loop, and zoom.

@screen sample | Pad A13 of the Drums kit plays a chord stab on layer 2.
@c 1 40 90 | **Waveform** with its start, loop, and end markers. Knobs 1–3 move them, and knob 4 zooms.
@c 2 620 88 | **Boxes for the encoder.** Tilt to a box, turn to change it, and push for its list or next value.
@c 3 600 216 | **Knob 5** picks the layer. **Knob 6** picks another sample of the project.
@c 4 250 52 | **Layers.** A bright number holds a sound.

{cols: 30 70}
| To | Do this |
| --- | --- |
| Pick a sample | Push on **SAMPLE**, or turn knob 6. Push to keep the new one, or tilt left for the old one with its start, end, and loop |
| Load from a drive | Push on **SAMPLE** and press [[F3]], **FROM DRIVE**. A push on a file puts it on the pad. Push again to keep it, or press [[F8]] for the old sound |
| Take a sample off the pad | Use the last line of the list. It asks first |
| Play an oscillator | Set **SOUND** to Oscillator, then pick its type from the list |
| Loop a sample | Set **PAD LOOP**. It needs Slice on Pad and Sample Play on Note On, and the page names what is missing |

@screen drive | A sample from a drive, on the pad for a try. Samples you only try leave the project again.

The pages for layers 5–8 appear once one of those layers holds a sound.

## Envelopes {#envelopes}

**ENVELOPES** draws the curve above the knobs that shape it. It has three pages: **AMP**, **FILTER**, and **PITCH**. Press [[F3]] again for the next one, or use [[Page]].

@screen envelope | The amp envelope of the kick on pad A01.

## Effects of a pad {#padfx}

**EFFECTS** has three pages: **SENDS**, **DRUM FX**, and **INSERTS**.

@screen drumfx | The eight Drum FX of a pad. Push on one to pick another from a list.

**INSERTS** holds the four insert effects of the pad. Turn to a slot and push for the list of effects, presets, and racks. The knobs change the preset and switch the effect on or off, and [[Plug-in]] opens its settings.

@screen inserts | Two insert effects on the crash, pad A11.

> NOTE | A new insert effect takes some seconds: the MPC opens its own Load window for it. [[Undo]] takes it back.

## Mod matrix {#matrix}

**MATRIX** lists its points on the left. Turn to a point, or to **+ Add a point**, and push. Then tilt left or right through its fields, and push to open a list of sources, targets, or shapers.

@screen matrix | One point: LFO 1 moves the attack of the amp envelope.

**Clear** empties the point. The MPC clears it in several steps, so [[Undo]] takes one press for each field.

## Keygroup tracks {#keygroups}

Keygroup tracks have pages of the same kinds, and tilt up or down picks the keygroup. **SAMPLES** also shows the keys of the keygroup and its root note.

Set the root note on the MPC. If the Keygroup field on the MPC is on **All**, tilt down to pick one keygroup before you change its sample.

Each keygroup has four insert effects of its own on the **INSERTS** page, and they work like those of a pad. Press **EFFECTS** ([[F5]]) again to open it. While an effect loads, the MPC goes to its Pad Mixer and comes back by itself.

# structure | How the MPC holds a song | Clips, sequences, the arrangement, and the song, and the button for each.

@fig structure | Four views of one project.

- **Clips** are loops in rows. They belong to the whole project, so every sequence plays the same clips.
- **A sequence** is one part of the song, such as a verse. It has a length, a tempo, and its own arrangement.
- **The arrangement** is the timeline of a sequence: what each track plays from bar to bar.
- **The song** is a list of steps. Each step plays a sequence a set number of times.

A track plays either its clip or its arrangement. The clip, Arrange, and track list pages show which one, and one press brings a track back to the arrangement.

# clips | Clips | Launch rows of loops with F1–F8, and record new ones on the spot.

[[Shift]] + [[Scene]] opens the clip page. The MPC shows its Track Mixer meanwhile, which gives the page live meters.

@screen clips | The clip page. The Verse row plays.
@c 1 208 19 | **Tracks.** Each column is a track.
@c 2 100 46 | **ARR row.** The top row stands for the arrangement of each track.
@c 3 340 94 | **The outlined row.** F1–F8 launch its clips. A triangle marks a clip that plays.
@c 4 810 94 | **+** marks an empty slot you can record into.
@c 5 282 192 | **Target line.** It tells where Rec records.
@c 6 480 238 | **Knobs.** They work as on the Mixer page.

{cols: 30 70}
| Control | Action |
| --- | --- |
| [[F1]]–[[F8]] | Launch the clip of that track in the outlined row |
| [[Shift]] + [[F1]]–[[F8]] | End the clip and play the track's arrangement |
| Turn | Pick a row |
| Push | Launch the whole row |
| [[Shift]] + push | Stop all clips |
| Tilt up or down | Choose what the knobs move: Volume, Pan, Monitor, or Send 1–4 |
| Tilt left or right | Select a track |

## Record a clip {#cliprec}

Recording into clips needs **Use Clip Workflow** in the MPC's Preferences. With it on, a **+** marks the empty slots of the outlined row.

1. Press the F button of an empty slot.
2. Press [[Rec]], then [[Play]].

@screen clip-rec | Rec waits on the Guitar track, row 2. The status line names the target.

If you press [[Rec]] first, the take starts at once. A press of [[Rec]] on any page tells where it records.

## Clip or arrangement {#target}

Turn the outline to the top row, **ARR**. An F button there records that track into the arrangement again.

For the current track, Setup has the same choice: **Track > Record to**. **Clip** takes the outlined row, or the first empty one.

## Clip tools {#cliptools}

Press [[Shift]] + [[Clear]] for the clip in the outlined row.

@screen clip-tools | Clip tools for the Verse clip of the Drums track.

{cols: 44 56}
| Line | Action |
| --- | --- |
| Duplicate clip | Copy it to the next empty slot of the track |
| Name, Length of the loop, Clip settings | Change the clip |
| Delete clip, Delete row | Ask first, and start on **Keep it** |
| Duplicate row | Copy all clips of the row to the next empty row |
| New row from what plays | Put the clips that play into a new row. The line shows while the MPC plays |
| Row into the arrangement | Write the row to the timeline |
| Color of the row | Give all clips of the row one color |
| Project | Open the project tools ({p:projects}) |

[[Undo]] takes back a copy, a new row, a delete, or a name. Clip names take letters, numbers, spaces, - and #.

> TIP | To see Clip Launch on the MPC while you work, set **Screens > The MPC, for clips** in Setup.

# sequences | Sequences and song | Build the parts of a song as sequences, then chain them into a song.

## Sequences {#seqpage}

[[Instance]] opens your sequences together with the MPC's Next Sequence screen. Press it again to go back.

@screen sequences | Five sequences. Verse plays, and Chorus comes next.
@c 1 100 50 | **A card** for each sequence: number, name, bars, and tempo.
@c 2 195 20 | A triangle and a green bar mark the sequence that plays.
@c 3 285 22 | **NEXT** marks the sequence that follows.
@c 4 690 55 | **+** marks an empty sequence.
@c 5 190 154 | The line under the cards tells what plays.

{cols: 30 35 35}
| Control | With the MPC stopped | While it plays |
| --- | --- | --- |
| [[F1]]–[[F8]] | Go to the sequence | Play it next. Press again to take it back |
| Turn | Go to the sequence before or after | Move the frame |
| Push | Open the sequence tools | Play the framed sequence next, or take it back |
| Tilt up or down | The 8 sequences before or after | The same |
| Tilt right | Open the song | The same |

The knobs work on the current sequence:

{cols: 10 40 10 40}
| Knob | Setting | Knob | Setting |
| --- | --- | --- | --- |
| 1 | Bars | 5 | When the next one starts |
| 2 | Loop start | 6 | Metronome |
| 3 | Loop end | 7 | Timing Correct |
| 4 | Tempo | 8 | Swing |

Knob 5 picks **At the end** of the sequence, **Next bar**, or **Sudden**.

## Record a new part {#newpart}

Press the F button of a **+**, then [[Rec]] and [[Play]]. The new sequence takes the bars and tempo of the last one, and the take goes into its arrangement. While you record, F1–F8 carry the recording on in another sequence.

> NOTE | Clips belong to all sequences. If the MPC has a clip selected, Rec records into that clip, and the line under the cards says so.

## Sequence tools {#seqtools}

Push the encoder on the current sequence, or press [[Shift]] + [[Clear]].

{cols: 38 62}
| Line | Action |
| --- | --- |
| Name | Pick a name from the list, or spell your own |
| Copy to a new sequence | Copy it to the first empty one and go there |
| Add to the song | Put it at the end of the song |
| Double the length, Half the length | Play the notes twice, or drop the second half |
| Insert or delete bars | Insert empty bars before the playhead, or delete the bars of the loop. Delete asks first |
| Copy bars | Open the MPC's Copy Bars window to copy bars to another place or another sequence |
| Transpose | Play the whole sequence up to two octaves higher or lower. The notes stay as they are |
| Transpose notes | Open the MPC's Transpose window to change the notes of one track |
| Tempo | Let the sequence play at its own tempo or at the global one |
| Time signature | Open the MPC's Time Signature window |
| Clear | Clear the notes, or everything. It asks first and starts on **Keep it** |

@screen seq-names | Names for a sequence. A name already in use gets a number.

@screen seq-tools | Sequence tools for Verse.

[[Undo]] takes back each tool. When the next sequence waits to start, use the tools after it starts.

## Song {#song}

[[Shift]] + [[Instance]] opens the song together with the MPC's Song screen. Each step plays a sequence as often as its number says.

@screen song | Night Drive as a song of seven steps. The frame is on step 5.
@c 1 100 19 | **Sequences.** Press an F button to add that sequence after the framed step.
@c 2 535 70 | **A step:** its number, its sequence, and how often it plays.
@c 3 615 45 | Steps and bars of the whole song.
@c 4 480 235 | **Knobs 1–4** work on the framed step. **Knobs 7 and 8** set the tempo and pick one of 32 songs.

{cols: 30 70}
| Control | Action |
| --- | --- |
| [[F1]]–[[F8]] | Add the sequence after the framed step |
| Turn, knob 1 | Go from step to step |
| Knob 2 | Pick another sequence for the step |
| Knob 3 | How often the step plays. **Hold**, below 1, repeats it until you go on |
| Knob 4 | Move the step |
| Push, [[Shift]] + [[Clear]] | Open the song tools |
| Tilt up or down | The 8 steps before or after |
| Tilt left | Back to the sequences |

[[Play]] starts at the framed step. [[Rec]] records into the arrangement of each sequence while it plays.

**Song tools** play from the step, copy it, or remove it. They also name, export, or clear the song, and turn it into one long sequence.

> NOTE | Another screen of the MPC ends the song. While a song plays, a button that opens one asks first and starts on **Let the song play**. The Mixer page opens without a question.

# arrange | The arrangement | A timeline for every track, with the loop, punch points, song length, and tempo on the knobs.

[[Scene]] opens the Arrange page. In Setup you can swap [[Scene]] and [[Shift]] + [[Scene]].

@screen arrange | Sixteen bars of Night Drive. The loop runs from bar 5 to bar 8.
@c 1 480 45 | **What each track plays:** the arrangement, or a clip.
@c 2 180 120 | **Lanes.** One colored line for each track.
@c 3 337 68 | **The loop**, in blue above the bars.
@c 4 272 148 | **The playhead**, in green.
@c 5 318 189 | What a turn and a push of the encoder do now.

{cols: 10 40 10 40}
| Knob | Setting | Knob | Setting |
| --- | --- | --- | --- |
| 1 | Position | 5 | Punch in |
| 2 | Loop start | 6 | Punch out |
| 3 | Loop end | 7 | Song length |
| 4 | Move the loop | 8 | Tempo |

{cols: 30 70}
| Encoder | Action |
| --- | --- |
| Turn | Move the playhead through the song |
| Tilt up or down | Set the step of a turn: 1 beat, 1 bar, 4 bars, or 8 bars |
| Tilt left or right | Jump to the ends of the song, the loop, and the punch points |
| Push | Start the loop here. Push again where it ends. [[Shift]] + [[Loop]] does the same |

Knob 1 moves the playhead by bars, and by beats with [[Shift]]. [[Shift]] + knob 8 sets the tempo in steps of 0.1.

## Record on the timeline {#arrrec}

With [[Loop]] on, recording stays in the loop. With Loop off, the song grows as you record. Set **Punch in** and **Punch out** to record between two points only.

A track that still plays a clip says so under its name. Push the encoder to bring all tracks back to the arrangement, or press [[Shift]] and the F button of one track.

## Arrange tools {#arrtools}

Press [[Shift]] + [[Clear]] on the Arrange page.

@screen arrange-tools | Arrange tools for the Verse sequence.

The tools insert or delete bars, double or halve the length, transpose, switch the tempo, set the time signature, copy the arrangement to a new sequence, and clear it, or open the [project tools](#ptools). The first seven work like the [sequence tools](#seqtools). The MPC shows its Next Sequence screen meanwhile and comes back at the end.

@break

# notes | Notes and automation | A piano roll on the screens: move, stretch, copy, and delete notes with the knobs.

[[Pattern]] opens the notes of the selected clip, or of the arrangement, together with the MPC's Grid View. Press it again to close both.

@screen notes | Two bars of the Keys track. The white note is the one the knobs change.
@c 1 240 16 | **F1–F4** choose what you change: a note, a chord, the bars shown, or all.
@c 2 720 16 | **F5–F8:** add, delete, copy bars, and automation.
@c 3 372 84 | **The marked note.** Its pitch, place, and velocity stand in the title line.
@c 4 240 225 | **Knobs 1–4:** pitch, place, length, and velocity.

{cols: 30 70}
| Control | Action |
| --- | --- |
| Turn | Go from note to note |
| Push, or [[F1]]–[[F4]] | Pick what you change: a note, a chord, the bars shown, or all |
| Tilt left or right | Show the bars before or after |
| Tilt up or down | Change the step |
| Knobs 1–4 | Pitch, place, length, and velocity |
| Knob 5, knob 8 | Step, and how many bars the page shows |
| Knob 6 | Playhead, beat by beat. With [[Shift]], step by step |
| [[F5]] ADD | Put a note at the marked place when you play a key |
| [[F6]] DELETE | Delete the note or chord. For bars or all, it asks first |
| [[F7]] COPY BARS | Repeat the bars shown |
| [[F8]] AUTOMATION | Show the points of one parameter |

[[Undo]] takes back a whole change. Notes keep their modifiers and ratchets when you move, change, or copy them. The page changes nothing while you record.

## Automation {#automation}

[[F8]] swaps the notes for the points of one parameter. Knob 1 picks the parameter, knob 2 moves a point, and knob 4 sets its value. [[F8]] again brings the notes back.

@screen automation | Volume automation on the Keys track, with four points.

> NOTE | Edit muted notes and notes with a Sample Slice modifier on the MPC.

## The Step Sequencer {#steps-seq}

[[Shift]] + [[Pattern]] opens the MPC's Step Sequencer. F1–F8 switch steps 1–8 or 9–16 on and off, and [[Page]] moves between the two halves.

The knobs set the velocities of eight steps. Turn the encoder to pick a pad, and tilt left or right to pick the bar.

# mixer | Mixer | Eight channel strips with live meters. The encoder chooses what the knobs move.

@fig signal | The path of a track through the mixer, and the page for each stage.

[[Mixer]] opens the MPC's Track Mixer and the Mixer page together. Press it again to go back. The page shows the group of eight tracks that holds the current track.

@screen mixer | The Mixer page with the knobs on Volume.
@c 1 75 45 | **Knob rows.** The white name is the row the knobs move.
@c 2 120 65 | **M**, **S**, and record arm of each track.
@c 3 340 96 | **Pan** of each track.
@c 4 340 185 | **Fader and meter.** The white frame marks the current track.
@c 5 850 42 | Two shortcuts from this page.

{cols: 30 70}
| Control | Action |
| --- | --- |
| Knobs 1–8 | Move the chosen row for the eight tracks |
| Tilt up or down | Choose the row: Volume, Pan, Monitor, or Send 1–4 |
| Push | Bring the knobs back to Volume |
| Turn | Select a track |
| Tilt left or right | The 8 tracks before or after |
| [[F1]]–[[F8]] | Select a track. Hold [[M]] or [[S]] to mute or solo it |
| [[Plug-in]] | Open the effects of the selected track |

## Sends {#sends}

On a Send row, each strip shows all four sends, and the knobs move the framed one.

@screen mixer-sends | The knobs on Send 1.

**Monitor** steps through Off, In, Auto, and Merge. For audio tracks, set it on the Track page.

## Returns, outputs, and submixes {#returns}

Two more groups follow the last tracks: Returns 1–4 with the first four outputs, and the submixes. Go there with the encoder or with [[Shift]] + [[Page]]. F1–F8 select them, and mute and record arm work as on tracks.

@screen returns | The four returns and the first four outputs.

[[Shift]] + [[Mixer]] jumps to Out 1/2 and back to your track.

> TIP | The tracks have live meters while the MPC shows the Volume tab of its Track Mixer.

# effects | Effects | Four slots for each track, return, submix, and output.

Press [[Page]] until **EFFECTS** is white, or press [[Plug-in]] on the Mixer page.

@screen effects | The effects of the Keys track. Slot 3 is off.
@c 1 405 124 | **A slot:** its number and effect.
@c 2 105 240 | **First knob of a pair:** the preset. It loads when you stop turning.
@c 3 222 240 | **Second knob:** the effect on or off.
@c 4 865 124 | An empty slot. Push the encoder on it to add an effect.

Turn the encoder to pick a slot, and push it to open the list of effects. Tilt left or right to select another track.

## The list of effects {#fxlist}

@screen fxlist | Delays and reverbs for slot 4 of the Keys track, with the presets of the framed one.

{cols: 30 70}
| Control | Action |
| --- | --- |
| [[F1]]–[[F6]] | The MPC's types of effects |
| [[F7]] | Your own VST effects, and MPC effects that fit no type |
| [[F8]] | Racks: ready-made sets of four effects |
| Turn | Move through the list. Tilt up or down to move faster |
| Push | Load the framed effect or rack, or open a folder of racks |
| Tilt right | Pick a preset before you load the effect |
| Tilt left | Go back, or close the list |

**None**, at the top of each type, empties the slot.

@screen racks | A rack fills all four slots.

[[Undo]] brings the old effects back. If slot 1 was empty, the MPC's Undo loses or moves the others: load them again from the list.

> NOTE | The MPC loads all four effects of the track again for each change. Make big changes while the track is quiet. It shows a Progress window for a moment when the page reads or loads effects.

## Effect settings {#fxsettings}

Frame a slot and press [[Plug-in]]. The settings work like those of a plugin ({p:plugin}). Tilt left goes back, and tilt right goes to the next effect.

# qlinks | Q-Links | All 16 Q-Links of the MPC on two knob pages.

Press [[Page]] until **Q-LINKS 1-8** or **Q-LINKS 9-16** is white. The knobs move the Q-Links of that half, and the upper row shows the other half.

@screen qlinks | Q-Links 1–8 on the Drums track.
@c 1 125 250 | **The lower row** belongs to the knobs.
@c 2 125 175 | **The upper row** shows the other eight Q-Links.
@c 3 450 121 | The shortcut to the Q-Link mode.

On these pages the encoder selects tracks. Push it to open the list of tracks.

## Q-Link mode {#qmode}

Some controls on the keyboard need the MPC's Q-Links in **Screen** mode:

- the loop and length of the arrangement and of sequences
- the input and Monitor of an audio track
- the settings of plugins, effects, drum tracks, and keygroup tracks

The keyboard switches the mode when you use one of them. The MPC's Q-Links window opens for a moment, and the Q-Links stay in Screen mode afterward. On the Arrange and Sequences pages, the first turn of a knob switches the mode, and the next turn changes the value.

To pick another mode, press [[Shift]] + [[Plug-in]]. [[F2]] is **Screen**, [[F3]] **Track**, [[F4]] **Project**, and [[F5]] **Pad Scene**.

> NOTE | Bars and beats follow the time signature while the Q-Links are in Project mode. In the other modes the last time signature stays, starting from 4/4.

# play | Touch strip and key lights | Rolls, a fader, the song position, and keys that play along.

## Touch strip {#strip}

@fig strip | The three jobs of the touch strip.

- **On a drum track** it repeats the pads you hold. A triplet setting in Timing Correct makes the repeats triplets.
- **On other tracks** it is a fader for the knob you touched last. It starts from the knob's value. After you change the track or the page, touch a knob again.
- **With [[Shift]]** it moves the playhead through the sequence, or through the loop while Loop is on.

The lights of the strip show what it does. With no finger on it, they show the position while the sequence plays.

## Key lights {#keys}

@fig keylights | The key lights on a plugin track, in a C minor scale.

The keys show the notes that the current track plays, from the arrangement or from a clip.

- **On a drum track** each key has the color of its pad. The colors are dim, and a key lights up brightly when its pad plays, when you hit the pad, or when you press the key.
- **On other tracks** the notes light up green. The scale of your project is yellow, with the root in red.

To change the scale, press [[Scale]]. Pad Perform opens on both screens: tilt the encoder to pick the root or the scale, and turn it to change it. The keys follow at once.

[[Key Mode]] switches the key lights on and off.

The keyboard reads the notes of a track about a second after you select it, and again after you change them. The MPC shows a Progress window for a moment. Notes you record light up after you stop recording.

For a calmer look, set **Lights > Keys show** to **Blue** in Setup. All keys are dim blue, the notes you play are violet, and the notes the track plays are green. On a drum track, the keys that have a pad keep its color.

## Velocity {#velocity}

[[Fixed Vel]] presses the MPC's Full Level, and all keys play at 127. [[Shift]] + [[Fixed Vel]] is Half Level, and all keys play at 64.

# projects | Projects and the MPC's own pages | Open and save projects, and work the MPC's Browser, Sampler, and windows from the keyboard.

## Open a project at power-on {#open}

When the MPC asks for a project, the keyboard lists **Empty project**, **Demos**, **Templates**, and your newest projects. Turn the encoder and push it to open one.

For a demo or template, the right screen names its expansion. Demos from an expansion for a larger MPC can need more memory than yours has.

**Look on the drives** at the end goes through all folders. A tap on the MPC works at any time, too.

@screen projects | The list of projects after power-on.

## Project tools {#ptools}

Press [[Shift]] + [[Clear]] outside the clip, Arrange, sequence, and song pages. On those pages, pick **Project** in their tools.

{cols: 32 68}
| Line | Action |
| --- | --- |
| Save new version | Save a copy with the next number. It never replaces a file |
| Open a project | List the demos, the templates, and the newest projects on all drives |
| New project | Start with one drum track and no sounds. It asks first, because this discards unsaved work |
| Export mix | Open the MPC's export window |
| Notes and automation | Open the notes |

@screen version | Save new version: Night Drive 3 becomes Night Drive 4.

[[Shift]] + [[Browser]] saves the project.

- When you open a project, the MPC asks first if you have unsaved work.
- The keyboard refuses a damaged file.
- If the samples of a project may not fit in the MPC's memory, the keyboard shows how much they need and how much is free. Choose **Go back** or **Open it anyway**.
- For a project from MPC 2, the MPC may ask what to import. The keyboard shows that question: turn the encoder to change it, and press [[F4]], **DO IT**.

## The MPC's own pages {#mpcpages}

The MPC's Browser, Sampler, Sample Edit, List Edit, and Looper appear on the keyboard's screens while they are open on the MPC. You see the parts you work with, large enough to read. The encoder is the MPC's data wheel, push, and cursor here.

{cols: 30 70}
| Control | Action |
| --- | --- |
| [[F1]]–[[F6]] | The six buttons of the MPC's page, with their captions above them. Hold one to hold it on the MPC, such as Play in the Browser |
| [[F7]] | **CLOSE**, or **BACK** from a list, number pad, or keyboard |
| [[F8]] | **TOUCH**: knobs 1 and 2, or a tilt, move a finger over the MPC's screen, and a push touches |
| Knobs | Q-Links 1–8 of the page, and 9–16 after [[Page]] right |
| [[Page]] beyond either end | The keyboard's own pages. Press the button of the MPC's page to return |

In the Sampler, [[F6]] is **REC**: press once to arm and again to start. While it records, [[F5]] stops and [[F6]] adds a slice. After a take, **DISCARD** asks first.

## Windows {#windows}

When the MPC opens a window, the keyboard shows a copy of it under the window's buttons on F1–F8. The encoder works it as on the MPC. If a window is wide, the right screen enlarges the field with the cursor.

## The Quantize window {#quantize}

[[Quantize]] opens the MPC's Timing Correct window, and the keyboard draws its own page for it. Tilt left or right to move the frame.

@screen quantize | Timing Correct at 1/16 with 58% swing.

{cols: 24 38 38}
| Field | Turn | Push |
| --- | --- | --- |
| Division | 4/4 to 1/64 | Do It |
| Triplet | On or off | On or off |
| On or off | Timing Correct on or off | Timing Correct on or off |
| Swing | 50 to 75% | Do It |
| Strength | 0 to 100 | Do It |

**Do It** quantizes the notes, and [[Undo]] takes it back. Hold [[Quantize]] and turn the encoder to set the swing.

## Tempo and Undo {#tempo}

- **Tempo.** Tap [[Tempo]] to tap the tempo. Hold it and turn the encoder to set the tempo in steps of 1. Push the encoder for steps of 0.1.
- **Undo.** Hold [[Undo]] and turn the encoder to go back and forth in the MPC's Undo History.

## The idle screen {#idle}

After three minutes without a touch, the screens show a large tempo and position. Any control brings the page back. A button or a knob on the keyboard also wakes a dimmed MPC screen.

@screen idle | The idle screen while Night Drive plays.

# setup | Setup: every option | Seven tabs. The first choice in each row is the one the keyboard starts with, unless the row names another.

Press [[Setup]]. [[F1]]–[[F7]] pick a tab, and so does a tilt left or right. Turn the encoder to an option and push to change it.

The top line shortens two names: **SHIFT** and **STRIP**. The keyboard keeps your options in `options.txt`, next to the scripts.

@screen setup-track | The Track tab works on the current track.

{cols: 27 23 50}
| Tab | Option | Choices |
| --- | --- | --- |
| [[F1]] **Track** | Monitor | Off, In, Auto, Merge |
| | Record arm | Off, On |
| | Automation | Read, Write, Off |
| | Record to | Arrangement, Clip |
| [[F2]] **Buttons** | Rec | Record, Overdub. [[Shift]] + [[Rec]] does the other one |
| | Scene | Arrange, or another screen |
| | Pattern | Grid View, or another screen |
| | Instance | Sequences, or another screen |
| | MIDI | Sampler, or another screen |
| [[F3]] **Buttons with Shift** | Shift + F1-F8 | Record arm, Monitor, Mute, Solo |
| | Shift + Scene | **Arrange/Clips** (Clip Launch), or another screen |
| | Shift + Pattern | **Grid/Steps** (Step Sequencer), or another screen |
| | Shift + Instance | Song, or another screen |
| | Shift + MIDI | Sample Edit, or another screen |
| [[F4]] **Knobs** | Speed | Slow, Normal, Fast. Starts on Normal |
| | First page | Track, Effects, Q-Links 1-8, Q-Links 9-16 |
| [[F5]] **Touch strip** | Drum tracks | Roll, Fader, Off |
| | Other tracks | Roll, Fader, Off. Starts on Fader |
| [[F6]] **Lights** | Keys show | Scale, Notes only, Off, Blue |
| | Key brightness | Low, Medium, High |
| | Button brightness | Low, Medium |
| [[F7]] **Screens** | Idle screen after | 1 min, 3 min, 10 min, Never. Starts on 3 min |
| | In the Track Mixer | Mixer page, Knob page |
| | The MPC, for clips | Track Mixer, Clip Launch |
| | Projects at start | On, Off |

The Track tab shows the settings of the current track as the MPC has them.

## Screens for the mode buttons {#modes}

[[Scene]], [[Pattern]], [[Instance]], and [[MIDI]] each open a screen, and a second one with [[Shift]]. Press the button again to return to the screen before.

{cols: 30 70}
| For | Screens to choose from |
| --- | --- |
| The button alone | Sampler ([[MIDI]] only), Arrange, Grid View, Sequences, MIDI Learn, Clip Launch, Step Sequencer, List Edit, Track View, Track Mute, Pad Mixer, Sample Edit, Sounds |
| The button with Shift | Arrange, Grid View, Song, List Edit, Sampler, Looper, Track View, Track Mute, Pad Mute, Sample Edit, Next Sequence, XYFX |

@screen setup-buttons | The Buttons tab.

# reference | Quick reference | Every button, alone and with Shift, and the encoder on every page.

@fig pagemap | Where the buttons lead.

The button lights follow the MPC. Rec blinks while the MPC overdubs, and Tempo blinks on the beat. **Octave -** and **Octave +** change the keyboard itself.

@break

## Buttons {#buttons}

{cols: 17 45 38}
| Button | Alone | With Shift |
| --- | --- | --- |
| [[Scale]] | Pad Perform | Grid View |
| [[Arp]] | Arpeggiator on and off | Arpeggiator window |
| [[Undo]] | Undo. Hold and turn the encoder: Undo History | Redo |
| [[Quantize]] | Timing Correct window. Hold and turn the encoder: swing | Timing Correct on and off |
| [[Auto]] | Automation Read or Write | Automation off |
| [[Loop]] | Loop on and off | On the Arrange page: start or end the loop |
| [[Metro]] | Metronome on and off | Count-in on and off |
| [[Tempo]] | Tap tempo. Hold and turn the encoder: tempo | |
| [[Play]] | Play | Play from the start |
| [[Rec]] | Record | Overdub |
| [[Stop]] | Stop | Go to the start |
| [[M]], [[S]] | Mute or solo the current track | Unmute or unsolo all tracks |
| [[Preset]] | Next or previous plugin preset | Steps of 10 |
| [[Page]] | Knob page | The 8 tracks before or after. Sequences and Song: 8 sequences |
| [[Scene]] | Arrange | Clips |
| [[Pattern]] | Notes, with Grid View | Step Sequencer |
| [[Track]] | Main, with the Track page. Hold: the MPC's list of tracks | Track View |
| [[Key Mode]] | Key lights on and off | Add a track |
| [[Clear]] | Erase. While the MPC plays, hold it and hold pads to erase their notes | Clip, arrange, sequence, or song tools, or project tools |
| [[Browser]] | The list for the current track. Again: the MPC's Browser | Save the project |
| [[Plug-in]] | Settings of the plugin, sound, or effect | Q-Links window |
| [[Mixer]] | Track Mixer, with the Mixer page | On the Mixer page: Out 1/2 and back. Elsewhere: Pad Mixer |
| [[Instance]] | Sequences | Song |
| [[MIDI]] | Sampler | Sample Edit |
| [[Setup]] | Options of the keyboard | MPC Menu |
| [[Fixed Vel]] | Full Level, and all keys play at 127 | Half Level, and all keys play at 64 |

## The encoder on every page {#encodertable}

{cols: 19 20 21 20 20}
| Where | Turn | Push | Tilt up / down | Tilt left / right |
| --- | --- | --- | --- | --- |
| Track page | Change the framed field | Open its list | 8 tracks before or after | Move between fields |
| Q-Links pages | Select a track | List of tracks | 8 tracks before or after | |
| Effects page | Pick a slot | List of effects | | Select a track |
| Mixer page | Select a track | Knobs back to Volume | Pick the knob row | 8 tracks before or after |
| Clips | Pick a row | Launch the row | Pick the knob row | Select a track |
| Arrange | Move through the song | Start or end the loop | Size of the steps | Next loop, punch, or song end |
| Sequences | Go to a sequence | Tools, or play next | 8 sequences before or after | Song |
| Song | Go from step to step | Song tools | 8 steps before or after | Sequences |
| Notes | Go from note to note | Note, chord, bars, or all | Change the step | Bars before or after |
| Plugin and sound settings | Frame a setting | Next value | Pad or keygroup | Back, or the next track or effect |
| Samples and envelopes | Change the framed box | Its list or next value | Pad | Move between boxes |
| Step Sequencer | Pick a pad | Data wheel push | Cursor keys | Pick the bar |
| Setup | Pick an option | Change it | Pick an option | Switch tabs |
| Quantize window | Change the framed field | Do It, or switch | | Move between fields |
| Everywhere else | Data wheel | Data wheel push | Cursor keys | Cursor keys |

# trouble | Troubleshooting | Quick fixes for the screens, the scripts, and the MPC.

{cols: 36 64}
| What you see | What to do |
| --- | --- |
| The keyboard's screens stay dark | Check **Enable Enhancements** and **Unverified Controller Scripts** in **Preferences > Enhancements**. Check that all eight files sit side by side in the folder, and that the folder sits in `MPC Documents/Devices`. Then switch the MPC off and on |
| **HELPER AND SCRIPTS DIFFER** in Setup | An older helper still runs after an update. Save your project, then switch the MPC off and on |
| The scripts stopped after an MPC crash | The MPC turns enhancements off when it restarts from a crash. Turn both switches on again |
| The encoder does nothing on a page | Look at its lights. Red lights mean it works the MPC. Rest a finger on it to read its jobs |
| Rec ignores the clip slot | Turn on **Use Clip Workflow** in the MPC's Preferences |
| The key lights show no scale | Set **Lights > Keys show** to **Scale** in Setup |
| The touch strip does nothing on a plugin track | Touch a knob first. The strip is a fader for the knob you touched last |
| Bars and beats look wrong in an odd time signature | Press [[Shift]] + [[Plug-in]] and [[F4]] for Project mode once. The keyboard reads the time signature there |
| A knob on Arrange or Sequences skips its first turn | That turn switches the Q-Links to Screen mode. Turn again |
| No list of projects at power-on | Set **Screens > Projects at start** to **On** in Setup |
| The meters stand still | The meters need the MPC on Main or on the Volume tab of its Track Mixer |
| Your options are back to their defaults | The folder lost `options.txt`. Keep that file when you update |

For a closer look, the helper writes a log to `/tmp/s61helper.log` on the MPC. A healthy log shows the USB device, **controls taken over**, and the time of the first picture.

# credits | Credits and license | Who made this, and under which terms.

**S61 and S49 MK2 for MPC** by anthonytheinventor. December 29, 2026.

S61 and S49 MK2 for MPC is an independent project. Akai Professional and Native Instruments neither made nor endorse it, and all product names belong to their owners.

- Source, updates, and the full reference: `github.com/anthonytheinventor/s61-mpc`
- License: MIT. See `LICENSE` in the repository.
- CompleteControl, SynthesiaKontrol, KompleteSynthesia, and Encdr documented how the keyboards talk over USB. Thank you!
- The screens and this manual use Titillium Web under the SIL Open Font License.
