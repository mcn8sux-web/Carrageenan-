#pragma once
#include "Engine.h"

namespace carrageenan
{

struct ExportSettings
{
    enum class Format { wav16, wav24, mp3_192, mp3_320 };
    Format format = Format::wav24;
    bool normalise = true;
    double targetLufs = -14.0;     // streaming level; -9 to -11 is "loud"
    float ceilingDb = -1.0f;       // true-peak ceiling, so nothing ever clips
    bool loopOnly = false;         // export just the loop region
    int bars = 0;                  // >0: export only the first N bars (8/12/16-bar beat versions)
    double tailSeconds = 2.0;      // reverb / delay tails after the last note
    juce::File file;
};

struct ExportReport
{
    bool ok = false;
    juce::String message;
};

// Writes every (unmuted) track as its own 32-bit float WAV into s.file (a folder), all lined
// up from the same start and exactly as loud as in the mix, so they sum back to the mix.
ExportReport exportStems (Engine&, const ExportSettings&, std::function<bool (double, const juce::String&)> progress);

// Renders the song, makes it safe (loudness + true-peak limit) and writes the file.
// Runs on a background thread; `progress` returns false to cancel.
ExportReport exportSong (Engine&, const ExportSettings&, std::function<bool (double, const juce::String&)> progress);

juce::String formatExtension (ExportSettings::Format);

} // namespace carrageenan
