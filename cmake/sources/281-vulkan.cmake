# The Vulkan renderer backend (src/platform/vk, docs/platform/vulkan.md): a GL ES 3.0 subset on Vulkan behind the same entry-point table as the GL
# context (p4gl_win.h dispatches at run time: P4PC_GFX=vulkan). OFF by default; the GL renderer is unchanged either way.
option(P4_VULKAN "Build the Vulkan renderer backend (experimental; run with P4PC_GFX=vulkan or video.renderer = vulkan)" OFF)
if(P4_VULKAN)
  target_sources(p4port PRIVATE
    src/platform/vk/p4vk_loader.c
    src/platform/vk/p4vk_devpack.c
    src/platform/vk/p4vk_mem.c
    src/platform/vk/p4vk_dev.c
    src/platform/vk/p4vk_draw.c
    src/platform/vk/p4vk_plan.c
    src/platform/vk/p4vk_prof.c
    src/platform/vk/p4vk_ir.c
    src/platform/vk/p4vk_swapchain.c
    src/platform/vk/p4vk_gl.c
    src/platform/vk/p4vk_gl_tex.c
    src/platform/vk/p4vk_gl_buf.c
    src/platform/vk/p4vk_gl_prog.c
    src/platform/vk/p4vk_passrules.c
    src/platform/vk/p4vk_guard.c
    src/platform/vk/p4vk_sdl.c
    src/platform/vk/p4vk_android.c
    # the exactness core (Neon): the startup self-test (its family shader pack, src/platform/vk/p4vk_shader_pack.c, is the test oracle and stays out of the game)
    src/platform/vk/p4vk_selftest.c)
  target_include_directories(p4port PRIVATE "${CMAKE_SOURCE_DIR}/third_party/vulkan-headers/include")
  if(ANDROID AND ANDROID_ABI STREQUAL "arm64-v8a") # the bundled Turnip driver is loaded with libadrenotools (src/platform/vk/p4vk_android.c); its four hook libraries are packaged next to the driver
    add_subdirectory("${CMAKE_SOURCE_DIR}/third_party/libadrenotools" "${CMAKE_BINARY_DIR}/libadrenotools")
    # p4port64 (350-port64-player.cmake) copies p4port's include directories, and libmain.so links p4port64's objects: the include directory and the library are
    # named here and used by the `main` target (P4_VK_ANDROID_LIBS)
    target_include_directories(p4port PRIVATE "${CMAKE_SOURCE_DIR}/third_party/libadrenotools/include")
    set(P4_VK_ANDROID_LIBS adrenotools)
    set(P4_VK_CRT_PROJECT64 --project-lib "$<TARGET_FILE:adrenotools>") # a project archive linked into libmain: its definitions are the product's, not host exports
    set(P4_VK_ANDROID_DEPS hook_impl main_hook file_redirect_hook gsl_alloc_hook)
  endif()
  target_compile_definitions(p4port PRIVATE P4PC_VULKAN=1)

  # Rebuilds and audits the SPIR-V pack when the shader sources change (glslangValidator, spirv-val, spirv-dis on PATH); the generated headers are checked in.
  find_program(P4VK_GLSLANG NAMES glslangValidator)
  find_program(P4VK_SPIRV_VAL NAMES spirv-val)
  find_program(P4VK_SPIRV_DIS NAMES spirv-dis)

  set(P4VK_SHADER_SOURCES
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/p4_shader_dialect.glsl"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/atomic.vert"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/atomic.frag"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/im2d.vert"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/im2d.frag"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/exact_cell.vert"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/exact_cell.frag"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/halo.vert"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/halo.frag"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/im3d.vert"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/im3d.frag"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/yuv.frag"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/yuv_scale.frag"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/date_r8_copy.frag"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/present.vert"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/present.frag"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/void_fill.frag"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/selftest/st_quad.vert"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/selftest/st_setup.frag"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/selftest/st_zf.frag"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/selftest/st_exact.frag"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/selftest/st_date_r8.frag"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/selftest/st_tex_gs.frag"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/selftest/st_skin_ssbo.vert"
    "${CMAKE_SOURCE_DIR}/src/platform/vk/shaders/selftest/st_skin_ssbo.frag"
  )

  if(P4VK_GLSLANG AND P4VK_SPIRV_VAL AND P4VK_SPIRV_DIS)
    add_custom_target(p4vk_shaders
      COMMAND "${P4_PYTHON}" "${CMAKE_SOURCE_DIR}/tools/build_vk_shaders.py"
      DEPENDS ${P4VK_SHADER_SOURCES} "${CMAKE_SOURCE_DIR}/tools/build_vk_shaders.py"
      COMMENT "Compiling, validating, and auditing Neon-VK SPIR-V shader pack")
  endif()


endif()
