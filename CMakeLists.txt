cmake_minimum_required(VERSION 3.21)
project(Jaura VERSION 0.1.0 LANGUAGES C CXX)
if(NOT WIN32 OR NOT MSVC)
  message(FATAL_ERROR "Jaura currently targets Windows using Visual Studio 2022")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CONFIGURATION_TYPES Release CACHE STRING "" FORCE)
set(USE_SANDBOX ON CACHE BOOL "Require the CEF sandbox" FORCE)
set(USE_ATL OFF CACHE BOOL "" FORCE)
file(TO_CMAKE_PATH "${CEF_ROOT}" CEF_ROOT)
file(TO_CMAKE_PATH "${JAUC_EXECUTABLE}" JAUC_EXECUTABLE)
if(NOT EXISTS "${CEF_ROOT}/Release/bootstrap.exe")
  message(FATAL_ERROR "A CEF M138+ binary distribution with sandbox bootstrap.exe is required")
endif()
if(NOT EXISTS "${JAUC_EXECUTABLE}")
  message(FATAL_ERROR "Set JAUC_EXECUTABLE to a built Jau compiler")
endif()
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  set(PROJECT_ARCH x86_64)
  set(JAU_TARGET windows-x86_64)
else()
  set(PROJECT_ARCH x86)
  set(JAU_TARGET windows-x86)
