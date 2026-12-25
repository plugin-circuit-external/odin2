/*
    Odin 2's editor as ui.wasm.

    The stand-in processor is the original's own, never playing: the editor reads and edits it directly. What was edited
    beside parameters goes to the module (sync.h).
*/

#include <emscripten.h>

#include "JuceHeader.h"
#include "sync.h"
#include "ConfigFileManager.h"
#include "WebFonts.h"

#include <wclap_juce/editor.h>
#include <wclap_juce/editor_bridge.h>

EM_JS (void, wclap_js_send, (const void* data, int size), {
    const host = Module["webclapHost"];
    if (host && host.send) host.send (HEAPU8.slice (data, data + size));
});

namespace
{
using ProcessorBridge = juce::webclap::ProcessorBridge;

void sendToHost (const void* data, size_t size) { wclap_js_send (data, (int) size); }

struct App final
{
    App()
    {
        processor = std::make_unique<OdinAudioProcessor>();
        settings = std::make_unique<odin2_sync::Settings> (*processor);
        tuning = odin2_sync::getTuning (*processor);
        processor->onPatchRead = [this] { patchLoaded = patchLoaded || ! receiving; };

        bridge = std::make_unique<ProcessorBridge> (*processor, sendToHost);
        bridge->onRemoteState = [this]
        {
            settings->assumeSent();
            tuning = odin2_sync::getTuning (*processor);
        };
        bridge->onPluginFrame = [this] (uint8_t type, const uint8_t* payload, size_t size) { receiveFrame (type, payload, size); };

        // An empty bank, which the original's installers create
        files.getRoot().getChildFile ("Soundbanks/User Patches").createDirectory();
        createEditor();
    }

    void receive (const void* data, size_t size)
    {
        receiving = true;
        bridge->receive (data, size);
        receiving = false;
    }

    void tick (double timeMs)
    {
        sendEdits();
        bridge->flush();

        if (hasUserFiles && timeMs - lastFiles > 100.0)
        {
            lastFiles = timeMs;
            files.sendChanges ([this] (const std::vector<uint8_t>& payload) { bridge->sendPluginFrame (odin2_sync::kFile, payload.data(), payload.size()); }, 4 << 20);
        }
    }

    std::unique_ptr<OdinAudioProcessor> processor;
    std::unique_ptr<ProcessorBridge> bridge;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    int lastWidth = 0, lastHeight = 0;

private:
    void createEditor()
    {
        editor.reset (processor->createEditorIfNeeded());
    }

    void sendEdits()
    {
        if (std::exchange (patchLoaded, false))
        {
            juce::MemoryBlock state;
            processor->getStateInformation (state);
            bridge->sendPluginFrame (odin2_sync::kPatch, state.getData(), state.getSize());
            settings->assumeSent();
        }
        else if (const auto edits = settings->takeChanges(); edits.getNumChildren() > 0)
        {
            const auto block = odin2_sync::toBlock (edits);
            bridge->sendPluginFrame (odin2_sync::kEdits, block.getData(), block.getSize());
        }

        // The tuning is the processor's, nothing reports it
        if (auto now = odin2_sync::getTuning (*processor); ! now.isEquivalentTo (tuning))
        {
            tuning = now;
            const auto block = odin2_sync::toBlock (tuning);
            bridge->sendPluginFrame (odin2_sync::kTuning, block.getData(), block.getSize());
        }
    }

    void receiveFrame (uint8_t type, const uint8_t* payload, size_t size)
    {
        switch (type)
        {
            case odin2_sync::kStep:
                if (int32_t step; size == sizeof (step))
                {
                    std::memcpy (&step, payload, sizeof (step));
                    processor->m_step_led_active.set (step);
                }
                break;
            case odin2_sync::kFile:
                files.receive (payload, size);
                filesArrived = true;
                break;
            case odin2_sync::kFilesDone: userFilesArrived(); break;
            default: break;
        }
    }

    /** The user's settings and soundbanks are here: the editor has read the folder before. */
    void userFilesArrived()
    {
        if (std::exchange (hasUserFiles, true) || ! filesArrived)
            return;

        sendEdits();
        processor->editorBeingDeleted (editor.get());
        editor.reset();
        ConfigFileManager::getInstance().loadDataFromFile();
        createEditor();
        showEditor();
        settings->assumeSent();
    }

public:
    void showEditor()
    {
        editor->addToDesktop (0);
        editor->setVisible (true);
        editor->grabKeyboardFocus();
    }

private:
    wclap_juce::FileSync files { juce::File (ODIN_STORAGE_PATH) };
    std::unique_ptr<odin2_sync::Settings> settings;
    juce::ValueTree tuning;
    double lastFiles = 0.0;
    bool receiving = false, patchLoaded = false, hasUserFiles = false, filesArrived = false;
};

std::unique_ptr<juce::ScopedJuceInitialiser_GUI> juceInitialiser;
App* app = nullptr;
} // namespace

