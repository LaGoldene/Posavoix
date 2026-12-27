# Posavoix - logiciel libre (AGPL v3)
cmake_minimum_required(VERSION 3.22)

project(Posavoix VERSION 0.6.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Exécutable autonome : pas besoin d'installer le runtime Visual C++.
if (MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    # Les dossiers du PC qui compile ne sont pas recopiés dans le programme.
    file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}" SOURCES_FOLDER)
    add_compile_options("/d1trimfile:${SOURCES_FOLDER}")
endif()

set(DEPS "${CMAKE_CURRENT_SOURCE_DIR}/.deps" CACHE PATH "Dossier des bibliothèques")
set(TRACKTION "${DEPS}/tracktion_engine")

add_subdirectory("${TRACKTION}/modules/juce" "${CMAKE_BINARY_DIR}/juce")
add_subdirectory("${TRACKTION}/modules" "${CMAKE_BINARY_DIR}/tracktion")

# RNNoise 0.2 (licence BSD) : suppression du bruit. Les versions AVX2 et SSE4.1 sont choisies au lancement selon le processeur.
set(RNNOISE "${DEPS}/rnnoise")
add_library(rnnoise STATIC
    "${RNNOISE}/src/denoise.c" "${RNNOISE}/src/rnn.c" "${RNNOISE}/src/pitch.c" "${RNNOISE}/src/kiss_fft.c"
    "${RNNOISE}/src/celt_lpc.c" "${RNNOISE}/src/nnet.c" "${RNNOISE}/src/nnet_default.c" "${RNNOISE}/src/parse_lpcnet_weights.c"
    "${RNNOISE}/src/rnnoise_data.c" "${RNNOISE}/src/rnnoise_tables.c" "${RNNOISE}/src/x86/nnet_sse4_1.c"
    "${RNNOISE}/src/x86/nnet_avx2.c" "${RNNOISE}/src/x86/x86_dnn_map.c" "${RNNOISE}/src/x86/x86cpu.c")
target_include_directories(rnnoise PUBLIC "${RNNOISE}/include" PRIVATE "${RNNOISE}/src")
target_compile_definitions(rnnoise PRIVATE RNN_ENABLE_X86_RTCD CPU_INFO_BY_C)
if (MSVC)
    target_compile_definitions(rnnoise PRIVATE __SSE2__ _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
    target_compile_options(rnnoise PRIVATE /MP /W1 /wd4244 /wd4305)
    set_source_files_properties("${RNNOISE}/src/x86/nnet_sse4_1.c" PROPERTIES COMPILE_DEFINITIONS "__SSE4_1__")
    set_source_files_properties("${RNNOISE}/src/x86/nnet_avx2.c" PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
endif()

juce_add_gui_app(Posavoix
    PRODUCT_NAME "Posavoix"
    COMPANY_NAME "Posavoix"
    BUNDLE_ID "org.posavoix.app"
    VERSION "${PROJECT_VERSION}"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icone.png"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Enregistrer votre voix")

juce_generate_juce_header(Posavoix)

# Les bruitages, rangés dans le logiciel lui-même.
file(GLOB SOUND_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/sons/*.ogg")
juce_add_binary_data(PosavoixSons HEADER_NAME SonsData.h NAMESPACE SonsData
    SOURCES assets/sons/sons.json ${SOUND_FILES})

target_sources(Posavoix PRIVATE
    src/Main.cpp
    src/Effects.cpp
    src/PitchCorrector.cpp
    src/Plugins.cpp
    src/Presets.cpp
    src/OnlineLibrary.cpp
    src/LibraryWindow.cpp
    src/EffectsPanel.cpp
    src/Rescue.cpp
    src/SafeFile.cpp
    src/Session.cpp
    src/SessionExport.cpp
    src/SessionFiles.cpp
    src/SessionTakes.cpp
    src/TakeFile.cpp
    src/MediaCodec.cpp
    src/Metronome.cpp
    src/MissingSounds.cpp
    src/ArrangeView.cpp
    src/Theme.cpp
    src/KeyFinder.cpp
    src/KeyView.cpp
    src/SoundLibrary.cpp
    src/SoundPanel.cpp
    src/ProjectKey.cpp
    src/ProjectTempo.cpp
    src/TempoFinder.cpp
    src/TempoView.cpp
    src/Preview.cpp
    src/Tutorial.cpp
    src/ShortcutsWindow.cpp
    src/MainComponent.cpp
    src/SelfTest.cpp
    src/EffectTest.cpp
    src/EditTest.cpp
    src/PluginTest.cpp
    src/OnlineTest.cpp
    src/TutorialTest.cpp
    src/KeyTest.cpp
    src/LoopTest.cpp
    src/CardTest.cpp
    src/MissingTest.cpp
    src/TempoTest.cpp
    src/SoundTest.cpp
    src/RescueTest.cpp
    src/ExportTest.cpp
    src/ImportTest.cpp
    src/AudioCheck.cpp)

# Vide : le studio marche, mais dit que la bibliothèque n'est pas encore ouverte. Pour les essais : variable d'environnement STUDIO_BIBLIOTHEQUE.
set(STUDIO_LIBRARY_URL "" CACHE STRING "Adresse de la bibliothèque de presets en ligne")

target_compile_definitions(Posavoix PRIVATE
    STUDIO_LIBRARY_URL="${STUDIO_LIBRARY_URL}"
    JUCE_ASIO=1
    JUCE_WASAPI=1
    JUCE_DIRECTSOUND=1
    JUCE_PLUGINHOST_VST3=1
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1)

target_include_directories(Posavoix PRIVATE "${DEPS}/asio/common")

if (MSVC)
    target_compile_options(Posavoix PRIVATE /utf-8 /MP /bigobj)
endif()

target_link_libraries(Posavoix PRIVATE
    tracktion::tracktion_core
    tracktion::tracktion_engine
    tracktion::tracktion_graph
    juce::juce_audio_devices
    juce::juce_audio_processors
    juce::juce_audio_utils
    rnnoise
    PosavoixSons
    juce::juce_recommended_config_flags)

# Outils de fabrication (réglage de la tonalité, sons) : hors du logiciel, compilés seulement à la demande.
add_subdirectory(outils)
