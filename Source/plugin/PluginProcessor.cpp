#include "PluginProcessor.h"
#include "PluginEditor.h"

GuitarToMidiProcessor::GuitarToMidiProcessor()
    : AudioProcessor(BusesProperties().withInput("Guitar",juce::AudioChannelSet::mono(),true)
                                      .withOutput("Monitor",juce::AudioChannelSet::mono(),true)),
      parameters(*this,nullptr,"PARAMETERS",makeParameters()) {
    algorithm_=parameters.getRawParameterValue("algorithm");
    highPass_=parameters.getRawParameterValue("highPass");
    adaptive_=parameters.getRawParameterValue("adaptiveNoise");
    gate_=parameters.getRawParameterValue("gate");
    sensitivity_=parameters.getRawParameterValue("sensitivity");
    channel_=parameters.getRawParameterValue("channel");
    monitor_=parameters.getRawParameterValue("monitor");
}
GuitarToMidiProcessor::~GuitarToMidiProcessor() { engine_.stop(); }

juce::AudioProcessorValueTreeState::ParameterLayout GuitarToMidiProcessor::makeParameters() {
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"algorithm",1},"Algorithm",
        juce::StringArray{"Harmonic NNLS","gdi2m (neural)"},
#if GTM_BUNDLED_MODEL
        1));
#else
        0));
