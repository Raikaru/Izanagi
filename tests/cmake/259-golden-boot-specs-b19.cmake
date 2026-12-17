# The first two boss fights (first-bosses-golden-vs-ps2.md, golden-first-bosses-map.json): Shadow Yosuke (encounter 512 = BTL_BOSS_200) and Shadow Chie (513) in both games, the enemy AI program run on a model of the interpreter, the party by date, the castle hubs, the Golden-only commands of the castle scripts and the exact PS2 sprite shells (installed-data re-reads with P4PC_PS2_BTL_DIR, P4PC_PS2_FIELD_DIR, P4PC_PS2_ELF, P4PC_GOLDEN_DIR).
add_test(NAME golden_first_bosses
  COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/golden_first_bosses_test.py")
set_tests_properties(golden_first_bosses PROPERTIES LABELS "tools;port64" TIMEOUT 300)
