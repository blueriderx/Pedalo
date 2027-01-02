cmake_minimum_required(VERSION 3.24)
# The C++ runtime goes into the executables, so nothing else needs to be installed.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# macOS: Apple Silicon and Intel in one app. Set before project(), which reads them.
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Oldest macOS to support")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
project(Pedalo VERSION 0.3.5 LANGUAGES C CXX)
set(PEDALO_SOURCE_URL "https://github.com/blueriderx/Pedalo")

get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT multi_config AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE) # an unoptimised NAM can't keep up
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)
option(PEDALO_BUILD_TESTS "Build the test runner and its fixture plug-in" ON)

if(ANDROID)
  # JUCE logs assertions there even in release builds, with each source file's full path: keep this machine's folders out of the app.
  add_compile_options("-ffile-prefix-map=${CMAKE_SOURCE_DIR}=.")
endif()

# ---- Dependencies (pinned). A checkout in external/ is used when present. ----
include(FetchContent)
if(EXISTS "${CMAKE_SOURCE_DIR}/external/JUCE/CMakeLists.txt")
  set(FETCHCONTENT_SOURCE_DIR_JUCE "${CMAKE_SOURCE_DIR}/external/JUCE")
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/external/NeuralAmpModelerCore/NAM/dsp.h")
  set(FETCHCONTENT_SOURCE_DIR_NAMCORE "${CMAKE_SOURCE_DIR}/external/NeuralAmpModelerCore")
endif()
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.7 GIT_SHALLOW ON)
# SOURCE_SUBDIR points at a folder without a CMakeLists: we only want the sources, not NAM's own tools.
FetchContent_Declare(namcore GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore.git GIT_TAG v0.6.2
                     GIT_SHALLOW ON SOURCE_SUBDIR NAM)
# Header only: keep their own CMake projects out.
FetchContent_Declare(stretch GIT_REPOSITORY https://github.com/Signalsmith-Audio/signalsmith-stretch.git GIT_TAG 1.4.0
                     GIT_SHALLOW ON SOURCE_SUBDIR headers-only)
FetchContent_Declare(linear GIT_REPOSITORY https://github.com/Signalsmith-Audio/linear.git GIT_TAG 0.6.6
                     GIT_SHALLOW ON SOURCE_SUBDIR headers-only)
FetchContent_MakeAvailable(JUCE namcore stretch linear)

if(MSVC)
  add_compile_options(/utf-8 /MP)
endif()

# ---- Neural Amp Modeler ----
# An OBJECT library on purpose: model architectures register themselves through static
# initialisers, which the linker would drop from a static library.
file(GLOB NAM_SOURCES CONFIGURE_DEPENDS "${namcore_SOURCE_DIR}/NAM/*.cpp" "${namcore_SOURCE_DIR}/NAM/*/*.cpp")
add_library(nam_core OBJECT ${NAM_SOURCES} src/engine/NamModel.cpp src/engine/NamModel.h)
target_include_directories(nam_core SYSTEM PRIVATE
  "${namcore_SOURCE_DIR}"
  "${namcore_SOURCE_DIR}/NAM"
  "${namcore_SOURCE_DIR}/Dependencies/eigen"
  "${namcore_SOURCE_DIR}/Dependencies/nlohmann"
  "${namcore_SOURCE_DIR}/Dependencies/AudioDSPTools")
target_compile_definitions(nam_core PRIVATE NAM_SAMPLE_FLOAT NAM_ENABLE_A2_FAST NOMINMAX WIN32_LEAN_AND_MEAN)
if(MSVC)
  set(NAM_ARCH_OPTIONS /arch:AVX2 /bigobj /W0)
  target_compile_options(nam_core PRIVATE ${NAM_ARCH_OPTIONS} $<$<CONFIG:Release>:/O2 /Ob3 /fp:fast>)
else()
  set(NAM_ARCH_OPTIONS -w)
  if(APPLE)
    list(APPEND NAM_ARCH_OPTIONS -Xarch_x86_64 -march=haswell) # the Intel half only; ARM always has NEON
  elseif(ANDROID)
    list(APPEND NAM_ARCH_OPTIONS -fsigned-char) # WDL (in AudioDSPTools) refuses to build where char is unsigned, as on ARM Linux
  endif()
  # NAM checks its input with isfinite(), so infinities and NaNs have to keep working.
  target_compile_options(nam_core PRIVATE ${NAM_ARCH_OPTIONS} $<$<CONFIG:Release>:-O3 -ffast-math -fno-finite-math-only>)
