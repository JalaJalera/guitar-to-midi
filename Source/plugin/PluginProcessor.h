#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "../dsp/AnalysisEngine.h"

class GuitarToMidiProcessor final : public juce::AudioProcessor {
public:
    GuitarToMidiProcessor();
    ~GuitarToMidiProcessor() override;
    void prepareToPlay(double sampleRate,int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override { resetRequested_.store(true); }
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&,juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&,juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int,const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*,int) override;

    juce::AudioProcessorValueTreeState parameters;
    void selectModel(const juce::File& file);
    juce::String modelPath() const;
    juce::String modelStatus() const { return juce::String::fromUTF8(engine_.status().c_str()); }
    int activeNotes() const noexcept { return activeCount_.load(); }
private:
    static juce::AudioProcessorValueTreeState::ParameterLayout makeParameters();
    void restart(juce::MidiBuffer& midi,int offset);
    void flush(juce::MidiBuffer& midi,int offset);
    void outputEvent(const gtm::NoteEvent&,juce::MidiBuffer&,int channel,int offset);
    gtm::AnalysisEngine engine_;
    juce::MidiBuffer midiScratch_;
    gtm::AudioPacket packet_;
    uint64_t epoch_=1, revision_=0;
    int previousAlgorithm_=-1, previousChannel_=-1;
    bool wasBypassed_=false, wasPlaying_=false;
    std::array<int,128> soundingChannels_{};
    std::atomic<int> activeCount_{0};
    std::atomic<bool> resetRequested_{true};
    std::atomic<float>* algorithm_=nullptr;
    std::atomic<float>* highPass_=nullptr;
    std::atomic<float>* adaptive_=nullptr;
    std::atomic<float>* gate_=nullptr;
    std::atomic<float>* sensitivity_=nullptr;
    std::atomic<float>* channel_=nullptr;
    std::atomic<float>* monitor_=nullptr;
    mutable std::mutex pathMutex_;
    juce::String path_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GuitarToMidiProcessor)
};
