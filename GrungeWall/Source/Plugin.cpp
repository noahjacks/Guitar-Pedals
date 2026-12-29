#include <juce_audio_utils/juce_audio_utils.h>
#include "WallEngine.h"

namespace
{
struct Knob { const char* id; const char* name; float min, max, def; const char* unit; };
constexpr Knob knobs[] {
    { "boogie", "Boogie x2",  0, 100, 80, " %" }, { "pedal", "Pedal x2", 0, 100, 80, " %" },
    { "fuzz",   "Fuzz",       0, 100, 70, " %" }, { "clean", "Clean",    0, 100, 35, " %" },
    { "drive",  "Drive",      0, 100, 50, " %" }, { "tight", "Tightness", 0, 100, 60, " %" },
    { "width",  "Width",      0, 100, 100, " %" }, { "tone", "Tone", -100, 100, 0, " %" },
    { "gate",   "Gate",       0, 100, 30, " %" }, { "output", "Output", -24, 12, -6, " dB" },
};
constexpr size_t count = std::size (knobs);
const juce::Colour ink { 0xff161b22 }, panel { 0xff212a35 }, cream { 0xfff1ead8 }, blue { 0xff5fb3e4 }, yellow { 0xffe9c54a };
}

class WallProcessor final : public juce::AudioProcessor
{
public:
    WallProcessor()
        : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo())
                                           .withOutput ("Output", juce::AudioChannelSet::stereo())),
          state (*this, nullptr, "GrungeWall", layout())
    {
        for (size_t i = 0; i < count; ++i) values[i] = state.getRawParameterValue (knobs[i].id);
        rat = state.getRawParameterValue ("rat");
        cab = state.getRawParameterValue ("cab");
    }
    void prepareToPlay (double sampleRate, int blockSize) override
    {
        maxBlock = juce::jmax (1, blockSize);
        engine.prepare (sampleRate, maxBlock);
        mono.assign ((size_t) maxBlock, 0.0f);
        right.assign ((size_t) maxBlock, 0.0f);
        setLatencySamples (engine.getLatency());
        gain.reset (sampleRate, 0.03);
        gain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (values[9]->load()));
    }
    void releaseResources() override {}
    void reset() override { if (! mono.empty()) engine.reset(); }
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
        const auto m = juce::AudioChannelSet::mono(), s = juce::AudioChannelSet::stereo();
        return (in == m && (out == m || out == s)) || (in == s && out == s);
    }
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        if (mono.empty()) { buffer.clear(); return; }
        auto v = [this] (int i) { return values[(size_t) i]->load() * 0.01f; };
        WallEngine::Settings s;
        for (int g = 0; g < 4; ++g) s.group[(size_t) g] = v (g);
        s.drive = v (4); s.tight = v (5); s.width = v (6); s.tone = v (7); s.gate = v (8);
        s.rat = rat->load() > 0.5f; s.cab = cab->load() > 0.5f;
        gain.setTargetValue (juce::Decibels::decibelsToGain (values[9]->load()));

        const int ins = juce::jmin (2, getTotalNumInputChannels()), outs = juce::jmin (2, getTotalNumOutputChannels());
        for (int start = 0; start < buffer.getNumSamples(); start += maxBlock)
        {
            const int n = juce::jmin (maxBlock, buffer.getNumSamples() - start);
            for (int i = 0; i < n; ++i)
                mono[(size_t) i] = ins > 1 ? 0.5f * (buffer.getSample (0, start + i) + buffer.getSample (1, start + i))
                                           : buffer.getSample (0, start + i);
            engine.process (mono.data(), mono.data(), right.data(), n, s);
            for (int i = 0; i < n; ++i)
            {
                const float g = gain.getNextValue(), l = mono[(size_t) i], r = right[(size_t) i];
                if (outs > 1) { buffer.setSample (0, start + i, g * l); buffer.setSample (1, start + i, g * r); }
                else buffer.setSample (0, start + i, g * 0.7071f * (l + r));
            }
        }
    }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.1; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& b) override { if (auto x = state.copyState().createXml()) copyXmlToBinary (*x, b); }
    void setStateInformation (const void* d, int size) override
    {
        if (auto x = getXmlFromBinary (d, size)) if (x->hasTagName (state.state.getType())) state.replaceState (juce::ValueTree::fromXml (*x));
    }
    juce::AudioProcessorValueTreeState state;
private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        for (auto& k : knobs)
            l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { k.id, 1 }, k.name, juce::NormalisableRange<float> (k.min, k.max, 0.1f),
                       k.def, juce::AudioParameterFloatAttributes().withLabel (juce::String (k.unit).trim())));
        l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "rat", 1 }, "Pedal type", juce::StringArray { "DS-1 style", "Rat style" }, 0));
        l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "cab", 1 }, "Speaker", true));
        return l;
    }
    WallEngine engine;
    int maxBlock = 0;
    std::vector<float> mono, right;
    std::array<std::atomic<float>*, count> values {};
    std::atomic<float>* rat = nullptr; std::atomic<float>* cab = nullptr;
    juce::SmoothedValue<float> gain;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WallProcessor)
};

juce::AudioProcessorEditor* WallProcessor::createEditor() { return new juce::GenericAudioProcessorEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new WallProcessor(); }
