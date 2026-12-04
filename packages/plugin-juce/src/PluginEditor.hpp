#pragma once

#include "PluginProcessor.hpp"
#include <juce_gui_extra/juce_gui_extra.h>
#include <cstdint>
#include <map>

class FormantForgeEditor final : public juce::AudioProcessorEditor,
                                 private juce::Timer {
public:
    explicit FormantForgeEditor(FormantForgeProcessor& processor);
    ~FormantForgeEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;
    void loadBundledWebAssets();
    std::optional<juce::WebBrowserComponent::Resource> provideResource(const juce::String& path);
    void handleFrontendMessage(const juce::var& msg);

    FormantForgeProcessor& processor_;
    std::map<juce::String, juce::WebBrowserComponent::Resource> webAssets_;
    juce::WebBrowserComponent webView_;
    uint64_t lastSentRevision_ = 0;
    uint64_t lastSentCaptureRevision_ = 0;
    uint64_t lastSentHostSpecRevision_ = 0;
    bool wasShowing_ = false;
    bool lastTelemetrySilent_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FormantForgeEditor)
};