extern "C"
{
EMSCRIPTEN_KEEPALIVE void wclap_ui_set_screen (int width, int height)
{
    juce::webclap::setScreenSize (width, height);
}

EMSCRIPTEN_KEEPALIVE int wclap_ui_init (double pixelRatio)
{
    if (app != nullptr)
        return 1;

    juce::webclap::registerFont (WebFonts::DejaVuSans_ttf, (size_t) WebFonts::DejaVuSans_ttfSize, true);
    juce::webclap::registerFont (WebFonts::DejaVuSansBold_ttf, (size_t) WebFonts::DejaVuSansBold_ttfSize);
    juce::webclap::setDesktop (16, 16, pixelRatio);
    juceInitialiser = std::make_unique<juce::ScopedJuceInitialiser_GUI>();

    app = new App();
    if (app->editor == nullptr)
        return 0;

    app->lastWidth = app->editor->getWidth();
    app->lastHeight = app->editor->getHeight();
    juce::webclap::setDesktop (app->lastWidth, app->lastHeight, pixelRatio);

    app->showEditor();

    app->bridge->sendResize (app->lastWidth, app->lastHeight);
    app->bridge->sendHello();
    return 1;
}

/** Returns the number of dirty rectangles to copy to the canvas. */
EMSCRIPTEN_KEEPALIVE int wclap_ui_frame (double timeMs)
{
    if (app == nullptr)
        return 0;

    const auto changed = juce::webclap::tick (timeMs);
    app->tick (timeMs);

    if (app->editor->getWidth() != app->lastWidth || app->editor->getHeight() != app->lastHeight)
    {
        app->lastWidth = app->editor->getWidth();
        app->lastHeight = app->editor->getHeight();
        app->bridge->sendResize (app->lastWidth, app->lastHeight);
    }

    return changed ? (int) juce::webclap::getDirtyRects().size() : 0;
}

EMSCRIPTEN_KEEPALIVE void wclap_ui_set_desktop (int width, int height, double pixelRatio)
{
    juce::webclap::setDesktop (width, height, pixelRatio);
}

EMSCRIPTEN_KEEPALIVE const uint8_t* wclap_ui_framebuffer() { return juce::webclap::getFramebuffer(); }
EMSCRIPTEN_KEEPALIVE int wclap_ui_framebuffer_width()      { return juce::webclap::getFramebufferWidth(); }
EMSCRIPTEN_KEEPALIVE int wclap_ui_framebuffer_height()     { return juce::webclap::getFramebufferHeight(); }

/** x, y, width, height per rectangle, physical pixels. */
EMSCRIPTEN_KEEPALIVE const int* wclap_ui_dirty_rects()
{
    return reinterpret_cast<const int*> (juce::webclap::getDirtyRects().data());
}

EMSCRIPTEN_KEEPALIVE void wclap_ui_mouse (int type, float x, float y, int buttons, int modifiers)
{
    juce::webclap::mouse ((juce::webclap::MouseEventType) type, x, y, buttons, modifiers);
}

EMSCRIPTEN_KEEPALIVE int wclap_ui_wheel (float x, float y, float deltaX, float deltaY, int isSmooth, int modifiers)
{
    return juce::webclap::wheel (x, y, deltaX, deltaY, isSmooth != 0, modifiers) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE int wclap_ui_key (int isDown, int keyCode, int textCharacter, int modifiers)
{
    return juce::webclap::key (isDown != 0, keyCode, (juce::juce_wchar) textCharacter, modifiers) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE void wclap_ui_focus (int hasFocus) { juce::webclap::focus (hasFocus != 0); }

EMSCRIPTEN_KEEPALIVE void wclap_ui_clipboard (const char* utf8)
{
    juce::webclap::setClipboardText (juce::String::fromUTF8 (utf8));
}

/** A protocol frame from the DSP side (relayed by the host). */
EMSCRIPTEN_KEEPALIVE void wclap_ui_receive (const uint8_t* data, int size)
{
    if (app != nullptr)
        app->receive (data, (size_t) size);
}

/** Parameter list as JSON, for test hosts that have no DSP module to ask. Not part of the protocol. */
EMSCRIPTEN_KEEPALIVE const char* wclap_ui_describe()
{
    static std::string json;

    if (app == nullptr)
        return "[]";

    juce::Array<juce::var> list;

    for (auto* parameter : app->processor->getParameters())
    {
        auto* object = new juce::DynamicObject();
        object->setProperty ("id", (juce::int64) juce::webclap::ProcessorBridge::clapIdFor (*parameter));
        object->setProperty ("name", parameter->getName (64));
        object->setProperty ("value", parameter->getValue());
        object->setProperty ("text", parameter->getCurrentValueAsText());
        list.add (juce::var (object));
    }

    json = juce::JSON::toString (juce::var (list), true).toStdString();
    return json.c_str();
}

/** Display text for a normalised value, for the same test hosts. */
EMSCRIPTEN_KEEPALIVE const char* wclap_ui_value_text (uint32_t clapId, double value)
{
    static std::string text;

    if (app == nullptr)
        return "";

    if (auto* parameter = app->bridge->findParameter (clapId))
        text = parameter->getText ((float) value, 32).toStdString();
    else
        text.clear();

    return text.c_str();
}
}
