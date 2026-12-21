cmake_minimum_required(VERSION 3.22)
project(GuitarToMidi VERSION 0.3.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GTM_BUILD_PLUGIN "Build the JUCE VST3 and Standalone targets" ON)
option(GTM_BUILD_TESTS "Build dependency-free DSP tests" ON)
option(GTM_ENABLE_GDI2M "Enable ONNX Runtime for the gdi2m backend" OFF)
set(GTM_MODEL_DIR "" CACHE PATH "Optional directory with gdi2m.onnx, gdi2m.json and gdi2m_front.bin for Windows VST3")
set(JUCE_SOURCE_DIR "" CACHE PATH "Optional existing JUCE checkout")
set(ONNXRUNTIME_ROOT "" CACHE PATH "ONNX Runtime distribution or installation prefix")

add_library(gtm_dsp STATIC
    Source/dsp/InputConditioner.cpp
    Source/dsp/HarmonicDictionary.cpp
    Source/dsp/NoteTracker.cpp
    Source/dsp/SpectralDetector.cpp)
target_include_directories(gtm_dsp PUBLIC Source/dsp)
set_target_properties(gtm_dsp PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(GTM_BUILD_TESTS)
    enable_testing()
    add_executable(gtm_core_tests Tests/CoreTests.cpp)
    target_link_libraries(gtm_core_tests PRIVATE gtm_dsp)
    add_test(NAME core COMMAND gtm_core_tests)
    add_executable(gtm_conditioner_tests Tests/ConditionerTests.cpp)
    target_link_libraries(gtm_conditioner_tests PRIVATE gtm_dsp)
    add_test(NAME conditioner COMMAND gtm_conditioner_tests)
    find_package(Threads REQUIRED)
    add_executable(gtm_worker_tests Tests/WorkerTests.cpp
        Source/dsp/AnalysisEngine.cpp Source/dsp/Gdi2mDetector.cpp)
    target_compile_definitions(gtm_worker_tests PRIVATE GTM_ENABLE_GDI2M=0)
    target_link_libraries(gtm_worker_tests PRIVATE gtm_dsp Threads::Threads)
    add_test(NAME worker COMMAND gtm_worker_tests)
endif()

if(GTM_BUILD_PLUGIN)
    if(NOT JUCE_SOURCE_DIR)
        set(JUCE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ThirdParty/JUCE")
    endif()
    if(NOT EXISTS "${JUCE_SOURCE_DIR}/CMakeLists.txt")
        message(FATAL_ERROR "JUCE missing. Run git submodule update --init ThirdParty/JUCE or set JUCE_SOURCE_DIR.")
    endif()
    add_subdirectory("${JUCE_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/JUCE")

    find_package(Threads REQUIRED)
    set(gtm_formats VST3 Standalone)
    if(GTM_MODEL_DIR)
        if(NOT WIN32 OR NOT GTM_ENABLE_GDI2M)
            message(FATAL_ERROR "GTM_MODEL_DIR requires Windows and GTM_ENABLE_GDI2M=ON")
        endif()
        set(gtm_formats VST3)
    endif()
    juce_add_plugin(GuitarToMidi
        COMPANY_NAME "Guitar to MIDI"
        BUNDLE_ID "io.github.jalajalera.guitartomidi"
        PLUGIN_MANUFACTURER_CODE Jala
        PLUGIN_CODE GtMi
        FORMATS ${gtm_formats}
        PRODUCT_NAME "Guitar to MIDI"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT TRUE
        IS_MIDI_EFFECT FALSE
        VST3_CATEGORIES Fx Tools
        COPY_PLUGIN_AFTER_BUILD FALSE)

    target_sources(GuitarToMidi PRIVATE
        Source/plugin/PluginProcessor.cpp
        Source/plugin/PluginEditor.cpp
        Source/dsp/AnalysisEngine.cpp
        Source/dsp/Gdi2mDetector.cpp)
    target_compile_definitions(GuitarToMidi PUBLIC
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
        GTM_ENABLE_GDI2M=$<BOOL:${GTM_ENABLE_GDI2M}>)
    target_link_libraries(GuitarToMidi PRIVATE
        gtm_dsp Threads::Threads juce::juce_audio_utils
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

    if(GTM_ENABLE_GDI2M)
        # An explicit SDK takes precedence. Keep its headers and library together.
        set(ort_search_args "")
        if(ONNXRUNTIME_ROOT)
            set(ort_search_args PATHS "${ONNXRUNTIME_ROOT}" NO_DEFAULT_PATH)
        endif()
        unset(ORT_INCLUDE_DIR CACHE)
        unset(ORT_LIBRARY CACHE)
        find_path(ORT_INCLUDE_DIR NAMES onnxruntime_cxx_api.h
            ${ort_search_args} PATH_SUFFIXES include include/onnxruntime include/onnxruntime/core/session)
        find_library(ORT_LIBRARY NAMES onnxruntime
            ${ort_search_args} PATH_SUFFIXES lib lib64)
        if(NOT ORT_INCLUDE_DIR OR NOT ORT_LIBRARY)
            message(FATAL_ERROR "ONNX Runtime headers/library not found. See README.md for the submodule build, set ONNXRUNTIME_ROOT or use -DGTM_ENABLE_GDI2M=OFF for a spectral-only build.")
        endif()
        target_include_directories(GuitarToMidi PRIVATE "${ORT_INCLUDE_DIR}")
        if(GTM_MODEL_DIR)
            target_compile_definitions(GuitarToMidi PRIVATE GTM_BUNDLED_MODEL=1)
            foreach(asset gdi2m.onnx gdi2m.json gdi2m_front.bin)
                if(NOT EXISTS "${GTM_MODEL_DIR}/${asset}")
                    message(FATAL_ERROR "Missing ${GTM_MODEL_DIR}/${asset}")
                endif()
                add_custom_command(TARGET GuitarToMidi_VST3 POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:GuitarToMidi_VST3>/../Resources"
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${GTM_MODEL_DIR}/${asset}"
                        "$<TARGET_FILE_DIR:GuitarToMidi_VST3>/../Resources/${asset}" VERBATIM)
            endforeach()
        else()
            target_link_libraries(GuitarToMidi PRIVATE "${ORT_LIBRARY}")
        endif()
        # Local runtime distribution: Linux/macOS loader can locate the
        # linked version using the build directory's runtime search path.
        get_filename_component(ORT_LIB_DIR "${ORT_LIBRARY}" DIRECTORY)
        foreach(format IN LISTS gtm_formats)
            set_property(TARGET GuitarToMidi_${format} APPEND PROPERTY BUILD_RPATH "${ORT_LIB_DIR}")
        endforeach()
        if(WIN32)
            unset(ORT_DLL CACHE)
            find_file(ORT_DLL NAMES onnxruntime.dll ${ort_search_args} PATH_SUFFIXES lib bin)
            if(ORT_DLL)
                foreach(format IN LISTS gtm_formats)
                    set(wrapper GuitarToMidi_${format})
                    add_custom_command(TARGET ${wrapper} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ORT_DLL}" "$<TARGET_FILE_DIR:${wrapper}>")
                endforeach()
            elseif(GTM_MODEL_DIR)
                message(FATAL_ERROR "Windows bundle requires onnxruntime.dll")
            else()
                message(WARNING "onnxruntime.dll must be discoverable by the DAW at runtime.")
            endif()
        endif()
    endif()
endif()
