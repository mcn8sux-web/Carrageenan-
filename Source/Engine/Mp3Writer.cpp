#include "Mp3Writer.h"

#if defined(_WIN32)

#ifndef _WIN32_WINNT
 #define _WIN32_WINNT 0x0A00
#endif
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace carrageenan
{
namespace
{
template <typename T> void safeRelease (T*& p) { if (p != nullptr) { p->Release(); p = nullptr; } }

std::string hrText (const char* what, HRESULT hr)
{
    char buf[128];
    snprintf (buf, sizeof (buf), "%s failed (0x%08lX)", what, (unsigned long) hr);
    return buf;
}
} // namespace

bool mp3EncoderAvailable() { return true; }

bool writeMp3File (const wchar_t* path, const float* left, const float* right, int64_t numFrames,
                   int sampleRate, int kbps, std::string& error)
{
    const HRESULT coHr = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
    const bool needUninit = SUCCEEDED (coHr);

    HRESULT hr = MFStartup (MF_VERSION);
    if (FAILED (hr)) { error = hrText ("Starting Media Foundation", hr); if (needUninit) CoUninitialize(); return false; }

    IMFAttributes* attrs = nullptr;
    IMFSinkWriter* writer = nullptr;
    IMFMediaType* outType = nullptr;
    IMFMediaType* inType = nullptr;
    DWORD stream = 0;
    bool ok = false;

    do
    {
        hr = MFCreateAttributes (&attrs, 1);                                   if (FAILED (hr)) { error = hrText ("MFCreateAttributes", hr); break; }
        attrs->SetGUID (MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MP3);
        hr = MFCreateSinkWriterFromURL (path, nullptr, attrs, &writer);         if (FAILED (hr)) { error = hrText ("Creating the MP3 file", hr); break; }

        hr = MFCreateMediaType (&outType);                                      if (FAILED (hr)) { error = hrText ("MFCreateMediaType", hr); break; }
        outType->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        outType->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_MP3);
        outType->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, (UINT32) sampleRate);
        outType->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, 2);
        outType->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, (UINT32) (kbps * 1000 / 8));
        outType->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, 1);
        hr = writer->AddStream (outType, &stream);                              if (FAILED (hr)) { error = hrText ("Setting up the MP3 encoder (try 192 or 320 kbps at 44.1/48 kHz)", hr); break; }

        hr = MFCreateMediaType (&inType);                                       if (FAILED (hr)) { error = hrText ("MFCreateMediaType", hr); break; }
        inType->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        inType->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_PCM);
        inType->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, (UINT32) sampleRate);
        inType->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, 2);
        inType->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        inType->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        inType->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, (UINT32) (sampleRate * 4));
        inType->SetUINT32 (MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
        hr = writer->SetInputMediaType (stream, inType, nullptr);               if (FAILED (hr)) { error = hrText ("Setting the MP3 input format", hr); break; }

        hr = writer->BeginWriting();                                            if (FAILED (hr)) { error = hrText ("BeginWriting", hr); break; }

        const int64_t chunk = 4096;
        bool failed = false;
        for (int64_t pos = 0; pos < numFrames; pos += chunk)
        {
            const int64_t frames = std::min (chunk, numFrames - pos);
            const DWORD bytes = (DWORD) (frames * 4);
            IMFMediaBuffer* buffer = nullptr;
            IMFSample* sample = nullptr;
            hr = MFCreateMemoryBuffer (bytes, &buffer);
            if (FAILED (hr)) { error = hrText ("MFCreateMemoryBuffer", hr); failed = true; break; }
            BYTE* data = nullptr;
            buffer->Lock (&data, nullptr, nullptr);
            auto* out = reinterpret_cast<int16_t*> (data);
            for (int64_t i = 0; i < frames; ++i)
            {
                const float l = std::max (-1.0f, std::min (1.0f, left[pos + i]));
                const float r = std::max (-1.0f, std::min (1.0f, right[pos + i]));
                out[2 * i] = (int16_t) std::lrint (l * 32767.0f);
                out[2 * i + 1] = (int16_t) std::lrint (r * 32767.0f);
            }
            buffer->Unlock();
            buffer->SetCurrentLength (bytes);
            hr = MFCreateSample (&sample);
            if (SUCCEEDED (hr)) hr = sample->AddBuffer (buffer);
            if (SUCCEEDED (hr)) hr = sample->SetSampleTime ((LONGLONG) (pos * 10000000LL / sampleRate));
            if (SUCCEEDED (hr)) hr = sample->SetSampleDuration ((LONGLONG) (frames * 10000000LL / sampleRate));
            if (SUCCEEDED (hr)) hr = writer->WriteSample (stream, sample);
            safeRelease (sample);
            safeRelease (buffer);
            if (FAILED (hr)) { error = hrText ("Encoding MP3", hr); failed = true; break; }
        }
        if (failed) break;

        hr = writer->Finalize();                                                if (FAILED (hr)) { error = hrText ("Finishing the MP3 file", hr); break; }
        ok = true;
    } while (false);

    safeRelease (inType);
    safeRelease (outType);
    safeRelease (writer);
    safeRelease (attrs);
    MFShutdown();
    if (needUninit) CoUninitialize();
    return ok;
}

} // namespace carrageenan

#else

namespace carrageenan
{
bool mp3EncoderAvailable() { return false; }
bool writeMp3File (const wchar_t*, const float*, const float*, int64_t, int, int, std::string& error)
{
    error = "MP3 export uses the encoder built into Windows, so it is only available on Windows.";
    return false;
}
}

#endif