endif()

# ---- Splitting songs into stems: desktop only, it takes about 2.6 GB per worker ----
if(IOS OR ANDROID)
  set(PEDALO_SEPARATION 0)
else()
  set(PEDALO_SEPARATION 1)
  find_package(Git REQUIRED)
  # The patch makes group_norm walk memory in order, several times faster. Checking out first makes applying it again harmless.
  FetchContent_Declare(demucs GIT_REPOSITORY https://github.com/sevagh/demucs.cpp.git GIT_TAG 4edae497a114de1ccb17ac9b4a2b8fc0144714d7
                       GIT_SUBMODULES "" SOURCE_SUBDIR src
                       PATCH_COMMAND "${GIT_EXECUTABLE}" checkout -- src/layers.cpp
                             COMMAND "${GIT_EXECUTABLE}" apply "${CMAKE_SOURCE_DIR}/cmake/demucs-group-norm.patch")
  FetchContent_MakeAvailable(demucs)
  file(GLOB DEMUCS_SOURCES CONFIGURE_DEPENDS "${demucs_SOURCE_DIR}/src/*.cpp")
  add_library(demucs_core STATIC ${DEMUCS_SOURCES} src/practice/Demucs.cpp src/practice/Demucs.h src/practice/DemucsQuiet.h)
  target_include_directories(demucs_core SYSTEM PRIVATE "${demucs_SOURCE_DIR}/src" "${namcore_SOURCE_DIR}/Dependencies/eigen")
  # Eigen's templates are inline: built with other settings than in nam_core (EIGEN_USE_BLAS replaces some), the linker would
  # keep one copy for both. Renaming the namespace here gives these sources their own.
  target_compile_definitions(demucs_core PRIVATE Eigen=PedaloDemucsEigen NDEBUG $<$<BOOL:${APPLE}>:EIGEN_USE_BLAS>)
  if(MSVC)
    target_compile_options(demucs_core PRIVATE ${NAM_ARCH_OPTIONS} "/FI${CMAKE_SOURCE_DIR}/src/practice/DemucsQuiet.h" $<$<CONFIG:Release>:/O2 /Ob3 /fp:fast>)
  else()
    # Optimised in every configuration: unoptimised Eigen would take hours per song.
    target_compile_options(demucs_core PRIVATE ${NAM_ARCH_OPTIONS} "-include${CMAKE_SOURCE_DIR}/src/practice/DemucsQuiet.h" -O3 -ffast-math -fno-finite-math-only)
  endif()
  if(APPLE)
    target_link_libraries(demucs_core PRIVATE "-framework Accelerate") # its BLAS: faster than Eigen's own matrix products
  endif()
endif()

# ---- The YouTube player of the jam tracks: desktop only; phones open YouTube itself ----
if(WIN32)
  include(cmake/WebView2.cmake)
endif()
if(IOS OR ANDROID)
  set(PEDALO_VIDEO 0)
else()
  set(PEDALO_VIDEO 1)
endif()

# ---- Documents and pictures inside the app ----
include(cmake/Notices.cmake)
# The support QR codes stay out of the phone and tablet apps: store payment rules.
if(NOT (IOS OR ANDROID))
  set(SUPPORT_PICTURES assets/support-kakao.jpg assets/support-toss.jpg)
