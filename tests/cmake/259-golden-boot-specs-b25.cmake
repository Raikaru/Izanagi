# The dungeon checkpoint specification (dungeon-checkpoint-continue-golden-vs-ps2.md): the guard table against the C guard, the named addresses, the hook and BF 4149 wiring, the sections left out.
add_test(NAME golden_checkpoint_doc
  COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/golden_checkpoint_doc_test.py")
set_tests_properties(golden_checkpoint_doc PROPERTIES LABELS "tools;port64" TIMEOUT 60)

# The difficulty specification (difficulty-golden-vs-ps2.md): the factor table against golden_difficulty.c, the flag ids, the named addresses, the overrides, the damage-tail constants.
add_test(NAME golden_difficulty_doc
  COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/golden_difficulty_doc_test.py")
set_tests_properties(golden_difficulty_doc PROPERTIES LABELS "tools;port64" TIMEOUT 60)
