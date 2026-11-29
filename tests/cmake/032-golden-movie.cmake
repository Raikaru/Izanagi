# Original synthetic USM vectors and optional owner-local corpus qualification.
add_executable(golden_movie_cli golden_movie_cli.c ${P4_PNG_SOURCES}
  "${CMAKE_SOURCE_DIR}/src/platform/golden/golden_usm.c"
  "${CMAKE_SOURCE_DIR}/src/platform/golden/golden_movie.c"
  "${CMAKE_SOURCE_DIR}/src/platform/golden/golden_formats.c"
  "${CMAKE_SOURCE_DIR}/src/platform/golden/golden_hca_header.c"
  "${CMAKE_SOURCE_DIR}/src/platform/golden/golden_hca.c"
  "${CMAKE_SOURCE_DIR}/src/platform/golden/golden_adx.c"
  "${CMAKE_SOURCE_DIR}/src/movie/adx_dec.c"
  "${CMAKE_SOURCE_DIR}/src/platform/config/p4cfg.c"
  "${CMAKE_SOURCE_DIR}/src/platform/config/game_mode.c" "${P4_OS_SRC}")
target_include_directories(golden_movie_cli PRIVATE "${CMAKE_SOURCE_DIR}/include"
  "${CMAKE_SOURCE_DIR}/src/movie" "${CMAKE_SOURCE_DIR}/src/viewer" "${P4_FFMPEG_INC}")
target_link_libraries(golden_movie_cli ${P4_SDL3_LIB} ${P4_FFMPEG_LIBS} m)
p4_target_command(golden_movie_command golden_movie_cli)
add_test(NAME golden_movie COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/golden_movie_test.py" ${golden_movie_command})
set_tests_properties(golden_movie PROPERTIES TIMEOUT 120)
add_test(NAME golden_movie_steam COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/golden_movie_steam_test.py" ${golden_movie_command})
set_tests_properties(golden_movie_steam PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1800)
