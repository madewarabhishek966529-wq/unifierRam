cmake_minimum_required(VERSION 3.24)

if(POLICY CMP0141)
    cmake_policy(SET CMP0141 NEW)
endif()
set(CMAKE_POLICY_DEFAULT_CMP0141 NEW)
if(CMAKE_HOST_WIN32 AND NOT DEFINED CMAKE_MSVC_DEBUG_INFORMATION_FORMAT)
    # Embedded (/Z7) avoids mspdbsrv.exe RPC dependencies in parallel/sandboxed builds.
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "Embedded" CACHE STRING "MSVC debug info format")
endif()

project(unifierRam
    VERSION 0.1.0
    DESCRIPTION "Unified Memory Intelligence & Performance Optimization Platform for Windows 11"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT WIN32)
    message(FATAL_ERROR "unifierRam targets Windows 11 x64.")
endif()

option(UNIFIERRAM_BUILD_TESTS "Build native unit and integration tests" ON)
option(UNIFIERRAM_FETCH_GTEST "Fetch GoogleTest via FetchContent when not installed locally" OFF)

function(unifierram_apply_compiler_defaults target_name)
    target_compile_features(${target_name} PUBLIC cxx_std_20)
    target_compile_definitions(${target_name} PRIVATE
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
    )
    if(MSVC)
        target_compile_options(${target_name} PRIVATE
            /W4
            /WX
            /permissive-
            /EHsc
            /utf-8
        )
    endif()
endfunction()

# Milestone 1: standalone hardware and memory inventory probe
add_executable(unifierRam_probe
    src/main.cpp
)
unifierram_apply_compiler_defaults(unifierRam_probe)
target_link_libraries(unifierRam_probe PRIVATE
    dxgi
)