#endif
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"gate",1},"Gate (dBFS)",
        juce::NormalisableRange<float>{-75.f,-15.f,.5f},-48.f));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"sensitivity",1},"Spectral sensitivity",
        juce::NormalisableRange<float>{0.f,1.f,.01f},.5f));
    layout.add(std::make_unique<juce::AudioParameterInt>(juce::ParameterID{"channel",1},"MIDI channel",1,16,1));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"monitor",1},"Dry monitoring",false));
    layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"highPass",1},"High-pass (Hz, 0 off)",
        juce::NormalisableRange<float>{0.f,60.f,1.f},0.f));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"adaptiveNoise",1},"Adaptive noise reduction",false));
    return layout;
}
bool GuitarToMidiProcessor::isBusesLayoutSupported(const BusesLayout& layout) const {
    const auto in=layout.getMainInputChannelSet(),out=layout.getMainOutputChannelSet();
    return (in==juce::AudioChannelSet::mono() || in==juce::AudioChannelSet::stereo()) &&
           (out==juce::AudioChannelSet::mono() || out==juce::AudioChannelSet::stereo());
}
void GuitarToMidiProcessor::prepareToPlay(double rate,int) {
    midiScratch_.ensureSize(32768);
    engine_.prepare(rate);
    resetRequested_=true;
}
void GuitarToMidiProcessor::releaseResources() { engine_.stop(); resetRequested_=true; }
void GuitarToMidiProcessor::flush(juce::MidiBuffer& midi,int offset) {
    for(int n=0;n<128;++n) {
        if(soundingChannels_[n]) midi.addEvent(juce::MidiMessage::noteOff(soundingChannels_[n],n),offset);
        soundingChannels_[n]=0;
    }
    activeCount_=0;
}
void GuitarToMidiProcessor::restart(juce::MidiBuffer& midi,int offset) {
    flush(midi,offset); ++epoch_; packet_.count=0;
}
void GuitarToMidiProcessor::outputEvent(const gtm::NoteEvent& event,juce::MidiBuffer& midi,int channel,int offset) {
    const int n=event.note;
    if(n<0 || n>=128) return;
    if(soundingChannels_[n]) {
        midi.addEvent(juce::MidiMessage::noteOff(soundingChannels_[n],n),offset);
        soundingChannels_[n]=0;
        --activeCount_;
    }
    if(event.on) {
        midi.addEvent(juce::MidiMessage::noteOn(channel,n,juce::uint8(std::clamp(event.velocity,1,127))),offset);
        soundingChannels_[n]=channel;
        ++activeCount_;
    }
}
void GuitarToMidiProcessor::processBlock(juce::AudioBuffer<float>& audio,juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    midi.clear();
    if(audio.getNumSamples()==0) return;
    midiScratch_.clear();
    const int algorithm=int(algorithm_->load()), channel=int(channel_->load());
    const uint64_t rev=engine_.modelRevision();
    bool playing=false;
    if(auto* ph=getPlayHead()) if(auto pos=ph->getPosition()) playing=pos->getIsPlaying();
    if(resetRequested_.exchange(false) || wasBypassed_ || (wasPlaying_&&!playing) ||
       previousAlgorithm_!=algorithm || previousChannel_!=channel || revision_!=rev ||
       engine_.overflowEpoch()==epoch_ || !engine_.running())
        restart(midiScratch_,0);
    wasPlaying_=playing; wasBypassed_=false;
    previousAlgorithm_=algorithm; previousChannel_=channel; revision_=rev;
    gtm::EventPacket result;
    // Results become available asynchronously. Deliver at the next host
    // block boundary, never backdate or write outside the current block.
    while(engine_.receive(result)) if(result.epoch==epoch_) outputEvent(result.event,midiScratch_,channel,0);
    if(engine_.running()) {
        const int channels=std::min(getTotalNumInputChannels(),audio.getNumChannels());
        for(int i=0;i<audio.getNumSamples();++i) {
            float sample=0;
            // Direct guitar DI is typically mono; stereo inputs are averaged.
            for(int c=0;c<channels;++c) sample+=audio.getSample(c,i);
            sample/=float(std::max(1,channels));
            if(packet_.count==0) {
                packet_.epoch=epoch_; packet_.algorithm=gtm::Algorithm(algorithm);
                packet_.highPassHz=highPass_->load(); packet_.adaptiveNoise=adaptive_->load()>.5f;
                packet_.gateDb=gate_->load(); packet_.sensitivity=sensitivity_->load();
            }
            packet_.samples[size_t(packet_.count++)]=std::isfinite(sample) ? sample : 0.f;
            if(packet_.count==gtm::AudioPacket::length) {
                if(!engine_.submit(packet_)) restart(midiScratch_,i);
                packet_.count=0;
            }
        }
        // Low-buffer hosts should not have to wait for a full 128 samples.
        if(packet_.count>0) {
            if(!engine_.submit(packet_)) restart(midiScratch_,audio.getNumSamples()-1);
            packet_.count=0;
        }
    }
    if(monitor_->load()<.5f) audio.clear();
    else {
        for(int c=getTotalNumInputChannels();c<getTotalNumOutputChannels() && c<audio.getNumChannels();++c) {
            if(getTotalNumInputChannels()==1) audio.copyFrom(c,0,audio,0,0,audio.getNumSamples());
            else audio.clear(c,0,audio.getNumSamples());
        }
    }
    // swap avoids copying MIDI event storage; the host owns the returned buffer.
    midi.swapWith(midiScratch_);
}
void GuitarToMidiProcessor::processBlockBypassed(juce::AudioBuffer<float>& audio,juce::MidiBuffer& midi) {
    midi.clear();
    if(audio.getNumSamples()>0 && !wasBypassed_) { restart(midi,0); wasBypassed_=true; }
    for(int c=getTotalNumInputChannels();c<getTotalNumOutputChannels() && c<audio.getNumChannels();++c)
        audio.clear(c,0,audio.getNumSamples());
}
void GuitarToMidiProcessor::selectModel(const juce::File& file) {
    {
        std::lock_guard<std::mutex> lock(pathMutex_); path_=file.getFullPathName();
    }
    engine_.requestModel(std::filesystem::u8path(file.getFullPathName().toRawUTF8()));
}
juce::String GuitarToMidiProcessor::modelPath() const { std::lock_guard<std::mutex> lock(pathMutex_); return path_; }
void GuitarToMidiProcessor::getStateInformation(juce::MemoryBlock& dest) {
    auto state=parameters.copyState();
    state.setProperty("modelPath",modelPath(),nullptr);
    if(auto xml=state.createXml()) copyXmlToBinary(*xml,dest);
}
void GuitarToMidiProcessor::setStateInformation(const void* data,int size) {
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data,size));
    if(xml && xml->hasTagName(parameters.state.getType().toString())) {
        auto state=juce::ValueTree::fromXml(*xml);
        parameters.replaceState(state);
        auto path=state.getProperty("modelPath").toString();
        {
            std::lock_guard<std::mutex> lock(pathMutex_); path_=path;
        }
        engine_.requestModel(std::filesystem::u8path(path.toRawUTF8()));
        resetRequested_=true;
    }
}
juce::AudioProcessorEditor* GuitarToMidiProcessor::createEditor(){return new GuitarToMidiEditor(*this);}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new GuitarToMidiProcessor();}