endif()
file(GLOB GEAR_PICTURES CONFIGURE_DEPENDS assets/gear/*.webp) # made by assets/gear/make_gear.py
juce_add_binary_data(PedaloData HEADER_NAME PedaloData.h NAMESPACE PedaloData
  SOURCES ${GEAR_PICTURES} assets/gear/gear.json assets/plugins/packages.json LICENSE PRIVACY.md "${NOTICES_FILE}" assets/icon.png ${SUPPORT_PICTURES})

# ---- Everything except main(), so the app and the tests run the same code ----
add_library(pedalo_core STATIC
  src/engine/Block.h       src/engine/MidiTrigger.h
  src/engine/Blocks.h      src/engine/Blocks.cpp
  src/engine/Pedals.h      src/engine/Pedals.cpp
  src/engine/Drives.h      src/engine/Drives.cpp     src/engine/PedalMath.h
  src/engine/Tone.h        src/engine/Tone.cpp
  src/engine/Pitch.h       src/engine/Pitch.cpp
  src/engine/Amps.h        src/engine/Amps.cpp
  src/engine/CabinetData.h src/engine/CabinetData.cpp
  src/engine/Modulation.h  src/engine/Modulation.cpp
  src/engine/PluginBlock.h src/engine/PluginBlock.cpp
  src/engine/PluginReaper.h src/engine/PluginReaper.cpp
  src/engine/Engine.h      src/engine/Engine.cpp
  src/engine/DspUtils.h
  src/engine/PitchDetector.h
  src/practice/Practice.h src/practice/Practice.cpp
  src/practice/Rhythm.h   src/practice/Rhythm.cpp
  src/practice/Player.h   src/practice/Player.cpp
  src/practice/SongAnalysis.h src/practice/SongAnalysis.cpp
  src/practice/Looper.h   src/practice/Looper.cpp
  src/practice/Recorder.h src/practice/Recorder.cpp
  src/practice/JamTracks.h src/practice/JamTracks.cpp
  src/practice/SongBook.h src/practice/SongBook.cpp
  src/practice/Scales.h
  src/session/Session.h       src/session/Session.cpp
  src/session/FactoryPresets.h src/session/FactoryPresets.cpp
  src/session/PluginScanner.h src/session/PluginScanner.cpp
  src/session/Updater.h       src/session/Updater.cpp
  src/session/History.cpp
  src/session/AutoLevel.h    src/session/AutoLevel.cpp
  src/session/Setlist.h      src/session/Setlist.cpp
  src/session/Backup.h       src/session/Backup.cpp
  src/session/Packages.h     src/session/Packages.cpp
  src/session/Tone3000.h     src/session/Tone3000.cpp
  src/session/MidiController.h src/session/MidiController.cpp
  src/ui/Skin.h src/ui/Skin.cpp
  src/ui/Gear.h src/ui/Gear.cpp
  src/ui/Style.h
  src/Language.h
  src/ui/AboutPanel.h    src/ui/AboutPanel.cpp
  src/ui/AudioPanel.h    src/ui/AudioPanel.cpp
  src/ui/BlockCard.h     src/ui/BlockCard.cpp
  src/ui/BlockPicker.h   src/ui/BlockPicker.cpp
  src/ui/InputPitch.h
  src/ui/FlowView.cpp src/ui/FlowView.h
  src/ui/MidiPanel.h     src/ui/MidiPanel.cpp
  src/ui/KnobPicker.h    src/ui/KnobPicker.cpp
  src/ui/SetlistPanel.h  src/ui/SetlistPanel.cpp
  src/ui/PackagesPanel.h src/ui/PackagesPanel.cpp
  src/ui/Tone3000Panel.h src/ui/Tone3000Panel.cpp
  src/ui/PracticePanel.h src/ui/PracticePanel.cpp
  src/ui/PracticeParts.h src/ui/RecordingPage.cpp
  src/ui/JamPage.cpp     src/ui/BackingPage.cpp src/ui/LooperPage.cpp
  src/ui/ToolsPanel.h    src/ui/ToolsPanel.cpp
  src/ui/MainComponent.h src/ui/MainComponent.cpp)
target_include_directories(pedalo_core PUBLIC src)
target_include_directories(pedalo_core SYSTEM PRIVATE "${stretch_SOURCE_DIR}/include" "${linear_SOURCE_DIR}/include")
# Apple's FFT for the stretcher; elsewhere its own
set_source_files_properties(src/practice/Player.cpp PROPERTIES COMPILE_DEFINITIONS "$<$<BOOL:${APPLE}>:SIGNALSMITH_USE_ACCELERATE>")
if(PEDALO_SEPARATION)
  target_sources(pedalo_core PRIVATE src/practice/Separator.h src/practice/Separator.cpp)
  target_link_libraries(pedalo_core PRIVATE demucs_core)
endif()
target_compile_definitions(pedalo_core PUBLIC PEDALO_SEPARATION=${PEDALO_SEPARATION})
# Off in the builds that are published, until the official logos and the marks on loaded blocks are in, which TONE3000 asks for
option(PEDALO_TONE3000 "Show the menu entries for TONE3000" OFF)
target_compile_definitions(pedalo_core PUBLIC
  PEDALO_TONE3000=$<BOOL:${PEDALO_TONE3000}> PEDALO_VIDEO=${PEDALO_VIDEO} JUCE_WEB_BROWSER=${PEDALO_VIDEO} JUCE_USE_CURL=0
  $<$<BOOL:${WIN32}>:JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1>
  JUCE_PLUGINHOST_VST3=1
  JUCE_USE_MP3AUDIOFORMAT=1
  $<$<BOOL:${WIN32}>:JUCE_ASIO=1> $<$<BOOL:${WIN32}>:JUCE_WASAPI=1> $<$<BOOL:${WIN32}>:JUCE_DIRECTSOUND=1>
  $<$<BOOL:${APPLE}>:JUCE_PLUGINHOST_AU=1>
  JUCE_MODAL_LOOPS_PERMITTED=0
  PEDALO_VERSION="${PROJECT_VERSION}" PEDALO_SOURCE_URL="${PEDALO_SOURCE_URL}")
target_link_libraries(pedalo_core
  PRIVATE PedaloData juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp juce::juce_cryptography
  PUBLIC juce::juce_recommended_config_flags)
if(WIN32)
  target_link_libraries(pedalo_core PRIVATE pedalo_webview2 crypt32)
endif()
# JUCE modules are compiled once here; consumers only need their headers and definitions.
target_include_directories(pedalo_core INTERFACE $<TARGET_PROPERTY:pedalo_core,INCLUDE_DIRECTORIES>)
target_compile_definitions(pedalo_core INTERFACE $<TARGET_PROPERTY:pedalo_core,COMPILE_DEFINITIONS>)
target_sources(pedalo_core INTERFACE $<TARGET_OBJECTS:nam_core>)

# ---- App ----
juce_add_gui_app(Pedalo PRODUCT_NAME "Pedalo" COMPANY_NAME "Pedalo" VERSION ${PROJECT_VERSION}
  BUNDLE_ID io.github.blueriderx.pedalo
  MICROPHONE_PERMISSION_ENABLED TRUE
  MICROPHONE_PERMISSION_TEXT "Pedalo plays your guitar through the audio input. It is recorded only when you start a recording, and the recording stays on this device."
  # iOS only: the Documents folder shows up in the Files app, where NAM models and IRs are put
  FILE_SHARING_ENABLED TRUE DOCUMENT_BROWSER_ENABLED TRUE
  # iOS only: the phone layout is made for portrait; iPads keep every orientation
  IPHONE_SCREEN_ORIENTATIONS UIInterfaceOrientationPortrait
  # macOS: jam tracks at http:// addresses, such as internet radio; only inside the web view
  PLIST_TO_MERGE "<plist><dict><key>NSAppTransportSecurity</key><dict><key>NSAllowsArbitraryLoadsInWebContent</key><true/></dict></dict></plist>"
  ICON_BIG "${CMAKE_SOURCE_DIR}/assets/icon.png" ICON_SMALL "${CMAKE_SOURCE_DIR}/assets/icon-small.png")
target_sources(Pedalo PRIVATE src/Main.cpp)
target_link_libraries(Pedalo PRIVATE pedalo_core)
if(ANDROID)
  # JUCE's CMake makes only the native library on Android; android/ packages it under the name JUCE's Java code loads.
  set_target_properties(Pedalo PROPERTIES OUTPUT_NAME juce_jni)
endif()

# ---- Installer: cmake --build build --config Release --target installer ----
if(APPLE)
  # "-" signs for this Mac only. To give the app to others, pass a "Developer ID Application" identity and notarise the image.
  set(PEDALO_SIGN_IDENTITY "-" CACHE STRING "codesign identity")
  if(PEDALO_SIGN_IDENTITY STREQUAL "-")
    set(sign_options --force --sign -)
  else()
    set(sign_options --force --options runtime --timestamp --entitlements "${CMAKE_SOURCE_DIR}/installer/Pedalo.entitlements" --sign "${PEDALO_SIGN_IDENTITY}")
  endif()
  set(stage "${CMAKE_BINARY_DIR}/dmg")
  add_custom_target(installer
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${stage}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${stage}" "${CMAKE_BINARY_DIR}/installer"
    COMMAND ditto "$<TARGET_BUNDLE_DIR:Pedalo>" "${stage}/Pedalo.app"
    COMMAND codesign ${sign_options} "${stage}/Pedalo.app"
    COMMAND ${CMAKE_COMMAND} -E create_symlink /Applications "${stage}/Applications"
    COMMAND hdiutil create -volname Pedalo -srcfolder "${stage}" -ov -format UDZO "${CMAKE_BINARY_DIR}/installer/Pedalo-${PROJECT_VERSION}.dmg"
    DEPENDS Pedalo VERBATIM)
endif()
find_program(ISCC NAMES ISCC HINTS "${CMAKE_BINARY_DIR}/tools/inno" "$ENV{ProgramFiles\(x86\)}/Inno Setup 6" "$ENV{LOCALAPPDATA}/Programs/Inno Setup 6")
if(ISCC AND WIN32)
  add_custom_target(installer
    COMMAND "${CMAKE_COMMAND}" "-DLIST=${CMAKE_SOURCE_DIR}/assets/plugins/packages.json" "-DOUT=${CMAKE_BINARY_DIR}/plugins" "-DCACHE=${CMAKE_BINARY_DIR}/plugins-cache"
            "-DLICENCES=${CMAKE_SOURCE_DIR}" -P "${CMAKE_SOURCE_DIR}/cmake/Plugins.cmake"
    COMMAND "${ISCC}" /Qp "/DAppVersion=${PROJECT_VERSION}" "/DAppExe=$<TARGET_FILE:Pedalo>" "/DNotices=${NOTICES_FILE}" "/DPlugins=${CMAKE_BINARY_DIR}/plugins"
            "/DOutput=${CMAKE_BINARY_DIR}/installer" "${CMAKE_SOURCE_DIR}/installer/Pedalo.iss"
    DEPENDS Pedalo VERBATIM)
elseif(WIN32)
  message(STATUS "Inno Setup 6 not found: no installer target")
endif()

# ---- Tests ----
if(PEDALO_BUILD_TESTS)
  enable_testing()
  juce_add_plugin(HostFixture PRODUCT_NAME "HostFixture" COMPANY_NAME "PedaloTests" FORMATS VST3
    PLUGIN_MANUFACTURER_CODE Nmht PLUGIN_CODE Fixt IS_SYNTH FALSE VST3_AUTO_MANIFEST FALSE COPY_PLUGIN_AFTER_BUILD FALSE)
  target_sources(HostFixture PRIVATE tests/fixture/Fixture.cpp)
  target_compile_definitions(HostFixture PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
  target_link_libraries(HostFixture PRIVATE juce::juce_audio_processors PUBLIC juce::juce_recommended_config_flags)

  juce_add_console_app(PedaloTests PRODUCT_NAME "PedaloTests")
  target_sources(PedaloTests PRIVATE tests/Tests.cpp tests/EffectTests.cpp tests/AmpTests.cpp tests/PracticeTests.cpp tests/UpdaterTests.cpp tests/Tone3000Tests.cpp tests/RigTests.cpp tests/Screenshots.cpp tests/NamReference.cpp)
  target_include_directories(PedaloTests SYSTEM PRIVATE $<TARGET_PROPERTY:nam_core,INCLUDE_DIRECTORIES>)
  set_source_files_properties(tests/NamReference.cpp PROPERTIES
    COMPILE_DEFINITIONS "NAM_SAMPLE_FLOAT;NAM_ENABLE_A2_FAST" COMPILE_OPTIONS "${NAM_ARCH_OPTIONS}")
  target_link_libraries(PedaloTests PRIVATE pedalo_core $<$<BOOL:${WIN32}>:dbghelp>)
  target_link_options(PedaloTests PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/DEBUG>) # symbols for the stack dumps
  target_compile_definitions(PedaloTests PRIVATE
    TEST_MODEL_DIR="${namcore_SOURCE_DIR}/example_models"
    TEST_FIXTURE_VST3="$<GENEX_EVAL:$<TARGET_PROPERTY:HostFixture_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
  add_dependencies(PedaloTests HostFixture_VST3)
  foreach(group dsp effects amps nam ir engine lanes session midi plugin tuner ui practice updater tone3000 rig)
    add_test(NAME ${group} COMMAND PedaloTests ${group})
    set_tests_properties(${group} PROPERTIES TIMEOUT 120)
  endforeach()
  add_test(NAME bench COMMAND PedaloTests bench)
  set_tests_properties(bench PROPERTIES RUN_SERIAL ON TIMEOUT 120)
  if(PEDALO_SEPARATION)
    target_sources(PedaloTests PRIVATE tests/SeparatorTests.cpp)
    add_test(NAME separator COMMAND PedaloTests separator)
    set_tests_properties(separator PROPERTIES TIMEOUT 120)
  endif()
endif()