endif()
list(APPEND CMAKE_MODULE_PATH "${CEF_ROOT}/cmake")
find_package(CEF REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(CEF_WRAPPER_PREBUILT "" CACHE FILEPATH "Optional matching prebuilt CEF C++ wrapper")
if(CEF_WRAPPER_PREBUILT AND EXISTS "${CEF_WRAPPER_PREBUILT}")
  add_library(libcef_dll_wrapper STATIC IMPORTED)
  set_target_properties(libcef_dll_wrapper PROPERTIES IMPORTED_LOCATION "${CEF_WRAPPER_PREBUILT}")
else()
  add_subdirectory("${CEF_LIBCEF_DLL_WRAPPER_PATH}" libcef_dll_wrapper)
endif()
ADD_LOGICAL_TARGET(libcef_lib "${CEF_LIB_DEBUG}" "${CEF_LIB_RELEASE}")
SET_CEF_TARGET_OUT_DIR()

set(GENERATED "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${GENERATED}")
set(JAU_OBJ "${GENERATED}/jau_policy.obj")
set(JAU_HEADER "${GENERATED}/jau_policy.h")
if(PROJECT_ARCH STREQUAL "x86")
  # Jau's original COFF writer does not yet emit SafeSEH feature metadata.
  # Assemble its restricted, handler-free x86 output with MSVC MASM /safeseh,
  # preserving the linker's protection instead of disabling it.
  enable_language(ASM_MASM)
  add_custom_command(OUTPUT "${JAU_OBJ}" "${JAU_HEADER}"
    COMMAND "${JAUC_EXECUTABLE}" header "${CMAKE_CURRENT_SOURCE_DIR}/src/policy.jau" --target "${JAU_TARGET}" -o "${JAU_HEADER}"
    COMMAND "${JAUC_EXECUTABLE}" asm "${CMAKE_CURRENT_SOURCE_DIR}/src/policy.jau" --library --target "${JAU_TARGET}" -O2 -o "${GENERATED}/jau_policy.s"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/jau_masm.py" "${GENERATED}/jau_policy.s" "${GENERATED}/jau_policy.asm"
    COMMAND "${CMAKE_ASM_MASM_COMPILER}" /nologo /c /coff /safeseh "/Fo${JAU_OBJ}" "${GENERATED}/jau_policy.asm"
    DEPENDS src/policy.jau tools/jau_masm.py "${JAUC_EXECUTABLE}" VERBATIM)
else()
  add_custom_command(OUTPUT "${JAU_OBJ}" "${JAU_HEADER}"
    COMMAND "${JAUC_EXECUTABLE}" header "${CMAKE_CURRENT_SOURCE_DIR}/src/policy.jau" --target "${JAU_TARGET}" -o "${JAU_HEADER}"
    COMMAND "${JAUC_EXECUTABLE}" obj "${CMAKE_CURRENT_SOURCE_DIR}/src/policy.jau" --target "${JAU_TARGET}" -O2 -o "${JAU_OBJ}"
    DEPENDS src/policy.jau "${JAUC_EXECUTABLE}" VERBATIM)
endif()
add_custom_target(jau_policy DEPENDS "${JAU_OBJ}" "${JAU_HEADER}")
set_source_files_properties("${JAU_OBJ}" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
file(GLOB LOCALES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/locales/*.json")
file(GLOB LUCIDE_ICONS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/lucide/*.svg")
add_custom_command(OUTPUT "${GENERATED}/home_html.h" "${GENERATED}/home_html_en.h" "${GENERATED}/home_html_fa.h" "${GENERATED}/home_html_de.h" "${GENERATED}/locales.h" "${GENERATED}/chrome_html.h" "${GENERATED}/jaura_font.h" "${GENERATED}/lucide_icons.h"
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed.py" "${CMAKE_CURRENT_SOURCE_DIR}/ui/home.html" "${GENERATED}/home_html.h"
  DEPENDS tools/embed.py ui/home.html ui/chrome.html ui/Vazirmatn-Bold.woff2 ${LUCIDE_ICONS} ${LOCALES} VERBATIM)
add_library(Jaura SHARED src/browser.cpp "${JAU_OBJ}" "${JAU_HEADER}" "${GENERATED}/home_html.h" "${GENERATED}/home_html_en.h" "${GENERATED}/home_html_fa.h" "${GENERATED}/home_html_de.h" "${GENERATED}/locales.h" "${GENERATED}/chrome_html.h" "${GENERATED}/jaura_font.h" "${GENERATED}/lucide_icons.h")
add_dependencies(Jaura jau_policy libcef_dll_wrapper)
SET_LIBRARY_TARGET_PROPERTIES(Jaura)
target_compile_options(Jaura PRIVATE /utf-8 /WX-)
target_include_directories(Jaura PRIVATE "${GENERATED}" "${CEF_ROOT}")
target_link_libraries(Jaura PRIVATE libcef_lib libcef_dll_wrapper ${CEF_STANDARD_LIBS} dwmapi shell32 ole32 uuid crypt32 winhttp)
COPY_SINGLE_FILE(Jaura "${CEF_BINARY_DIR}/bootstrap.exe" "${CEF_TARGET_OUT_DIR}/Jaura.exe")
COPY_FILES(Jaura "${CEF_BINARY_FILES}" "${CEF_BINARY_DIR}" "${CEF_TARGET_OUT_DIR}")
COPY_FILES(Jaura "${CEF_RESOURCE_FILES}" "${CEF_RESOURCE_DIR}" "${CEF_TARGET_OUT_DIR}")
SET_LPAC_ACLS(Jaura)
add_custom_command(TARGET Jaura POST_BUILD
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/brand_bootstrap.py" "${CEF_TARGET_OUT_DIR}/Jaura.exe"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/ui/Vazirmatn-Bold.ttf" "${CEF_TARGET_OUT_DIR}/Vazirmatn-Bold.ttf"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/ui/lucide/LICENSE" "${CEF_TARGET_OUT_DIR}/Lucide-LICENSE.txt"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/ui/OFL.txt" "${CEF_TARGET_OUT_DIR}/Vazirmatn-OFL.txt"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CEF_ROOT}/LICENSE.txt" "${CEF_TARGET_OUT_DIR}/CEF-LICENSE.txt"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE" "${CEF_TARGET_OUT_DIR}/LICENSE.txt"
  VERBATIM)
option(BUILD_TESTING "Build policy tests" OFF)
if(BUILD_TESTING)
add_executable(policy_test tests/policy_test.cpp "${JAU_OBJ}" "${JAU_HEADER}")
add_dependencies(policy_test jau_policy)
target_include_directories(policy_test PRIVATE src "${GENERATED}")
target_compile_options(policy_test PRIVATE /utf-8)
enable_testing()
add_test(NAME jau_native_policy COMMAND policy_test)
add_executable(security_test tests/security_test.cpp)
target_include_directories(security_test PRIVATE src)
add_test(NAME jaura_security_errors COMMAND security_test)
add_executable(profile_test tests/profile_test.cpp)
target_include_directories(profile_test PRIVATE src)
add_test(NAME jaura_profile_privacy COMMAND profile_test)

endif()

