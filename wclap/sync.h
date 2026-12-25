/*
    What the editor (ui.wasm) and the engine (module.wasm) exchange beside parameters and whole states. Both sides hold a
    complete OdinAudioProcessor. The editor's never plays: it is what the editor edits and reads.

        edits     UI -> module   what changed in the state beside parameters, a ValueTree: see Settings
        patch     UI -> module   the state after a patch was loaded: it also silences what sounds, as the original does
        tuning    UI -> module   a ValueTree with the texts of the scale and the keyboard mapping
        step      module -> UI   int32: the arpeggiator's step
        file      both           a file of the user's folder (settings and patches), see wclap_juce/file_sync.h
        filesDone module -> UI   all of the user's files were sent
*/

#pragma once

#include "PluginProcessor.h"

#include <wclap_juce/file_sync.h>
#include <wclap_juce/protocol.h>

namespace odin2_sync {

enum Frame : uint8_t {
  kEdits = juce::webclap::protocol::firstPluginType,
  kPatch,
  kTuning,
  kStep,
  kFile,
  kFilesDone
};

inline MemoryBlock toBlock(const ValueTree& tree) {
  MemoryOutputStream stream;
  tree.writeToStream(stream);
  return stream.getMemoryBlock();
}

/** The parts of the state that aren't parameters: the editor's side finds out what the module doesn't have yet. */
class Settings : private ValueTree::Listener {
  public:
    static constexpr const char* kTrees[] = { "fx", "lfo", "misc", "mod", "osc", "draw" };

    explicit Settings(OdinAudioProcessor& processor) : state_(processor.getValueTree().state) {
      state_.addListener(this);
      assumeSent();
    }

    ~Settings() override { state_.removeListener(this); }

    /** The module has what is here now. */
    void assumeSent() {
      sent_ = ValueTree("sent");
      for (const char* name : kTrees)
        sent_.appendChild(state_.getChildWithName(name).createCopy(), nullptr);
      changed_.clear();
    }

    /** Returns what changed since the last call: a tree without children if nothing did. */
    ValueTree takeChanges() {
      ValueTree edits("edits");
      for (const Identifier& name : std::exchange(changed_, {})) {
        ValueTree now = state_.getChildWithName(name), sent = sent_.getChildWithName(name), changes(name);
        for (int i = 0; i < now.getNumProperties(); ++i) {
          Identifier property = now.getPropertyName(i);
          const var& value = now[property];
          if (!sent[property].equalsWithSameType(value)) {
            changes.setProperty(property, value, nullptr);
            sent.setProperty(property, value, nullptr);
          }
        }
        if (changes.getNumProperties() > 0)
          edits.appendChild(changes, nullptr);
      }
      return edits;
    }

  private:
    void valueTreePropertyChanged(ValueTree& tree, const Identifier&) override {
      Identifier type = tree.getType();
      for (const char* name : kTrees) {
        if (type == Identifier(name))
          changed_.addIfNotAlreadyThere(type);
      }
    }

    ValueTree state_, sent_;
    Array<Identifier> changed_;
};

/** On the engine's side, main thread. The processor listens to its own tree, the rest is what the editor's components do
    beside setting a property. */
inline void applyEdits(OdinAudioProcessor& processor, const ValueTree& edits) {
  ValueTree state = processor.getValueTree().state;
  std::set<std::pair<String, int>> drawn; // kind, oscillator
  for (ValueTree changes : edits) {
    ValueTree tree = state.getChildWithName(changes.getType());
    if (!tree.isValid())
      continue;
    for (int i = 0; i < changes.getNumProperties(); ++i) {
      Identifier property = changes.getPropertyName(i);
      tree.setProperty(property, changes[property], nullptr);
      // osc1_wavedraw_values_17
      if (changes.hasType("draw")) {
        StringArray parts = StringArray::fromTokens(property.toString(), "_", {});
        int osc = parts[0].getTrailingIntValue();
        if (parts.size() == 4 && osc >= 1 && osc <= 3)
          drawn.insert({ parts[1], osc });
      }
    }

    if (changes.hasType("fx"))
      processor.setFXButtonsPosition(tree["delay_position"], tree["phaser_position"], tree["flanger_position"],
                                     tree["chorus_position"], tree["reverb_position"]);
    if (changes.hasProperty("legato")) {
      // the audio thread only tries this lock
      const ScopedLock lock(processor.getCallbackLock());
      processor.setMonoPolyLegato(VALUETREETOPLAYMODE((int) tree["legato"]));
    }
  }

  ValueTree draw = state.getChildWithName("draw");
  for (auto& [kind, osc] : drawn) {
    float values[WAVEDRAW_STEPS_X] = {};
    int steps = kind == "wavedraw" ? WAVEDRAW_STEPS_X : kind == "chipdraw" ? CHIPDRAW_STEPS_X : SPECDRAW_STEPS_X;
    for (int i = 0; i < steps; ++i)
      values[i] = draw["osc" + String(osc) + "_" + kind + "_values_" + String(i)];

    WavetableContainer* tables = processor.getWavetableContainerPointer();
    if (kind == "wavedraw")
      tables->createWavedrawTable(osc - 1, values, 44100);
    else if (kind == "chipdraw")
      tables->createChipdrawTable(osc - 1, values, 44100);
    else if (kind == "specdraw")
      tables->createSpecdrawTable(osc - 1, values, 44100);
  }
}

inline ValueTree getTuning(const OdinAudioProcessor& processor) {
  ValueTree tree("tuning");
  tree.setProperty("scl", String(processor.m_tuning.scale.rawText), nullptr);
  tree.setProperty("kbm", String(processor.m_tuning.keyboardMapping.rawText), nullptr);
  return tree;
}

inline void setTuning(OdinAudioProcessor& processor, const ValueTree& tree) {
  try {
    auto tuning = OdinAudioProcessor::makeTuning(Tunings::parseSCLData(tree["scl"].toString().toStdString()),
                                                 Tunings::parseKBMData(tree["kbm"].toString().toStdString()));
    const ScopedLock lock(processor.getCallbackLock());
    std::swap(processor.m_tuning, tuning);
  }
  catch (const std::exception&) {
  }
}

} // namespace odin2_sync
