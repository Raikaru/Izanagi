# Model effects ([resource-effect], src/platform/mods/mod_effects_boot.c): the pure block layer (chunk lookup, the
# strict EPL validator, the colour/texture/life patcher) on synthetic bytes, then the boot handler on real selected
# provider plans, a developer tree standing in for the disc, and the frozen table.
add_executable(p4model_effect_test p4model_effect_test.c "${CMAKE_SOURCE_DIR}/src/platform/models/p4model_effect.c")
target_compile_definitions(p4model_effect_test PRIVATE ${P4_PORT_DEFINES})
add_test(NAME p4model_effect COMMAND p4model_effect_test)

add_executable(mod_effects_boot mod_effects_boot_test.c "${P4_TABLES}"
  $<TARGET_OBJECTS:p4decomp> $<TARGET_OBJECTS:p4port> $<TARGET_OBJECTS:p4portee>)
target_include_directories(mod_effects_boot PRIVATE "${CMAKE_SOURCE_DIR}/include" "${CMAKE_SOURCE_DIR}/src/platform/mods")
target_compile_options(mod_effects_boot PRIVATE -fno-builtin)
target_compile_definitions(mod_effects_boot PRIVATE ${P4_PORT_DEFINES})
target_link_libraries(mod_effects_boot m ${P4_SDL3_LIB} ${P4_FFMPEG_LIBS})
p4_ps2_exe(mod_effects_boot)
if(TARGET p4_dlls)
  add_dependencies(mod_effects_boot p4_dlls)
endif()
get_target_property(_p4_effect_boot_runner mod_effects_boot CROSSCOMPILING_EMULATOR)
if(NOT _p4_effect_boot_runner)
  unset(_p4_effect_boot_runner)
endif()
add_test(NAME mod_effects_boot COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/mod_effects_boot_test.py"
  ${_p4_effect_boot_runner} "$<TARGET_FILE:mod_effects_boot>" --driver-end)
set_tests_properties(mod_effects_boot PROPERTIES LABELS host TIMEOUT 300)
unset(_p4_effect_boot_runner)
