# Declared item ids versus the ids the running game registers (include/p4pc/mod_ids.h).
add_executable(mod_ids_test mod_ids_test.c)
target_include_directories(mod_ids_test PRIVATE "${CMAKE_SOURCE_DIR}/include")
target_compile_definitions(mod_ids_test PRIVATE ${P4_PORT_DEFINES})
add_test(NAME mod_ids COMMAND mod_ids_test)
set_tests_properties(mod_ids PROPERTIES LABELS "host" TIMEOUT 30)