# Milestones 2-6 & 8: native core library
add_library(unifierRam_core STATIC
    core/safety/safety_limits.cpp
    core/safety/safety_controller.cpp
    core/hardware/adapter_discovery.cpp
    core/monitoring/telemetry_pipeline.cpp
    core/monitoring/telemetry_collector.cpp
    core/monitoring/budget_watcher.cpp
    core/memory/pressure_detector.cpp
    core/memory/policy_engine.cpp
    core/optimization/profiles.cpp
    core/optimization/benchmark_lab.cpp
    core/optimization/telemetry_store.cpp
    core/graphics/d3d12_experiment.cpp
)
unifierram_apply_compiler_defaults(unifierRam_core)
target_include_directories(unifierRam_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(unifierRam_core PUBLIC
    dxgi
    d3d12
    winsqlite3
)

# Milestone 9: opt-in integration SDK libraries (static + shared DLL for C# P/Invoke)
add_library(unifierRam_sdk STATIC
    sdk/src/unifierram_sdk.cpp
)
set_target_properties(unifierRam_sdk PROPERTIES OUTPUT_NAME "unifierRam_sdk_static")
unifierram_apply_compiler_defaults(unifierRam_sdk)
target_include_directories(unifierRam_sdk PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/sdk/include
)
target_link_libraries(unifierRam_sdk PRIVATE
    unifierRam_core
)

add_library(unifierRam_sdk_shared SHARED
    sdk/src/unifierram_sdk.cpp
)
set_target_properties(unifierRam_sdk_shared PROPERTIES OUTPUT_NAME "unifierRam_sdk")
unifierram_apply_compiler_defaults(unifierRam_sdk_shared)
target_compile_definitions(unifierRam_sdk_shared PRIVATE
    UNIFIERRAM_SDK_SHARED_EXPORTS=1
)
target_include_directories(unifierRam_sdk_shared PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/sdk/include
)
target_link_libraries(unifierRam_sdk_shared PRIVATE
    unifierRam_core
)

# Milestone 10: ACL-hardened local named-pipe IPC and unprivileged service host
add_library(unifierRam_service_core STATIC
    apps/service/ipc_protocol.cpp
    apps/service/named_pipe_ipc.cpp
    apps/service/service_host.cpp
)
unifierram_apply_compiler_defaults(unifierRam_service_core)
target_link_libraries(unifierRam_service_core PUBLIC
    unifierRam_core
    advapi32
)

add_executable(unifierRam_service_host
    apps/service/main.cpp
)
unifierram_apply_compiler_defaults(unifierRam_service_host)
target_link_libraries(unifierRam_service_host PRIVATE
    unifierRam_service_core
)

# Native CLI runner exercising telemetry, policies, D3D12 experiments, SQLite, and IPC client
add_executable(unifierRam_cli
    apps/cli/main.cpp
)
unifierram_apply_compiler_defaults(unifierRam_cli)
target_link_libraries(unifierRam_cli PRIVATE
    unifierRam_core
    unifierRam_service_core
)

# Native Windows 11 Direct2D + DirectWrite desktop software UI
add_executable(unifierRam_ui WIN32
    apps/ui/main.cpp
    apps/ui/ui_state.cpp
    apps/ui/d2d_dashboard.cpp
)
unifierram_apply_compiler_defaults(unifierRam_ui)
target_link_libraries(unifierRam_ui PRIVATE
    unifierRam_core
    unifierRam_service_core
    d2d1
    dwrite
    dwmapi
    shell32
)

if(UNIFIERRAM_BUILD_TESTS)
    enable_testing()

    find_package(GTest CONFIG QUIET)
    set(UNIFIERRAM_GTEST_TARGET "")

    if(GTest_FOUND)
        set(UNIFIERRAM_GTEST_TARGET GTest::gtest_main)
    elseif(UNIFIERRAM_FETCH_GTEST)
        include(FetchContent)
        FetchContent_Declare(
            googletest
            URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.zip
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        )
        set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
        FetchContent_MakeAvailable(googletest)
        set(UNIFIERRAM_GTEST_TARGET GTest::gtest_main)
    endif()

    add_executable(unifierRam_tests
        tests/test_hardware_and_telemetry.cpp
        tests/test_pressure_and_policy.cpp
        tests/test_safety_and_optimization.cpp
        tests/test_graphics_and_sdk.cpp
        tests/test_ipc_and_soak.cpp
        tests/test_ui_controller.cpp
        apps/ui/ui_state.cpp
    )
    unifierram_apply_compiler_defaults(unifierRam_tests)
    target_link_libraries(unifierRam_tests PRIVATE
        unifierRam_core
        unifierRam_sdk
        unifierRam_service_core
    )
    add_dependencies(unifierRam_tests unifierRam_sdk_shared)

    if(UNIFIERRAM_GTEST_TARGET)
        target_compile_definitions(unifierRam_tests PRIVATE UNIFIERRAM_HAS_GTEST=1)
        target_link_libraries(unifierRam_tests PRIVATE ${UNIFIERRAM_GTEST_TARGET})
    endif()

    add_test(NAME unifierRam_tests COMMAND unifierRam_tests)
endif()

# Milestone 11: staging install rules and CPack ZIP release packaging
include(GNUInstallDirs)

install(TARGETS
    unifierRam_probe
    unifierRam_cli
    unifierRam_service_host
    unifierRam_ui
    unifierRam_sdk_shared
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

install(FILES
    sdk/include/unifierram_sdk.h
    sdk/include/unifierram_sdk.hpp
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(FILES
    README.md
    docs/ARCHITECTURE.md
    docs/MEMORY_MODEL.md
    docs/SECURITY.md
    docs/ROADMAP.md
    docs/TASKS.md
    docs/BENCHMARKING.md
    docs/PACKAGING.md
    DESTINATION ${CMAKE_INSTALL_DOCDIR}
)

set(CPACK_PACKAGE_NAME "unifierRam")
set(CPACK_PACKAGE_VENDOR "unifierRam")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_GENERATOR "ZIP")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
include(CPack)
