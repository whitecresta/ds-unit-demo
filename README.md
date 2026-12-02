# DS-Unit v0.39

A synthesised drum machine plugin (VST3, plus a standalone app), named after the idea at its heart: every copy is a slightly different unit, with its own component tolerances, with a step sequencer with per-step parameter locks, effects, and the character of one particular, slightly imperfect piece of hardware. Sixteen tracks, numbered 1 to 16, and every one can play every machine: analog-style synthesis and FM voiced for each drum, the Tri and Bridge circuit kicks and snares, a sample of your own, a mono bass synth, a six-voice FM synth and an eight-voice analogue polysynth for strings, brass and pads. Tracks 1 to 11 start as a drum kit and tracks 12 to 16 as empty Sample tracks. Every knob can be automated from your DAW.

## Tracks and MIDI channels

Each track plays from its own MIDI channel: track 1 from channel 1, up to track 16 from channel 16. A keyboard machine (Bass, FM Synth) plays the keys chromatically. A Sample machine follows the key too, with its **Root** note (C3 unless set or found, v0.32) playing it as recorded. Any other machine plays a hit whichever key you press. With **MIDI channel 16 plays the selected track** ticked in the Menu, channel 16 plays whichever track you've selected instead, so one keyboard can play every track in turn.

**In the standalone app** (v0.39) a MIDI keyboard plays the selected track on any channel, with nothing to set up: plug it in (the app opens keyboards as they are connected), click a track and play. The display shows the key you pressed, bottom left. To go back to one channel per track, untick **MIDI keyboard plays the selected track** under Options.

A track is named by its number and what it plays: "1 Kick", "12 Bass", or a loaded sample's file name. Double-click a pad to give the track a name of your own (leave it empty to go back). Your DAW's automation and output lists keep fixed names ("1 Kick", "Track 12"), since they can't change while a project is open.

| Track | Starts as | Analog machine knobs |
|---|---|---|
| 1 | Kick | Tune, Sweep, Sweep Time, Hold, Decay, Click, Click Tone, Wave |
| 2 | Snare | Tune, Sweep, Body Decay, Snap, Snap Tone, Snap Decay, Crack, Rattle |
| 3 | Rim | Tune, Decay, Tone, Click, Snap |
| 4 | Clap | Tone, Spread, Bursts, Tail, Tail Level, Room, Hands |
| 5, 6, 7 | Low, Mid and High Tom | Tune, Sweep, Sweep Time, Hold, Decay, Click, Skin, Modes |
| 8 | Closed Hat | Tune, Decay, Tone, Noise, Tick, Choke |
| 9 | Open Hat | Tune, Decay, Tone, Noise, Tick, Choke |
| 10 | Cymbal | Tune, Decay, Tone, Noise, Ping, Shimmer |
| 11 | Cowbell | Tune, Interval, Decay, Tone |
| 12 to 16 | Sample (empty) | Whichever machine the track is on |

These are the knobs of each track's **Analog** machine. Harder hits are brighter as well as louder on every sound, so accents and ghost notes sound like different strokes.

- **Toms** ring at several pitches that aren't harmonics of each other, as a real drumhead does. **Modes** sets how much of those overtones you hear (harder hits bring more), **Skin** is a splash of tuned noise and **Click** the stick.
- **Hats** drop fast and then tail off. **Tick** adds the stick, and **Choke** sets how quickly a hat closes when the other one cuts it off: short is a hard cut, longer sounds like a foot closing the pedal.
- **Cymbal** splits into three bands that die away at different rates, as on classic analog cymbals: the low clang goes first and the high shimmer hangs on. **Shimmer** sets how long; **Ping** is the stick's bright attack.
- **Clap**: **Hands** makes the bursts uneven in timing, level and pitch, as real hands are; **Room** gives the tail its own darker, wider sound, like the room answering.
- **Rim**: **Snap** drives it into clipping, which is where a classic analog rimshot gets its bite.
- The snare's head rings at three pitches, the stick lands with a short **Crack**, and the wires start a moment after the hit; **Rattle** makes them buzz in time with the head, the way real snare wires slap against it. Every sound also has **Drive**, **Drift** (small random variation per hit, like analog circuits), **Level** and **Pan**. There is a **Master** level as well. The two hats cut each other off, as on most drum machines.

## Every machine on every track

The menu beside a track's name lists every machine. On tracks 1 to 11 the track's own machines come first (Analog, FM, and on the kick and snare Tri and Bridge), then Sample, Bass (Ladder and OTA) and FM Synth, then the Analog and FM versions of every other drum and the Tri and Bridge kick and snare. Tracks 12 to 16 have the same list without the first group. Each machine comes with all of its knobs, and on FM its starting points and pad, and a track remembers each machine's knobs when you switch between them.

So the snare track can be a second bass line, track 3 a sub kick under track 1, or every track a melody. Every track has the Arp page once it's on a keyboard machine.

The two hats still cut each other off (tracks 8 and 9), and the kick (track 1) still drives the ducking, whatever they play. Kits you save include all sixteen tracks. Loading a factory kit sets tracks 1 to 11 and leaves 12 to 16 as they are.

## Notes: putting melodies into the steps

**Notes** (v0.28, in the track row beside Grid) opens a panel for writing tunes on the selected track. Notes go in as locks on the steps: the Note knob's lock on the Bass and FM Synth, Tune on a Sample machine (the sample's Root note plays it as recorded). On any other machine the panel tells you to pick one of these first. While the panel is open each step shows the note its trig plays. Afterwards the steps with a note of their own keep showing it.

- **Key and Scale.** Pick the key note and one of 39 scales: major and minor, the modes, pentatonics and blues, Japanese scales (Yo, In, Hirajoshi, Iwato, Kumoi, Ryukyu), jazz scales, scales from around the world, and symmetric ones. They are saved with the project. The lane shades notes outside the scale and marks the key note. **In key** shows only the scale's notes in the lane, and puts any key you play outside the scale onto the nearest note in it (from the panel's keyboard, the computer's keys or a MIDI keyboard).
- **The lane** shows two octaves from the key note against the sixteen steps on the page. Click a cell to put that note on that step, and click it again to take it away. A faint note plays the knob's note instead of a lock of its own. A note above or below the lane shows as a small arrow at the column's top or bottom.
- **The keyboard** covers two octaves from the octave shown, set with **Oct -** and **Oct +**. On the computer's keyboard A to ' play C up to F an octave higher (W, E, T, Y, U, O and P are the black keys), and Z and X move an octave. Your MIDI keyboard plays the track on its channel (Tracks and MIDI channels, above) and enters notes the same way.

Three ways to enter notes:

- **Hold step + key.** Hold a step down and play a key: the note goes on that step (a new trig if it was empty). Keys go on the selected steps too (right-click), or on the last column you clicked in the lane. With nothing held or picked, keys just play.
- **Step record.** Each key goes on the step under the cursor and moves the cursor on, turning the page when it gets there. Click a column in the lane to move the cursor. **Rest** leaves the step empty. **Tie** puts the last note on the step as a tie, so it carries on without being played again (a line on the step joins it to the one before).
- **Live record.** Press Play and play. Each note lands on the nearest step as the pattern goes round, and a pass you didn't like is one Undo away. While stopped the keys just play.

