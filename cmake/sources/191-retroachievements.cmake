# RetroAchievements, Casual mode (docs/platform/retroachievements.md). rcheevos 12.5.0 is vendored in third_party/rcheevos (MIT, no changes; its 3DS
# decryption, ROM-container hashing and RAIntegration DLL loader are not part of the vendored subset); the port's code is src/platform/ra.
# One thread calls rc_client (the game thread), so rcheevos' mutexes are compiled out; only the PS2 disc hash is used.
set(P4_RCHEEVOS_SRC
  third_party/rcheevos/src/api/rc_api_common.c third_party/rcheevos/src/api/rc_api_editor.c third_party/rcheevos/src/api/rc_api_info.c
  third_party/rcheevos/src/api/rc_api_runtime.c third_party/rcheevos/src/api/rc_api_user.c
  third_party/rcheevos/src/client/rc_client.c third_party/rcheevos/src/client/rc_client_async.c third_party/rcheevos/src/client/rc_client_do_frame.c
  third_party/rcheevos/src/client/rc_client_external.c third_party/rcheevos/src/client/rc_client_game.c third_party/rcheevos/src/client/rc_client_info.c
  third_party/rcheevos/src/client/rc_client_load.c third_party/rcheevos/src/client/rc_client_server.c third_party/rcheevos/src/client/rc_client_user.c
  third_party/rcheevos/src/hash/rc_cdreader.c third_party/rcheevos/src/hash/rc_hash.c third_party/rcheevos/src/hash/rc_hash_disc.c
  third_party/rcheevos/src/hash/rc_hash_rom.c third_party/rcheevos/src/hash/rc_hash_zip.c
  third_party/rcheevos/src/runtime/rc_alloc.c third_party/rcheevos/src/runtime/rc_condition.c third_party/rcheevos/src/runtime/rc_condset.c
  third_party/rcheevos/src/runtime/rc_consoleinfo.c third_party/rcheevos/src/runtime/rc_format.c third_party/rcheevos/src/runtime/rc_lboard.c
  third_party/rcheevos/src/runtime/rc_memref.c third_party/rcheevos/src/runtime/rc_operand.c third_party/rcheevos/src/runtime/rc_richpresence.c
  third_party/rcheevos/src/runtime/rc_runtime.c third_party/rcheevos/src/runtime/rc_runtime_progress.c third_party/rcheevos/src/runtime/rc_trigger.c
  third_party/rcheevos/src/runtime/rc_typed_value.c third_party/rcheevos/src/runtime/rc_validate.c third_party/rcheevos/src/runtime/rc_value.c
  third_party/rcheevos/src/util/md5.c third_party/rcheevos/src/util/rc_compat.c third_party/rcheevos/src/util/rc_util.c third_party/rcheevos/src/util/rc_version.c)
set(P4_RCHEEVOS_DEFINES RC_NO_THREADS=1 RC_CLIENT_SUPPORTS_HASH=1 RC_HASH_NO_ROM=1 RC_HASH_NO_ZIP=1 RC_HASH_NO_ENCRYPTED=1)
# Recomp Achievements (RecompLauncher's own achievement system, memory rules only; docs/platform/recomp_achievements.md): the library's core (rl_achievements.c, the launcher
# channel and the rule evaluator) and cJSON, vendored in third_party/rl_achievements (Recomp Achievements License 1.0, free for any game; rcheevos and cJSON MIT). It runs on
# the rcheevos runtime above; its own RetroAchievements half (rl_ra.c) is compiled in its no-op form (RL_ACH_WITH_RA is not defined): RetroAchievements is src/platform/ra/p4ra*.c.
set(P4_RL_ACHIEVEMENTS_SRC third_party/rl_achievements/src/rl_achievements.c third_party/rl_achievements/src/rl_ra.c third_party/rl_achievements/cjson/cJSON.c)
target_sources(p4port PRIVATE
  src/platform/ra/p4ra.c src/platform/ra/p4ra_core.c src/platform/ra/p4ra_gate.c src/platform/ra/p4ra_mem.c src/platform/ra/p4ra_net.c src/platform/ra/p4ra_page.c
  src/platform/ra/p4ra_ui.c src/platform/ra/p4rl.c
  ${P4_RCHEEVOS_SRC} ${P4_RL_ACHIEVEMENTS_SRC})
target_include_directories(p4port PRIVATE "${CMAKE_SOURCE_DIR}/third_party/rcheevos/include" "${CMAKE_SOURCE_DIR}/third_party/rl_achievements/include"
  "${CMAKE_SOURCE_DIR}/third_party/rl_achievements/cjson")
target_compile_definitions(p4port PRIVATE ${P4_RCHEEVOS_DEFINES})
