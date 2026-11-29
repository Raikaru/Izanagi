add_executable(golden_movie_player_test golden_movie_player_test.c guest_test.c
  "${CMAKE_SOURCE_DIR}/src/platform/gport.c" "${CMAKE_SOURCE_DIR}/src/platform/guest.c"
  "${CMAKE_SOURCE_DIR}/src/movie/mwply.c"
  "${CMAKE_SOURCE_DIR}/src/platform/files/vfs.c"
  "${CMAKE_SOURCE_DIR}/src/platform/files/iso9660.c"
  ${P4_GOLDEN_MOVIE_TEST_SOURCES} "${P4_OS_SRC}" $<TARGET_OBJECTS:p4movie>)
target_include_directories(golden_movie_player_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_SOURCE_DIR}/include" "${CMAKE_SOURCE_DIR}/src/movie"
  "${CMAKE_SOURCE_DIR}/src/platform/files" "${P4_FFMPEG_INC}")
target_compile_definitions(golden_movie_player_test PRIVATE ${P4_PORT_DEFINES})
target_link_libraries(golden_movie_player_test ${P4_SDL3_LIB} ${P4_FFMPEG_LIBS} m)
p4_target_command(golden_movie_player_command golden_movie_player_test)
add_test(NAME golden_movie_player COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/golden_movie_player_test.py" ${golden_movie_player_command})
set_tests_properties(golden_movie_player PROPERTIES TIMEOUT 120)
