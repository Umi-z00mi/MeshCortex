cmake_minimum_required(VERSION 3.16)

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" MESH_CORTEX_VERSION
     LIMIT_COUNT 1)
if(NOT MESH_CORTEX_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "VERSION must contain a Semantic Versioning value")
endif()

project(MeshCortex VERSION "${MESH_CORTEX_VERSION}" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Protobuf 3.12 REQUIRED)
find_package(CURL 7.68 REQUIRED)
find_package(nlohmann_json 3.9 REQUIRED)
find_package(Threads REQUIRED)
find_path(SQLITE3_INCLUDE_DIR NAMES sqlite3.h)
find_library(SQLITE3_LIBRARY NAMES sqlite3)
if(NOT SQLITE3_INCLUDE_DIR OR NOT SQLITE3_LIBRARY)
    message(FATAL_ERROR "SQLite 3 development files are required")
endif()

include(FetchContent)
FetchContent_Declare(
    meshtastic_protobufs
    GIT_REPOSITORY https://github.com/meshtastic/protobufs.git
    GIT_TAG 62b09edf40711fd7bd17804b2fa62ba327fcea60
)
FetchContent_MakeAvailable(meshtastic_protobufs)

set(MESHTASTIC_PROTO_ROOT "${meshtastic_protobufs_SOURCE_DIR}")
set(MESHTASTIC_PROTO_NAMES
    meshtastic/atak.proto
    meshtastic/channel.proto
    meshtastic/config.proto
    meshtastic/device_ui.proto
    meshtastic/field_metadata.proto
    meshtastic/mesh.proto
    meshtastic/module_config.proto
    meshtastic/portnums.proto
    meshtastic/telemetry.proto
    meshtastic/xmodem.proto
)
set(MESHTASTIC_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(MESHTASTIC_PROTO_PATH_ARGS
    "--proto_path=${MESHTASTIC_PROTO_ROOT}"
)
foreach(PROTOBUF_INCLUDE_DIR IN LISTS Protobuf_INCLUDE_DIRS)
    list(APPEND MESHTASTIC_PROTO_PATH_ARGS
         "--proto_path=${PROTOBUF_INCLUDE_DIR}")
endforeach()
set(MESHTASTIC_PROTOC_OPTIONS)
if(Protobuf_VERSION VERSION_LESS 3.15)
    list(APPEND MESHTASTIC_PROTOC_OPTIONS
         "--experimental_allow_proto3_optional")
endif()
set(MESHTASTIC_PROTO_SOURCES)
set(MESHTASTIC_PROTO_HEADERS)

foreach(PROTO_NAME IN LISTS MESHTASTIC_PROTO_NAMES)
    set(PROTO_FILE "${MESHTASTIC_PROTO_ROOT}/${PROTO_NAME}")
    string(REGEX REPLACE "\\.proto$" ".pb.cc" GENERATED_SOURCE
           "${MESHTASTIC_GENERATED_DIR}/${PROTO_NAME}")
    string(REGEX REPLACE "\\.proto$" ".pb.h" GENERATED_HEADER
           "${MESHTASTIC_GENERATED_DIR}/${PROTO_NAME}")
    get_filename_component(GENERATED_DIRECTORY "${GENERATED_SOURCE}" DIRECTORY)

    add_custom_command(
        OUTPUT "${GENERATED_SOURCE}" "${GENERATED_HEADER}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${GENERATED_DIRECTORY}"
        COMMAND "${Protobuf_PROTOC_EXECUTABLE}"
                ${MESHTASTIC_PROTO_PATH_ARGS}
                ${MESHTASTIC_PROTOC_OPTIONS}
                "--cpp_out=${MESHTASTIC_GENERATED_DIR}"
                "${PROTO_FILE}"
        DEPENDS "${PROTO_FILE}"
        VERBATIM
    )
    list(APPEND MESHTASTIC_PROTO_SOURCES "${GENERATED_SOURCE}")
    list(APPEND MESHTASTIC_PROTO_HEADERS "${GENERATED_HEADER}")
endforeach()

add_library(meshcortex_meshtastic_proto STATIC
    ${MESHTASTIC_PROTO_SOURCES}
    ${MESHTASTIC_PROTO_HEADERS}
)
target_include_directories(meshcortex_meshtastic_proto
    SYSTEM PUBLIC "${MESHTASTIC_GENERATED_DIR}"
)
target_link_libraries(meshcortex_meshtastic_proto
    PUBLIC protobuf::libprotobuf
)

add_executable(MeshCortex
    src/app.cpp
    src/config.cpp
    src/gps_client.cpp
    src/main.cpp
    src/meshcore_client.cpp
    src/message_log.cpp
    src/message_router.cpp
    src/meshtastic_client.cpp
    src/network_store.cpp
    src/ollama_client.cpp
    src/response_sender.cpp
    src/statistics_collector.cpp
    src/statistics_query.cpp
    src/web_server.cpp
    src/worker_pool.cpp
)
target_include_directories(MeshCortex PRIVATE include "${SQLITE3_INCLUDE_DIR}")
target_compile_definitions(MeshCortex
    PRIVATE MESH_CORTEX_VERSION="${PROJECT_VERSION}"
)
target_link_libraries(MeshCortex
    PRIVATE
        meshcortex_meshtastic_proto
        CURL::libcurl
        nlohmann_json::nlohmann_json
        "${SQLITE3_LIBRARY}"
        Threads::Threads
)

if(MSVC)
    target_compile_options(MeshCortex PRIVATE /W4)
else()
    target_compile_options(MeshCortex PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(message_queue_test tests/message_queue_test.cpp)
    target_include_directories(message_queue_test PRIVATE include)
    target_link_libraries(message_queue_test PRIVATE Threads::Threads)
    add_test(NAME message_queue_test COMMAND message_queue_test)

    add_executable(message_router_test
        tests/message_router_test.cpp
        src/message_router.cpp
    )
    target_include_directories(message_router_test PRIVATE include)
    target_link_libraries(message_router_test
        PRIVATE meshcortex_meshtastic_proto Threads::Threads
    )
    add_test(NAME message_router_test COMMAND message_router_test)

    add_executable(meshcore_protocol_test tests/meshcore_protocol_test.cpp)
    target_include_directories(meshcore_protocol_test PRIVATE include)
    add_test(NAME meshcore_protocol_test COMMAND meshcore_protocol_test)

    add_executable(config_test
        tests/config_test.cpp
        src/config.cpp
    )
    target_include_directories(config_test PRIVATE include)
    add_test(NAME config_test COMMAND config_test)

    add_executable(text_utils_test tests/text_utils_test.cpp)
    target_include_directories(text_utils_test PRIVATE include)
    add_test(NAME text_utils_test COMMAND text_utils_test)

    add_executable(network_store_test tests/network_store_test.cpp
        src/network_store.cpp
    )
    target_include_directories(network_store_test
        PRIVATE include "${SQLITE3_INCLUDE_DIR}"
    )
    target_link_libraries(network_store_test PRIVATE "${SQLITE3_LIBRARY}")
    add_test(NAME network_store_test COMMAND network_store_test)

    add_executable(statistics_query_test
        tests/statistics_query_test.cpp
        src/network_store.cpp
        src/statistics_query.cpp
    )
    target_include_directories(statistics_query_test
        PRIVATE include "${SQLITE3_INCLUDE_DIR}"
    )
    target_link_libraries(statistics_query_test PRIVATE "${SQLITE3_LIBRARY}")
    add_test(NAME statistics_query_test COMMAND statistics_query_test)
endif()

include(GNUInstallDirs)
install(TARGETS MeshCortex RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES config/meshcortex.conf.example
        DESTINATION "${CMAKE_INSTALL_DATADIR}/meshcortex")
install(FILES LICENSE README.md document/FOSS-components.md
        DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/meshcortex")
install(FILES document/architecture.md document/network-statistics.md
        document/meshcore.md document/web.md
        DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/meshcortex/document")
install(FILES deploy/systemd/meshcortex.service
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/systemd/system")
