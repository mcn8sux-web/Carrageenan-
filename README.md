# Carrageenan

A custom DAW for the Carrageenan project. It's built for a fresh idea and a new band
direction: metal, EBM, industrial, synthpop, darkwave and hip-hop. The aim is to get ideas
down simply, without Reason's technical bloat.

It runs on a Windows laptop, at home or on the road. It records audio, hosts your VST3
instruments and effects, and exports WAV and MP3 files that can't clip.

Version 0.7, made for personal use. Older `.carryon` songs still open.

---

## Getting the program (no programming needed)

GitHub builds `Carrageenan.exe` for you automatically.

1. Make a free account at github.com, then click **New repository**. Name it `carrageenan`,
   choose **Private**, and click **Create repository**.
2. On the new repository page, click **uploading an existing file**. Drag in **everything in this
   folder** (`CMakeLists.txt`, `README.md`, `Source`, `Resources`, `Tests`, `SETUP`), then click
   **Commit changes**.
3. Add the build recipe. Click **Add file > Create new file**. In the name box, type
   `.github/workflows/build-windows.yml` (the slashes create the folders). Open
   `SETUP\build-windows.yml` in Notepad, copy everything, paste it into the page, then click
   **Commit changes**.
4. Open the **Actions** tab. A build called *Build Carrageenan for Windows* starts on its own
   and takes about 15–20 minutes. A green tick means it worked.
5. Click the finished build. Under **Artifacts**, download **Carrageenan-Windows**, unzip it,
   and double-click `Carrageenan.exe`.
   - The first time, Windows SmartScreen may say "Windows protected your PC". The program
     isn't code-signed. Click **More info > Run anyway**.

When the code changes, upload the changed files the same way and a new build starts.

---

## Quick start

1. **Pick a starting point.** The first screen offers song templates: Empty song, Quick idea,
   Hip-hop beat, Metal band, Post-metal / Doom, EBM, Industrial, Synthpop, Darkwave and
   Remix (acapella + stems). Each one sets up tracks, built-in instruments, effects and a
   drum pattern.
2. **Press Space** to play. Tap **A W S E D F T G Y H U J K** on your laptop keyboard to play
   notes on the selected track. **Z/X** change the octave and **C/V** change velocity.
   A USB MIDI keyboard also works; just plug it in.
3. **Set up audio:** click the device box (top right), then choose **Travelling – laptop only**
   or **At home – audio interface**. The window shows your delay in milliseconds.
4. **Add your VST3 plugins:** go to **Plugins > Scan for VST3 plugins**. Carrageenan looks in
   `C:\Program Files\Common Files\VST3`. Add more folders under **Plugins > Plugin folders**.
5. **Export:** click **Export** (or press Ctrl+E). Choose WAV or MP3 and a loudness level,
   and optionally tick **Beat tape** to also get 8, 12 and 16-bar versions.

### The four views

| View | What it's for |
|---|---|
| **Arrange** | Your tracks and clips on a timeline. Drag clips to move them. **Double-click** an instrument lane to make a MIDI clip, and double-click a clip to edit its notes. **Drop audio files** (WAV/AIFF/FLAC/OGG/MP3) or **.mid** files in. Dropping several files at once (stems) gives each its own track. Click the ruler to move the playhead, and **Shift-drag** the ruler to set the loop. |
| **Mixer** | Volume, pan, mute and solo, the **instrument slot** and **effect slots** (click a slot to open, bypass, replace, move or remove it), level meters, and a master clip light. |
| **Piano roll** | Click to add notes (drag to make them longer), drag to move, and right-click or double-click to delete. Includes snap, quantize, velocity and clip length. |
| **Steps** | The step sequencer for the selected instrument track: drums, a bass/lead line, or an arpeggiator (see below). |

### Recording
- **Audio:** press **R** on a track header to arm it. Use the **...** menu on the track to
  pick its input (*Record from*), then press **Rec** or the **R** key. Turn on **In** to hear
  yourself, and wear headphones to avoid feedback. Takes are shifted automatically to
  make up for your sound card's delay.
- **MIDI:** arm an instrument track, then play the laptop keys or a MIDI keyboard while
  recording. A MIDI clip appears when you stop.

### Keyboard shortcuts
| Key | Action |
|---|---|
| Space | Play / stop |
| R | Record |
| L | Loop on/off |
| Home / Enter | Go to start |
| Ctrl+Z / Ctrl+Y | Undo / redo |
| Delete | Delete the selected clip or note |
| Ctrl+S | Save |
| Ctrl+Shift+S | Save new version |
| Ctrl+O | Open |
| Ctrl+E | Export |
| A–K | Play notes |
| Z / X | Octave down / up |
| C / V | Velocity down / up |

