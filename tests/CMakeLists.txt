find_package(SDL2 REQUIRED)
find_package(SDL2_mixer REQUIRED)
add_executable(audio_test audio_test.cpp)
target_link_libraries(audio_test PRIVATE Freesynd::Engine Freesynd::Engine::SdlMixer Freesynd::Utils SDL2::Mixer SDL2::Main)
target_compile_definitions(audio_test PRIVATE HAVE_SDL_MIXER=1)
if(WIN32)
  file(GLOB AUDIO_TEST_DLLS "${CMAKE_SOURCE_DIR}/extern/*/lib/${FREESYND_ARCH}/*.dll")
  add_custom_command(TARGET audio_test POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AUDIO_TEST_DLLS} "$<TARGET_FILE_DIR:audio_test>" VERBATIM)
endif()
add_test(NAME audio_regression COMMAND audio_test)
set_tests_properties(audio_regression PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy")

add_executable( campaign_test campaign_test.cpp ../game/core/gamecontroller.cpp ../game/core/gamesession.cpp )
target_include_directories( campaign_test PRIVATE ../game )
target_link_libraries( campaign_test PRIVATE Freesynd::Kernel Freesynd::Engine Freesynd::Utils )
target_compile_definitions( campaign_test PRIVATE FS_TEST_DATA="${CMAKE_SOURCE_DIR}/data" FS_TEST_ARTIFACTS="${CMAKE_BINARY_DIR}/test-artifacts" )
add_test( NAME campaign_regression COMMAND campaign_test )

add_executable( display_test display_test.cpp )
target_link_libraries( display_test PRIVATE Freesynd::Engine Freesynd::Engine::Sdl )
add_test( NAME display_regression COMMAND display_test )
set_tests_properties( display_regression PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy" )

add_executable( settings_test settings_test.cpp )
target_link_libraries( settings_test PRIVATE Freesynd::Engine Freesynd::Utils )
target_compile_definitions( settings_test PRIVATE FS_TEST_DATA="${CMAKE_SOURCE_DIR}/data" FS_TEST_ARTIFACTS="${CMAKE_BINARY_DIR}/test-artifacts" )
add_test( NAME settings_regression COMMAND settings_test )
if ( WIN32 )
    foreach ( test_target campaign_test display_test settings_test )
        add_custom_command( TARGET ${test_target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AUDIO_TEST_DLLS} "$<TARGET_FILE_DIR:${test_target}>" VERBATIM )
    endforeach ( )
endif ( )

add_executable( emissive_test emissive_test.cpp )
target_link_libraries( emissive_test PRIVATE Freesynd::Engine Freesynd::Engine::Sdl Freesynd::Utils )
if ( WIN32 )
    add_custom_command(
        TARGET emissive_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AUDIO_TEST_DLLS}
        "$<TARGET_FILE_DIR:emissive_test>"
        VERBATIM
    )
endif ( )
add_test( NAME emissive_regression COMMAND emissive_test )
add_executable( environment_test environment_test.cpp weather_palette_test.cpp )
target_include_directories( environment_test PRIVATE ../game )
target_link_libraries( environment_test PRIVATE Freesynd::Engine Freesynd::Engine::Sdl Freesynd::Utils )
if ( WIN32 )
    add_custom_command(
        TARGET environment_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AUDIO_TEST_DLLS}
        "$<TARGET_FILE_DIR:environment_test>"
        VERBATIM
    )
endif ( )
add_test( NAME environment_regression COMMAND environment_test )

set_tests_properties( emissive_regression environment_regression PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy" )
