#include "PluginEditor.h"

GuitarToMidiEditor::GuitarToMidiEditor(GuitarToMidiProcessor& p)
    : AudioProcessorEditor(&p),processor_(p) {
    setSize(440,439);
    algorithm_.addItem("Harmonic NNLS",1);
    algorithm_.addItem("gdi2m (neural)",2);
    addAndMakeVisible(algorithm_);
    const auto label=[this](juce::Label& l,const juce::String& name) {
        l.setText(name,juce::dontSendNotification);
        l.setColour(juce::Label::textColourId,juce::Colour(0xffcbd5da));
        addAndMakeVisible(l);
    };
    label(algorithmLabel_,"Algorithm");
    label(highPassLabel_,"High-pass (0 = off)");
    label(gateLabel_,"Input gate");
    label(sensitivityLabel_,"Spectral sensitivity");
    label(channelLabel_,"MIDI channel");
    label(status_,"");
    label(notes_,"");
    for(auto* s:{&highPass_,&gate_,&sensitivity_,&channel_}) {
        s->setSliderStyle(juce::Slider::LinearHorizontal);
        s->setTextBoxStyle(juce::Slider::TextBoxRight,false,65,24);
        addAndMakeVisible(*s);
    }
    highPass_.setTextValueSuffix(" Hz");
    gate_.setTextValueSuffix(" dB");
    channel_.setNumDecimalPlacesToDisplay(0);
    addAndMakeVisible(adaptive_);
    highPassAttachment_=std::make_unique<APVTS::SliderAttachment>(p.parameters,"highPass",highPass_);
    adaptiveAttachment_=std::make_unique<APVTS::ButtonAttachment>(p.parameters,"adaptiveNoise",adaptive_);
    addAndMakeVisible(monitor_);
    addAndMakeVisible(model_);
    algorithmAttachment_=std::make_unique<APVTS::ComboBoxAttachment>(p.parameters,"algorithm",algorithm_);
    gateAttachment_=std::make_unique<APVTS::SliderAttachment>(p.parameters,"gate",gate_);
    sensitivityAttachment_=std::make_unique<APVTS::SliderAttachment>(p.parameters,"sensitivity",sensitivity_);
    channelAttachment_=std::make_unique<APVTS::SliderAttachment>(p.parameters,"channel",channel_);
    monitorAttachment_=std::make_unique<APVTS::ButtonAttachment>(p.parameters,"monitor",monitor_);
    model_.onClick=[this] {
        chooser_=std::make_unique<juce::FileChooser>("Choose trained gdi2m ONNX export",
            juce::File{},"*.onnx");
        auto safe=juce::Component::SafePointer<GuitarToMidiEditor>(this);
        chooser_->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,
            [safe](const juce::FileChooser& f) {
                if(safe && f.getResult().existsAsFile()) safe->processor_.selectModel(f.getResult());
            });
    };
    startTimerHz(15);
}
void GuitarToMidiEditor::paint(juce::Graphics& g) {
    g.fillAll(juce::Colour(0xff152027));
    g.setColour(juce::Colour(0xff78d3c4));
    g.setFont(24.f);
    g.drawText("Guitar to MIDI",20,15,getWidth()-40,34,juce::Justification::centredLeft);
}
void GuitarToMidiEditor::resized() {
    auto area=getLocalBounds().reduced(20);
    area.removeFromTop(44);
    const auto row=[&area](juce::Component& label,juce::Component& control) {
        auto r=area.removeFromTop(38);
        label.setBounds(r.removeFromLeft(155));
        control.setBounds(r.reduced(0,5));
    };
    row(algorithmLabel_,algorithm_);
    row(highPassLabel_,highPass_);
    adaptive_.setBounds(area.removeFromTop(36).withTrimmedLeft(155));
    row(gateLabel_,gate_);
    row(sensitivityLabel_,sensitivity_);
    row(channelLabel_,channel_);
    auto r=area.removeFromTop(36);
    monitor_.setBounds(r.removeFromLeft(155));
    model_.setBounds(r.reduced(0,4));
    notes_.setBounds(area.removeFromTop(28));
    status_.setBounds(area);
}
void GuitarToMidiEditor::timerCallback() {
    const bool isNeural=algorithm_.getSelectedId()==2;
    sensitivity_.setEnabled(!isNeural);
    model_.setEnabled(gtm::Gdi2mDetector::compiledIn());
    notes_.setText("Active MIDI notes: "+juce::String(processor_.activeNotes()),juce::dontSendNotification);
    status_.setText(processor_.modelStatus(),juce::dontSendNotification);
    status_.setTooltip(processor_.modelStatus()+"\n"+processor_.modelPath());
}