### Tuner (guitar & bass)
- Click **Tuner** (top left of Arrange), press **Ctrl+T**, or use a track's **... > Tuner**.
- Choose **Guitar** or **Bass** and a tuning:
  - **Guitar:** standard, Eb, drop D, D standard, drop C and drop B; on 7-string, B standard and
    drop A; on 8-string, F# standard.
  - **Bass:** 4-string standard, Eb, drop D, D standard and drop C; 5-string B standard and
    drop A; 6-string B standard.
- Play one open string at a time. The tuner finds the nearest string, shows how many cents
  sharp or flat it is, and turns green when it's within 3 cents. Click a string to lock onto it
  when you're way out of tune.
- It listens to the selected track's input. You can pick a different input in the tuner, mute
  the speakers while tuning, and change the A4 reference (430–450 Hz). It works down to a
  6-string bass's low B.

### Sidechain ducking (the EBM pump)
- In the **Mixer**, click **Duck: off** under a track's effects, or use **... > Sidechain / duck**
  on the track. Then choose **Duck when this plays** and pick the source, usually the drums or a kick track.
- **Amount** sets how far it dips: 25%, 50% (classic EBM pump), 75% or 100% (full gate).
  **Release** sets how quickly it swells back: 60 ms is tight, 150 ms pumps, 500 ms is a slow swell.
- It follows how loud the source plays, so it works at any level.
- A **muted** source still triggers it. Make a kick track, mute it, and use it as a silent
  pump for pads and bass.
- The EBM, Industrial, Synthpop and Darkwave templates already have the bass and pad ducking
  to the drums.

### Freeze (save CPU and battery)
- On a track's **...** menu, choose **Freeze**. Carrageenan renders the track, including its
  effects and sidechain, to audio and stops running its plugins. Heavy amp sims and synths
  then cost almost nothing.
- The fader, pan, mute and solo still work on a frozen track.
- Choose **Unfreeze** to edit it again. Frozen audio is kept in the song's `Audio\Frozen` folder,
  and freezing can be undone.

### Stems (for collaborators)
- **Export > Format > Stems** writes every unmuted track as its own WAV into a folder you pick,
  named like `Song - 01 Drums.wav`.
- The stems all start at the same point and are the same length. They're exactly as loud as
  in your mix, so when someone puts them all at bar 1 they add back up to your mix.
- They're 32-bit float WAV, so they can't clip. The range options (loop or first 8/12/16 bars)
  apply to stems too.

### Step sequencer (drums, bass lines, arpeggiator)
Open **Steps** with an instrument track selected. Pick what the track does at the top:
- **Drums:** six rows of 16 steps (General MIDI notes, so most drum plugins work).
  Right-click or Shift-click a step for an **accent**. Each row has its own **length**: a 12-step
  hat row against 16-step kicks drifts in and out of phase, a classic industrial trick.
- **Notes:** a bass or lead line, one note per step, shown on a 2-octave grid shaded by the song
  key. With **Key lock** on, every note lands in the key, and if you change the song key later
  the line follows. **Oct -/+** moves the whole line.
- **Arp:** the arpeggiator. Hold a chord on the keyboard (or the laptop keys), or draw chords in a
  MIDI clip on the same track, and it plays them in the rhythm of the top row. Choose the order
  (up, down, up-down, random, as played, or whole chords), speed (1/8, 1/16, 1/16 triplets,
  1/32) and 1-4 octaves. It runs even when the song is stopped, so you can jam with it.

The lane under the grid sets more per step: **Accent**, **Roll** (2-4 fast hits inside one step,
for snare rolls and stutters), **Chance** (the step only sometimes plays, but always the same way
each time, so exports and freezes match), and for notes **Length** and **Slide** (the note holds
into the next one, so mono synths glide, like an acid line).

**Patterns A, B and Fill:** each track has three. "Bars play" says which one each bar uses, for
example `AAAB` or `AAAF` for a fill every fourth bar. **Copy...** copies a pattern to another
slot so you can make a variation, and can nudge all steps left or right.

**Genre presets...** has starting points for EBM, industrial, synthpop, darkwave, metal and
hip-hop: beats, basslines (rolling 16ths, offbeat, octave, acid with slides, gallop) and arps.
Lines are written in the song key. The electronic song templates use them too.

