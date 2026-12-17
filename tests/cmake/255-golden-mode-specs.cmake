# Golden mode milestone-3 format specs (docs/golden_mode/specs) and the layout measurement tool
# (tools/golden_mode/layouts.py), on synthetic fixtures and the specs' own synthetic vectors: no Golden or
# retail bytes, no game. Labelled explicitly: this fragment follows the plain-test label sweep.
foreach(_p4_golden_mode_check IN ITEMS layouts specs)
  add_test(NAME golden_mode_${_p4_golden_mode_check}
    COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/golden_mode_${_p4_golden_mode_check}_test.py")
  set_tests_properties(golden_mode_${_p4_golden_mode_check} PROPERTIES LABELS "tools;port64" TIMEOUT 120)
endforeach()
unset(_p4_golden_mode_check)
# The i386 BF registry reading (docs/golden_mode/specs/re/bf-i386-registry.json) against the Markdown tables derived from it.
add_test(NAME golden_bf_registry
  COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/golden_bf_registry_test.py")
set_tests_properties(golden_bf_registry PROPERTIES LABELS "tools;port64" TIMEOUT 120)
# The first-dungeon BF commands (bf-first-dungeon-commands-i386.md, bf-trophy-events-i386.json) as executable reference models.
add_test(NAME golden_bf_first_dungeon
  COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/golden_bf_first_dungeon_test.py")
set_tests_properties(golden_bf_first_dungeon PROPERTIES LABELS "tools;port64" TIMEOUT 120)
# The effect pack (effect-pack-golden-vs-ps2.md, golden-effpack-ps2-map.json): PS2 archive container and Golden PAK v2 as executable models.
add_test(NAME golden_effpack
  COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/golden_effpack_test.py")
set_tests_properties(golden_effpack PROPERTIES LABELS "tools;port64" TIMEOUT 120)
