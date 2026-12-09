# The dungeon return specification (dungeon-return-golden-vs-ps2.md): the named flags, item, step and addresses against golden_return.c, the four mirror hooks, the removed refusal.
add_test(NAME golden_return_doc
  COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/golden_return_doc_test.py")
set_tests_properties(golden_return_doc PROPERTIES LABELS "tools;port64" TIMEOUT 60)
