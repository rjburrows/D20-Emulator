# Target/lifecycle pattern adapted from Di-111 plugin/CMakeLists.txt, pinned in
# docs/upstream.md. D-20 hardware, editor, worker and identity are local.
if(D20_ENABLE_COVERAGE)
    file(GLOB D20_PLUGIN_COVERAGE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
    set_property(SOURCE ${D20_PLUGIN_COVERAGE_SOURCES} APPEND PROPERTY COMPILE_OPTIONS -fprofile-instr-generate -fcoverage-mapping)
    set_property(SOURCE ../tests/juce_shell_test.cpp ../tests/midi_output_test.cpp APPEND PROPERTY COMPILE_OPTIONS -fprofile-instr-generate -fcoverage-mapping)
endif()
set(D20_FORMATS Standalone VST3)
if(APPLE)
    list(APPEND D20_FORMATS AU)
endif()
juce_add_plugin(D20Emulator
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/AppIcon.png"
    COMPANY_NAME "MIDI Vintage"
    # Preserve the existing AU/VST3 identity for saved host sessions.
    BUNDLE_ID "org.rolandmidi.d20emulator"
    PLUGIN_MANUFACTURER_CODE Rmid
    PLUGIN_CODE Dtwe
    PRODUCT_NAME "D-20 Emulator"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS ${D20_FORMATS})
if(APPLE)
    # Only the app owns its Dock tile. Never set a DAW's application icon.
    target_sources(D20Emulator_Standalone PRIVATE DockIcon.mm)
    set_source_files_properties(DockIcon.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()
include(../cmake/MacStandaloneWindow.cmake)
use_mac_standalone_window(D20Emulator_Standalone "${D20_PREPARED_JUCE}/modules")
target_sources(D20Emulator PRIVATE PluginProcessor.cpp PluginEditor.cpp SettingsPages.cpp FrontPanel.cpp UserDefault.cpp RomLoader.cpp StateCodec.cpp FloppyManager.cpp ToolsManager.cpp)
target_compile_definitions(D20Emulator PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(D20Emulator PRIVATE d20_machine d20_renderer d20_tools juce::juce_audio_utils juce::juce_cryptography
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Exercise the actual compiled processor/ROM loader, without audio hardware.
add_executable(D20ShellTest)
add_executable(D20CliFixture ../tests/cli_fixture.cpp)
target_link_libraries(D20CliFixture PRIVATE Threads::Threads)
add_dependencies(D20ShellTest D20CliFixture)
target_sources(D20ShellTest PRIVATE ../tests/juce_shell_test.cpp)
target_include_directories(D20ShellTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(D20ShellTest PRIVATE D20Emulator d20_machine
    juce::juce_audio_utils juce::juce_cryptography)
target_compile_definitions(D20ShellTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_compile_definitions(D20ShellTest PRIVATE D20_CLI_FIXTURE="$<TARGET_FILE:D20CliFixture>")
add_test(NAME juce_shell COMMAND D20ShellTest)
add_test(NAME project_regressions COMMAND D20ShellTest --project-regressions)

# The actual prepared-JUCE parsers and worker deadline, without ROMs or devices.
# Kept separate so sanitizers need only the audio-device modules, not the editor.
add_executable(D20MidiBoundaryTest ../tests/juce_sysex_boundary_test.cpp)
target_link_libraries(D20MidiBoundaryTest PRIVATE d20_machine juce::juce_audio_devices
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
target_compile_definitions(D20MidiBoundaryTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
add_test(NAME native_sysex_boundary COMMAND D20MidiBoundaryTest)

# Owned ROMs are optional inputs; public CTest explicitly reports the skip.
add_executable(D20MidiOutputTest ../tests/midi_output_test.cpp)
target_include_directories(D20MidiOutputTest PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(D20MidiOutputTest PRIVATE D20Emulator d20_machine
    juce::juce_audio_utils juce::juce_cryptography)
target_compile_definitions(D20MidiOutputTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
add_test(NAME midi_output_firmware COMMAND D20MidiOutputTest)
set_tests_properties(midi_output_firmware PROPERTIES SKIP_RETURN_CODE 77)

# Apple Silicon's linker signs the executable before the app resources exist.
# Seal the completed bundles, after JUCE has generated VST3 module metadata.
if(APPLE)
    foreach(D20_BUNDLE_TARGET D20Emulator_Standalone D20Emulator_AU D20Emulator_VST3)
        add_custom_command(TARGET ${D20_BUNDLE_TARGET} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_BUNDLE_DIR:${D20_BUNDLE_TARGET}>/Contents/Resources/Licenses"
            COMMAND "${CMAKE_COMMAND}" -E copy
                "${CMAKE_SOURCE_DIR}/third_party/di111-munt/AUTHORS.txt"
                "${CMAKE_SOURCE_DIR}/third_party/di111-munt/COPYING.LESSER.txt"
                "${CMAKE_SOURCE_DIR}/third_party/di111-munt/COPYING.txt"
                "${CMAKE_SOURCE_DIR}/third_party/di111-munt/NOTICE.md"
                "${CMAKE_SOURCE_DIR}/third_party/d20-tools-NOTICE.md"
                "$<TARGET_BUNDLE_DIR:${D20_BUNDLE_TARGET}>/Contents/Resources/Licenses"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_SOURCE_DIR}/LICENSE"
                "$<TARGET_BUNDLE_DIR:${D20_BUNDLE_TARGET}>/Contents/Resources/Licenses/D20-LICENSE.txt"
            COMMAND /usr/bin/codesign --force --deep --sign - "$<TARGET_BUNDLE_DIR:${D20_BUNDLE_TARGET}>"
            VERBATIM)
    endforeach()
endif()

if(APPLE)
    target_sources(D20ShellTest PRIVATE ../tests/hosted_click_mac.mm)
    include(HostedMouse.cmake)
    add_test(NAME hosted_click COMMAND D20ShellTest --hosted-click)
endif()

# Compatibility is mandatory for both installer platforms.
add_test(NAME d20_state_compatibility COMMAND D20ShellTest --compatibility
    "${CMAKE_SOURCE_DIR}/tests/compatibility")
set_tests_properties(d20_state_compatibility PROPERTIES LABELS compatibility TIMEOUT 90)
if(APPLE OR WIN32)
    set(identity_args "$<TARGET_FILE_DIR:D20Emulator_VST3>/../Resources/moduleinfo.json")
    if(APPLE)
        list(APPEND identity_args "$<TARGET_BUNDLE_DIR:D20Emulator_VST3>/Contents/Info.plist"
                                  "$<TARGET_BUNDLE_DIR:D20Emulator_AU>/Contents/Info.plist")
    endif()
    add_test(NAME d20_plugin_identity COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_SOURCE_DIR}/tests/plugin_identity.py" ${identity_args})
    set_tests_properties(d20_plugin_identity PROPERTIES LABELS compatibility)
endif()
