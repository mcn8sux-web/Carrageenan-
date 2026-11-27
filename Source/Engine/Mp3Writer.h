#pragma once
#include <string>
#include <cstdint>

// MP3 encoding through Windows' own MP3 encoder (Media Foundation), so no
// extra libraries are needed. Kept free of JUCE headers on purpose.
namespace carrageenan
{
bool mp3EncoderAvailable();

// left/right: float samples (-1..1), numFrames each. sampleRate must be 44100 or 48000.
bool writeMp3File (const wchar_t* path, const float* left, const float* right, int64_t numFrames,
                   int sampleRate, int kbps, std::string& error);
}
