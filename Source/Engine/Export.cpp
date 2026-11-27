#include "Export.h"
#include "ExportDsp.h"
#include "Mp3Writer.h"

namespace carrageenan
{

juce::String formatExtension (ExportSettings::Format f)
{
    return (f == ExportSettings::Format::mp3_192 || f == ExportSettings::Format::mp3_320) ? ".mp3" : ".wav";
}

ExportReport exportStems (Engine& engine, const ExportSettings& s, std::function<bool (double, const juce::String&)> progress)
{
    ExportReport report;
    double startBeat = 0.0, endBeat = 0.0;
    struct Stem { int id; juce::String name; };
    std::vector<Stem> stems;
    {
        juce::ScopedLock sl (engine.lock);
        endBeat = engine.songEndBeats();
        bool anySolo = false;
        for (auto& t : engine.tracks) anySolo = anySolo || t->solo;
        for (auto& t : engine.tracks)
            if (! t->mute && (! anySolo || t->solo) && engine.hasContentToRender (*t))
                stems.push_back ({ t->id, t->name });
    }
    if (s.loopOnly) { startBeat = engine.loopStart.load(); endBeat = engine.loopEnd.load(); }
    if (s.bars > 0) endBeat = startBeat + s.bars * 4.0;
    if (stems.empty() || endBeat <= startBeat + 0.01)
    {
        report.message = "There are no unmuted tracks with anything on them to export.";
        return report;
    }

    auto folder = s.file;
    folder.createDirectory();
    const auto song = juce::File::createLegalFileName (engine.projectName);
    float loudestDb = -200.0f;
    juce::StringArray written;
    for (size_t i = 0; i < stems.size(); ++i)
    {
        const double base = (double) i / (double) stems.size(), span = 1.0 / (double) stems.size();
        const auto label = "Stem " + juce::String ((int) i + 1) + " of " + juce::String ((int) stems.size()) + ": " + stems[i].name;
        juce::AudioBuffer<float> audio;
        if (! engine.renderOffline (startBeat, endBeat, s.bars > 0 ? 0.0 : s.tailSeconds, audio,
                                    [&] (double p) { return progress ? progress (base + p * span * 0.9, label) : true; },
                                    stems[i].id, false))
        {
            report.message = "Export cancelled.";
            return report;
        }
        loudestDb = juce::jmax (loudestDb, juce::Decibels::gainToDecibels (audio.getMagnitude (0, audio.getNumSamples()), -200.0f));
        const auto file = folder.getChildFile (song + " - " + juce::String ((int) i + 1).paddedLeft ('0', 2) + " "
                                               + juce::File::createLegalFileName (stems[i].name) + ".wav");
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> os (file.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto writer = os ? wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (engine.getSampleRate()).withNumChannels (2)
                                                       .withBitsPerSample (32).withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint))
                         : nullptr;
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()))
        {
            report.message = "Couldn't write " + file.getFullPathName();
            return report;
        }
        written.add (file.getFileName());
    }
    if (progress) progress (1.0, "Done");
    report.ok = true;
    juce::String m;
    m << "Saved " << (int) written.size() << " stems to\n" << folder.getFullPathName() << "\n\n"
      << "All start at the same point and are the same length - put them all at bar 1 in any DAW and they "
      << "add back up to your mix (faders, pan and sidechain included).\n\n"
      << "Format: 32-bit float WAV, " << (int) engine.getSampleRate() << " Hz, " << juce::String (engine.bpm.load(), 0) << " BPM.";
    if (loudestDb > 0.0f)
        m << "\n\nThe loudest stem peaks at +" << juce::String (loudestDb, 1) << " dB. Float WAV keeps that safe, "
          << "but if someone needs 24-bit files, turn that track down a little first.";
    report.message = m;
    return report;
}

