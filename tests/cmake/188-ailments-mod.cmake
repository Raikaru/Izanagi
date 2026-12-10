# The shared Freeze and Shock library (mods/p4pc.ailments) plus hard mode's remaining side tables hold exactly the rows hard
# mode's own files held before the library existed (tests/mod_ailments_identity_test.py).
add_test(NAME mod_ailments_identity COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/mod_ailments_identity_test.py")
set_tests_properties(mod_ailments_identity PROPERTIES LABELS "host" TIMEOUT 120)
