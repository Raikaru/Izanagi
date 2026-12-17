# The riverbank fishing minigame in the real game (public issue 50: the first bite stopped the Android app), explicitly
# selected only in the separately admitted witness lane (P4PC_MOD_WITNESS_TESTS, tests/cmake/014-mod-recovery.cmake).
# Private copied card, no references.
if(P4PC_MOD_WITNESS_TESTS)
  foreach(_p4_fishing_pair "p4pc64|64" "p4pc64w|64w")
    string(REPLACE "|" ";" _p4_fishing_parts "${_p4_fishing_pair}")
    list(GET _p4_fishing_parts 0 _p4_fishing_target)
    list(GET _p4_fishing_parts 1 _p4_fishing_suffix)
    if(NOT TARGET ${_p4_fishing_target})
      continue()
    endif()
    get_target_property(_p4_fishing_runner ${_p4_fishing_target} CROSSCOMPILING_EMULATOR)
    if(NOT _p4_fishing_runner)
      set(_p4_fishing_runner "")
    endif()
    if(_p4_fishing_suffix STREQUAL "64w")
      set(_p4_fishing_runner "${P4_MOD_WINE}")
    endif()
    _add_test(NAME mod_fishing_game${_p4_fishing_suffix} COMMAND "${P4_PYTHON}"
      "${CMAKE_CURRENT_SOURCE_DIR}/mod_fishing_game_test.py"
      --out "${CMAKE_BINARY_DIR}/mod-fishing-witness${_p4_fishing_suffix}"
      --driver ${_p4_fishing_runner} "$<TARGET_FILE:${_p4_fishing_target}>")
    set_tests_properties(mod_fishing_game${_p4_fishing_suffix} PROPERTIES
      LABELS "mod-witness" TIMEOUT 3600 SKIP_RETURN_CODE 77
      ENVIRONMENT "P4PC_MODS=1;P4PC_PACKS=0;P4PC_INPUT=script;P4PC_MOD_WITNESS=1")
    if(_p4_fishing_suffix STREQUAL "64w")
      set_property(TEST mod_fishing_game${_p4_fishing_suffix} APPEND PROPERTY ENVIRONMENT
        WINEDEBUG=-all "WINEPREFIX=${CMAKE_BINARY_DIR}/tests/wine64prefix")
    endif()
  endforeach()
  unset(_p4_fishing_pair)
  unset(_p4_fishing_parts)
  unset(_p4_fishing_target)
  unset(_p4_fishing_suffix)
  unset(_p4_fishing_runner)
endif()
