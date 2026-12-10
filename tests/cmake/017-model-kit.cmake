# Animation kits (src/platform/models/p4model_retarget.c and its readers): synthetic skeletons only, no retail bytes. The
# developer driver (p4model_kit_cli.c) cooks a kit from real packs and is built by hand (docs/modding/animations.md).
add_executable(p4model_kit_test p4model_kit_test.c
  "${CMAKE_SOURCE_DIR}/src/platform/models/p4model_rmd.c" "${CMAKE_SOURCE_DIR}/src/platform/models/p4model_retarget.c"
  "${CMAKE_SOURCE_DIR}/src/platform/models/p4model_kit.c" "${CMAKE_SOURCE_DIR}/src/platform/models/p4model_donor.c"
  "${CMAKE_SOURCE_DIR}/src/platform/models/p4model_stream.c" "${P4_OS_SRC}")
target_include_directories(p4model_kit_test PRIVATE "${CMAKE_SOURCE_DIR}/include")
target_compile_definitions(p4model_kit_test PRIVATE ${P4_PORT_DEFINES})
target_link_libraries(p4model_kit_test m)
add_test(NAME p4model_kit COMMAND p4model_kit_test)
set_tests_properties(p4model_kit PROPERTIES TIMEOUT 60)