### Song key and the key check
The **key button** in the top bar (it shows `Em`, for example) sets the song key. It can also
work it out from the notes you've written. With a key set:
- The **piano roll** shades in-key rows lighter and the key note amber. Any note outside the
  key gets a **red "!" mark**, and a red button shows how many there are. One click fixes them all
  (each moves to the nearest in-key note). **Key lock** makes new notes snap into the key.
- The **step sequencer** shows the key on its note grid and keeps lines in it.
- Drum tracks are left alone (their notes pick drum sounds, not pitches).

### Remixes: tempo finder
When you drop audio in, Carrageenan also finds its **tempo** and where its beats and bars
fall. The clip shows it, e.g. `93.5 BPM`.
- If it differs from your song, you can **set the song to its tempo**, or **stretch the audio**
  to your song's tempo (the pitch stays the same). Either way it moves the clip so its first
  "1" lands on a bar line, so it's in time straight away. Stems dropped together move together.
- Any tempo can be counted at half or double speed (a 76 BPM hip-hop beat feels like 152 with
  fast hats). Carrageenan says both, and when stretching it picks whichever is closer to your
  song, so a 174 BPM drum & bass loop in a 90 BPM song is treated as 87.
- Right-click a clip > **Tempo** to detect again, set the song tempo (or half / double), stretch
  it to the song, line it up with the bars, or put it back to its original speed.
- It needs a beat to work from: drums, a bassline or a strummed guitar. A lone acapella often
  has no steady beat, so detect the tempo from the instrumental or the full song it came from.
- Stretching more than about 20% starts to sound processed, especially on vocals.

### Remixes: key and tuning of acapellas and stems
When you drop audio in (or use Import), Carrageenan listens to it and works out its **key** and
whether it's **in standard tuning** (A440). Old records and vinyl rips are often 20-40 cents
off, which makes a remix sound wrong even in the right key. The result shows on the clip, e.g.
`F# minor, tuned 30 cents flat`.
- If it doesn't match your song, it says by how much and offers to **shift the audio** (keeping
  its speed), **change the song key** instead, or leave it. Stems dropped together are shifted
  together.
- Right-click a clip > **Key and pitch** to detect again, match the song key, fix the tuning,
  shift by any number of semitones, or go back to the original.
- Shifting is done once, in the background, so it costs nothing during playback. It's accurate
  to about a cent. Like any pitch shifter, big shifts (more than 3 or 4 semitones) start to
  change the character of a voice.
- Detection is most reliable on a single voice, bass or instrument. On a full mix it's right
  most of the time but can mix up a minor key and its relative major (E minor and G major use
  the same notes). When it isn't sure it shows both, and you have the final say.

### Undo
- **Ctrl+Z** undoes and **Ctrl+Y** (or Ctrl+Shift+Z) redoes. The **Undo** and **Redo** buttons
  are at the top, and the File menu shows what will be undone.
- Undo covers clips, notes, step patterns, tracks, mixer moves, tempo, the song key, clip pitch shifts, and adding, removing
  or replacing plugins. A removed plugin comes back with all its settings.
- One drag or one slider move counts as one undo step. Up to 100 steps are kept.
- Starting a new song or opening one clears the history. Plugins' own knob changes are
  handled inside each plugin, not by Carrageenan's undo.

### Songs and versions
- Songs are kept in **Documents\Carrageenan Projects\<song name>\**. Each folder holds an
  `Audio` folder and one or more `.carrageenan` files.
- **Save new version** (Ctrl+Shift+S) writes `Song v2.carrageenan`, `v3` and so on. Versions share
  the same audio files, so they take almost no space, unlike saving full copies of a song.
- Carrageenan autosaves every 2 minutes to `autosave.carrageenan`, saves when you close it, and
  opens your last song when you start it again.

### Safe export
Every export goes through these steps:
1. **Loudness:** the song is set to your target (−14 LUFS for streaming, −11 loud,
   −9 very loud, or left alone), measured to the broadcast standard (ITU-R BS.1770 / EBU R128).
2. **True-peak limiter at −1 dBTP:** it checks between samples as well as on them, so the
   file can't clip, even after a phone or streaming site re-encodes it.
3. **A report:** the final loudness and peak, and whether your mix would have clipped
   without these steps.

MP3s use the encoder built into Windows, so nothing extra is needed.

---

## Your plugins
`PLUGIN-CHECK.md` lists which plugins on this laptop Carrageenan can load. In short: all your
VST3s work (Reason Rack Plugin, u-he, Melda, iZotope, Acon, ADSR), and so do 64-bit VST2s.

