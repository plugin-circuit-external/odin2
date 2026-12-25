// Odin 2 as module.wasm: the original's processor, compiled with ODIN_HEADLESS (no editor code), wrapped by circuit-forge's
// plugin.cpp. OdinPage is the module's end of sync.h.

#include <wclap_juce/plugin.h>

#include <clap/plugin-features.h>

#include "sync.h"

namespace
{
struct OdinPage final : wclap_juce::PageExtension
{
    void opened() override
    {
        sentStep = -2;
        files.forget();
        sendingFiles = true;
    }

    void receive (juce::AudioProcessor& p, uint8_t type, const void* payload, size_t size) override
    {
        auto& processor = static_cast<OdinAudioProcessor&> (p);

        switch (type)
        {
            case odin2_sync::kFile:
                files.receive (payload, size);
                return;
            case odin2_sync::kEdits:
                odin2_sync::applyEdits (processor, juce::ValueTree::readFromData (payload, size));
                break;
            case odin2_sync::kTuning:
                odin2_sync::setTuning (processor, juce::ValueTree::readFromData (payload, size));
                break;
            case odin2_sync::kPatch:
            {
                // The audio thread only tries this lock
                const juce::ScopedLock lock (processor.getCallbackLock());
                processor.setStateInformation (payload, (int) size);
                processor.resetAudioEngine();
                break;
            }
            default:
                return;
        }
        pageEditedState = true;
    }

    void update (juce::AudioProcessor& p, const Sender& send) override
    {
        auto& processor = static_cast<OdinAudioProcessor&> (p);

        // MIDI wheels are written past the parameters. With an open editor the original's knobs then set those
        for (const auto* id : { "pitchbend", "modwheel" })
        {
            auto* parameter = processor.getValueTree().getParameter (id);
            const auto value = parameter->convertTo0to1 (processor.getValueTree().getRawParameterValue (id)->load());
            if (std::abs (value - parameter->getValue()) > 1.0e-4f)
                parameter->setValueNotifyingHost (value);
        }

        if (const int32_t step = processor.m_step_led_active.get(); step != sentStep)
        {
            sentStep = step;
            send (odin2_sync::kStep, &step, sizeof (step));
        }

        if (sendingFiles && files.sendChanges ([&] (const std::vector<uint8_t>& payload) { send (odin2_sync::kFile, payload.data(), payload.size()); }, 1 << 20))
        {
            sendingFiles = false;
            send (odin2_sync::kFilesDone, nullptr, 0);
        }
    }

private:
    int32_t sentStep = -2;
    bool sendingFiles = false;
    wclap_juce::FileSync files { juce::File (ODIN_STORAGE_PATH) };
};
} // namespace

std::unique_ptr<wclap_juce::PageExtension> wclap_juce::createPageExtension() { return std::make_unique<OdinPage>(); }

const wclap_juce::PluginInfo& wclap_juce::getPluginInfo()
{
    static const char* const features[] = { CLAP_PLUGIN_FEATURE_INSTRUMENT, "virtual analog", CLAP_PLUGIN_FEATURE_SYNTHESIZER, CLAP_PLUGIN_FEATURE_STEREO, nullptr };

    static const PluginInfo info {
        "com.thewavewarden.odin2",
        "Odin2",
        "TheWaveWarden",
        "https://www.thewavewarden.com",
        JucePlugin_VersionString,
        "Polyphonic synthesizer with 24 voices",
        features,
        "/ui/index.html",
        GUI_BASE_WIDTH * int (GuiScale::Z150),
        GUI_BASE_HEIGHT * int (GuiScale::Z150)
    };

    return info;
}
