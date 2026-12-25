# Trois petits plugins VST3 qui servent seulement aux tests automatiques (--selftest-plugins).
#   cmake -S tests/plugins-essai -B build/plugins-essai -G "Visual Studio 17 2022" -A x64
#   cmake --build build/plugins-essai --config Release
cmake_minimum_required(VERSION 3.22)
project(PluginsEssai VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../.deps/tracktion_engine/modules/juce" "${CMAKE_BINARY_DIR}/juce")

function(essai cible nom code genre)
    juce_add_plugin(${cible}
        PRODUCT_NAME "${nom}"
        COMPANY_NAME "Posavoix Essai"
        BUNDLE_ID "org.posavoix.essai${genre}"
        PLUGIN_MANUFACTURER_CODE Smes
        PLUGIN_CODE ${code}
        FORMATS VST3
        VST3_CATEGORIES Fx
        VST3_AUTO_MANIFEST FALSE        # sinon la compilation lancerait le plugin qui plante
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(${cible} PRIVATE Essai.cpp)
    target_compile_definitions(${cible} PUBLIC ESSAI_GENRE=${genre} JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_compile_options(${cible} PRIVATE /utf-8 /MP)
    target_link_libraries(${cible} PRIVATE juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
endfunction()

essai(EssaiGain "Essai Gain" Egai 0)
essai(EssaiPlante "Essai Plante" Epla 1)
essai(EssaiLent "Essai Lent" Elen 2)
