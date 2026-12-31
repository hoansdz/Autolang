cmake_minimum_required(VERSION 3.20)
project(AutoLangC LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MINGW)
  add_compile_options(-Wa,-mbig-obj)
endif()

if(EMSCRIPTEN)
  add_compile_options(-fexceptions)
endif()

# -------------------------------------------------------------------
# 1. DEPENDENCIES (FetchContent)
# -------------------------------------------------------------------
include(FetchContent)

# After initial configure, dependencies are downloaded in _deps/.
# Turn ON to skip git remote checks on subsequent re-configures.
option(FETCHCONTENT_UPDATES_DISCONNECTED
       "Skip dependency update checks (enable after initial download)" ON)

# --- libcurl (static) ---
if(NOT EMSCRIPTEN)
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
  set(BUILD_CURL_EXE    OFF CACHE BOOL "" FORCE)
  set(BUILD_TESTING     OFF CACHE BOOL "" FORCE)
  set(ENABLE_CURL_MANUAL OFF CACHE BOOL "" FORCE)
  set(BUILD_LIBCURL_DOCS OFF CACHE BOOL "" FORCE)
  set(CURL_DISABLE_LDAP  ON CACHE BOOL "" FORCE)
  set(CURL_DISABLE_LDAPS ON CACHE BOOL "" FORCE)
  set(CMAKE_WARN_DEPRECATED OFF CACHE BOOL "" FORCE)

  if(APPLE)
    set(CURL_USE_OPENSSL   OFF CACHE BOOL "" FORCE)
    set(CURL_USE_SECTRANSP ON  CACHE BOOL "" FORCE)
  endif()

  FetchContent_Declare(curl
    GIT_REPOSITORY https://github.com/curl/curl.git
    GIT_TAG        curl-8_8_0
    GIT_SHALLOW    ON
  )
  FetchContent_MakeAvailable(curl)
endif()

# --- rapidfuzz ---
FetchContent_Declare(rapidfuzz
  GIT_REPOSITORY https://github.com/rapidfuzz/rapidfuzz-cpp.git
  GIT_TAG        v3.3.2
  GIT_SHALLOW    ON
)

FetchContent_MakeAvailable(rapidfuzz)

# -------------------------------------------------------------------
# 2. AUTOLANG STATIC LIBRARY
# -------------------------------------------------------------------
file(GLOB_RECURSE SRC CONFIGURE_DEPENDS "src/*.cpp")
list(FILTER SRC EXCLUDE REGEX ".*AVM_run\\.cpp$")

add_library(autolang_lib STATIC ${SRC})

target_include_directories(autolang_lib PUBLIC src)

target_compile_definitions(autolang_lib PUBLIC
  NOMINMAX
  _CRT_SECURE_NO_WARNINGS
  AUTOLANG_LIMIT_OPCODE
)

if(NOT EMSCRIPTEN)
  target_compile_definitions(autolang_lib PUBLIC CURL_STATICLIB)
  target_link_libraries(autolang_lib PUBLIC libcurl)
  if(APPLE)
    target_link_libraries(autolang_lib PUBLIC "-framework Security" "-framework CoreFoundation")
  endif()
endif()

target_link_libraries(autolang_lib PUBLIC rapidfuzz)

# -------------------------------------------------------------------
# 3. TARGETS
# -------------------------------------------------------------------
if(EMSCRIPTEN)
  add_executable(autolang_wasm "release/wasm/main.cpp")
  target_link_libraries(autolang_wasm PRIVATE autolang_lib)

  set(AUTOLANG_WASM_OUTPUT_DIR "${CMAKE_SOURCE_DIR}/../AutoLangNpm/bin" CACHE PATH "Output directory for WASM artifacts")
  set_target_properties(autolang_wasm PROPERTIES
    OUTPUT_NAME "autolang"
    SUFFIX ".js"
    RUNTIME_OUTPUT_DIRECTORY "${AUTOLANG_WASM_OUTPUT_DIR}"
  )

  target_link_options(autolang_wasm PRIVATE
    "-O3"
    "-fexceptions"
    "--bind"
    "-sALLOW_MEMORY_GROWTH=1"
    "-sALLOW_TABLE_GROWTH=1"
    "-sINITIAL_MEMORY=10MB"
    "-sSTACK_SIZE=2MB"
    "-sASYNCIFY"
    "-sFETCH=1"
    "-sMODULARIZE=1"
    "-sEXPORT_NAME=AutoLangModule"
    "-sENVIRONMENT=web,node"
    "-sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPF64,HEAP32"
  )
