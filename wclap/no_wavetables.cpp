// In place of WavetableData.cpp in the editor's half, which never plays: the same table, silent and without its 11 MB
#include "audio/Oscillators/Wavetables/Tables/WavetableData.h"

static float silence[NUMBER_OF_WAVETABLES][SUBTABLES_PER_WAVETABLE][WAVETABLE_LENGTH];

const float (*getWavetableData())[NUMBER_OF_WAVETABLES][SUBTABLES_PER_WAVETABLE][WAVETABLE_LENGTH] { return &silence; }
const float* getOneSubTable (int p_wavetable, int p_subtable) { return silence[p_wavetable][p_subtable]; }
