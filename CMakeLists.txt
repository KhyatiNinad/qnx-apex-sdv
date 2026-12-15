# QNX Apex-SDV (qnx-apex-sdv)
# QNX is a descriptor only. Not affiliated with BlackBerry/QNX.
cmake_minimum_required(VERSION 3.20)
project(qnx_apex_sdv VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
find_package(Threads REQUIRED)

option(APEX_BUILD_TESTS "Build QNX Apex-SDV unit and integration tests" ON)
option(APEX_WITH_VLM_PIPELINE "Link vlm_core from qnx-vlm-pipeline" ON)
option(APEX_WITH_AGENT_RUNTIME "Link qnx_agent_runtime::sdk from qnx-agent-runtime" ON)
option(APEX_WITH_LADECIDE "Link libladecide from qnx-decision-inference" ON)
option(APEX_FETCH_DEPS "Fetch missing dependencies from GitHub via FetchContent when deps/ is absent" ON)

set(APEX_VLM_GIT_REPOSITORY "https://github.com/KhyatiNinad/qnx-vlm-pipeline.git" CACHE STRING "Git URL for qnx-vlm-pipeline")
set(APEX_VLM_GIT_TAG "3984b73d20d8c614742fd85e61da304c0b1780da" CACHE STRING "Pinned commit SHA for qnx-vlm-pipeline")
set(APEX_AGENT_RUNTIME_GIT_REPOSITORY "https://github.com/KhyatiNinad/qnx-agent-runtime.git" CACHE STRING "Git URL for qnx-agent-runtime")
set(APEX_AGENT_RUNTIME_GIT_TAG "92092481bdc15e61f9d65d9378f5eadea3c717ab" CACHE STRING "Pinned commit SHA for qnx-agent-runtime")
set(APEX_LADECIDE_GIT_REPOSITORY "https://github.com/KhyatiNinad/qnx-decision-inference.git" CACHE STRING "Git URL for qnx-decision-inference")
set(APEX_LADECIDE_GIT_TAG "5e263cabad003591548aa3775b7eea6fd326afbf" CACHE STRING "Pinned commit SHA for qnx-decision-inference")

# Phase 1: Pure C11 deterministic 100 Hz vehicle core & rule verifier
add_library(apex_core STATIC
    common/src/jsmn_rule_parser.c
    common/src/apex_core.c
)

target_include_directories(apex_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/common/include>
        $<INSTALL_INTERFACE:include>
)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|QCC")
    target_compile_options(apex_core PRIVATE -Wall -Wextra -Werror -Wpedantic)
endif()

target_link_libraries(apex_core PUBLIC m)

# 1. Resolve qnx-vlm-pipeline (deps/ submodule or GitHub FetchContent)
set(_HAS_VLM_PIPELINE OFF)
if(APEX_WITH_VLM_PIPELINE)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/deps/qnx-vlm-pipeline/CMakeLists.txt")
        set(_VLM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps/qnx-vlm-pipeline")
    elseif(APEX_FETCH_DEPS)
        FetchContent_Declare(
            qnx_vlm_pipeline_ext
            GIT_REPOSITORY "${APEX_VLM_GIT_REPOSITORY}"
            GIT_TAG "${APEX_VLM_GIT_TAG}"
        )
        FetchContent_Populate(qnx_vlm_pipeline_ext)
        if(EXISTS "${qnx_vlm_pipeline_ext_SOURCE_DIR}/CMakeLists.txt")
            set(_VLM_DIR "${qnx_vlm_pipeline_ext_SOURCE_DIR}")
        endif()
    endif()
    if(DEFINED _VLM_DIR)
        set(QNX_VLM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
        add_subdirectory("${_VLM_DIR}" qnx_vlm_build EXCLUDE_FROM_ALL)
        set(_HAS_VLM_PIPELINE ON)
    endif()
endif()

# 2. Resolve qnx-agent-runtime (deps/ submodule or GitHub FetchContent)
set(_HAS_AGENT_RUNTIME OFF)
if(APEX_WITH_AGENT_RUNTIME)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/deps/qnx-agent-runtime/CMakeLists.txt")
        set(_AR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps/qnx-agent-runtime")
    elseif(APEX_FETCH_DEPS)
        FetchContent_Declare(
            qnx_agent_runtime_ext
            GIT_REPOSITORY "${APEX_AGENT_RUNTIME_GIT_REPOSITORY}"
            GIT_TAG "${APEX_AGENT_RUNTIME_GIT_TAG}"
        )
        FetchContent_Populate(qnx_agent_runtime_ext)
        if(EXISTS "${qnx_agent_runtime_ext_SOURCE_DIR}/CMakeLists.txt")
            set(_AR_DIR "${qnx_agent_runtime_ext_SOURCE_DIR}")
        endif()
    endif()
    if(DEFINED _AR_DIR)
        set(QNX_AGENT_RUNTIME_BUILD_TESTS OFF CACHE BOOL "" FORCE)
        add_subdirectory("${_AR_DIR}" qnx_agent_runtime_build EXCLUDE_FROM_ALL)
        set(_HAS_AGENT_RUNTIME ON)
    endif()
endif()

# 3. Resolve qnx-decision-inference / libladecide (deps/ submodule or GitHub FetchContent)
set(_HAS_LADECIDE OFF)
if(APEX_WITH_LADECIDE)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/deps/qnx-decision-inference/libladecide/CMakeLists.txt")
        set(_LADECIDE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/deps/qnx-decision-inference/libladecide")
    elseif(APEX_FETCH_DEPS)
        FetchContent_Declare(
            qnx_decision_inference_ext
            GIT_REPOSITORY "${APEX_LADECIDE_GIT_REPOSITORY}"
            GIT_TAG "${APEX_LADECIDE_GIT_TAG}"
        )
        FetchContent_Populate(qnx_decision_inference_ext)
        if(EXISTS "${qnx_decision_inference_ext_SOURCE_DIR}/libladecide/CMakeLists.txt")
            set(_LADECIDE_ROOT "${qnx_decision_inference_ext_SOURCE_DIR}/libladecide")
        endif()
    endif()
    if(DEFINED _LADECIDE_ROOT)
        add_subdirectory("${_LADECIDE_ROOT}" qnx_ladecide_build EXCLUDE_FROM_ALL)
        set(_HAS_LADECIDE ON)
    endif()
endif()

# Phase 2: Native QNX 8.0 Resource Managers & Plant
if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
    add_executable(vehicle_rm qnx_runtime/vehicle_rm/vehicle_rm.c)
    target_link_libraries(vehicle_rm PRIVATE apex_core slog2 Threads::Threads)
    target_compile_options(vehicle_rm PRIVATE -Wall -Wextra -Werror -Wpedantic)
    if(_HAS_AGENT_RUNTIME)
        target_compile_definitions(vehicle_rm PRIVATE APEX_HAS_ACTUARD=1)
    endif()

    add_executable(coolant_pump_drv qnx_runtime/coolant_pump_drv/coolant_pump_drv.c)
    target_link_libraries(coolant_pump_drv PRIVATE slog2)
    target_compile_options(coolant_pump_drv PRIVATE -Wall -Wextra -Werror -Wpedantic)

    add_executable(sim_telemetry qnx_runtime/sim_telemetry/sim_telemetry.c)
    target_link_libraries(sim_telemetry PRIVATE apex_core slog2)
    target_compile_options(sim_telemetry PRIVATE -Wall -Wextra -Werror -Wpedantic)
endif()

# Phase 3: Tier 1 (laya_router), Tier 2A (vlm_worker), Tier 2B (apex_agents)
if(_HAS_LADECIDE)
    add_executable(laya_router qnx_runtime/laya_router/laya_router.cpp)
    target_link_libraries(laya_router PRIVATE apex_core ladecide Threads::Threads)
    if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
        target_link_libraries(laya_router PRIVATE slog2 socket)
    endif()
endif()

if(_HAS_VLM_PIPELINE)
    add_executable(vlm_worker qnx_runtime/vlm_worker/vlm_worker.cpp)
    target_link_libraries(vlm_worker PRIVATE apex_core vlm_core Threads::Threads)
    target_include_directories(vlm_worker PRIVATE "${_VLM_DIR}/vlm_server")
    if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
        target_link_libraries(vlm_worker PRIVATE slog2 socket)
    endif()
endif()

if(_HAS_AGENT_RUNTIME)
    add_executable(apex_agents qnx_runtime/apex_agents/apex_agents.cpp)
    target_link_libraries(apex_agents PRIVATE apex_core qnx_agent_runtime::sdk Threads::Threads)
    if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
        target_link_libraries(apex_agents PRIVATE slog2 socket)
    endif()
endif()

if(APEX_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests/unit)
    if(_HAS_VLM_PIPELINE AND _HAS_AGENT_RUNTIME)
        add_executable(test_e2e_3acts tests/integration/test_e2e_3acts.cpp)
        target_link_libraries(test_e2e_3acts PRIVATE apex_core vlm_core qnx_agent_runtime::sdk Threads::Threads)
        target_include_directories(test_e2e_3acts PRIVATE "${_VLM_DIR}/vlm_server")
        if(CMAKE_SYSTEM_NAME STREQUAL "QNX")
            target_link_libraries(test_e2e_3acts PRIVATE socket)
        endif()
        add_test(NAME apex_e2e_3acts_test
                 COMMAND test_e2e_3acts "${CMAKE_CURRENT_SOURCE_DIR}/qnx_runtime/configs/apex_policy.yaml")
    endif()
endif()
