# Standalone CMake project for building & ctest-verifying p4vk_core without requiring P4_DECOMP.
cmake_minimum_required(VERSION 3.20)
project(p4vk_core_standalone C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
enable_testing()

get_filename_component(P4VK_REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
find_program(P4_PYTHON NAMES python3 python REQUIRED)
find_program(P4VK_GLSLANG NAMES glslangValidator)
find_program(P4VK_SPIRV_VAL NAMES spirv-val)
find_program(P4VK_SPIRV_DIS NAMES spirv-dis)
find_path(P4VK_VULKAN_INCLUDE_DIR vulkan/vulkan.h
  HINTS "$ENV{VULKAN_SDK}/Include" "/mingw64/include" "C:/msys64/mingw64/include" REQUIRED)

add_library(p4vk_core STATIC
  "${CMAKE_CURRENT_LIST_DIR}/p4vk_shader_pack.c"
  "${CMAKE_CURRENT_LIST_DIR}/p4vk_selftest.c"
)
target_include_directories(p4vk_core PUBLIC "${CMAKE_CURRENT_LIST_DIR}" "${P4VK_VULKAN_INCLUDE_DIR}")
target_compile_definitions(p4vk_core PUBLIC VK_NO_PROTOTYPES)
if(NOT MSVC)
  target_compile_options(p4vk_core PRIVATE -Wall -Wextra -Werror -Wno-missing-field-initializers)
endif()

add_executable(p4vk_exact_math_test "${P4VK_REPO_ROOT}/tests/p4vk_exact_math_test.c")
target_link_libraries(p4vk_exact_math_test PRIVATE p4vk_core)
if(NOT WIN32)
  target_link_libraries(p4vk_exact_math_test PRIVATE m)
endif()
if(NOT MSVC)
  target_compile_options(p4vk_exact_math_test PRIVATE -Wall -Wextra -Werror)
endif()
add_test(NAME p4vk_exact_math COMMAND p4vk_exact_math_test)

add_executable(p4vk_gpu_conformance_test "${P4VK_REPO_ROOT}/tests/p4vk_gpu_conformance_test.c")
target_link_libraries(p4vk_gpu_conformance_test PRIVATE p4vk_core)
if(NOT WIN32)
  target_link_libraries(p4vk_gpu_conformance_test PRIVATE m dl)
endif()
if(NOT MSVC)
  target_compile_options(p4vk_gpu_conformance_test PRIVATE -Wall -Wextra -Werror -Wno-missing-field-initializers)
endif()
add_test(NAME p4vk_gpu_conformance_hardware COMMAND p4vk_gpu_conformance_test --device discrete)

if(EXISTS "E:/p4pc-out/VulkanSpike/ext-mesa/x64/lvp_icd.x86_64.json")
  add_test(NAME p4vk_gpu_conformance_lavapipe COMMAND p4vk_gpu_conformance_test --device lavapipe)
  set_tests_properties(p4vk_gpu_conformance_lavapipe PROPERTIES
    ENVIRONMENT "VK_DRIVER_FILES=E:/p4pc-out/VulkanSpike/ext-mesa/x64/lvp_icd.x86_64.json;VK_ICD_FILENAMES=E:/p4pc-out/VulkanSpike/ext-mesa/x64/lvp_icd.x86_64.json"
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:E:/p4pc-out/VulkanSpike/ext-mesa/x64")
endif()

if(P4VK_GLSLANG AND P4VK_SPIRV_VAL AND P4VK_SPIRV_DIS)
  add_test(NAME p4vk_shader_pack_check COMMAND "${P4_PYTHON}" "${P4VK_REPO_ROOT}/tools/build_vk_shaders.py" --check)
endif()
