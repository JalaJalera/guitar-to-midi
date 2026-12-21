#pragma once
#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

class GuitarToMidiEditor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit GuitarToMidiEditor(GuitarToMidiProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override;
    GuitarToMidiProcessor& processor_;
    juce::ComboBox algorithm_;
    juce::Slider highPass_,gate_,sensitivity_,channel_;
    juce::ToggleButton adaptive_{"Adaptive noise reduction"};
    juce::ToggleButton monitor_{"Dry monitoring"};
    juce::TextButton model_{"Choose model..."};
    juce::Label highPassLabel_,algorithmLabel_,gateLabel_,sensitivityLabel_,channelLabel_,status_,notes_;
    std::unique_ptr<juce::FileChooser> chooser_;
    using APVTS=juce::AudioProcessorValueTreeState;
    std::unique_ptr<APVTS::ComboBoxAttachment> algorithmAttachment_;
    std::unique_ptr<APVTS::SliderAttachment> highPassAttachment_,gateAttachment_,sensitivityAttachment_,channelAttachment_;
    std::unique_ptr<APVTS::ButtonAttachment> adaptiveAttachment_,monitorAttachment_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GuitarToMidiEditor)
};
