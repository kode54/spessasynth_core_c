cmake_minimum_required(VERSION 3.21)
project(spessasynth_core VERSION 4.4.14 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# ── Options ──────────────────────────────────────────────────────────────────
option(SS_ENABLE_SF3_VORBIS  "Enable SF3 OGG Vorbis decoding via libvorbisfile" ON)
option(SS_ENABLE_SF3_FLAC    "Enable SF3 FLAC decoding via libFLAC"             ON)
option(SS_BUILD_SHARED       "Build as a shared library"                        ON)
option(SS_BUILD_EXAMPLES     "Build example tools"                              ON)

# ── Core source list ─────────────────────────────────────────────────────────
set(SS_SOURCES
    src/utils/byte_functions.c
    src/utils/random.c
    src/utils/file.c
    src/utils/riff_chunk.c
    src/utils/sync_primitives.c
    src/utils/wav_writer.c
    src/midi/midi_loader.c
    src/midi/midi_writer.c
    src/midi/midi_emidi.c
    src/midi/parsers/smf.c
    src/midi/parsers/rmidi.c
    src/midi/parsers/mus.c
    src/midi/parsers/mids.c
    src/midi/parsers/xmi.c
    src/midi/parsers/gmf.c
    src/midi/parsers/hmp.c
    src/midi/parsers/hmi.c
    src/midi/parsers/lds.c
    src/midi/parsers/xmf.c
    src/soundbank/soundbank.c
    src/soundbank/dls_reader.c
    src/soundbank/soundfont_reader.c
    src/synthesizer/audio_engine/channel/render_voice.c
    src/synthesizer/audio_engine/channel/program_change.c
    src/synthesizer/audio_engine/channel/note_on.c
    src/synthesizer/audio_engine/channel/note_off.c
    src/synthesizer/audio_engine/channel/controller_change.c
    src/synthesizer/audio_engine/channel/controller_matrix.c
    src/soundbank/modulator_curve.c
    src/synthesizer/audio_engine/channel/portamento_time.c
    src/synthesizer/audio_engine/channel/reset.c
    src/synthesizer/audio_engine/channel/data_entry.c
    src/synthesizer/audio_engine/channel/awe32_nrpn.c
    src/synthesizer/audio_engine/parameters.c
    src/synthesizer/audio_engine/engine_methods/system_exclusive.c
    src/synthesizer/audio_engine/engine_methods/system_exclusive/universal.c
    src/synthesizer/audio_engine/engine_methods/system_exclusive/roland.c
    src/synthesizer/audio_engine/engine_methods/system_exclusive/yamaha.c
    src/synthesizer/audio_engine/engine_components/voice.c
    src/synthesizer/audio_engine/engine_components/midi_channel.c
    src/synthesizer/audio_engine/engine_components/compute_modulator.c
    src/synthesizer/audio_engine/engine_components/unit_converter.c
    src/synthesizer/audio_engine/engine_components/dsp_chain/wavetable_oscillator.c
    src/synthesizer/audio_engine/engine_components/dsp_chain/volume_envelope.c
    src/synthesizer/audio_engine/engine_components/dsp_chain/lowpass_filter.c
    src/synthesizer/audio_engine/engine_components/dsp_chain/modulation_envelope.c
    src/synthesizer/audio_engine/effects/delay_line.c
    src/synthesizer/audio_engine/effects/dsp/first_order_filter.c
    src/synthesizer/audio_engine/effects/dsp/svf_section.c
    src/synthesizer/audio_engine/effects/dsp/state_variable_filter.c
    src/synthesizer/audio_engine/effects/dsp/lfo.c
    src/synthesizer/audio_engine/effects/dsp/kaiser.c
    src/synthesizer/audio_engine/effects/dsp/oversampler.c
    src/synthesizer/audio_engine/effects/dsp/delay_line.c
    src/synthesizer/audio_engine/effects/dsp/delay_memory.c
    src/synthesizer/audio_engine/effects/dsp/fixed_read.c
    src/synthesizer/audio_engine/effects/dsp/grid_read.c
    src/synthesizer/audio_engine/effects/dsp/faded_read.c
    src/synthesizer/audio_engine/effects/xg/dsp/levels.c
    src/synthesizer/audio_engine/effects/xg/dsp/conversion.c
    src/synthesizer/audio_engine/effects/xg/dsp/blocks/clip_stack.c
    src/synthesizer/audio_engine/effects/xg/dsp/blocks/input_eq.c
    src/synthesizer/audio_engine/effects/xg/dsp/blocks/diffuser.c
    src/synthesizer/audio_engine/effects/xg/dsp/blocks/tapped_line.c
    src/synthesizer/audio_engine/effects/xg/dsp/blocks/modulated_line.c
    src/synthesizer/audio_engine/effects/xg/dsp/blocks/allpass_chain.c
    src/synthesizer/audio_engine/effects/xg/dsp/blocks/drive_section.c
    src/synthesizer/audio_engine/effects/xg/dsp/xg_effect.c
    src/synthesizer/audio_engine/effects/xg/dsp/effect_list.c
    src/synthesizer/audio_engine/effects/xg/dsp/effect_block.c
    src/synthesizer/audio_engine/effects/xg/dsp/xg_blocks.c
    src/synthesizer/audio_engine/effects/xg/dsp/effects/universal.c
    src/synthesizer/audio_engine/effects/xg/dsp/effects/eq.c
    src/synthesizer/audio_engine/effects/xg/dsp/effects/delays.c
    src/synthesizer/audio_engine/effects/xg/dsp/effects/choruses.c
    src/synthesizer/audio_engine/effects/xg/dsp/effects/tremolo.c
    src/synthesizer/audio_engine/effects/xg/dsp/effects/sweep_effect.c
    src/synthesizer/audio_engine/effects/xg/dsp/effects/drives.c
    src/synthesizer/audio_engine/effects/xg/dsp/effects/phasers.c
    src/synthesizer/audio_engine/effects/xg/dsp/effects/auto_wah.c
    src/synthesizer/audio_engine/effects/xg/dsp/effects/symphonic.c
    src/synthesizer/audio_engine/effects/xg/dsp/effects/rotary_speaker.c
    src/synthesizer/audio_engine/effects/xg/dsp/effects/early_reflections.c
    src/synthesizer/audio_engine/effects/xg/dsp/effects/reverbs.c
    src/synthesizer/audio_engine/effects/gs/equalizer.c
    src/synthesizer/audio_engine/effects/gs/chorus.c
    src/synthesizer/audio_engine/effects/gs/delay.c
    src/synthesizer/audio_engine/effects/gs/dsp/glue.c
    src/synthesizer/audio_engine/effects/gs/dsp/conversion.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/first_order_filter.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/delay_line.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/send_input.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/lfo.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/biquad.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/peaking_band.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/output_lag.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/mono_mix.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/mono_pan.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/tremolo.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/phaser.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/wah.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/oversampler.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/state_variable_filter.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/drive.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/amp_simulator.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/shelf_eq.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/enhancer.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/dynamics.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/kaiser.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/crossfade.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/modulated_delay.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/delay.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/stereo_output.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/hrtf_pair.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/positioner_3d.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/output_mode_3d.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/crosstalk_3d.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/rotary.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/lofi_quantizer.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/noise_generator.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/reverb.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/gate_reverb.c
    src/synthesizer/audio_engine/effects/xg/xg_effect.c
    src/synthesizer/audio_engine/effects/xg/xg_dsp_program.c
    src/synthesizer/audio_engine/effects/xg/xg_reverb.c
    src/synthesizer/audio_engine/effects/xg/xg_chorus.c
    src/synthesizer/audio_engine/effects/xg/xg_variation_program.c
    src/synthesizer/audio_engine/effects/xg/xg_delay.c
    src/synthesizer/audio_engine/effects/xg/xg_tremolo.c
    src/synthesizer/audio_engine/effects/xg/xg_modulation.c
    src/synthesizer/audio_engine/effects/xg/xg_mono_effects.c
    src/synthesizer/audio_engine/effects/xg/xg_distortion.c
    src/synthesizer/audio_engine/effects/xg/xg_filter_effects.c
    src/synthesizer/audio_engine/effects/xg/xg_variation.c
    src/synthesizer/audio_engine/effects/reverb/reverb.c
    src/synthesizer/audio_engine/effects/reverb/dattorro.c
    src/synthesizer/audio_engine/effects/insertion_list.c
    src/synthesizer/audio_engine/effects/insertion/convert.c
    src/synthesizer/audio_engine/effects/insertion/utils.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/thru.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/equalizer.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/spectrum.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/enhancer.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/dynamics_effect.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/compressor.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/limiter.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/phaser.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/auto_pan.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/auto_wah.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/drive_effect.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/ph_auto_wah.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/tremolo_effect.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/stereo_modulated_delay.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/stereo_chorus_flanger.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/step_flanger.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/hexa_chorus.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/tremolo_chorus.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/space_d.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/stereo_delay.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/modulation_delay.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/tap_delay.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/time_control_delay.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/three_d.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/three_d_auto.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/three_d_manual.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/three_d_stage_effect.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/three_d_chorus.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/three_d_delay.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/combination_stage.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/drive_combination.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/enhancer_combination.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/modulation_series.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/rotary.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/parallel_stage.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/parallel_combination.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/modulation_parallel.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/lo_fi_1.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/lo_fi_2.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/reverb_effect.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/reverb.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/gate_reverb.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/pitch_shifter.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/formant_filter.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/pitch_shifter_effect.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/two_voice_pitch_shifter.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/feedback_pitch_shifter.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/humanizer.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/ring_modulator.c
    src/synthesizer/audio_engine/effects/gs/dsp/blocks/bass_amp_simulator.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/multi_effect.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/rotary_multi.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/guitar_multis.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/clean_guitar_multi.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/bass_multi.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/rhodes_multi.c
    src/synthesizer/audio_engine/effects/gs/dsp/effects/keyboard_multi.c
    src/synthesizer/processor.c
    src/sequencer/sequencer.c
    src/sflist/sflist.c
    extern/json/json.c
    extern/json/json-builder.c
)

# ── Library target ────────────────────────────────────────────────────────────
if(SS_BUILD_SHARED)
    add_library(spessasynth SHARED ${SS_SOURCES})
    if(MSVC)
        include(GenerateExportHeader)
        GENERATE_EXPORT_HEADER(spessasynth
            BASE_NAME spessasynth
            EXPORT_MACRO_NAME SPESSASYNTH_EXPORTS
            EXPORT_FILE_NAME spessasynth_exports.h
            STATIC_DEFINE SHARED_EXPORTS_BUILT_AS_STATIC)
        include_directories(${CMAKE_CURRENT_BINARY_DIR})
    endif()
else()
    add_library(spessasynth STATIC ${SS_SOURCES})
endif()

set_target_properties(spessasynth PROPERTIES VERSION 4.4.14 SOVERSION 12)

target_include_directories(spessasynth
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
            ${CMAKE_CURRENT_SOURCE_DIR}/include
            ${CMAKE_CURRENT_SOURCE_DIR}/include/spessasynth/sflist
            ${CMAKE_CURRENT_SOURCE_DIR}/extern/json
)

# ── stb_vorbis (header-only; compiled as a unity .c translation unit) ────────
if(SS_ENABLE_SF3_VORBIS)
    if(MSVC)
        find_package(Vorbis CONFIG REQUIRED)
        target_sources(spessasynth PRIVATE src/soundbank/vorbis_decode.c)
        target_link_libraries(spessasynth PRIVATE Vorbis::vorbisfile)
        target_compile_definitions(spessasynth PRIVATE SS_HAVE_LIBVORBISFILE=1)
        message(STATUS "libvorbisfile found")
    else()
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(Vorbis REQUIRED vorbisfile)
            if(Vorbis_FOUND)
                target_sources(spessasynth PRIVATE src/soundbank/vorbis_decode.c)
                include_directories(${Vorbis_INCLUDE_DIRS})
                link_directories(${Vorbis_LIBRARY_DIRS})
                target_link_libraries(spessasynth PRIVATE ${Vorbis_LIBRARIES})
                target_compile_definitions(spessasynth PRIVATE SS_HAVE_LIBVORBISFILE=1)
                message(STATUS "libvorbisfile found")
            else()
                message(STATUS "libvorbisfile not found - Vorbis SF3 sample support disabled.")
            endif()
        else()
            message(STATUS "pkgconfig not found - Vorbis SF3 sample support disabled.")
        endif()
    endif()
endif()

# ── libFLAC ──────────────────────────────────────────────────────────────────
if(SS_ENABLE_SF3_FLAC)
    if(MSVC)
        find_package(FLAC CONFIG REQUIRED)
        target_sources(spessasynth PRIVATE src/soundbank/flac_decode.c)
        target_link_libraries(spessasynth PRIVATE FLAC::FLAC)
        target_compile_definitions(spessasynth PRIVATE SS_HAVE_LIBFLAC=1)
        message(STATUS "libFLAC found")
    else()
        find_package(Threads QUIET)
        find_package(FLAC QUIET)
        if(FLAC_FOUND)
            target_sources(spessasynth PRIVATE src/soundbank/flac_decode.c)
            target_link_libraries(spessasynth PRIVATE FLAC::FLAC)
            target_compile_definitions(spessasynth PRIVATE SS_HAVE_LIBFLAC=1)
            message(STATUS "libFLAC found")
        else()
            find_package(PkgConfig QUIET)
            if(PKG_CONFIG_FOUND)
                pkg_check_modules(FLAC flac)
            endif()
            if(FLAC_FOUND)
                target_sources(spessasynth PRIVATE src/soundbank/flac_decode.c)
                target_include_directories(spessasynth PRIVATE ${FLAC_INCLUDE_DIRS})
                target_link_libraries(spessasynth PRIVATE ${FLAC_LIBRARIES})
                target_compile_definitions(spessasynth PRIVATE SS_HAVE_LIBFLAC=1)
            else()
                message(WARNING "libFLAC not found — FLAC SF3 sample support disabled.")
            endif()
        endif()
    endif()
endif()

# ── zlib (XMF compressed FileNodes) ──────────────────────────────────────────
find_package(ZLIB)
if(ZLIB_FOUND)
    target_link_libraries(spessasynth PRIVATE ZLIB::ZLIB)
    target_compile_definitions(spessasynth PRIVATE SS_HAVE_ZLIB=1)
    message(STATUS "zlib found - compressed XMF FileNodes supported")
else()
    message(STATUS "zlib not found - compressed XMF FileNodes will not load")
endif()

# ── Math ─────────────────────────────────────────────────────────────────────
if(NOT MSVC)
target_link_libraries(spessasynth PRIVATE m)
endif()

# ── Warnings ─────────────────────────────────────────────────────────────────
if(MSVC)
    target_compile_options(spessasynth PRIVATE /W3)
else()
    target_compile_options(spessasynth PRIVATE -Wall -Wextra -Wno-unused-parameter -pedantic)
endif()

# ── Examples ─────────────────────────────────────────────────────────────────
if(SS_BUILD_EXAMPLES)
    add_executable(spessasynth-example examples/example.c)
    target_link_libraries(spessasynth-example PRIVATE spessasynth)
    if(NOT MSVC)
        target_link_libraries(spessasynth-example PRIVATE m)
    endif()
    target_include_directories(spessasynth-example PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/examples
    )
    if(NOT MSVC)
        target_compile_options(spessasynth-example PRIVATE -Wall -Wextra -Wno-unused-parameter -pedantic)
    endif()
endif()

# ── Install ──────────────────────────────────────────────────────────────────
include(GNUInstallDirs)
install(TARGETS spessasynth
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
