cmake_minimum_required(VERSION 3.16)
project(net-clipboard VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Wextra)

find_package(Threads REQUIRED)

set(CORE_SOURCES
    src/core/crypto.cpp
    src/core/json.cpp
    src/core/util.cpp
    src/core/config.cpp
    src/core/http.cpp
    src/core/shell_history.cpp
)
set(CLIENT_SOURCES
    ${CORE_SOURCES}
    src/client/clipboard.cpp
    src/client/api.cpp
    src/client/sync.cpp
    src/client/history_sync.cpp
)

add_executable(net-clipboardd ${CLIENT_SOURCES} src/client/panel.cpp src/client/daemon.cpp)
target_link_libraries(net-clipboardd PRIVATE Threads::Threads)

add_executable(net-clipboard-cli ${CLIENT_SOURCES} src/cli/main.cpp)
target_link_libraries(net-clipboard-cli PRIVATE Threads::Threads)

include(CTest)
if(BUILD_TESTING)
    add_executable(nc_tests ${CLIENT_SOURCES} src/client/panel.cpp tests/test_core.cpp)
    target_link_libraries(nc_tests PRIVATE Threads::Threads)
    add_test(NAME core COMMAND nc_tests)
endif()

install(TARGETS net-clipboardd net-clipboard-cli RUNTIME DESTINATION bin)
install(DIRECTORY web/ DESTINATION share/net-clipboard/web)
install(FILES debian/net-clipboard.conf DESTINATION etc RENAME net-clipboard.conf)
install(FILES debian/net-clipboard.service DESTINATION lib/systemd/system)
