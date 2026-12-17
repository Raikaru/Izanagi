# [resource-animation] admission (src/platform/mods/mod_anim_boot.c): real selected provider plans, the retarget, its content-hash cache and
# the frozen kit table; a developer tree stands in for the disc and the driver writes its synthetic packs (no retail bytes).
add_executable(mod_anim_boot mod_anim_boot_test.c "${P4_TABLES}"
  $<TARGET_OBJECTS:p4decomp> $<TARGET_OBJECTS:p4port> $<TARGET_OBJECTS:p4portee>)
target_include_directories(mod_anim_boot PRIVATE "${CMAKE_SOURCE_DIR}/include" "${CMAKE_SOURCE_DIR}/src/platform/mods" "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(mod_anim_boot PRIVATE -fno-builtin)
target_compile_definitions(mod_anim_boot PRIVATE ${P4_PORT_DEFINES})
target_link_libraries(mod_anim_boot m ${P4_SDL3_LIB} ${P4_FFMPEG_LIBS})
p4_ps2_exe(mod_anim_boot)
if(TARGET p4_dlls)
  add_dependencies(mod_anim_boot p4_dlls)
endif()
get_target_property(_p4_anim_boot_runner mod_anim_boot CROSSCOMPILING_EMULATOR)
if(NOT _p4_anim_boot_runner)
  unset(_p4_anim_boot_runner)
endif()
add_test(NAME mod_anim_boot COMMAND "${P4_PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/mod_anim_boot_test.py"
  ${_p4_anim_boot_runner} "$<TARGET_FILE:mod_anim_boot>" --driver-end)
set_tests_properties(mod_anim_boot PROPERTIES LABELS host TIMEOUT 300)
unset(_p4_anim_boot_runner)
