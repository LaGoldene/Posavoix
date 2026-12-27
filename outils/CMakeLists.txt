# Outils de fabrication de Posavoix : ils ne font pas partie du logiciel.
# Pour les compiler : cmake --build build --config Release --target PosavoixOutils
juce_add_console_app (PosavoixOutils PRODUCT_NAME "PosavoixOutils")
target_sources (PosavoixOutils PRIVATE Outils.cpp ../src/KeyFinder.cpp)
target_compile_definitions (PosavoixOutils PRIVATE JUCE_USE_MP3AUDIOFORMAT=1 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_include_directories (PosavoixOutils PRIVATE ../src)

if (MSVC)
    target_compile_options (PosavoixOutils PRIVATE /utf-8 /MP /bigobj)
endif()

target_link_libraries (PosavoixOutils PRIVATE juce::juce_audio_formats juce::juce_dsp juce::juce_recommended_config_flags)
set_target_properties (PosavoixOutils PROPERTIES EXCLUDE_FROM_ALL TRUE)
