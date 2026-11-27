# Plugin check: what Carrageenan can load on this laptop

Checked 24 November 2026 by reading the plugin files in:
- `C:\Program Files\Common Files\VST3`
- `C:\Program Files\VSTPlugins`
- `C:\Program Files\Steinberg\VstPlugins`
- `C:\Program Files (x86)\VSTPlugins`
- `C:\Program Files\Native Instruments\VSTPlugins 32/64 bit`

For each plugin the check confirmed the format, that it's 64-bit, and that it has the VST3
entry point. These are Windows files, so they couldn't actually be *opened* here. The real
test is **Plugins > Scan for VST3 plugins** in Carrageenan.

## ✅ Will load: VST3, 64-bit

| Plugin | What it is | Why it matters for Carrageenan |
|---|---|---|
| **Reason Rack Plugin** | Your Reason devices inside other DAWs | Your Reason instruments, effects and Combinator patches (such as *Too Dark Park VOX*) can be used in Carrageenan. It needs your Reason licence, so check it opens **offline** before a trip. |
| **u-he Repro-1** | Monophonic analog-style synth | Ideal for EBM, industrial and darkwave basslines and leads. |
| **u-he Podolski** | Free virtual-analog synth | Pads, arps, synthpop. |
| **u-he TripleCheese** | Free synth | Odd, metallic and cold tones (industrial, darkwave). |
| **iZotope Vocal Doubler** 1.2 | Vocal thickener | Doubles for rap ad-libs and darkwave vocals. |
| **Acon Digital Multiply** 1.3.1 | Chorus | Darkwave bass and clean guitar. |
| **ADSR Sample Manager** 1.7.4 | Sample browser | Finding drum hits and loops. |
| **MeldaProduction**, about 105 plugins | Everything from amps to vocoders | See the highlights below. |

### Melda highlights for your genres
- **Guitar and bass:** MGuitarArchitect, MAmp, MTurboAmp, MCabinet (speaker cabinet), MBassador
- **Industrial and EBM:** MVocoder, MBitFun, MWaveFolder, MWaveShaper, MSaturator, MPolySaturator, MWobbler, MRingModulator
- **Drums:** MDrumReplacer, MDrumEnhancer, MDrumLeveler
- **Vocals:** MAutoPitch (pitch correction), MHarmonizerMB, MDoubleTracker
- **Space:** MTurboReverb, MConvolutionEZ, MTurboDelay, MSpectralDelay
- **Mixing and mastering:** MCompressor, MLimiterX, MLoudnessAnalyzer, MAutoEqualizer
- **Tools:** MTuner, MSuperLooper, MRhythmizer, MNotepad

**Two Melda notes:**
- Melda installs *every* plugin, licensed or not. Ones you haven't bought, and that aren't in the
  free bundle, run in demo mode (for example, they go quiet now and then).
- Skip the multi-channel versions (**MXXX6in6out, MXXX6out, MSuperLooper16out,
  MSuperLooper16in16out**). Carrageenan tracks are stereo, so use the normal versions.

## ❌ Won't load
| What | Why | What to do |
|---|---|---|
| ADSR Sample Manager **VST2** (`VSTPlugins\…dll`, plus a 32-bit copy in `Program Files (x86)`) | Carrageenan hosts VST3 only. Steinberg no longer licenses VST2 to new programs. | Nothing: the VST3 version above works. |
| iZotope Vocal Doubler **VST2** (`Steinberg\VstPlugins`) | VST2 | Nothing: the VST3 version works. |
| **Native Instruments** (Komplete Elements 7, Maschine 1.6 installers on F:) | Not installed: both NI plugin folders are empty. Those 2011-era versions also predate VST3. | If you want NI sounds, install current versions through **Native Access**, which provides VST3. |
| **Stutter Edit** (installer on F:) | That old release is VST2/RTAS only | No fix for that version. |
| **Graillon 2.7** and **IVGI2** (zips on F:) | Downloaded but not installed | Install them. Current downloads of both include a VST3 version, so they'll then appear in Carrageenan. |

## Also noticed
- **ASIO4ALL** is installed. Without an audio interface, choosing it in **Audio setup** can give
  lower latency than Windows Audio on the laptop's built-in sound.
