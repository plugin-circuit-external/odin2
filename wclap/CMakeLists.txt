cmake_minimum_required(VERSION 3.25)
project(odin2-wclap VERSION 2.4.2 LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CIRCUIT_FORGE "${CMAKE_CURRENT_LIST_DIR}/../../circuit-forge" CACHE PATH "circuit-forge checkout")

set(CIRCUIT_FORGE_JUCE_DEFINITIONS
    JucePlugin_Name="Odin2" JucePlugin_Desc="Odin2" JucePlugin_Manufacturer="TheWaveWarden"
    JucePlugin_VersionString="${PROJECT_VERSION}" JucePlugin_IsSynth=1 JucePlugin_WantsMidiInput=1
    JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0 JucePlugin_EditorRequiresKeyboardFocus=0)
include("${CIRCUIT_FORGE}/cmake/circuit-forge-juce.cmake")

set(ROOT "${CMAKE_CURRENT_LIST_DIR}/..")
set(BUNDLE "${CMAKE_BINARY_DIR}/odin2.wclap")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/GitCommitId.h" "#define GIT_COMMIT_ID \"47234790\"\n")
# Most files include it as "../JuceLibraryCode/JuceHeader.h"
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/JuceLibraryCode/JuceHeader.h" "#include \"${CMAKE_CURRENT_LIST_DIR}/shim/JuceHeader.h\"\n")

# The original's own lists. Utilities.cpp made its wavetables and isn't used in a release
file(READ "${ROOT}/CMakeLists.txt" LISTS)
string(REGEX MATCHALL "Source/[A-Za-z0-9_/]+\\.cpp" SOURCES "${LISTS}")
list(REMOVE_ITEM SOURCES "Source/Utilities.cpp")

if(CIRCUIT_FORGE_VARIANT STREQUAL "editor")
    file(READ "${ROOT}/assets/CMakeLists.txt" LISTS)
    string(REGEX MATCHALL "\n *\"[^\"\n]+\"" ASSETS "${LISTS}")
    list(TRANSFORM ASSETS REPLACE "\n *\"(\\./)?([^\"]+)\"" "${ROOT}/assets/\\2")
    # Only the module plays: the editor's half does without the 11 MB of wavetables
    list(FILTER SOURCES EXCLUDE REGEX "/WavetableData\\.cpp$")
    set(HEADLESS 0)
else()
    set(ASSETS "${ROOT}/assets/init_patch.odin" "${ROOT}/assets/font/aldrich_regular.ttf")
    list(FILTER SOURCES INCLUDE REGEX "Source/(audio/|PluginProcessor|gui/(ModMatrix|OdinArpeggiator)\\.cpp)")
    set(HEADLESS 1)
endif()
list(TRANSFORM SOURCES PREPEND "${ROOT}/")

# A copy of the tuning library with changes: it always took the first repetition of a keyboard mapping and read outside of the
# keys if the reference note wasn't in it. Such mappings have no old pitches to keep, so they get the right ones: every
# repetition is as many degrees of the scale higher as the mapping says. With the reference note in the first repetition the
# library ignores that number as before, so that sessions sound as in the original
set(LIBRARY "${ROOT}/libs/tuning-library/include")
set(TUNING "${CMAKE_CURRENT_BINARY_DIR}/generated/tuning-library")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${LIBRARY}/TuningsImpl.h")
file(READ "${LIBRARY}/TuningsImpl.h" TEXT)
function(replace old new)
    string(FIND "${TEXT}" "${old}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "TuningsImpl.h has no \"${old}\"")
    endif()
    string(REPLACE "${old}" "${new}" TEXT "${TEXT}")
    set(TEXT "${TEXT}" PARENT_SCOPE)
endfunction()
replace("            scalePositionOfTuningNote = k.keys[scalePositionOfTuningNote];" "        {
            outside = scalePositionOfTuningNote < 0 || scalePositionOfTuningNote >= k.count;
            scalePositionOfTuningNote = outside ? degreeOf( scalePositionOfTuningNote ) : k.keys[scalePositionOfTuningNote];
            if( outside )
            {
                base = scalePositionOfTuningNote / s.count * s.count;
                scalePositionOfTuningNote -= base;
            }
        }")