**Held notes in Live record** (v0.39). On Poly and Wave, Live record keeps how long you held a note or chord: when you let go, the length goes on the step as a lock on the **Hold** knob, to the nearest quarter of a step, so a pad chord held for two bars plays back for two bars. The lane draws a faint tail behind the note for as long as it lasts. A chord longer than 16 steps (Hold's limit) carries on through tied steps written for you. A chord's length is taken when its last key comes up. The Bass and FM Synth have no Hold knob, so they record where notes start, as before. Use ties for longer notes on those.

**Ties** play legato on a keyboard machine: the sound isn't started again, so the Bass's contours carry on and a different note slides into place. Tie a step to a different note in the lane to make a slide. On other machines a tied trig plays as an ordinary one.

Every note you enter is one undo step (a whole live pass is one).

**Chords** (v0.29). On the FM Synth a step can hold a chord of up to six notes, and it plays them instead of the track's Chord setting. The step shows the chord's name (Am, Fmaj7, C/E for an inversion, or the lowest note and how many more, as in C3+2, for a cluster with no name).

- Keys played together go on one step as a chord, in every mode: hold a step and play a chord, play one in Step record (the cursor moves on once), or play one in Live record (it lands on the step its first note found). A MIDI keyboard, several computer keys at once, or Shift-clicks on the panel's keyboard all count.
- In the lane, Shift-click adds a note to a step's chord. Clicking a note in a chord takes just that note away. A plain click on an empty cell puts a single note there, as before.
- **Tie** carries the whole last chord on. A tied step with the same notes lets them ring. With different notes it plays them.
- The lowest note is the step's own note (its Note lock) and the others are stored as intervals above it, so a chord moves with the Note knob's lock and with anything that moves the note.
- The Bass is a monosynth and a Sample machine plays one note, so on those a chord step plays only its own note. With the Bass's arp on, a chord step gives the arp its notes to run through.

**Chords from the key** (v0.29). The Arp page's Chord has two more choices, **Triad in key** and **7th in key** (Key triad and Key 7th on its buttons). They build the chord on each note from the project's key and scale, every other note of the scale up from it. In A minor a tune of A, F, C, G plays Am, F, C, G, and B plays B diminished. A note outside the scale builds from the nearest note in it. They work for a trig, a key, and the arp's runs.

## Bass

**Bass** (v0.20, on every track since v0.27) is a monophonic synth voice in the classic ladder-filter mould: two oscillators, a mixer that can overload the filter, a transistor ladder filter, filter and loudness contours, and glide.

| Knob | What it does |
|---|---|
| Note | The note, C0 to C7. Lock it on steps to write a bass line, or play it from a keyboard (below) |
| Wave | Six shapes: triangle, shark tooth (its triangle and saw hybrid), saw, square, then the pulse narrowing to 35% and 15%. Between the first four it blends; past the square it narrows the pulse continuously |
| Detune | Brings in a second oscillator, detuned up to 50 cents. Off at zero. The two wander slightly and independently (more with Drift), so the beating never repeats exactly |
| Cutoff | The ladder's cutoff. It follows the note by half, between the usual 1/3 and 2/3 keyboard tracking settings |
| Resonance | The ladder's feedback. It starts to self-oscillate a little past 90%. Half of the bass that resonance costs is given back |
| Contour | How far the filter contour opens the filter, up to six octaves. Harder notes and accents open it further |
| Decay | The filter contour's decay. The loudness contour lasts 2.5 times as long (plus 80 ms), so short decays give the classic plucked bass and long ones a held note |
| Glide | A slide of the same length whatever the interval, with the filter sliding along. Off at zero. Like every machine knob it is read when a note starts, so lock it on the steps you want to slide into, acid-style |

**Drive** (on the same page) is the Bass's mixer level. Turned up, it overloads the ladder's input transistors as a hot mixer does on the classic ladder synths: a thicker, rounder, then broken-up sound. Accents push it further. The pad has Cutoff across and Resonance up, and six starting points: Classic, Acid, Sub, Rubber, Reese and Pluck.

The contours are shaped like analog ones: each charges quickly towards a level above its peak and stops there, and a new note starts them from wherever they are. Notes never click and fast lines stay smooth.

**Playing it from a keyboard.** The track's MIDI channel plays it chromatically (track 12 on channel 12, and so on). Hold one key and play another and it slides into it legato, without starting the contours again (as on classic mono synths). Let go and it returns to the key still held. Letting go of the last key ends the note within 40 ms. Notes played in are not recorded into the steps; use Note locks for that, or the MIDI file (MIDI out, below) to go the other way.

**The arpeggiator** (the **Arp** page, next to LFO, on a track on the Bass) turns a note into a run. Its settings belong to the track. You can automate them from your DAW, but they don't lock per step.

The page shows what it will play (v0.22). Across the top, the notes of one pass, each at its pitch and as long as the Gate; the one playing lights up. Drag the end of any note to set the Gate for all of them; drag it past the start of the next note for Legato. Under the notes is the **rhythm row**, 16 steps at the arp's Rate: click a step to rest it, Shift-click (or hold it down) to accent it, and drag the marker at its end to make it shorter, so a 3- or 5-step row turns against the bar. A rest doesn't use up a note: the run carries on at the next step that plays. At Trig rate the row counts trigs. On the right, Mode, Rate, Octaves, Latch and Chord are buttons, and the **keyboard** under them shows the chord's notes from the root up to its octave; click a key to add or take away a note, which makes it a chord of your own (Custom).

| Setting | What it does |
|---|---|
| Mode | Off, Up, Down, Up & Down (turning at the ends without playing them twice), Order (as the keys were pressed), Random (every note once a pass, never the same note twice running) |
| Rate | 1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32, or **Trig**. At Trig, your trigs are the rhythm and the arp only picks the notes, so conditions, accents, micro timing and retrigs shape it. At 1/16 it swings with the pattern |
| Octaves | 1 to 4. The whole run plays in one octave, then the next (C E G, then C' E' G') |
| Gate | How long each note lasts. At the top it becomes **Legato**: notes tie into each other without starting the contours again, and slide if Glide is up |
| Chord | Note, Octave, Fifth, Minor, Major, Minor 7, Major 7, Dom 7, Sus 4, Minor 9, Custom (the keys picked on the keyboard), Triad in key or 7th in key (from the project's key and scale, v0.29). Built on each trig's Note, so a Note lock on a step changes the chord there. Built on held keys too, so one finger plays a whole chord's arp |
| Latch | Keeps the keys' arp going after you let go. The next key you press after letting go starts a new set |
| Rhythm | Which of the row's steps rest and which are accented, and how many steps it has (1 to 16) |

**How it plays.**
- **A trig** starts the arp on its Note and Chord. It runs until the next trig on the track; with the transport stopped, a pad press plays one bar.
- **Keys** held on the track's MIDI channel take over from the trigs while they're held. Keys added while it plays join the run in order. A chord sent all at once starts from its lowest note.
- **Timing:** notes land on the song's grid. The first plays as soon as the arp starts; a late start plays at once and then falls into the grid.
- **Stop** stops it.
- **MIDI out** writes the trigs, not the arp's notes.

**Two models: Ladder and OTA** (v0.21). The **Ladder / OTA** switch in the Bass view flips the voice between the ladder voice above and a leaner one built around an OTA filter. The knobs that make a line stay on the same knobs in both: Note, Wave, Cutoff, Resonance, Contour (Env on OTA), Decay and Glide. Your Note and Glide locks, the arp and the MIDI channel carry across, so flipping mid-line just changes the voice. Knob 3 is each model's own: Detune on Ladder, Sub on OTA.

The OTA model is built like a classic single-oscillator mono synth:
- **One oscillator.** **Wave** mixes its saw and pulse: saw, then saw and pulse together, then pulse.
- **A sub-oscillator made from flip-flops** toggled by the oscillator, so the sub is locked to it rather than beating against it. **Sub** sets its level. The strip along the bottom of the view picks one octave down, two down, or two down as a 25% pulse. The pulse keeps a strong octave-down partial too.
- **The pulse width.** **Width** sets it by hand (50% down to 5%). With the **LFO** or **Env** button on, it sets how far the track's LFO or the envelope moves it: a PWM source switch.
- **The filter: an OTA cascade,** the classic four-stage OTA filter design. Each stage saturates on the difference between its input and its own output, so pushed hard it slews and the cutoff moves with the level. The ladder saturates each side separately. The feedback is clipped by a diode pair, the stages lean slightly to one side, which brings in even harmonics, and the level lost to resonance is made up at the output. `tools/test_ota.cpp` checks it against its circuit equations integrated finely: tuning within about 3 cents to 18 kHz, self-oscillation within a cent and 0.1 dB, and harmonics within 0.004%.
- **One envelope for the filter and the amp,** so Decay shapes the level too: short and plucky, or long and held.
- **Auto glide:** it slides into notes that overlap the last (held keys, the arp's Legato gate) or where Glide is locked on the step. Plain trigs jump.

The OTA filter is also on every track's Filter page, as **OTA**.

**The ladder filter.** Its model is the transistor ladder's circuit equations, with the input transistor pair and all four stages saturating (Huovilainen, DAFx 2004). It is solved each sample without a unit delay in the feedback (Zavalishin, *The Art of VA Filter Design*), so it stays in tune right up to the top of the range. A 2026 study compared digital ladders with a SPICE simulation of the circuit (DAFx 2026, a study of nonlinear behaviour in digital ladder filters). It found that this placement of the nonlinearities matters most for how the filter distorts. Filters that saturate only at the input and the feedback, as JUCE's ladder does, drift well away from the circuit when driven. `tools/test_ladder.cpp` checks ours against the same equations integrated at 16 times the rate:
- tuning within about 3 cents up to 18 kHz;
- self-oscillation within a cent in pitch and 0.05 dB in level;
- harmonics within 0.003% at every drive level.

Every track's Filter page also has the ladder, as **Ladder** in the Filter menu: a 24 dB low-pass where a full-level drum just starts to round off the input transistors.

## FM Synth

**FM Synth** (v0.24, on every track since v0.27) is a four-operator FM synth for the classic digital FM sounds: electric pianos, bells, solid basses, brass, dub chords and mallets. It follows the simplified FM synths rather than the six-operator originals. There are no operator pages: one Ratio, one Brightness and one modulation envelope with an end level stand in for an envelope and a level per operator. It plays up to **six notes at once**.

| Knob | What it does |
|---|---|
| Note | The note, C1 to C8. Lock it on steps, or play it from a keyboard |
| Ratio | The modulator's tuning against the note, stepping through ratios that work: 0.5, 1, 1.41, 2, 2.76, 3, 3.5, 4, 5, 6, 7, 9, 11, 14. Whole numbers keep the sound harmonic; 1.41 and 2.76 are the bell and metal ratios. Each holds for most of its stretch of the knob and the gaps glide, so an LFO or a sweep moves smoothly but a knob left alone sits on a ratio |
| Brightness | How hard the modulators push the carriers: from a pure sine up to a harsh, buzzing tone |
| Pluck | How fast the modulation falls away after the attack: short for a plucked or struck sound, long for one that stays bright |
| Sustain | Where the modulation settles after Pluck: 0 ends on a pure tone, higher keeps some edge |
| Feedback | One operator modulating itself. To the right it leans towards a saw (every harmonic), to the left towards a square (odd harmonics only). Off in the middle |
| Detune | Pulls the operators apart in pitch: a slow shimmer at a few cents, a wide chorus past the middle |
| Decay | How long the note takes to die away (to -60 dB) |

**Built in, with no knobs:**
- **Velocity** opens the brightness as well as the level, so harder notes are brighter.
- **Higher notes** decay faster and are modulated less, as on an acoustic instrument.
- **Every attack** has a short burst of extra modulation, the punch at the start of a classic FM note.

**The strip along the bottom of the view:**
- **Algorithm.** Six pictures, one per wiring of the operators. Carriers are filled, on the output line; modulators sit above what they modulate; the small loop marks the operator with feedback.
  - **Stack:** four in a line, for basses and leads.
  - **Pairs:** two pairs. The body follows Ratio; the other is a bright tine at 14 that fades fast. This is the electric piano.
  - **Three to One:** brass and stabs.
  - **One to Three:** one modulator into carriers an octave apart around the note, for organs and pads.
  - **Stack + Sub:** a stack plus a sine an octave down, for techno basses.
  - **Additive:** four carriers like drawbars. Brightness and the envelope set the upper ones' levels.
- **Attack:** how long each note takes to swell in. The brightness swells with it, as brass does.
- **Clean or Vintage.** Vintage adds the grit of early-80s FM hardware, on its lines: envelopes that move in small steps, a 12-bit output sampled at 49.096 kHz (with that rate's aliasing on high, bright notes), and a gentle output filter.

The pad has Ratio across and Brightness up. There are six starting points: E.Piano, Bells, Bass, Brass, Dub and Mallet. Each also sets its algorithm.

**Chords.** With the Arp page's Mode on **Off**, a trig plays its Note with the Arp page's **Chord** at once. Minor 7, Custom or any of the others make a chord stab from one trig, and a Note lock moves the chord with it. Keys on the track's MIDI channel each play their own note, or their own chord with a Chord set. Letting a key go releases just its notes, over a release that follows Decay. Notes started together share the level of one note, so a chord is about as loud as a single note. Past six notes the oldest is faded out in 4 ms to make room, released notes first.

With a Mode on, the arp plays the FM Synth as it plays the Bass. Its notes can ring over each other, since there are six voices.

**MIDI out** writes the FM Synth's trigs with their chords, on the track's channel.

## Poly

**Poly** (v0.30, on every track, after the FM Synth in the machine menu) is an eight-note analogue polysynth in the spirit of the big late-70s Japanese flagships: strings, brass that swells, pads, choirs. It plays chords from steps, keys and the Notes panel just as the FM Synth does.

Each note is two complete layers, mixed together. Each layer has its own wave (saw, square, pulse, saw and pulse, or sine) and octave (16', 8' or 4'), and the two are detuned against each other so they beat slowly, which is most of what makes strings thick. The pulse waves' width wobbles on its own (PWM). The layers go through a 12 dB high-pass and then a 12 dB resonant low-pass. Their two humps give the slightly vocal, horn-like tone. The low-pass follows the keyboard by half, opens with velocity, and has its own envelope.

**Swell** leans into each note after it starts, the way players pressed into those keyboards: the filter opens (up to three octaves), the note gets louder (about 4 dB, more as the filter opens), and with Swell Pitch it rises a little. It takes Swell Time to get there. Lock Swell on a step to make one chord bloom and the next stay still. Aftertouch from a MIDI keyboard pushes it too: channel pressure leans every note in, and a keyboard that sends pressure per key (polyphonic aftertouch, or an MPE controller) leans each note on its own.

**Pitch bend** from a MIDI keyboard bends every note by up to Bend Range. Bend Glide makes the pitch follow slowly, for long sighing slides like a ribbon controller's.

**Ensemble** runs the whole track through three delays, a third of a cycle apart, each moved by a slow and a fast wobble: the 70s string machine's shimmer. It spreads the track across the stereo field (the left hears the first delay most, the right the third), and the mono sum stays as it is.

**Brightness, Resonance, Swell and Ensemble move notes that are already ringing** (v0.31), when you turn the knob or your DAW automates it: each note keeps its own velocity, key tracking and lock, and the knob's change is added on top. The other knobs, like the machine's settings, apply from the next note.

A trig holds its notes for **Hold** (in sixteenth steps), then lets them go over Release. A key is held until you let it go. A tied step with the same notes holds them for another Hold.

| Knob | What it does |
|---|---|
| Note | The note (C3 = 60), lockable per step |
| Brightness | The low-pass, from 50 Hz to 20 kHz |
| Resonance | The low-pass's peak (the high-pass gets a little of it too) |
| Attack | How long each note takes to come in, up to 6 s. The filter envelope rises with it. |
| Hold | How long a trig holds its notes, 1/4 step to 16 steps |
| Release | How long notes take to fade once let go, up to 10 s |
| Swell | How far each note leans in after it starts |
| Ensemble | The string-machine chorus, and how wide it spreads |

Its view shows the track settings as bars, with the starting points above them: Strings, Slow Strings, Brass Swell, Soft Brass, Pad, Choir, Sync Lead and Glass. A start sets the knobs and the settings. The settings are for the whole track (not lockable): Layer 1 and Layer 2 (wave and octave), Layer Mix, Detune, PWM, Noise, High-Pass, Filter Env (-100% to +100%), Filter Decay, Swell Time, Swell Pitch, Vibrato (fading in after Vib Delay), Bend Range and Bend Glide.

## Wave

**Wave** (v0.37, on every track, last in the machine menu) is a wavetable synth. A table is a row of single cycles (frames). Position picks where in the row a note plays, and moving through it changes the sound from one shape to the next. It plays eight notes and chords like Poly, or, with **Play** set to Hits, drum hits: every note becomes a one-shot that fades over Release, and Pitch Env drops it into its note from above. That makes kicks, toms, zaps, glitchy hats and bit-crushed snares, as well as pads, leads and basses.

Each note has one wavetable oscillator, a sine sub an octave or two down, and noise. They go through a high-pass and then a resonant low-pass with its own envelope, as on Poly.

**Scan** sweeps through the table at the start of every note: up from Position (or down, below zero), then back to Position over Scan Time. **Jitter** starts each note somewhere a little different in the table, so a run of hats is never the same twice.

**Warp** bends each cycle as it is read, by one of six types. Bend squeezes the middle of the cycle. Sync reads it faster and restarts it every cycle, the hard-sync sound. Pulse squeezes the whole cycle into the start and leaves silence after it. Mirror plays it forwards then backwards. Phase Dist reads the first half quickly and the second slowly. Crush lowers the sample rate and the number of levels.

**Mode** sets how frames are read. Smooth blends between neighbouring frames. Stepped jumps from frame to frame at the start of a cycle, as the early wavetable synths did, so a scan sounds as a run of distinct steps. Vintage is stepped and reads a coarse copy of each frame without smoothing, at 8 bits: grainy and a little aliased, on purpose.

Everything else is kept clean. Each frame is stored with fewer harmonics for each octave up, and the voice runs at four times the host rate, so high notes and hard warps don't fold back into the audible range.

**The tables.** Fourteen are built in, each 32 frames: Analog (sine, triangle, saw, square and narrow pulse), Pulse (width from 50% to 3%), Harmonics (one harmonic at a time, up to the 24th), Organ (drawbar settings), Vowels (A E I O U), Resonant (a saw through a peak that sweeps up), Sync, Fold (a sine folded back harder and harder), FM (two operators, the index rising), Digital (fewer steps and levels), Spectra (scattered harmonics), Noise (a different random cycle in every frame), Metal (sparse high partials) and Body (a clean sine growing a click, for kicks). They are made from their own formulas, not copied from any instrument.

**User** is the track's own table. **Load Table** reads a wavetable file: frames of 2048 samples one after another, the layout most wavetable synths save in (a frame size given in the file's 'clm ' chunk is used too). Any other sound is cut into its own cycles when it has a pitch (a sustained synth note, a sung vowel), each cycle becoming a frame, or into 2048-sample stretches when it doesn't (a drum loop, a noise). **From Sample** does the same with the track's sample. Up to 64 frames are kept. The table is saved inside the project and in sound presets.

**Position, Warp, Brightness and Resonance move notes that are already ringing**, as on Poly. The other knobs and the settings apply from the next note.

| Knob | What it does |
|---|---|
| Note | The note (C3 = 60), lockable per step |
| Position | Where in the table the note plays |
| Warp | How hard the Warp type bends each cycle |
| Scan | How far each note sweeps through the table as it starts (below zero: down) |
| Brightness | The low-pass, from 50 Hz to 20 kHz |
| Resonance | The low-pass's peak |
| Hold | How long a trig holds its notes in Notes, 1/4 step to 16 steps |
| Release | How long notes fade once let go, or how long a hit lasts |

Its view draws the table, a frame behind a frame, with the one at Position (bent by Warp) in colour, and Load Table and From Sample under it. The starting points are above: Digital Kick, Laser Tom, Zap, Glitch Hat, Metal Snap and Bit Snare (hits), and Glass Pad, Vowel Lead, Stepped Keys and Wave Bass (notes). The track settings are bars beside it (not lockable): Table, Mode, Warp (the type), Play (Notes or Hits), Scan Time, Jitter, Pitch Env and Pitch Decay, Sub and its octave, Noise, Attack, High-Pass, Filter Env, Filter Decay, Vibrato and Bend Range.

## Machines

Each track has a machine selector (Analog / FM / Sample, and on the kick and snare also Tri and Bridge) above its knob panel. Switching machine keeps the track's filter, effects, LFO, level, pan, mutes and pattern. Each track remembers every machine's knobs, so switching from Analog to Sample and back finds the analog sound, and the sample's markers, as you left them; a machine you haven't used on that track yet starts from its default sound. This memory is saved with the project. Dropping a new sample file on a pad starts its markers at full length. Each machine has eight knobs; the knobs keep their place on the panel and their DAW automation slots (Machine 1 to 8), but their meaning follows the machine.

**Tri and Bridge** (kick and snare, v0.19) are circuit models: built the way two classic analog drum circuits work, from published circuit analyses (Werner, Abel and Smith, 2014) rather than as oscillators with envelopes.

| Machine | How it works | Knobs |
|---|---|---|
| Tri Kick | A triangle oscillator, reset on every hit so every kick starts the same, pushed through a diode shaper into a near-sine, with a pitch sweep and its own attack circuit (a click plus low-passed noise). **Overload** drives the shaper into clipping, from more punch to total destruction | Tune, Sweep, Sweep Time, Hold, Decay, Attack, Attack Tone, Overload |
| Bridge Kick | A resonator rung by the trigger pulse, as a bridged-T network is. A hit while the last one rings joins it (adding or cancelling) instead of cutting it off, as on the real machine. **Attack** is the circuit's jump of more than an octave for the first few milliseconds, heard as punch; **Sigh** is the slow rise in pitch over the first 300 ms (about 20% at full). **Punch** sets the pulse's size and click, **Tone** the output filter, **Clip** the op-amp's clipping | Tune, Attack, Attack Time, Sigh, Decay, Tone, Punch, Clip |
| Tri Snare | Two triangle oscillators through sine shapers, and noise low-passed first, then split: part rides inside the body, the rest is the snappy wires. **Tone** is the noise filter, **Grit** pushes the shapers | Tune, Sweep, Body Decay, Snappy, Tone, Snap Decay, Interval, Grit |
| Bridge Snare | Two resonators, a fundamental and its octave, rung by the trigger pulse, with high-passed noise. **Snappy** sizes the pulse into the shells as well as the noise. **Shell** moves the pair from an octave to a real drumhead's modes | Tune, Tone (fundamental against harmonic), Decay, Snappy, Snap Tone, Snap Decay, Shell, Clip |

**What changed in the Analog machines in v0.19.** Each new knob is off at zero, which is how older projects open, so they sound as they did:

- Hats, cymbal and cowbell: **Grit** is a clipping VCA. The real circuit's VCAs are transistor stages that clip on purpose, which fills the sound with dense, inharmonic partials, and a diode shuts them off as the envelope dies. Grit changes the character, not the level. New kits start the hats with Grit on and no Noise (classic analog hats have none).
- Hats and cymbal: **Model** picks between two sets of six oscillators, **Wide** or **Close** (245 to 619 Hz); on the hats, **Close + tempo** also makes the decay follow the tempo, shorter as it gets faster.
- Clap: **Shape** turns the bursts into sawtooth envelopes, with the long "reverb" envelope running alongside them from the start.
- Rim: **Model** picks Classic (two oscillators) or Circuit (two resonators rung by the pulse).
- Toms: a hard hit stretches the head, so it starts slightly sharp and settles as it quietens (up to about 0.8 of a semitone; soft hits barely move). This one has no knob, so older projects' toms change slightly.

**FM** is voiced separately for each drum. Under the hood each track has its own FM design, but you never see operators: you get eight knobs named in drum terms, each ranged so that its whole travel sounds usable.

The skin drums (kick, snare, toms) are built the way FM drums are built on modern digital drum machines and in John Chowning's original FM drum: a hit is a burst that collapses into a tone.

- **Body** is the FM burst at the hit: big and noisy at the start, falling to nothing within **Body Time**, so what's left is close to a sine, which you hear as the drum's resonance. Without it, FM keeps ringing and sounds like struck metal.
- **Click** (kick, toms) and **Crack** (snare) are the attack: an FM operator fed back on itself until it turns to noise, with its own very fast envelope, rather than a pitched blip.
- The pitch falls with the loudness, as a real drumhead does when its tension relaxes, on top of the fast **Punch** sweep. On the toms, **Glide** sets how far.
- Harder hits give a bigger burst, more attack noise and more glide.

| Track | FM knobs | Starting points |
|---|---|---|
| Kick | Tune, Punch (pitch drop), Punch Time, Click, Body, Body Time, Grit, Decay | Punch, Boom, Thud, Rumble |
| Snare | Tune, Head (round to rattly, and how big the burst is), Body (head level), Snap (wires), Snap Tone, Crack, Body Decay, Snap Decay | Crack, Fat, Tight, Noisy |
| Toms | Tune, Punch, Body, Body Time, Ring (round, hollow, metallic), Click, Glide, Decay | Round, Skin, Synth, Metal |
| Hats and cymbal | Tune, Metal (classic, tight, bell, trashy), Bright, Noise, Spread, Tone, Shimmer, Decay | Hats: Classic, Tight, Bell, Trashy. Cymbal: Crash, Classic, Ride, China |
| Clap | Tone, Spread, Bursts, Grit, Body, Snap (burst length), Tail, Tail Level | Classic, Big, Tight, Dirty |
| Rim and cowbell | Tune, Interval (second tone), Metal (wood to metal), Bright, Wood (knock), Click, Drop (pitch drop), Decay | Rim: Rim, Block, Clave, Tick. Cowbell: Classic, Clank, Agogo, Wood |

On the rim and cowbell, **Metal** also sets how long the brightness lasts: woody settings get a short burst, metallic ones keep ringing.

The quickest way in is the FM view on the Sound page: pick a starting point, then drag the pad. Sideways moves the drum's character through named zones (for the hats: Classic, Tight, Bell, Trashy); up and down sets its length. Small circles on the pad show where the other starting points sit. **Nudge** moves every knob a little at random for a quick variation, and the knobs are there for detail.

**Sample** plays an audio file of your own. To load one, drag a WAV, AIFF (including AIFF-C), FLAC or Ogg file from your computer onto any pad (or onto the sample view), or press **Browse**. The track switches to the Sample machine by itself. Stereo files are mixed to mono, as on most drum machines, and files longer than 30 seconds are cut to 30 seconds. **Clear** (beside Browse) empties the track's sample, and the track is silent until you load another. It asks first, because loading and clearing samples aren't on the Undo list. A sample kept in the project can't be got back once cleared (recordings also have a copy in Documents/DS-Unit/Recordings).

| Knob | What it does |
|---|---|
| Tune | Pitch in semitones, two octaves either way. Pitching up also makes it shorter, as on a sampler |
| Fine | Pitch in cents, for matching a sample to a tuned kick or bass line |
| Start | Where playback starts, as a percentage of the file |
| End | Where it stops. Put End before Start and the sample plays backwards |
| Loop | Off, or the point it loops back to once it reaches End. The loop keeps going for as long as Hold lasts. At **Inf** it loops until the next hit on the track, until you let go of the pad or the MIDI note ends, or until the song ends or you press Stop. A loop point right at End makes a very short loop, which sounds as a high buzz |
| Attack | A fade-in, from a hard start to a slow swell |
| Hold | How long it plays at full level before Decay. **Inf** (the default) plays the whole sample |
| Decay | How long it takes to fade out once Hold ends |

Start and End can be parameter-locked per step, which is how you chop a break: load a drum loop, then lock a different Start on each step to rearrange it, an End before Start for a reversed hit, or a different Tune for a pitched one.

### Beat slicing

Every sample is sliced as it loads: DS-Unit finds the hits in it, and works out how many beats long it is. Press **Slice** (under the waveform) to use them, or **Sync** to play the sample in time with your tempo. The slices show as numbered blue lines, and a row of controls appears:

- **At hits / Every 1/4 ... 1/32**: cut at the hits it found, or into an even grid.
- **Sens**: for hits, how quiet a hit can be, and how close to the one before, to get its own slice.
- **Beats**: how long the whole sample is, which is what Sync stretches it to. **/2** and **x2** halve or double it: if a synced loop plays at half speed, press x2; at double speed, /2. The footer shows the tempo this works out to and where the length came from, in this order:
    - **the file**: loops from sample libraries often carry their length in an ACID (WAV) or Apple Loops (AIFF) tag;
    - **its name**: a tempo in the file name, such as "Groove_124bpm", "Break 172 BPM" or "Drums_128_Am";
    - **its hits**: otherwise DS-Unit listens to it, finding the beat count whose 16th-note grid the hits land on (allowing for swing), with the snare or clap on beats 2 and 4. Where a loop could honestly be read at half or double tempo (a 174 drum and bass loop is also an 87 half-time one), it picks the reading nearer your project's tempo, so Sync stretches it least;
    - **recorded**: a resampled recording knows its length exactly.
- **Sync**: play the sample in time with the tempo, over its length in beats. It works with or without slice mode, in one of two ways (the box beside the beats):
    - **Beats (drums)**: each slice moves to its new time instead of the sample being sped up or slowed down, so the hits sound exactly as recorded at any tempo, and Tune changes pitch without changing timing. Start, End and Loop snap to slices.
    - **Stretch (melodic)**: the whole loop is time stretched, which suits chords, bass lines and pads, where moving slices would leave gaps or overlaps. Tune transposes it without changing its length, so you can put a loop into your song's key. DS-Unit makes a stretched copy in the background whenever the tempo or Tune settles (the footer says "Stretching..." for a moment), so playing it costs no more than any other sample. Until the copy is ready the loop keeps time by speeding up or slowing down slightly. A Tune lock on a step plays relative to the copy, so per-step melodies still work.
- **To steps**: write one trig per slice onto this track, at the slice's place in the loop, each locked to its slice. Micro timing keeps each hit's exact feel, so a swung loop stays swung. Then move, delete, repeat or retrig them like any other trigs. It replaces the track's trigs, and Undo puts them back.

In slice mode, **Start**, **End** and **Loop** pick slices (the knobs say "Slice 3" and so on, and the markers snap to slice lines), so locking Start per step plays a different slice on each step. Double-click the waveform to add a slice, or on a slice line to remove it. Slices, beats and settings are saved with the project and in sample sounds.

**Where samples are kept:** **In project** (the default) saves the sample inside your DAW project, so the project always opens with it and you can move or delete the original file. **Linked** saves only where the file is, which keeps projects small, but the file has to stay put. If a linked file has moved, the track tells you which file it's looking for, and Browse finds it again.

### Machine views

The left half of the Sound page shows a view that follows what the machine does, and you can play it like a control:

- **Analog kick and toms:** an envelope drawing. The amber line is the pitch sweep and the grey shape is the level. Drag the handles to set Sweep, Sweep Time, Hold and Decay.
- **FM:** starting points across the top, the pad (character sideways, length up and down) and a picture of the hit that zooms to its length. A starting point lights up while the knobs match it; you hear each start, nudge and pad move as you make it.
- **Other analog sounds:** a picture of one hit, redrawn as you turn the knobs.
- **Sample:** the waveform, with **S**, **E** and **L** markers for Start, End and the loop point. Drag them (hold Shift for fine moves). The played region is lit, the loop is tinted, a small arrow shows which way it plays, and a line follows the playhead. Click the waveform to hear it. **Reverse** swaps Start and End, and **Loop** turns the loop on and off.

  **Zooming** (v0.31): scroll the mouse wheel over the waveform to zoom in or out around the pointer, and Shift-scroll (or scroll sideways) to move along. **+** zooms in around the marker you last moved, **-** zooms out and **All** shows the whole sample. Zoomed in far enough the wave is drawn as a line through each sample point. A bar under the waveform shows which part you're looking at, an arrow at the edge points to a marker that's out of view, and the footer says how many milliseconds are shown. Marker drags get finer as you zoom in. With **Zero** on (the default, saved with the project), a marker you let go of moves to the nearest point within 5 ms where the wave crosses zero, so the cut doesn't click; markers snapping to slices aren't moved. Letting go of Start plays the sample from there.

While trigs are selected (lock mode), the views show the first selected trig's locks, drawn in the lock colour. Dragging a handle, the FM pad or a sample marker locks that value on every selected trig, the same as turning its knob. Undo takes the whole drag back. The buttons (starting points, Nudge, Reverse, Loop, the Bass and FM Synth settings) don't change in lock mode, since they aren't per-trig.

## Effects

The knob panel has pages, chosen with the tabs at its top right. The selected track's pages (Sound, Filter & FX, EQ, LFO, and Arp on a keyboard machine) are amber and green. The kit's shared pages are blue, and live in the **Mixer** (v0.26, below): Mixer in the track row opens it, and the knob panel then shows the kit's pages, the sends first (Delay, Reverb, Gated, Chorus), then the master chain in the order the sound goes through it (EQ, Comp / Duck, Tape, Circuit, Limiter). Picking a kit page from anywhere opens the mixer, and a track page closes it.

## Mixer

The **Mixer** (v0.26) covers the pads and steps with a strip for each track and the master fader. Each strip has, from the top:

- **the track's EQ** as a small curve (grey when flat). Click it to open the track's EQ page.
- **Pan**: the same knob as on the Sound page.
- **a meter and the track's fader**, -inf to +6 dB. The fader comes after the track's EQ and before its pan and sends, so pulling a track down pulls down its delay and reverb too. It's separate from the sound's Level knob: Level belongs to the sound (it's saved with it and lockable), the fader balances the track in the mix and stays when you load another sound. Double-click a fader for 0 dB.
- **Mute** and **Solo**, the same as under the pads.

The **Master** strip has the master fader (the knob at the top right while the mixer is closed) and the output meter. **Close**, Escape, or picking a track page goes back to the pads and steps.

| Page | Knobs |
|---|---|
| Sound | The machine's eight knobs, plus Drive, Drift, Level, Pan |
| Filter & FX | **Filter** (buttons: Off / Low-pass / Band-pass / High-pass / Ladder / OTA, the two 24 dB filters described under Bass), **Cutoff**, **Resonance**, **Env Amount** and **Env Decay** (a filter envelope fired by each hit; negative amounts sweep down), **Bits** and **Rate Crush** (lo-fi bit-depth and sample-rate reduction), **Tape** (how hard this drum is recorded to tape), and the **Delay**, **Reverb**, **Chorus** and **Gated** send levels |
| EQ (amber) | This track's EQ (v0.26): **Low** and **Low Freq** (a shelf, 30 to 600 Hz), **Mid** and **Mid Freq** (a broad band, 150 Hz to 10 kHz), **High** and **High Freq** (a shelf, 1.5 to 16 kHz), each band ±12 dB. It comes after the filter and before the sends, so the delay and reverb hear it too. A mixer setting: automatable, not lockable per step |
| LFO | One LFO per sound (see below) |
| Delay | **Type** (Digital, Tape or Bucket, below), **Time** (note values synced to the tempo, 1/32 to 1 bar, including dotted and triplet), **Feedback**, **Ping-Pong**, **Low Cut** and **High Cut** (filtering the repeats), a **Character** knob named for the type (Age, Wear or Grit), **Motion**, **Level** |
| Reverb | **Type** (Hall or Plate, below), **Decay** (seconds), **Pre-delay**, **Size**, **Damping**, **Low Cut**, **Age**, **Motion**, **Level** |
| Gated | The gated reverb: **Gate** (how long it stays open), **Release** (how fast it shuts), **Size**, **Tone**, **Low Cut**, **Level** |
| Chorus | **Mode** (Clean, I, II, I+II, Free, below), **Rate** and **Depth** (Clean and Free), **Hiss**, **Level** |
| EQ (blue) | The master EQ (v0.26), first in the master chain, before the compressor: **Low Cut** (Off, or 24 dB per octave from 10 to 300 Hz), a **Low** shelf with its **Low Freq**, two mid bands (**Mid 1** and **Mid 2**, each with its **Freq** and **Width**, narrow to broad) and a **High** shelf with its **High Freq**. A curve under the knobs shows the result |
| Comp / Duck | Master compressor: **Character**, **Threshold**, **Ratio**, **Attack**, **Release**, **Makeup**, **Mix** (parallel compression), with a gain-reduction meter. **Duck** and **Duck Release** push everything except the kick down whenever the kick plays (sidechain pumping) |
| Tape | The tape machine's mixdown: **Drive**, **Bias**, **Head Bump**, **HF Loss**, **Wow**, **Hiss**, **Mix** |
| Circuit | **Circuit**, **Noise** and **Snare Buzz** (see below), and this copy's unit |
| Limiter | The master limiter and loudness meter (v0.24, below): **Limiter** (On or Off), **Release Mode** (Manual or Auto), **True Peak**, **Gain**, **Ceiling**, **Release**, **Clip** |

Everything on the Sound and Filter & FX pages belongs to one sound and can be parameter-locked per step, so you can, for example, send a single hi-hat into the delay, or open the snare's filter on one hit. The Delay, Reverb, Gated, Chorus, Comp / Duck and Tape pages are shared by the whole kit. The compressor does nothing until you lower its Threshold, and Duck is off until you turn it up.

**The delay has three types** (v0.23), picked with the Type buttons. Time, Feedback, Ping-Pong, Low Cut and High Cut do the same job on each; the Character knob changes name and job with the type. Changing type while it repeats crossfades.
- **Digital** is the clean delay of earlier versions. **Motion** moves the repeats a little (up to 0.4 ms, the two sides apart). **Age** goes back to the first digital delays: up to halfway, coarser and coarser gain-ranging converters (14 bits down to 8, so the tails get grainy); past halfway, a lower internal sampling rate and less bandwidth (12 kHz down to 5 kHz).
- **Tape** is a head on a loop of tape. **Motion** is wow, flutter and drift. **Wear** dulls the tape (each pass from 14 kHz down to 3 kHz), saturates it as it records and adds hiss. Time glides slowly, so changing it bends the repeats up or down, as moving a tape echo's speed does.
- **Bucket** is a bucket-brigade line, clocked: the clock sets the delay, so a longer delay runs a slower clock and is darker (the filters around the chip follow it). Up to 300 ms it's one 4,096-stage chip; longer delays chain chips, as long BBD delays did, so they stop getting darker there. A 2:1 compander is around the chip: **Grit** slows its expander (the breathing) and adds the chip's noise and overload. **Motion** wobbles the clock. Changing Time bends the repeats here too.

**The reverb has two types** (v0.23). **Hall** is the 8-line room of earlier versions: big and smooth. **Plate** is built on Jon Dattorro's plate (four input diffusers into a figure-eight tank of two modulated branches, read from fourteen taps): dense and bright from the first moment, the classic on snares. On both, **Motion** slowly moves the reverb's lines so long tails don't ring metallically, and **Age** goes back to the first digital reverbs, as on the Digital delay. Decay is the decay time in seconds on both.

**The chorus** (v0.23) is built like the two-line bucket-brigade chorus of early-80s polysynths. One LFO moves two delay lines, the right one opposite the left; each line has the 12 dB filters around the chip, its soft overload and its hiss, and its output is the dry plus the delayed copy, which is where the sound comes from. Modes:

| Mode | What it does |
|---|---|
| Clean | The chorus of earlier versions, a send. Rate and Depth set it |
| I | 0.513 Hz, the lines sweeping between 1.66 and 5.35 ms: gentle |
| II | 0.863 Hz, the same sweep: deeper and richer |
| I+II | 9.75 Hz between 3.3 and 3.7 ms, both lines moving together (mono): a fast warble |
| Free | The same circuit at your Rate and Depth |

In every mode but Clean, a track's **Chorus** knob (Filter & FX) is a blend rather than a send: as it goes up the track goes through the chorus instead of past it, and at 100% you hear only the chorused track, at about the same level. **Level** is the chorus's wet part (80% is the original's 1:1 mix). **Hiss** is the chips' noise; it's there while the chorus is in use and fades out a second or so after it isn't. A track on its own output keeps its dry there, and its chorused part goes to the main output.

**Gated reverb** is the big 1980s snare: a large, dense room that would ring for seconds, cut off by a gate. Every hit from a track that sends to it opens the gate for the Gate time, so the tail is the same length however hard you hit, and stops dead. It's separate from the normal reverb, so you can gate the snare and toms while everything else sits in a room. Try the snare's Gated send at 40-60% with Gate around 250 ms, or load the factory Gated kit. A track with no Gated send doesn't open the gate.

**Tape** works like a multitrack tape machine, in two places:

- Each track's **Tape** knob (Filter & FX) records that drum onto its own tape track. Turning it up squashes the peaks and brings up the body and tail, so the drum gets denser without getting louder: a hit peaking around -6 dB stays where it was. Highs saturate first, as on tape. It's lockable per step, and an accented or harder hit drives the tape harder.
- Both are subtle on purpose (v0.26): the first half of every tape knob is gentle colour, and the wobble, hiss and dulling only become obvious past halfway. Drive's middle is 6 dB.
- The **Tape** page is the mixdown, after the compressor. **Drive** (0 to 24 dB) saturates the whole mix. **Bias** sets the character for both stages, from clean to fat (more even harmonics). **Head Bump** lifts the low end around 70 Hz, **HF Loss** rolls off the top, **Wow** adds slow and fast pitch wobble, and **Hiss** adds tape noise. **Mix** brings the machine in; at Off it's out of the signal path.

The two work on their own: you can saturate just the kick and snare with no tape on the mix, or run the whole mix through the machine with no track drive.

**Character** morphs the compressor between two designs. **Glue** is a clean VCA bus compressor: it listens to its input, has a firm knee and a low-cut on its detector so the kick doesn't pump everything, and keeps transients punchy. **Smash** is a vintage FET style, after the "all buttons in" trick: it listens to its own output so it grabs and breathes, has a soft knee and a harder ratio, releases more slowly the harder it works, and gets grittier as it compresses. In between, all of these blend, so the middle positions are sounds of their own. The level stays roughly matched as you turn it.

## LFO

Every sound has two LFOs (since v0.38), on the **LFO** page, as on many hardware drum machines. Each can move up to three knobs at once, each with its own depth, and LFO 2 can also move LFO 1's speed and depth. The page shows one LFO at a time: the **LFO 1** and **LFO 2** buttons at its top left switch between them, and a dot on either means that LFO is moving something.

The wave is drawn as it is, two cycles from a hit, with a dot where the LFO is now:

- **Drag the wave** up or down for Depth 1 (the first destination's depth; below the line turns it upside down) and sideways for Phase. Hold Shift for finer moves; double-click to reset both. The faint line behind is the full shape, at 100%.
- **Fade** is the strip under the wave: drag left to fade in after each hit, right to fade out. The wave shows the fade.
- **Wave**, **Rate** and **Mode** are buttons; each wave button shows its shape.
- **Tempo** or **Free**, beside the rates: Tempo keeps the rate in bars and notes; Free swaps the rate buttons for a speed in Hz (0.02 to 40 Hz), the same at any tempo. Drag along it to set the speed; double-click to reset it.
- **Moves:** three rows, each a menu of what it moves and a bar for how far (drag it left for upside down; double-click resets it). Or drag the green **LFO** tab (at the top of the panel) onto any knob on the Sound or Filter & FX page: it goes to the first empty row of the LFO the page shows, and if that row's depth was zero it sets 50% so you hear it at once. A knob an LFO moves wears a green ring on any page: the arc is the range it sweeps, the dot is where it is now. When both LFOs move a knob, their movements add up.

| Setting | What it does |
|---|---|
| Rate | Cycle length, synced to the tempo: 16 bars down to 1/64, with triplets |
| Speed | With Free on: the speed in Hz, free of the tempo |
| Wave | Triangle, Sine, Square, Saw, Exp, Ramp (Exp and Ramp fall from 1 to 0), Random (a new value each cycle) |
| Destination 1 to 3 | Which of the sound's knobs it moves. LFO 2's lists start with LFO 1 Speed and LFO 1 Depth |
| Depth 1 to 3 | How far it moves each one; negative turns it upside down. At 100% it sweeps the whole range of the knob from its centre |
| Fade | Negative fades the LFO in after each hit, positive fades it out, over up to 4 cycles |
| Phase | Where in the cycle it starts when it restarts |
| Mode | **Free** runs continuously, locked to the song position (on Tempo), so playback is the same every time. **Trig** restarts on every hit. **Hold** samples the LFO at each hit and holds that value. **One-shot** restarts on a hit, runs one cycle and stops (an extra envelope). **Half** does the same for half a cycle |

**LFO 2 on LFO 1.** On **LFO 1 Speed**, LFO 2 speeds LFO 1 up and slows it down, up to four times either way at full depth: a wobble that comes and goes. On **LFO 1 Depth** it turns LFO 1 up and down, from nothing to twice as far: movement that swells and fades. The LFO 1 page says when LFO 2 is doing either. While LFO 2 pushes its speed, LFO 1 runs on its own rather than following the song position.

**What follows an LFO during a note.** Knobs on the Filter & FX page move continuously, so an LFO there sweeps during a hit (a filter wobble on an open hat, auto-pan, a rising reverb send). The first knob, every machine's pitch, starts each hit where the LFO is and then keeps moving while the sound rings, so a long tom, a Bridge kick or a sample can wobble or swoop. On Poly and Wave (v0.38) the knobs that move ringing notes (Brightness and Resonance, Position and Warp, and so on) follow the LFOs through a held note or chord too. The drum machines' other Sound-page knobs are read at the moment of each hit, so an LFO there changes the sound from hit to hit (Random in Hold mode on Decay for a humanised feel).

All the LFO settings can be parameter-locked per step, e.g. one step with a faster rate or a different destination: select the step and change them on the page as usual. Locked settings turn teal. Dropping the LFO tab on a knob while steps are selected locks that destination on those steps.

Projects, presets and automation from before v0.38 play as they did: the old LFO is LFO 1 with its first destination, and LFO 2 starts with nothing to move. The one difference is an LFO on a Poly or Wave knob, which now also moves notes that are already ringing.

## Hardware character

**Circuit** (Circuit page, default 50%) sets how much of the machine's hardware you hear:

- each voice saturates slightly, and slightly unevenly, with a softened top end
- component tolerances: every pad is a few cents out and a fraction of a dB different, and its decays a few percent longer or shorter, fixed for this unit
- thermal drift: tuning wanders a few cents over tens of seconds
- power-supply sag: when lots of hits stack up, the kit squashes slightly and pitches dip for a moment
- an output transformer that thickens and saturates the low end

**Noise** adds hiss and a faint 50 Hz mains hum (off by default).

**Snare Buzz** (default 30%): the snare's wires rattle quietly whenever the kick or a tom is hit, in time with the drum that hit it, as they do on a real kit. It follows the hitting drum's level and velocity, and it's silent while the snare is muted.

Every copy of DS-Unit is its own **unit** (shown as e.g. "Unit DS-6419"), with its own tolerances, saved with your project. **Swap Unit** gives you a different one, as if you'd bought another copy of the machine.

Some sounds start with a little reverb. In the demo pattern, one hi-hat and the high rim are locked into the delay.

Note names use the convention where middle C (60) is C3, as in Ableton, Cubase and Reaper. FL Studio labels octaves differently (it calls note 36 C3), but the note numbers are the same.

Velocity changes loudness and brightness on every sound and, depending on the sound, the pitch sweep, the click, the stick and the overtones.

## Sounds and kits

**Sounds & Kits** (above the steps, by Clear Track) opens the browser over the knob panel.

- **Sounds** are one track's machine and all of its knobs (filter, sends, LFO, level and pan included), plus its sample if it uses one. Analog and FM sounds load onto the same kind of drum they came from; sample sounds load onto any track, and carry their audio inside them.
- **Kits** are all sixteen tracks' sounds plus the delay, both reverbs, chorus, compressor and ducking. They leave the Circuit page alone, since that's the machine itself. Nine factory kits are built in: Analog, FM, Hybrid (analog kick, snare, clap and hats; FM toms, rim, cowbell and cymbal), Gated (the analog kit with the snare, toms and clap in the gated reverb), and from v0.19 **Peak Time** (Tri kick and snare, sawtooth clap, gritty hats, glued on the bus), **Deep Room** (a long Bridge kick with plenty of sigh, the Bridge snare), **Warehouse** (an overloaded Tri kick into tape, Close hats pushed hard), **Minimal** (short and dry, Close hats following the tempo, a woody rim into the delay) and **Industrial** (everything clipping).
- Click an entry to load it straight away (a sound also plays), so you can click through them; Undo takes you back. To save, type a name and press Save (a preset with that name is replaced). Delete moves your own presets to the bin.
- Presets are plain files in **Documents/DS-Unit** (Sounds/<Track>, Sounds/Samples and Kits), so you can back them up, share them or sort them into folders yourself. Open folder takes you there.

## Undo

**Undo** and **Redo** (beside Play) or Ctrl+Z and Ctrl+Shift+Z (Cmd on a Mac) cover knob moves, pattern and step edits, mutes and solos, machine switches, starting points and Nudge, preset loads, everything Generate does, and song edits. A drag counts as one step, and so does anything that changes several knobs at once. DAW automation isn't recorded, and loading a sample file isn't undoable (load the previous one again). A recording or a Catch is (v0.32). The history lasts until you reload the project, and survives closing the window.

## Keyboard

**Space** plays and stops (when your DAW is playing, the sequencer follows it instead). **Escape** closes the browser, Generate, Song, Grid, Perform or Notes panel, or the Mixer. While Notes is open, the letter keys play its keyboard (Notes, above). Some DAWs keep the space bar for their own transport; click inside DS-Unit first so it has the keyboard.

Clicking a pad always opens that track's Sound page.

**The master limiter** (v0.24) is the last thing on the main output, after the master level and the output stage. Nothing leaves above **Ceiling**.

- **Gain** pushes the mix into it, up to 18 dB, for a louder, denser master.
- **Ceiling** is where it stops, -1.0 dB to start with. With **True Peak** on (the default) the peaks are found on a 4x oversampled copy, so the peaks between samples (what a converter or a streaming encoder makes of them) stay under it too, and Ceiling reads in dBTP. Spotify asks for -1 dBTP, or -2 for masters louder than -14 LUFS.
- **Release Mode.** **Manual** comes back at the Release time. **Auto** (the default) is program dependent: a brief peak like a kick comes back fast, so it keeps its punch, while limiting that goes on (a held bass, a dense chord) comes back slowly, so it doesn't pump. In Auto, **Release** makes both faster or slower (80 ms is the middle). Either way it holds the gain for a moment before letting go (20 ms in Auto, a quarter of Release up to 20 ms in Manual), so a low bass held over the ceiling comes out clean instead of distorted by the gain moving with each cycle.
- **Clip** is a soft clipper in front of the limiter. It leaves anything 6 dB under the ceiling alone and bends what is above smoothly towards it, shaving the sharpest transients so the limiter works less: clip, then limit. At 100% the clipper does nearly all the work.
- It looks 1.5 ms ahead, so the gain is already down when a peak arrives: no clipped attacks and no clicks. That lookahead (and 6 samples for the true-peak detector) adds 1.6 ms to the latency the plugin reports, whether the limiter is on or off, so your DAW lines everything up.
- New projects start with it on. Projects from before v0.24 open with it off and sound as they did, through the old soft clipper. Kits don't change it.

**The meter** on the Limiter page measures the main output to ITU-R BS.1770 / EBU R128, as other loudness meters do:
- A graph of the last 5 seconds: the level going into the limiter (grey, after Gain and Clip) with the ceiling across it, so you can see how close you are; the gain reduction hanging from the top (amber); and the output's short-term loudness (a line) against your target.
- **Short-term** loudness (the last 3 s) in large type: the one to watch while you set Gain. It turns amber when it goes over the target.
- **Integrated** loudness since you last pressed **Reset**, **Momentary** (the last 400 ms) as a bar with the target marked, the **highest true peak** since Reset, and the most **reduction** over the last second. **Reset** clears all of these and the graph straight away.
- **Target**: -14 (what streaming services play everything at), -9 (loud, with room to breathe) or -6 (club loud). It only draws the line and colours the readings; it doesn't change the sound.

The GR row of the meter at the top of the window shows the compressor's and the limiter's reduction together. Each bounce reports its integrated loudness and true peak when it finishes.

## Separate outputs

Besides the main stereo output, DS-Unit has a stereo output for each track, switched off until your DAW turns it on. A track whose output is on leaves the main mix and comes out of its own; its delay, reverb and chorus sends still go to the shared effects on the main output, and the kick still drives the ducking. Master level, the compressor, the output stage and the limiter apply to the main output only. The separate outputs are delayed by the limiter's 1.6 ms too, so they stay lined up with the main output.

- **Ableton Live**: make a new audio track, set its Audio From to the DS-Unit track, then pick the output (e.g. "Snare") in the second menu.
- **Reaper**: in the plugin window's routing button (top right), enable the extra outputs and route them to new tracks.
- **FL Studio**: in the plugin's wrapper settings, under Processing, give each output its own mixer track.
- **Logic**: add DS-Unit as a Multi-Output instrument, then use the + button on the mixer channel to add the outputs.
- **Cubase**: in the VST Instruments window, activate the outputs.

## Projects

A project is everything the DAW saves with the plugin: patterns, song, every knob, the effects, samples (linked or inside it) and the unit. **Menu** has:

- **New project**: back to how a new copy starts (the demo pattern on pattern 1, default sounds), on the same unit.
- **Open project...** (Ctrl+O) and **Open recent**.
- **Open a demo** (v0.31): three finished projects to learn from. **Sixteen tracks** uses every track (drums, bass, strings, FM plucks, a glassy top line and a choir) in A minor; **Strings and swell** has brass chords that bloom at different rates over slow strings, in D minor; **Arp in key** is an FM electric piano arpeggiating 7th chords from the key over a pad. A demo opens as a new, unsaved project, asking first if yours has changes.
- **Save project** (Ctrl+S) and **Save project as...** (Ctrl+Shift+S). Projects are `.dsproj` files, kept in **Documents/DS-Unit/Projects** unless you choose somewhere else.

The project's name shows next to Menu, with `*` after it once something has changed since it was saved or opened. Moving around the window (pages, the selected track, the size) doesn't count as a change. New, Open and closing the app ask first if there are changes. Opening a project clears Undo.

The **standalone app** always starts with a new project; it doesn't reopen the last session. Its window title shows the project's name. Its Options button only has the audio and MIDI settings; projects are in Menu.

Inside a DAW the DAW still saves and reopens the plugin with its own project, as before. Project files are a way to move a beat between the app and a DAW, or keep versions.

## The window

Drag the bottom-right corner to make the window bigger or smaller (from 75% to 200%); everything scales together, and the size is saved with your project. Hover over a control for a short explanation.

**Button colours.** A button's colour says what it does:

| Colour | Means | Buttons |
|---|---|---|
| Rose edge | opens a panel (lit rose while it's open) | Song, Notes, Grid, Perform, Generate, Sounds & Kits, Mixer |
| Rose, lit | closes the panel it's in, always at the panel's top right | Close |
| Green edge | the transport (lit green while it runs) | Play, Fill, Play from row |
| Red edge, red text | clears or deletes | Clear, Clear Track, Clear Locks, Delete, the sample's Clear |
| Amber | what's selected or switched on | patterns, pages, Follow, modes |
| Blue | the kit's shared pages | the Mixer's sends and master chain |

**Menu** (under the DS-Unit name) has the project commands (above) and:

- **Skin**: Dark or Light. The light skin is a warm off-white case with a deeper amber; the display and LED meters stay dark, like the screen on a piece of hardware. Your choice applies to every project on this computer (it's kept in a small settings file, in `%APPDATA%\DS-Unit` on Windows).
- **Window size**: 75% to 200%, the same as dragging the corner.

## Getting the Windows plugin

### Option A: let GitHub build it (no tools to install)

1. Create a new (private is fine) repository on GitHub and upload this folder's contents to it, including the hidden `.github` folder.
2. GitHub builds it automatically, runs every test, and checks the plugin with pluginval (the standard plugin validator). Open the repository's **Actions** tab, click the latest run, and download **DS-Unit-Windows** from the Artifacts section at the bottom (takes around 15 minutes the first time). A red cross means a test or the validator failed; the run's log says which.

### Option B: build it on your PC

1. Install **Visual Studio 2022 Community** (free). In the installer, tick **Desktop development with C++** (this includes CMake). Also install **Git for Windows**.
2. Open **x64 Native Tools Command Prompt for VS 2022** from the Start menu, go to this folder, and run:

   ```
   cmake -S . -B build -A x64
   cmake --build build --config Release
   ```

   The first run downloads JUCE (the framework) and takes a few minutes.
3. The results are in `build\DrumSynth_artefacts\Release\`.
4. To build and run the tests as well, add `-DDRUMSYNTH_TESTS=ON` to the first command, then run `ctest --test-dir build -C Release --output-on-failure`.

### Installing

Copy the whole `DS-Unit.vst3` folder into `C:\Program Files\Common Files\VST3\`, then rescan plugins in your DAW. It appears as an instrument called DS-Unit by Chris Perkins. (Before v0.26 it was called DrumSynth. DAW projects made with the old name still find it, but remove the old `DrumSynth.vst3` folder so it isn't listed twice.) `DS-Unit.exe` in the `Standalone` folder runs without a DAW. Use its Options button to pick your audio device and a MIDI input.

## Getting the Mac version

The same GitHub build (Option A above) makes the Mac version too, since v0.39: download **DS-Unit-Mac** from the run's Artifacts. It holds `DS-Unit.vst3`, `DS-Unit.component` (the Audio Unit, for Logic and GarageBand) and `DS-Unit.app`, each built for both Apple Silicon and Intel Macs, for macOS 11 or later.

- Copy `DS-Unit.vst3` to `~/Library/Audio/Plug-Ins/VST3/` and `DS-Unit.component` to `~/Library/Audio/Plug-Ins/Components/`. Put the app wherever you like.
- These builds aren't signed with an Apple Developer ID yet, so macOS blocks them the first time. In Terminal, run `xattr -dr com.apple.quarantine` followed by the path of each of the three (drag them onto the Terminal window), or right-click the app and choose Open. Signed and notarised builds, in an installer, need an Apple Developer account and are the next step.
- The first time you record into a Sample track macOS asks whether DS-Unit may use the microphone (it means the audio input).

To build on a Mac yourself: install Xcode's command line tools and CMake, then `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0` and `cmake --build build`.

## The demo version

A free demo builds from the same code (since v0.39), for a "try before you buy" download. It is the whole instrument with three limits:

- **Nothing is saved.** Save project, and saving a sound or a kit, show a short message instead. In a DAW the demo's settings aren't kept with the DAW's project, so it opens fresh each time. Opening projects, sounds, kits and the built-in demos all work.
- **Nothing is exported.** Bounce and the MIDI button are switched off, and a recording made into a Sample track stays in the track without a copy in Recordings.
- **The sound pauses.** Every minute and a half every output is silent for three seconds.

It is called **DS-Unit Demo** everywhere (its files, the window title, a DAW's plugin list, a DEMO tag under the name) and has its own plugin code, so it installs beside the full version and a DAW project made with one never opens the other. **Menu > About the demo** lists the limits.

The GitHub workflow builds it alongside the full version: download **DS-Unit-Demo-Windows** and **DS-Unit-Demo-Mac** from a run's Artifacts. To build it yourself, add `-DDSUNIT_DEMO=ON` to the first cmake command.

## The standalone app's audio settings

**Options** (top left of the app's window) opens **Audio and MIDI settings**, where you pick the driver type, the device, the sample rate and the buffer size. The Options menu also shows what the app is running at, for example "DirectSound: 48.0 kHz, 512 samples".

Since v0.39 the app follows the sample rate Windows has set for your interface (Sound settings, or the interface's own control panel) when the driver type is **DirectSound** or **Windows Audio**. Those two let an app ask for any rate and convert behind its back when it differs from the device's, which costs CPU and can cause dropouts. The app checks at startup and every few seconds, and changes its own rate to match when the system's rate, the device or the driver type changes. A rate you then pick by hand in the settings stays until one of those changes again. On the Mac, and with the other driver types, the system already keeps the two in step.

If you hear dropouts, also try a bigger buffer (512 samples is a safe start), or the **Windows Audio (Low Latency Mode)** driver type, which talks to the interface at its own rate with a small buffer.

## Using it

The header has an amber **display** and **LED meters**:

- The display shows whatever you last changed (from a knob, a parameter lock, or your DAW's automation), with the sound or effect it belongs to, plus the pattern (with a queued pattern shown as "PTN 01>03"), whether the sequencer is playing, stopped or following the DAW, and the tempo.
- The meters show the output level of the left and right channels, with a peak-hold LED, and the compressor's gain reduction lighting up from the right.
- With **Circuit** turned up, all the LEDs dim very slightly when the power supply sags under big stacks of hits, as on real hardware.

- Click a pad to select a sound and hear it. Its knobs and its sequencer track appear underneath. Right-click a pad to mute its track.
- Drag knobs and bars up and down. Double-click to reset. Click a knob's value to type an exact number.
- Pads flash whenever a sound plays, from the sequencer or from MIDI.

## The sequencer

It follows your DAW: press play in the DAW and the sequencer plays in time with it, wherever the playhead is. When the DAW is stopped (or in the standalone app), the **Play** button runs it on its own clock at the **Tempo** shown. You can also still play the sounds from MIDI notes alongside the sequencer.

**Trigs.** Click a step to add or remove a trig. **Shift+click** a step to accent it (a bar appears along its top). Each track has up to 64 steps; the 1-16 ... 49-64 buttons switch pages, and **Follow** turns pages with the playhead.

**Copying 16 steps.** With no trig selected, the row under the steps has three buttons that follow the page shown. **Copy 1-16** copies the track's 16 steps on that page, with their notes, chords, locks and timing. **Paste onto 1-16** puts them over the page shown. **Copy to 17-32** copies the page straight onto the next 16 and takes you there, so a one-bar part becomes two bars you can then vary. The track (and the pattern, if it has to) grows to take what you paste, and each is one Undo step. They work the same with the Notes panel open, for melodies.

**Editing a trig.** Right-click a trig (Shift+right-click to select several). The trig row appears:

| Control | What it does |
|---|---|
| Accent | Accents the trig: louder, brighter and driven harder into the circuit. The **Accent** bar at the top sets how strong accents are (50% is about +3.5 dB) |
| Velocity | How hard the trig hits (1-127) |
| Micro | Nudges the trig early or late, in 1/384ths of a bar (24 = one step) |
| Condition | When the trig plays (see below) |
| Retrig, rate, Length, Fade | Repeats the hit at the chosen rate for the chosen length, with the velocity fading down (negative) or building up (positive) |
| Clear Locks | Removes this trig's parameter locks |
| Done | Leaves trig editing |

While trigs are selected, the knob panel turns teal: **turning a knob locks that value to those trigs only** (a parameter lock). Locked knobs show in teal, unlocked ones in grey; double-click a knob to remove its lock. Trigs with locks show a teal dot.

**Trig conditions**:

| Condition | Plays when |
|---|---|
| Fill / Not Fill | Fill is held / isn't held |
| Pre / Not Pre | The last condition evaluated on this track was true / false |
| Nei / Not Nei | The last condition on the track to the left (the neighbour) was true / false |
| 1st / Not 1st | It is / isn't the first time round since you pressed play or changed pattern |
| 1% ... 99% | That probability |
| A:B | On loop A of every B loops, e.g. 2:4 plays on the 2nd, 6th, 10th... time round |

**Mute and solo.** The **M** and **S** buttons under each pad mute or solo its track (right-clicking a pad also mutes). While any track is soloed, only soloed tracks play. Tracks you can't hear are dimmed. Muting a track silences it at once, cutting off anything it is still playing, and its trigs stay quiet until you unmute. You can still play any sound from MIDI or by clicking its pad. A song row's mutes only stop that row's trigs, so a cymbal from the row before rings out.

**Tracks.** Each track has its own **Track length** (1-64, for polymeters) and speed (**1/8x** to **2x**). Making a track longer than the pattern also makes the pattern that long, so a 64-step track gives a four-bar pattern. **Clear Track** empties it.

**Patterns.** 16 patterns per instance, each with its own **Swing** (50-80%) and **Pattern length**. The pattern length is how long the pattern lasts before a queued change or the next song row. You can set it shorter than the tracks, and they then start again from step 1 at the next song row or pattern change. Click a pattern number to switch: when stopped it changes immediately; while playing it waits until the end of the current pattern (the button flashes while queued). MIDI program changes 1-16 also switch patterns. **Copy / Paste / Clear** work on the whole pattern.

**Fill** is momentary: hold it with the mouse, or automate the Fill parameter from your DAW.

Pattern 1 starts with a demo groove showing conditions, retrigs, locks and swing. Hold Fill to hear the tom fill and snare roll.

Everything (patterns, the song, mutes, knob settings and samples) is saved with your DAW project.

## Generate

**Generate** (above the steps) opens a panel with four tools. Everything writes into the current pattern, and each click is one Undo step, so you can click until something grabs you and Undo back if not. **This track** / **Whole pattern** at the top decides whether Style, Mutate and Humanise touch only the selected track or all of them.

- **Style** writes a pattern in one of eight styles: Techno, House, Electro, Breaks, Hip Hop, Garage, Jungle and Afro. Each click gives a different take. **Density** decides how many of the optional hits come in. **Variation** adds trigs with conditions (50%, 1:2, Not 1st and so on), so the pattern changes from loop to loop, plus a few quiet extras; on 2- and 4-bar patterns it also makes a fill at the end. Writing the whole pattern also sets its length and the style's swing, and adds a fill that plays while you hold **Fill**. It writes trigs only; your sounds stay as they are.
- **Euclidean** spreads a number of **Hits** as evenly as possible over **Steps** (which becomes the track's length) and **Rotate** turns it round. It changes as you drag, on the selected track; the ring shows the result. Trigs that stay keep their level and locks.
- **Mutate** makes a variation of what's there: hits move a step, drop out, change level or become conditional, and a few quiet ones appear. Strong hits on the beat stay put unless **Amount** is very high, and empty tracks stay empty.
- **Humanise** nudges levels (**Velocity**) and timing (**Timing**, as micro timing) a little. The kick drifts half as far as the rest. It adds up if you click it again.

## Song

**Song** (left of the pattern numbers) opens the song arranger. A song is a list of rows; each row plays one pattern a number of times, and the small track buttons mute tracks for that row (lit means muted), so you can build intros and breakdowns from the same pattern.

- Each row lasts its pattern's **Pattern length** times the repeats. A row whose pattern has a track longer than that shows its length in amber, and **Fit lengths** (top of the panel) sets each such pattern to its longest track in one go.
- **Song mode on** makes the rows decide what plays; the Song button stays lit while it's on. Off, patterns play as you pick them, as before. While the song plays, the pattern numbers show which one is playing and you edit that one, but clicking another doesn't switch.
- In your DAW, the song starts at bar 1 of the DAW's timeline and follows the playhead, so you can jump around, loop a section or bounce the whole song. In the standalone app, Play starts from row 1; double-click a row (or select it and press **Play from row**) to start there.
- Drag a row's **Pattern** and **times** boxes to change them. **Add row** adds the current pattern after the selected row; **Duplicate**, **Delete**, **Move up** and **Move down** work on the selected row.
- **Loop** plays the song again after the last row; off, it goes quiet after the last row.
- The song's length and running time are shown beside its title. Tempo changes belong in the DAW's tempo track.

## Perform

**Perform** (in the track row) opens eight macro knobs that move the whole kit at once, for playing live or for automating from the DAW. Nothing is changed for good: put a knob back to off (double-click it, or press **All off**) and the kit is as it was.

| Knob | What it does |
|---|---|
| Filter | A 24 dB filter on the whole mix: low-pass to the left of centre, high-pass to the right |
| Decay | Every decay at once, from a quarter to four times as long (from the next hit) |
| Tune | Every track's pitch, an octave either way, while sounds ring |
| Drive | Adds drive on every track |
| Crush | Bit and sample-rate crushing on every track |
| Delay, Reverb | Send every track into the delay or the reverb |
| Tape | More of the master tape machine, driven harder |

## Grid

**Grid** (in the track row) shows every track's steps for one page at once, the way a DAW's drum editor does. Click a step to add or remove a trig (as one undo step); click a track's name to select it. Brighter cells are louder trigs; the playheads move across while it plays.

## MIDI out

**MIDI** (in the pattern row, by Copy) gives you the current pattern as a MIDI file. Drag it into your DAW and drop it on a track; or click it to save the file in Documents/DS-Unit/MIDI. The sequencer runs offline to write it, so trig conditions, micro timing, retrigs, swing and accents come out exactly as they play. A pattern that changes from loop to loop (conditions, tracks of different lengths or speeds) is written as four loops; otherwise as one. Each track writes to its own channel (track 1 on channel 1, and so on), so the file plays back into DS-Unit as it was. A hit is a C3 (60). A sample writes its Root note, moved by any Tune lock on the step. A track on the Bass or FM Synth writes its notes instead (from its Note locks, or the knob), each held until just before the track's next note, so the file plays the line back through the Bass. Glide doesn't travel in a MIDI file.

## Bounce

**Bounce** (v0.24, in the pattern row, by MIDI) renders audio to a WAV file. Click it and pick:

- **The pattern as a loop**, once, 2, 4 or 8 times. The loop is seamless: one pass plays first and isn't kept, so the delay and reverb tails from its end come round into its start, and it loops in your DAW without a gap or a jump. The file is tagged with its tempo and length in beats, so DAWs that read the tag (and DS-Unit's own Sample machine) know what it is.
- **The song**, from its first row to its last, then on until its tails have died away (at most 20 s more).

It renders offline, in the background, with every knob, lock, sample and setting as they are now. That includes the effects, the unit's character, the limiter and the Perform knobs. It uses the session's sample rate and the current tempo, as 24-bit stereo. The latency is taken out, so the file starts exactly on the downbeat. The button shows how far it has got; click it again to cancel. It takes a fraction of the time the music lasts (around a quarter, more with a busy kit), and you can keep playing while it works.

Files go to **Documents/DS-Unit/Bounces**, named after the pattern or song, its length and tempo; the folder opens when it's done. Then drag the Bounce button into your DAW to drop the last file on a track.

Bounce is the main mix. For separate tracks, use the separate outputs above and record them in your DAW.

## Recording

On the Sample machine, **Resample** records into that track's sample, from the **audio input** (v0.32), the main mix, or one track on its own. The take replaces the track's sample, is saved inside the project, and a copy goes into **Documents/DS-Unit/Recordings** as a WAV file. A take is one Undo step (v0.32), so a bad one is one click from gone.

**From** chooses the source. **Start** and **Stop** choose when the take begins and ends:

| Start | The take starts |
|---|---|
| Auto | While playing, at the next bar line, so loops come out in time. When stopped, with the next sound (clicking a pad, or the input reaching the level) |
| On sound | When the level passes **Level**, keeping 50 ms from just before, so the attack isn't cut |
| At once | When you press Record |

| Stop | The take ends |
|---|---|
| After length | After the **Length** (1 beat to 4 bars) |
| On silence | Once the sound has stayed below the level for the **Gap** (0.1 to 3 s). For one-shots, single words and single synth notes |
| When I stop | When you press Stop |

A take is 30 seconds at most. While waiting, the button reads **Cancel**. While recording it reads **Stop**, which keeps what's been recorded so far.

**The audio input.** In the standalone app it's your audio interface's input: choose the device and channels in **Options**. With DirectSound or Windows Audio, the app keeps the input closed until something needs it: the recording page set to Audio input opens it, and closes it again a few seconds after you leave. An input you choose yourself in Options stays open until you quit, and DS-Unit remembers it for the recording page next time. So Options may show the input as none when you open it; choose it there or just open the recording page. With ASIO the input is left as you set it. Running an input beside the output all the time made some drivers glitch, DirectSound especially with USB headphones, where the input and output keep separate clocks. In a DAW it's DS-Unit's side-chain input:

- **Ableton Live**: in DS-Unit's device, switch on **Sidechain** and choose the track to record from in **Audio From**.
- **Cubase**: route an audio track's output, or a send, to DS-Unit's side-chain input.
- **Reaper**: send the audio to DS-Unit's track, then in the plugin's pin connector (the I/O button) connect those channels to DS-Unit's input.
- Other DAWs: anything that can send audio to an instrument's side-chain input works. FL Studio generally can't send audio into an instrument plugin: use the standalone app, or record in FL and drop the file on a pad.

With **Audio input** chosen, a second row has the input's controls:

- **Left**, **Right** or **Both**: which channel to record. Left for a mic or guitar in input 1, Both for a stereo synth. Samples in DS-Unit are mono, so Both mixes the two.
- **Gain** (-24 to +36 dB), and a meter with a line at the level. Set the gain so the loudest part reaches the top without turning red.
- **Monitor** plays the input through DS-Unit's output. It starts off. With a mic, use headphones, or it will howl.
- **Low cut** takes out rumble and handling thumps below 40 Hz. For a mic, not for a bass synth.
- **Catch** keeps what just came into the input, even if you weren't recording: the last passage with sound in it, back to a pause of 2 seconds, up to 30 seconds ago. Sing or play something you like, then press Catch. (In the standalone app it reaches back as far as when you opened the recording page, since the input is closed before that.)

Takes from the input, and any take that isn't a loop from the bar line, are tidied: trimmed to the sound (10 ms before it, until it's 60 dB below its peak), faded in and out over a few milliseconds so they never click, and levelled so the loudest point is -1 dB. A loop recorded from the bar line for its full length keeps every frame, so it stays in time.

**Root note (v0.32).** Every sample has a **Root**, shown beside its name: the note it plays at its own pitch. Keys on the track's MIDI channel, the on-screen keyboard and the Notes panel all play relative to it, so a sung note or a synth note plays in tune across the keyboard. After a take from the input, DS-Unit finds the note it plays (by the YIN method, over the steady part of the sound) and sets the Root. If the note is 5 cents or more off, it sets **Fine** to put it in tune. A drum hit, a noise or a phrase that moves between notes gives no note, and the Root stays on C3. **Find** does the same for any sample. Drag the Root bar to set it yourself; double-click for C3. The Root is saved with the project and in sample sounds. Samples from before v0.32 are on C3, as they always played.

- One track on its own means its own sound after its level and pan, without the shared effects. The main mix is what you hear, effects and all.
- Resample a whole groove into one track and chop it with Start, End and Loop, or layer a kick and clap into one hit, then build it up again.

## Project layout

| Folder | What's in it |
|---|---|
| `dsp/` | The sound engine and sequencer. Plain C++, no JUCE: `Cores.h` (the analog sounds), `CircuitDrums.h` (the Tri and Bridge kick and snare), `Bass.h` (the Bass synth), `FmSynth.h` (the FM Synth), `Poly.h` (Poly), `Wave.h` and `WaveTable.h` (Wave and its tables), `Arp.h` (its arpeggiator's note order), `Ladder.h` (the transistor ladder and OTA cascade filters), `FmDrums.h` (the FM voicings), `SampleCore.h` (sample playback, slices and Sync), `Slicer.h` (finding hits, grids), `Stretch.h` (time stretching), `Voice.h` (oversampling, retrigger, drive, filter, circuit stage, crusher), `Effects.h` (the Digital delay, the Hall reverb, gated reverb, the Clean chorus, Glue/Smash compressor, ducker), `Spaces.h` (the Plate reverb, the Tape and Bucket delays and the BBD chorus), `Tape.h` (the tape tracks and tape machine), `Character.h` (tolerances, drift, supply sag, transformer, noise), `Lfo.h`, `Kit.h` (sound list, knobs, notes, mixer, sends), `Sequencer.h` (patterns, songs, timing, conditions, retrigs, locks), `Generate.h` (styles, Euclidean, Mutate, Humanise), `Migrate.h` (converting older projects), `DemoPattern.h` |
| `src/` | The JUCE plugin: processor (parameters, MIDI, resampling), editor (`PluginEditor.cpp`: layout, steps and trigs, pages; `Components.cpp`: look, pads, step buttons, display, meters; `MachineViews.cpp`: the envelope, scope, FM and sample views; `Browser.cpp`: the sounds and kits browser and knobs), `Panels.cpp` (the Generate and Song panels), `ModPanels.cpp` (the LFO and Arp pages, and choice buttons), `Workflow.cpp` (Grid, Perform, MIDI out), `Presets` (sounds and kits), `Undo` and `SampleBank` (loading samples, saving them with the project, handing them to the audio thread), `WaveBank` (Wave's User tables, the same way), `Projects` (New, Open, Save and their questions), `StandaloneApp.cpp` (the standalone app's window), `AppInfo.h` (the product name and its folders, in one place) |
| `tools/` | `render_kit.cpp` renders the kit to WAV files; `test_sequencer.cpp` checks the sequencer's timing and conditions; `test_fx.cpp` checks the effects (timing, decay, stability, locks, accents, CPU) and renders effect demos; `render_character.cpp` renders loudness-matched Circuit and Character comparisons; `test_lfo.cpp` checks the LFO (sync, modes, fade, destinations, locks) and renders an LFO demo; `render_analog.cpp` renders the analog kit's before-and-after, velocity, snare buzz and choke comparisons; `render_fm_rework.cpp` renders and measures the v0.11 and v0.12 FM drums side by side (attack and body brightness, overtones); `render_fm.cpp` renders every FM starting point, before-and-after comparisons and FM demos, and prints each sound's level, length and brightness; `test_sample.cpp` checks the Sample machine (pitch, length, reverse, loop, envelope, aliasing, CPU, slicing, time stretching) and renders slicing and stretching demos; `test_circuits.cpp` checks the Tri and Bridge machines, Grit, the Close oscillators, the clap's Shape, the rim's Circuit model, tom glide and the decay tolerance against the behaviour the circuit analyses describe; `test_ladder.cpp` checks the ladder filter against its circuit equations integrated finely, and compares Huovilainen's model; `test_ota.cpp` checks the OTA cascade against its circuit equations integrated finely (tuning, self-oscillation, harmonics, its even harmonics, cost); `test_arp.cpp` checks the arpeggiator (orders, chords, Custom chords, octaves, grid and swing, gate and legato, the rhythm row's rests, accents and length, keys, latch, Trig rate, how it ends); `test_bass.cpp` checks the Bass (pitch, the six waves, drive, resonance, contours, glide, legato, key release, no clicks, MIDI keys in the kit, cost) and the Filter page's Ladder; `test_reference.cpp` measures every synthesised machine and compares it with `tests/reference_sounds.txt`, so no sound changes by accident (run it with `--update` after a deliberate change, and say what changed) |
| `tests/` | Headless checks on the processor, and the reference sounds. With `-DDRUMSYNTH_TESTS=ON`, `ctest` runs everything |
| `third_party/signalsmith/` | Signalsmith Stretch and Signalsmith Linear, the time-stretching library and its FFTs (MIT licence), copied unchanged |

To add or change a knob, edit the machine's entry in `dsp/Kit.h` and its core in `dsp/Cores.h`. The plugin's parameters and interface are built from that list.

## Technical notes

- Each sound runs at 176.4 kHz or more (4x at 44.1 and 48 kHz, 2x at 88.2 and 96 kHz, as it is from 176.4 kHz) and is filtered back down, so pitch sweeps, distortion and the metallic oscillators stay clean. The filter's delay (about 0.3 ms) is reported to the DAW, which compensates for it.
- CPU (v0.19): a typical techno pattern at 48 kHz costs about half what it did in v0.18, and about 40% at 96 kHz, with no change to the sound (every machine measures the same to within -70 dB). The voices use a sine table and fast, accurate tanh and exp2, silent tracks cost almost nothing, and each track's knob values are worked out once per block unless an LFO is moving them.
- Saving the project no longer makes the audio thread wait while the patterns (about 2 MB) are copied.
- Hits land on the exact sample the DAW sends them.
- Knob values are read when a hit starts, as on an analog drum machine; Drive, Level and Pan respond continuously, and so does pitch when an LFO moves it.
- Signal path per sound: generator, drive, filter, circuit stage and tape track (all at 4x oversampling), then the crusher, level and pan, then post-fader sends. Master: dry mix plus effect returns, ducking (everything but the kick), compressor, tape machine, master level, soft clipper.
- The tape machine's saturation runs at 4x with antiderivative anti-aliasing; its delay (3 ms plus a little for the oversampling filters) is applied to the dry path too, so partial Mix doesn't comb-filter. Engaging or disengaging it fades over 20 ms.
- A gentle soft clipper on the master output stops stacked hits from hard-clipping.
- The Hall reverb is an 8-line feedback delay network with input diffusion; the Digital delay's repeats are filtered and gently saturated, so even 100% feedback stays bounded. The Plate, the Tape and Bucket delays and the BBD chorus are in `Spaces.h`; `tools/test_spaces.cpp` checks the chorus's rates, sweeps, stereo and mono modes and hiss; Hall and Plate's decay times, levels, density, stability, crossfading and cost; and each delay type's timing, level, stability, the Bucket getting darker as it gets longer, Tape's pitch bend, crossfading and cost. `tools/render_spaces.cpp` renders a loop through each delay and reverb type and a bass line through each chorus mode, to listen to.
- `tools/test_loudness.cpp` checks the meter against EBU Tech 3341's cases: a 1 kHz tone at -23 dBFS reads -23.0 LUFS (at 44.1, 48 and 96 kHz), the two gates, the windows, the K weighting, and a true peak of 0 dBTP read from samples at -3 dBFS. It checks that True Peak keeps the peaks between samples under the ceiling (measured with a 32x reconstruction), that Auto comes back faster than Manual after a brief peak and slower after long limiting, and that Clip takes work off the limiter and leaves quiet material alone.
- The master limiter holds each sample's needed gain at its lowest across the lookahead, then averages it over the same length, so the gain is down exactly by the time the peak arrives. `tools/test_fx.cpp` checks that nothing passes the ceiling with 12 dB pushed in, that a sudden 20 dB jump is caught without a click, that Release sets the recovery, and that Off is the signal untouched, only delayed. The processor test bounces a pattern and checks that it is exactly the pattern's length, tagged, and the same, sample for sample in time and to 0.1 dB in level, as playing it live with the latency taken out. It also checks that the loop is seamless, that the song runs to its end and its tails, and that a cancelled bounce leaves nothing behind.
- The FM Synth's operators run at the voice's oversampled rate with 32-bit integer phase, as an FM chip's accumulators do; feedback uses the average of the operator's last two outputs, which keeps it stable at full. `tools/test_fmsynth.cpp` checks pitch; that Brightness, velocity, Pluck and Sustain move the spectrum as they should; that whole-number ratios stay harmonic and 1.41 does not; that Feedback gives saw-like and square-like (odd-only) spectra; that every algorithm is stable at full Feedback and Brightness and within 6 dB of the others; and that Vintage changes the sound but not the level. In the kit it checks chords on a trig, keys released one by one, stealing past six notes without clicks, and cost. `tools/render_fmsynth.cpp` renders each starting point as a short phrase, the E.Piano in Clean and Vintage, and a Feedback sweep.
- The FM voices use a sine table rather than the maths library's sine, so six-operator hats stay cheap at 4x oversampling. With every track on FM and ringing at once, the kit uses about a quarter of one CPU core.
- Time stretching uses [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch). Copies are rendered offline on their own thread, a quarter of a second after the tempo or Tune stops moving; a 2-second loop takes about 30 ms. The loop is treated as circular (its end is put before its start while stretching) and the seam is crossfaded over 30 ms, so a stretched loop repeats without a click.
- Stop means silence: when the sequencer stops (the Play button, the space bar or the DAW's transport), every sound fades out over 8 ms and the delay, reverbs and chorus are emptied, so nothing plays out or echoes on. Pads still play as soon as you've stopped. MIDI All Sound Off and All Notes Off do the same.
- Changes in v0.39: a free demo version built from the same code (see The demo version); the standalone app follows the audio interface's sample rate on Windows (see The standalone app's audio settings); a MIDI keyboard plays the selected track in the standalone app with no setup, and newly connected keyboards open by themselves; Live record keeps the length of held notes and chords on Poly and Wave (see Notes); a tied step can carry its own Hold; and a Mac build (VST3, Audio Unit and app) from the same GitHub workflow.
- Changes in v0.38: two LFOs per track, each moving up to three knobs with its own depth; LFO 2 can move LFO 1's speed and depth; a Free speed in Hz besides the tempo rates; and on Poly and Wave the LFOs keep moving held notes (see LFO). Steps can now lock up to 64 knobs per sound (32 before), for the new LFO knobs. Projects from earlier versions open with their locks and chords as they were.
- Changes in v0.37: a new machine, Wave, a wavetable synth for notes, chords and glitchy drum hits (see Wave). Sound presets of the keyboard machines (Bass, FM Synth, Poly, Wave) now keep their track settings too. Before, a saved Poly sound came back with the track's current layers instead of its own.
- Changes in v0.36: fixed choosing an audio input in the standalone app, broken in v0.35. Picking an input in Options flipped back to none after a moment, and the recording page then opened the default input instead of yours, so there was nothing to record. Closing the input had also switched off its channels, so later choices came with none. Now an input you choose in Options stays chosen (with its first two channels on if none were), DS-Unit only closes an input it opened itself for the recording page, and it remembers the one you use. ASIO is left alone, since it runs input and output on one clock. A new test drives all of this with a fake sound card that has separate input and output devices, like DirectSound.
- Changes in v0.35: the standalone app opens the audio input only while you record from it (the recording page set to Audio input, or a take from the input running), and closes it about three seconds after you leave that page. From v0.32 to v0.34 it was open all the time, and with DirectSound, particularly with USB headphones, the separate input and output clocks drifted and the sound glitched at any buffer size. The input you choose in Options is remembered while it's closed. The plugin in a DAW is unchanged.
- Changes in v0.34: buttons are coloured by what they do. A rose edge opens a panel (Song, Notes, Grid, Perform, Generate, Sounds & Kits, Mixer), lit rose while it's open, and every panel's Close is lit rose at its top right (the Mixer's has moved up from the bottom of the master strip). A green edge is the transport (Play, Fill, Play from row), lit green while it runs. A red edge and red text clear or delete. Amber still means selected or switched on, and blue the kit's pages. With no trig selected, the row under the steps has Copy 1-16, Paste onto 1-16 and Copy to 17-32 (they follow the page shown): copy 16 steps of a track with their notes, chords, locks and timing, paste them onto another 16, or copy them straight onto the next 16. The track grows to take them, and each is one Undo step.
- Changes in v0.33: about half the processor use while playing, with the sound unchanged. Tracks only work through the voices that are sounding (they used to run every machine's voice to check), the vibrato, pulse-width, Ensemble, chorus and LFO sines come from a table, and a Poly layer mixed out entirely isn't worked out. The audio thread no longer asks for memory when several trigs land in one block, which on Windows could cause a dropout. The step buttons only redraw when they change. A test checks the audio thread never allocates memory, and ProcessorTest --bench measures the processor use of a 512-sample block.
- Changes in v0.32: recording from the audio input (the standalone app's input, or a side-chain input in a DAW) into a Sample track, with Start (Auto, On sound, At once) and Stop (After length, On silence, When I stop) for every source, a level, a gap, channel choice, gain, a meter, Monitor, Low cut and Catch; takes are tidied and one Undo step; every sample has a Root note, found from the sound after an input take or with Find, with Fine set to put it in tune; MIDI out writes a sample's notes from its Root. The plugin now has one input bus, a side-chain, off until your DAW routes audio to it. One new source file: dsp/Pitch.h.
- Changes in v0.31: zooming in the sample view (wheel, Shift-wheel, +, - and All), with Zero snapping markers to zero crossings and Start auditioning when you let go; Poly's Brightness, Resonance, Swell and Ensemble move held notes; three demo projects in Menu; a quick-start guide for testers. **The parameter layout is now fixed for future versions**: the Machine parameter has 40 slots (unused ones read "(none yet)"), and Chord, the FM algorithm and Poly's layer waves have room to grow, so new machines and choices won't move a DAW's automation again. This changes once more how a DAW's existing automation of Machine, Chord or FM Algorithm maps (saved projects themselves open as they were). Two new source files: src/Demos.h and src/Demos.cpp.
- Changes in v0.30.1: Poly is in the machine menu (v0.30 left it out). A test now checks every track's menu lists every machine it has.
- Changes in v0.30: Poly, an eight-note analogue polysynth on every track: two detuned layers per note, a high-pass and a resonant low-pass with its own envelope, Swell, delayed vibrato, pitch bend with glide, and a stereo string-machine Ensemble. MIDI channel pressure, polyphonic aftertouch and pitch bend now reach the track on their channel (Poly uses them). Every track's machine menu has one more entry at the end, so a DAW's automation of a Machine parameter spreads across the longer list. One new source file each in dsp and tools: dsp/Poly.h and tools/test_poly.cpp.
- Changes in v0.29: chords on a step (up to six notes on the FM Synth), entered by playing keys together or Shift-clicking the lane, named on the steps, carried on by Tie, written to MIDI out. Two new Chord choices built from the project's key and scale, Triad in key and 7th in key. Projects are saved in a new layout with room for the chords (older projects open as they were). The Chord setting has two more choices at the end, so a DAW's automation of it spreads across the longer list.
- Changes in v0.28: the Notes panel, for putting melodies into the steps: a key and 39 scales (saved with the project), In key, a lane of notes over the steps, a keyboard (on screen, the computer's keys or MIDI), and Hold step + key, Step record (with Rest and Tie) and Live record. Steps show their notes. Ties (new) play legato on the Bass and FM Synth. The track row's page buttons are a little narrower to make room for the Notes button. Two new source files: dsp/Scales.h and src/Keys.cpp.
- Changes in v0.27: sixteen tracks, numbered 1 to 16 (a fifth Sample track, and one more separate output), and every track can play every machine, the Bass and FM Synth included. Each track keeps its machines in their old order, so saved projects sound as they did; only your DAW's automation of a Machine parameter spreads across the longer list. MIDI in is now one channel per track (it used to be the General MIDI drum notes, and channels 2 to 5 for the utility tracks), with an optional Auto channel 16. MIDI out writes each track on its own channel. Tracks are named by their number and sound, and you can name them yourself.
- Changes in v0.26.1: the Comp / Duck and Limiter meters move again at every window size. At any size but 100% they only updated when you changed page.
- Changes in v0.26: renamed DS-Unit (DAW projects made with DrumSynth still find it; your Documents/DrumSynth folder keeps being used until you rename it DS-Unit yourself). A Mixer with a fader, pan, meter, mute and solo for each track, which also holds the kit's effect pages in signal order. The track EQ page has its curve beside the knobs, and the master EQ smaller knobs and a bigger curve. every track has an EQ (low shelf, mid, high shelf), and the master chain starts with a fuller EQ (low cut, two shelves, two mid bands with width), each with a curve. The tape is subtler: the knobs are rescaled so their first half is gentle and the defaults are lower, so a project that uses tape will sound a little less taped than before. A looping sample with Hold at Inf now stops looping (it decays) when you let go of its pad or its MIDI note ends, and when an unlooped song ends, so it can't drone on after everything else has stopped. The Song panel flags rows that cut a long track short, with a Fit lengths button. Lengthening a track past the pattern length (by dragging Track length, changing its speed, Euclidean, generating a track, or slicing to steps) now takes the pattern length with it. Before, a 64-step track in a 16-step pattern only ever played its first bar in song mode and when switching patterns. Mute now cuts off what the track is playing (a 3 ms fade) instead of letting it ring. A step 1 trig nudged early plays on the downbeat when Play is pressed, a song row starts or a pattern change lands (it used to be lost), and the next loop's step 1 no longer sneaks in just before a song row or pattern change. A bounced loop's first pass now counts as its first, so trigs marked 1st (and A:B) play where they should.
- Changes in v0.25: projects (New, Open, Open recent, Save, Save as) in Menu, with the name and a change marker next to it; the standalone app starts with a new project each time and asks before closing with changes; in lock mode the machine views' handles, pad and markers lock the selected trigs; the limiter page's Reset clears every reading and the graph at once; shorter tooltips. Project files are the same data the DAW saves, so a `.dsproj` and a DAW session hold the same thing.
- Changes in v0.24: the limiter's Auto release, True Peak and Clip, and the loudness meter (short-term, integrated, momentary, true peak) on the Limiter page; Bounce (a pattern as a seamless loop, or the song, to a WAV file); the master limiter (its own page; on in new projects, off in older ones, so they sound as they did); the reported latency is 1.6 ms longer (the limiter's lookahead and true-peak detector, on or off), and the separate outputs are delayed to match. The FM Synth machine on the utility tracks (four operators, six algorithms shown as pictures, up to six notes, chords from a trig or a key, Clean or Vintage). Utility tracks gain a machine at the end of their list, so saved projects keep their choices and no existing sound changes. Three track settings are new (Algorithm, Attack, Character), named "FM" in your DAW's automation list. The display now names the arp's and the keyboard machines' settings by their track rather than as Master.
- Changes in v0.23: the delay has three types (Digital, Tape, Bucket) with Character and Motion knobs; the reverb has two (Hall, Plate) with Age and Motion; the chorus is a two-line bucket-brigade chorus with modes I, II, I+II and Free, Hiss, and a blend instead of a send. Projects and kits from earlier versions keep the old chorus (Clean), the Digital delay and the Hall reverb with Motion off, so they sound as they did, with one exception: the reverb's Decay now always takes effect (before, it only did when Size had been moved too). New projects start on chorus mode I, the Digital delay and the Hall reverb, with Motion at 30%. Also: no brand or model names in the plugin (the kick and snare machines are Tri and Bridge, the hats' and cymbal's models Wide and Close; two factory kits are renamed Peak Time and Deep Room).
- Changes in v0.22: the LFO and Arp pages are drawn rather than knobs (the wave you drag, the notes and rhythm row you click); the LFO tab drags onto knobs, and the knobs it moves show a ring; choices with a few options (Filter type, the hats', cymbal's and rim's Model) are buttons. The arp gains a rhythm row (rests, accents, length) and a Custom chord. Everything underneath is the same parameters, so projects, presets, locks and automation carry on as before; the new arp settings start with every step playing, no accents, 16 steps.
- Changes in v0.21: the Bass's OTA model, with a Ladder / OTA switch that keeps the line playing; OTA on every track's Filter page. Utility tracks gain a machine at the end of their list (Bass OTA), so saved projects keep their choices, and no existing sound changes. If your DAW automates a track's Filter type, the automation's values now spread across six choices.
- Changes in v0.20: the Bass's arpeggiator (the Arp page). Pattern changes (song rows and queued patterns) now land exactly on the boundary. Before, at most tempos the outgoing pattern took the incoming one's first trig, so a new row's downbeat played the old pattern's step 1. A queued pattern now also starts from its own first step when its length differs from the one it follows. Also: a Clear button on the Sample machine; the Bass machine on the utility tracks, played from Note locks or MIDI channels 2 to 5; Ladder on every track's Filter page; MIDI out writes Bass lines pitched. Utility tracks gain a machine at the end of their list, so saved projects keep their choices, and no existing sound changes. If your DAW automates a track's Filter type, the automation's values now spread across five choices instead of four.
- The Bass costs about 2.3% of one CPU core while it sounds (one voice, at 48 kHz). The ladder alone is about 1% (one solve a sample, two when the cutoff is high enough that the waveform moves a long way between samples).
- Changes in v0.19: the Tri and Bridge kick and snare machines (circuit models); Grit and Model on the hats, cymbal and cowbell, Shape on the clap and Model on the rim (all off in older projects, so they sound as they did); tom glide (older projects' toms change slightly); decay tolerances on the Circuit page; an LFO on pitch now moves it while sounds ring; Perform, Grid and MIDI out; five new factory kits; lower CPU; latency reported to the DAW; the tests and pluginval run on every build.
- Changes in v0.18.1: Stop silences everything at once instead of letting samples and effect tails play out.
- Changes in v0.18: time stretching (Sync's Stretch mode), and Sync no longer needs slice mode. Older projects open with Sync in Beats mode, as before.
- Changes in v0.17.1: a loop's length in beats now comes from its file's tag, its name or its hits instead of a guess from its length, with /2 and x2 to correct it. Samples already in projects keep the length they had.
- Changes in v0.17: four utility tracks (notes 60 to 63, and four more separate outputs). The window is wider; projects that saved a window size open at that scale, so you may want to pick a size from the Menu. Older projects open with the utility tracks empty.
- Changes in v0.16: beat slicing. Older projects open with slice mode off; their samples are sliced on load, ready if you turn it on.
- Changes in v0.15.2: the knob panel's tabs are colour-coded (track pages amber, kit pages blue).
- Changes in v0.15.1: switching machines no longer resets the knobs of the machine you come back to.
- Changes in v0.15: older projects open as before, with the Tape knobs at zero and the tape machine's Mix off. Saved sounds and kits load with the tape at its defaults.
- Changes in v0.14: older projects open as before, with song mode off and the Gated sends at zero. Saved sounds and kits from v0.13 load with the gated reverb at its defaults.
- Changes in v0.13: no changes to the sound; older projects open as before.
- Changes in v0.12: the FM kick and toms have new knobs (Body, Body Time, and Grit or Glide), so projects that use them will sound different; pick a starting point to reset them. The FM snare keeps its knobs but sounds different.
- Changes in v0.10: older projects keep their sounds' settings. New knobs open at zero (rim Snap, clap Room and Hands, hat Tick, cymbal Ping and Shimmer) or at their shortest (hat Choke), the closest to how they sounded; the toms' last two knobs, Click Tone and Wave, become Skin and Modes. Snare Buzz starts at 30% in older projects too: turn it off on the Circuit page for the old behaviour.
- Changes in v0.9: projects saved by v0.7 or v0.8 that use FM keep FM selected, but its knobs now mean different things, so those tracks will sound different; pick a starting point to reset them. Their analog snares open with Crack and Rattle at 0, the closest to how they sounded; new snares start at the new defaults.
- Samples play inside the same 4x oversampled voice as the synthesised sounds, with 4-point interpolation, so pitching a sample up two octaves doesn't alias. Hits that are already playing keep their sample when you load a new one, and memory is never allocated or freed on the audio thread.
- Samples kept in the project are stored as 24-bit FLAC (or WAV for sample rates FLAC can't hold).
- Pattern formats: v0.7 and v0.8 hold 32 lockable knobs per sound, with the eight machine knobs first, so v0.7 projects open in v0.8 as they are. Projects saved by v0.3 to v0.6 are converted automatically when loaded: knob settings, locks and LFO destinations all move to their new places, and the tracks start on the Analog machine. Patterns from v0.2 don't load (knob settings do).
- Built with JUCE 8 (free Starter licence covers this), the VST3 SDK (MIT licence) and Signalsmith Stretch (MIT licence; `third_party/signalsmith/`).
- The display font is DotGothic16, bundled inside the plugin under the SIL Open Font License (`assets/fonts/OFL.txt`).
