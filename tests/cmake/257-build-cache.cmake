# Build-output caching never reuses test verdicts or relaxes generation guards.
add_test(NAME build_cache COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/build_cache_test.py")
set_tests_properties(build_cache PROPERTIES LABELS "tools;port64" TIMEOUT 180)
# Whole-step fast path (tools/build_fastpath.py): exact trees/inputs, cold fallback and hit/miss audit.
add_test(NAME build_fastpath COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/build_fastpath_test.py")
set_tests_properties(build_fastpath PROPERTIES LABELS "tools;port64" TIMEOUT 180)