replace("        int scalePositionOfTuningNote = k.tuningConstantNote - k.middleNote;" "        bool outside = false;
        int base = 0;
        const int octave = k.octaveDegrees > 0 ? k.octaveDegrees : k.count;
        const auto degreeOf = [&]( int distance ) {
            const int repetition = distance / k.count - ( distance % k.count < 0 ? 1 : 0 );
            return repetition * octave + k.keys[distance - repetition * k.count];
        };
        int scalePositionOfTuningNote = k.tuningConstantNote - k.middleNote;")
replace("                    thisRound = (distanceFromScale0 - push - 1) % s.count;" "                    thisRound = (distanceFromScale0 - push - 1) % s.count;
                    if( outside && cm >= 0 )
                    {
                        const int degree = degreeOf( distanceFromScale0 ) - base;
                        rounds = (degree - 1) / s.count;
                        thisRound = (degree - 1) % s.count;
                    }")
set(BEFORE)
if(EXISTS "${TUNING}/include/TuningsImpl.h")
    file(READ "${TUNING}/include/TuningsImpl.h" BEFORE)
endif()
if(NOT "${BEFORE}" STREQUAL "${TEXT}")
    file(WRITE "${TUNING}/include/TuningsImpl.h" "${TEXT}")
endif()
configure_file("${LIBRARY}/Tunings.h" "${TUNING}/include/Tunings.h" COPYONLY)

# As a list in a file: circuit_forge_binary_data puts the names on the command line, and 1500 are too long for Linux
list(JOIN ASSETS "\n" LISTS)
set(DATA "${CMAKE_CURRENT_BINARY_DIR}/generated/BinaryData")
file(GENERATE OUTPUT "${DATA}.txt" CONTENT "${LISTS}\n")
add_custom_command(OUTPUT "${DATA}.h" "${DATA}.cpp"
    COMMAND python3 "${CIRCUIT_FORGE}/scripts/binary_data.py" "${CMAKE_CURRENT_BINARY_DIR}/generated" BinaryData "@${DATA}.txt"
    DEPENDS ${ASSETS} "${DATA}.txt" "${CIRCUIT_FORGE}/scripts/binary_data.py" VERBATIM)

add_library(odin2_plugin OBJECT ${SOURCES} "${DATA}.h" "${DATA}.cpp")
target_include_directories(odin2_plugin PUBLIC "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_CURRENT_LIST_DIR}/shim"
    "${CMAKE_CURRENT_BINARY_DIR}/generated" "${CMAKE_CURRENT_BINARY_DIR}/generated/JuceLibraryCode" "${ROOT}/Source" "${TUNING}" "${ROOT}/libs/json/include")
# ODIN_LINUX: the user's files are in ~/.local/share/odin2
target_compile_definitions(odin2_plugin PUBLIC ODIN_LINUX=1 ODIN_HEADLESS=${HEADLESS} ODIN_NO_THREADS=1)
target_compile_options(odin2_plugin PUBLIC -w)
target_link_libraries(odin2_plugin PUBLIC circuit_forge_juce)

if(CIRCUIT_FORGE_VARIANT STREQUAL "editor")
    circuit_forge_binary_data(WEB_FONTS WebFonts
        "${CIRCUIT_FORGE}/.toolchains/fonts/DejaVuSans.ttf" "${CIRCUIT_FORGE}/.toolchains/fonts/DejaVuSans-Bold.ttf")
    add_executable(odin2_editor editor.cpp no_wavetables.cpp ${WEB_FONTS})
    target_link_libraries(odin2_editor PRIVATE odin2_plugin)
    circuit_forge_editor(odin2_editor BUNDLE "${BUNDLE}" PAGE "${CMAKE_CURRENT_LIST_DIR}/index.html")
else()
    add_executable(odin2_module module.cpp "${CIRCUIT_FORGE}/modules/wclap_juce/plugin.cpp")
    target_link_libraries(odin2_module PRIVATE odin2_plugin)
    circuit_forge_module(odin2_module BUNDLE "${BUNDLE}")
    add_custom_command(TARGET odin2_module POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy "${ROOT}/LICENSE" "${BUNDLE}" VERBATIM)
endif()