ExportReport exportSong (Engine& engine, const ExportSettings& s, std::function<bool (double, const juce::String&)> progress)
{
    ExportReport report;
    double startBeat = 0.0, endBeat = 0.0;
    {
        juce::ScopedLock sl (engine.lock);
        endBeat = engine.songEndBeats();
    }
    if (s.loopOnly)
    {
        startBeat = engine.loopStart.load();
        endBeat = engine.loopEnd.load();
    }
    if (s.bars > 0)
        endBeat = startBeat + s.bars * 4.0;
    if (endBeat <= startBeat + 0.01)
    {
        report.message = "There's nothing to export yet - add a clip or turn on a step pattern first.";
        return report;
    }

    // 1. Render (60% of the progress bar)
    juce::AudioBuffer<float> audio;
    const bool finished = engine.renderOffline (startBeat, endBeat, s.bars > 0 ? 0.0 : s.tailSeconds, audio,
                                                [&] (double p) { return progress ? progress (p * 0.6, "Rendering...") : true; });
    if (! finished)
    {
        report.message = "Export cancelled.";
        return report;
    }
    double rate = engine.getSampleRate();

    const bool mp3 = s.format == ExportSettings::Format::mp3_192 || s.format == ExportSettings::Format::mp3_320;
    if (mp3 && ! (std::abs (rate - 44100.0) < 1 || std::abs (rate - 48000.0) < 1))
    {
        if (progress) progress (0.62, "Converting sample rate...");
        audio = dsp::resample (audio, rate, 48000.0);
        rate = 48000.0;
    }

    // 2. Make it safe: hit the loudness target and never go over the ceiling
    if (progress && ! progress (0.65, "Checking loudness and peaks...")) { report.message = "Export cancelled."; return report; }
    // MP3 encoding can add up to ~1 dB of overshoot, so leave a little extra room.
    const float ceiling = mp3 ? juce::jmin (s.ceilingDb, -1.0f) - 0.3f : s.ceilingDb;
    auto result = dsp::makeSafe (audio, rate, s.normalise, s.targetLufs, ceiling);

    // 3. Write
    if (progress && ! progress (0.85, "Writing file...")) { report.message = "Export cancelled."; return report; }
    auto file = s.file.withFileExtension (formatExtension (s.format));
    file.getParentDirectory().createDirectory();

    if (mp3)
    {
        std::string err;
        const int kbps = s.format == ExportSettings::Format::mp3_320 ? 320 : 192;
        juce::Random rng;
        dsp::addTpdfDither16 (audio, rng);
        file.deleteFile();
        if (! writeMp3File (file.getFullPathName().toWideCharPointer(), audio.getReadPointer (0), audio.getReadPointer (1),
                            audio.getNumSamples(), (int) rate, kbps, err))
        {
            report.message = "MP3 export failed: " + juce::String (err);
            return report;
        }
    }
    else
    {
        const int bits = s.format == ExportSettings::Format::wav16 ? 16 : 24;
        if (bits == 16)
        {
            juce::Random rng;
            dsp::addTpdfDither16 (audio, rng);
        }
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> os (file.createOutputStream().release());
        if (os == nullptr)
        {
            report.message = "Couldn't write to " + file.getFullPathName();
            return report;
        }
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (bits));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()))
        {
            report.message = "Couldn't write the WAV file.";
            return report;
        }
    }

    if (progress) progress (1.0, "Done");
    report.ok = true;
    juce::String m;
    m << "Saved " << file.getFileName() << "\n\n"
      << "Loudness: " << juce::String (result.loudnessAfter, 1) << " LUFS";
    if (s.normalise)
        m << " (target " << juce::String (s.targetLufs, 1) << ")";
    m << "\nTrue peak: " << juce::String (result.peakAfterDb, 1) << " dBTP (ceiling " << juce::String (ceiling, 1) << ")";
    if (result.peakBeforeDb > 0.0f)
        m << "\nYour mix peaked at +" << juce::String (result.peakBeforeDb, 1) << " dB - it would have clipped. Fixed.";
    if (result.maxReductionDb > 6.0f)
        m << "\nThe limiter had to work hard (" << juce::String (result.maxReductionDb, 1)
          << " dB). Turning a few tracks down will sound cleaner.";
    report.message = m;
    return report;
}

} // namespace carrageenan
