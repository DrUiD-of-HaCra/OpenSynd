find_package( SDL2 REQUIRED )
add_executable( scaling_settings_test scaling_settings_test.cpp )
target_link_libraries( scaling_settings_test PRIVATE Freesynd::Engine Freesynd::Utils )
target_compile_definitions(
    scaling_settings_test
    PRIVATE FS_TEST_DATA="${CMAKE_SOURCE_DIR}/data"
    FS_TEST_ARTIFACTS="${CMAKE_BINARY_DIR}/test-artifacts"
)
add_test( NAME scaling_settings_regression COMMAND scaling_settings_test )
if ( WIN32 )
    file( GLOB SCALING_TEST_DLLS "${CMAKE_SOURCE_DIR}/extern/*/lib/${FREESYND_ARCH}/*.dll" )
    add_custom_command(
        TARGET scaling_settings_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SCALING_TEST_DLLS}
        "$<TARGET_FILE_DIR:scaling_settings_test>"
        VERBATIM
    )
endif ( )
add_executable( session_tape_test session_tape_test.cpp )
target_link_libraries( session_tape_test PRIVATE Freesynd::Utils )
target_compile_definitions(
    session_tape_test
    PRIVATE FS_TEST_ARTIFACTS="${CMAKE_BINARY_DIR}/test-artifacts"
)
add_test( NAME session_tape_regression COMMAND session_tape_test )
add_executable(
    campaign_test campaign_test.cpp ../game/core/gamecontroller.cpp ../game/core/gamesession.cpp
    ../game/core/testlevel.cpp
)
target_include_directories( campaign_test PRIVATE ../game )
target_link_libraries( campaign_test PRIVATE Freesynd::Kernel Freesynd::Engine Freesynd::Utils )
target_compile_definitions(
    campaign_test
    PRIVATE FS_TEST_DATA="${CMAKE_SOURCE_DIR}/data"
    FS_TEST_ARTIFACTS="${CMAKE_BINARY_DIR}/test-artifacts"
)
add_test( NAME campaign_regression COMMAND campaign_test )
if ( USE_SDL_MIXER )
    find_package( SDL2_mixer REQUIRED )
endif ( )
add_executable( frame_limiter_test frame_limiter_test.cpp )
target_link_libraries( frame_limiter_test PRIVATE Freesynd::Engine Freesynd::Utils )
add_test( NAME frame_limiter_regression COMMAND frame_limiter_test )
if ( WIN32 )
    file( GLOB AUDIO_TEST_DLLS "${CMAKE_SOURCE_DIR}/extern/*/lib/${FREESYND_ARCH}/*.dll" )
endif ( )
if ( USE_SDL_MIXER )
    add_executable( audio_test audio_test.cpp )
    target_link_libraries(
        audio_test
        PRIVATE Freesynd::Engine Freesynd::Engine::Sdl Freesynd::Engine::SdlMixer Freesynd::Utils
        SDL2::Mixer SDL2::Main
    )
    target_compile_definitions( audio_test PRIVATE HAVE_SDL_MIXER=1 )
    if ( WIN32 )
        file( GLOB AUDIO_TEST_DLLS "${CMAKE_SOURCE_DIR}/extern/*/lib/${FREESYND_ARCH}/*.dll" )
        add_custom_command(
            TARGET audio_test POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AUDIO_TEST_DLLS}
            "$<TARGET_FILE_DIR:audio_test>"
            VERBATIM
        )
    endif ( )
    add_test( NAME audio_regression COMMAND audio_test )
    set_tests_properties(
        audio_regression
        PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy;SDL_VIDEODRIVER=dummy"
    )
else ( )
    add_executable( default_audio_test default_audio_test.cpp )
    target_link_libraries( default_audio_test PRIVATE Freesynd::Engine Freesynd::Utils )
    if ( WIN32 )
        add_custom_command(
            TARGET default_audio_test POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AUDIO_TEST_DLLS}
            "$<TARGET_FILE_DIR:default_audio_test>"
            VERBATIM
        )
    endif ( )
    add_test( NAME default_audio_regression COMMAND default_audio_test )
endif ( )

add_executable( display_test display_test.cpp )
target_compile_definitions(
    display_test
    PRIVATE FS_TEST_ARTIFACTS="${CMAKE_BINARY_DIR}/test-artifacts"
)
target_link_libraries( display_test PRIVATE Freesynd::Engine Freesynd::Engine::Sdl )
if ( WIN32 )
    add_custom_command(
        TARGET display_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AUDIO_TEST_DLLS}
        "$<TARGET_FILE_DIR:display_test>"
        VERBATIM
    )
endif ( )
add_test( NAME display_regression COMMAND display_test )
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
set_tests_properties(
    environment_regression
    PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy"
)
set_tests_properties(
    emissive_regression
    PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy"
)
add_test( NAME lighting_regression COMMAND display_test --lighting-only )
set_tests_properties(
    lighting_regression
    PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy"
)
add_test( NAME display_init_failure COMMAND display_test --init-failure )
set_tests_properties(
    display_init_failure
    PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=nonexistent;SDL_AUDIODRIVER=dummy"
)
add_test( NAME display_renderer_failure COMMAND display_test --init-failure )
set_tests_properties(
    display_renderer_failure
    PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy"
)
set_tests_properties(
    display_regression
    PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy"
)

add_executable( debug_test debug_test.cpp )
target_include_directories( debug_test PRIVATE ../engine/include )
target_link_libraries( debug_test PRIVATE Freesynd::Utils Freesynd::Engine::Sdl )
target_compile_definitions( debug_test PRIVATE FS_TEST_ARTIFACTS="${CMAKE_BINARY_DIR}/test-artifacts" )
if ( WIN32 )
    add_custom_command(
        TARGET debug_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AUDIO_TEST_DLLS} "$<TARGET_FILE_DIR:debug_test>"
        VERBATIM
    )
endif ( )
add_test( NAME debug_regression COMMAND debug_test )
set_tests_properties(
    debug_regression
    PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy" TIMEOUT 30
)

add_executable(
    gameplay_input_test
    gameplay_input_test.cpp
    minimap_input_checks.cpp
    ../game/menus/gameplaymenu.cpp
    ../game/menus/sessionreplay.cpp
    ../game/menus/maprenderer.cpp
    ../game/menus/minimaprenderer.cpp
    ../game/menus/agentselectorrenderer.cpp
    ../game/menus/squadselection.cpp
    ../game/core/gamecontroller.cpp
    ../game/core/gamesession.cpp
    ../game/core/testlevel.cpp
)
target_include_directories( gameplay_input_test PRIVATE ../game "${CMAKE_BINARY_DIR}/generated" )
target_link_libraries(
    gameplay_input_test
    PRIVATE Freesynd::Kernel Freesynd::Engine Freesynd::Engine::Sdl Freesynd::Utils
)
target_compile_definitions(
    gameplay_input_test
    PRIVATE FS_TEST_WEAPONS="${CMAKE_SOURCE_DIR}/data/ref/weapons.dat"
)
if ( WIN32 )
    add_custom_command(
        TARGET gameplay_input_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AUDIO_TEST_DLLS}
        "$<TARGET_FILE_DIR:gameplay_input_test>"
        VERBATIM
    )
endif ( )
add_test( NAME gameplay_input_regression COMMAND gameplay_input_test )
set_tests_properties(
    gameplay_input_regression
    PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy" TIMEOUT 30
)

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
