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

struct TemplateInfo { juce::String id, name, description; double bpm; };
const std::vector<TemplateInfo>& songTemplates();
void buildTemplate (AppContext&, const juce::String& templateId);
}
