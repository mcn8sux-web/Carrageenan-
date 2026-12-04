#pragma once
#include "Shared.h"

namespace carrageenan
{
void showAudioSetup (AppContext&);
void scanPlugins (AppContext&);
void editPluginFolders (AppContext&);
void showExportDialog (AppContext&);
void showMessage (const juce::String& title, const juce::String& text);
void showTuner (AppContext&);
void freezeTrack (AppContext&, int trackId);
void showDuckMenu (AppContext&, int trackId, juce::Component* target);
void closeTuner();

// ---- Song key and clip pitch (remixes) ----
struct ClipRef { int trackId; int clipIndex; };
// Works out each clip's key and tuning; if they clash with the song key, offers to fix it.
void analyseClips (AppContext&, std::vector<ClipRef> clips, bool askAboutClashes);
// Pitch-shifts clips in the background (one undo step for all of them).
// timeRatio: new length / original length (-1 keeps each clip's current speed).
// `then` runs on the message thread after the new audio is in place.
void shiftClips (AppContext&, std::vector<ClipRef> clips, float semitones, float cents,
                 double timeRatio = -1.0, std::function<void()> then = {});
juce::PopupMenu clipTempoMenu (AppContext&, ClipRef clip);   // item ids 2000+
void handleClipTempoMenu (AppContext&, ClipRef clip, int result);
juce::PopupMenu clipPitchMenu (AppContext&, ClipRef clip);   // item ids 1000+
void handleClipPitchMenu (AppContext&, ClipRef clip, int result);
juce::String pitchLabel (const AudioClip&);                   // "+2 st -30 c" or empty
juce::String tempoLabel (const AudioClip&);                   // "93.5 BPM" / "stretched to 120 BPM" or empty

struct TemplateInfo { juce::String id, name, description; double bpm; };
const std::vector<TemplateInfo>& songTemplates();
void buildTemplate (AppContext&, const juce::String& templateId);
}