else()
  set(TEST_SOURCES
    "tests/main.cpp"
    "tests/compiler/compiler_tests.cpp"
    "tests/vm/vm_tests.cpp"
    "tests/libraries/library_tests.cpp"
    "tests/bindings/binding_tests.cpp"
    "tests/intelligence/intelligence_tests.cpp"
    "tests/regression/regression_tests.cpp"
    "tests/runtime_intelligence/runtime_intelligence_tests.cpp"
    "tests/ai/ai_integration_tests.cpp"
    "tests/tooling/tooling_tests.cpp"
    "tests/compiled_program/compiled_program_tests.cpp"
  )
  add_executable(autolang ${TEST_SOURCES})
  target_include_directories(autolang PRIVATE tests)
  target_compile_definitions(autolang PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(autolang PRIVATE autolang_lib)

  enable_testing()
  foreach(SUITE correctness compiler vm libraries bindings intelligence regression runtime_intelligence ai_integration tooling compiled_program rules)
    add_test(NAME autolang_${SUITE}
             COMMAND $<TARGET_FILE:autolang> --suite ${SUITE}
             WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  endforeach()

  add_executable(autolang_cli "release/cli/main.cpp")
  target_compile_definitions(autolang_cli PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(autolang_cli PRIVATE autolang_lib)

  add_executable(autolang_lsp "release/lsp/main.cpp")
  target_compile_definitions(autolang_lsp PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(autolang_lsp PRIVATE autolang_lib)

  add_executable(compiled_program_bench "benchmarks/compiled_program_bench.cpp")
  target_compile_definitions(compiled_program_bench PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(compiled_program_bench PRIVATE autolang_lib)

  add_executable(fast_execution_bench "benchmarks/fast_execution_bench.cpp")
  target_compile_definitions(fast_execution_bench PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(fast_execution_bench PRIVATE autolang_lib)

  add_executable(autolang_fast_execution "tests/compiled_program/fast_execution_tests.cpp")
  target_compile_definitions(autolang_fast_execution PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(autolang_fast_execution PRIVATE autolang_lib)
  add_test(NAME autolang_fast_execution
           COMMAND $<TARGET_FILE:autolang_fast_execution>
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

  add_executable(compiled_program_examples "examples/compiled_program_examples.cpp")
  target_compile_definitions(compiled_program_examples PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(compiled_program_examples PRIVATE autolang_lib)

  if(MSVC)
    target_link_options(autolang PRIVATE "/STACK:16777216")
    target_link_options(autolang_cli PRIVATE "/STACK:16777216")
    target_link_options(autolang_lsp PRIVATE "/STACK:16777216")
  endif()

  add_library(autolang_cabi STATIC "release/golang/cabi/autolang_cabi.cpp")
  target_compile_definitions(autolang_cabi PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
  target_include_directories(autolang_cabi PUBLIC src release/golang/cabi)
  target_link_libraries(autolang_cabi PUBLIC autolang_lib)

  if(WIN32)
    add_library(autolang_cabi_shared SHARED "release/golang/cabi/autolang_cabi.cpp")
    set_target_properties(autolang_cabi_shared PROPERTIES
      OUTPUT_NAME "autolang_cabi"
      PREFIX ""
    )
    target_compile_definitions(autolang_cabi_shared PRIVATE
      NOMINMAX
      _CRT_SECURE_NO_WARNINGS
      AUTOLANG_CABI_BUILD_DLL
    )
    target_include_directories(autolang_cabi_shared PUBLIC src release/golang/cabi)
    target_link_libraries(autolang_cabi_shared PRIVATE autolang_lib)
    if(MINGW)
      target_link_options(autolang_cabi_shared PRIVATE
        "-static"
        "-static-libgcc"
        "-static-libstdc++"
        "-Wl,--export-all-symbols"
      )
      target_link_libraries(autolang_cabi_shared PRIVATE
        ws2_32
        bcrypt
        advapi32
        crypt32
        kernel32
        user32
        gdi32
        winspool
        shell32
        ole32
        oleaut32
        uuid
        comdlg32
      )
    endif()
  endif()

  # "cmake --build build --target run" to build and run immediately
  add_custom_target(run
    COMMAND ${CMAKE_COMMAND} -E chdir ${CMAKE_SOURCE_DIR} $<TARGET_FILE:autolang>
    DEPENDS autolang
    USES_TERMINAL
  )
endif()