### VST2 plugins
Carrageenan loads VST2 plugins (`.dll` files) as well as VST3.
- **Plugins > Plugin folders...** has a second list for VST2 folders. The usual ones
  (`C:\Program Files\VSTPlugins`, `C:\Program Files\Steinberg\VstPlugins` and the Native
  Instruments 64-bit folder) are added for you. Then use **Plugins > Scan**.
- VST2s show up in the plugin menus with **(VST2)** after the name. If a plugin is installed
  as both VST2 and VST3, only the VST3 is listed. It's the newer, better-behaved version.
- **Only 64-bit VST2s work.** Plugins in `Program Files (x86)` are 32-bit, and a 64-bit
  program can't load them. If a scan lists a plugin as failed, look for a 64-bit or VST3
  version from its maker.
- Songs remember which version a track used, so a song made with a VST2 keeps using it.

About the licence: Steinberg stopped licensing VST2 to new programs in 2018. Carrageenan uses
**FST**, an independent, open-source (GPLv3) re-creation of the VST2 interface, so no
Steinberg code is involved. That's fine for your own use. If you ever wanted to *sell*
Carrageenan, VST2 support would need a second look (and the ASIO and JUCE licences too).
If the build server can't download FST, the program is built with VST3 only; `BUILD-INFO.txt`
in the download says which you have.

## Moving from Reason
- Carrageenan can't open `.reason` files. In Reason, export each song's mixer channels as WAV
  stems, then drop them all onto Carrageenan's Arrange view at once. Each stem gets its own track.
- The **Reason Rack Plugin** is already installed on this laptop. It's a VST3, so your Reason
  devices and Combinator patches can run inside Carrageenan.

## Not in yet
- Trimming, splitting or fading audio clips
- Automation lanes (drawing filter sweeps over time)
- Songs that change tempo partway through (the tempo finder assumes one steady tempo)
- Count-in before recording
- Comping of vocal takes (in the design mockup)

## Built-in instruments and effects
- **Instruments:** Simple Synth, Seq Bass (saw + sub), Simple Keys (FM), Pad, and Drum Machine
  (808-ish / Industrial / 80s kits).
- **Effects:** EQ, Compressor, Reverb, tempo-synced Delay (with ping-pong), Chorus,
  Distortion, Bitcrusher and Limiter.

## Building programs yourself: Build It
`tools/BuildIt` (also on your Desktop as **Build It**) turns C/C++ code into a Windows program.
Drag a project folder, a GitHub .zip, a .sln or some .c/.cpp files onto **Build It.bat**, or
double-click it and paste a GitHub address. It installs Microsoft's free compiler the first time
if needed, builds a release version and puts the .exe in **Built Programs** on the Desktop.
Dropping the Carrageenan folder on it builds Carrageenan.exe the same way GitHub does.
See `tools/BuildIt/README.txt`.

## For developers
Building it yourself needs Visual Studio 2022 or newer (with "Desktop development with C++") and
CMake 3.22 or later:
```
cmake -S . -B build -A x64 -DCARRAGEENAN_BUILD_TESTS=ON
cmake --build build --config Release
```
- JUCE 8 is downloaded automatically. Pass `-DCARRAGEENAN_JUCE_DIR=...` to use a local copy.
- For ASIO, download Steinberg's ASIO SDK and pass `-DCARRAGEENAN_ASIO_SDK_COMMON=<sdk>\common`.
- Pitch shifting uses Signalsmith Stretch 1.4.0 and Signalsmith Linear 0.6.4 (both MIT), downloaded
  automatically. Pass `-DCARRAGEENAN_STRETCH_DIR=... -DCARRAGEENAN_LINEAR_DIR=...` to use local copies.
- For VST2, clone https://git.iem.at/zmoelnig/FST.git, check out commit `647af06`, and pass
  `-DCARRAGEENAN_FST_DIR=<folder>`. The build makes a copy of its header with the speaker list
  sized the way JUCE expects. The tests then build a tiny VST2 synth and load it.
- `Source/Engine` holds the audio engine, built-in plugins and export. `Source/UI` holds the
  interface.
- `Tests/` contains headless tests for the export maths and the engine.

**Licences:** this is personal software built on JUCE (AGPLv3 for free use) and the VST3 SDK
(MIT). Builds with ASIO use Steinberg's ASIO SDK under GPLv3, and VST2 builds use FST (GPLv3). Pitch shifting uses Signalsmith Stretch (MIT). That's all fine for private
use. Sharing or selling the program would mean following those licences or buying a JUCE
licence.
