# The bundled Wild Card Arsenal (mods/p4pc.yu-arsenal): Yu with the party's weapon classes in the real game, alone and beside
# Physical Split, explicitly selected only in the separately admitted witness lane. Never a retail gate or reference.
if(P4PC_MOD_WITNESS_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/mod_yu_arsenal_game_test.py")
  foreach(_p4_arsenal_pair "p4pc|" "p4pc64|64" "p4pc64w|64w")
    string(REPLACE "|" ";" _p4_arsenal_parts "${_p4_arsenal_pair}")
    list(GET _p4_arsenal_parts 0 _p4_arsenal_target)
    list(LENGTH _p4_arsenal_parts _p4_arsenal_count)
    set(_p4_arsenal_suffix "")
    if(_p4_arsenal_count GREATER 1)
      list(GET _p4_arsenal_parts 1 _p4_arsenal_suffix)
    endif()
    if(NOT TARGET ${_p4_arsenal_target})
      continue()
    endif()
    get_target_property(_p4_arsenal_runner ${_p4_arsenal_target} CROSSCOMPILING_EMULATOR)
    if(NOT _p4_arsenal_runner)
      set(_p4_arsenal_runner "")
    endif()
    if(_p4_arsenal_suffix STREQUAL "64w")
      set(_p4_arsenal_runner "${P4_MOD_WINE}")
    endif()
    if(NOT TEST mod_yu_arsenal_game${_p4_arsenal_suffix})
      add_test(NAME mod_yu_arsenal_game${_p4_arsenal_suffix} COMMAND "${P4_PYTHON}"
        "${CMAKE_CURRENT_SOURCE_DIR}/mod_yu_arsenal_game_test.py"
        --out "${CMAKE_BINARY_DIR}/mod-yu-arsenal-witness${_p4_arsenal_suffix}"
        --driver ${_p4_arsenal_runner} "$<TARGET_FILE:${_p4_arsenal_target}>")
    endif()
    set_tests_properties(mod_yu_arsenal_game${_p4_arsenal_suffix} PROPERTIES
      LABELS "mod-witness" TIMEOUT 10800 SKIP_RETURN_CODE 77
      ENVIRONMENT "P4PC_MODS=1;P4PC_PACKS=0;P4PC_INPUT=script;P4PC_MOD_WITNESS=1")
    if(_p4_arsenal_suffix STREQUAL "64w")
      set_property(TEST mod_yu_arsenal_game${_p4_arsenal_suffix} APPEND PROPERTY ENVIRONMENT
        WINEDEBUG=-all "WINEPREFIX=${CMAKE_BINARY_DIR}/tests/wine64prefix")
    endif()
  endforeach()
  unset(_p4_arsenal_pair)
  unset(_p4_arsenal_parts)
  unset(_p4_arsenal_count)
  unset(_p4_arsenal_target)
  unset(_p4_arsenal_suffix)
  unset(_p4_arsenal_runner)
endif()
