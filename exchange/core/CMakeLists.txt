# ------------------------------------------------------------------------
# 名称：CMakeLists.txt
# 说明：电话局的核心库：交换机、应答调制解调器、线路服务、配置、登录主机、用户表，静态库文件名 exchange（Windows 上是 exchange.lib），静态链接进各平台的可执行程序；测试在 EMBER_BUILD_TESTS 时构建。
# 作者：sungbin
# 邮箱：sungbin@3578.cn
# 日期：2026-12-14
# 备注：目标名 exchange_core，对外的包含目录是 src（写作 exchange/<分组>/<文件>.hpp）与 ember 核心的 src，编译选项也一并传给可执行程序。
# ------------------------------------------------------------------------

add_library(exchange_core STATIC
  ${EMBER_CORE}/src/shared/phone-line/line-protocol.cpp
  ${EMBER_CORE}/src/platform/network/tcp-socket.cpp
  ${EMBER_CORE}/src/logic/hardware/modem-hayes/line-modem.cpp
  ${EMBER_CORE}/src/logic/hardware/modem-hayes/modem-hayes.cpp
  src/config/config.cpp
  src/host/file-library.cpp
  src/host/message-desk.cpp
  src/host/message-store.cpp
  src/host/text-codec.cpp
  src/host/yuxing-host.cpp
  src/log/file-log.cpp
  src/transfer/zmodem-receiver.cpp
  src/transfer/zmodem-sender.cpp
  src/phone/answer-modem.cpp
  src/phone/line-server.cpp
  src/phone/switch.cpp
  src/users/user-store.cpp
  src/web/html-text.cpp
  src/web/http-fetch.cpp
  src/web/registration.cpp
  src/web/site-directory.cpp
  src/web/site-server.cpp
  src/web/url.cpp
  src/web/web-desk.cpp)
if(WIN32)
  target_sources(exchange_core PRIVATE src/web/http-fetch-winhttp.cpp)
else()
  target_sources(exchange_core PRIVATE src/web/http-fetch-curl.cpp)
  find_package(CURL QUIET)
  if(CURL_FOUND)
    target_compile_definitions(exchange_core PRIVATE EXCHANGE_HAS_CURL=1)
    target_link_libraries(exchange_core PUBLIC CURL::libcurl)
  endif()
endif()
set_target_properties(exchange_core PROPERTIES OUTPUT_NAME exchange)
target_include_directories(exchange_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${EMBER_CORE}/src)
target_include_directories(exchange_core SYSTEM PUBLIC ${EMBER_THIRD_PARTY}/nlohmann-json/include)
target_link_libraries(exchange_core PUBLIC ember_spandsp)
if(WIN32)
  target_link_libraries(exchange_core PUBLIC ws2_32 winhttp)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(exchange_core PUBLIC Threads::Threads m)
endif()
if(MSVC)
  target_compile_options(exchange_core PUBLIC /utf-8 /W4 /permissive- /EHsc)
else()
  target_compile_options(exchange_core PUBLIC -Wall -Wextra -Wpedantic)
endif()
# 预编译头：最重的 nlohmann/json 与常用标准库头，只用于核心库自己的源文件
set(EXCHANGE_PCH_HEADERS
  <nlohmann/json.hpp>
  <algorithm> <atomic> <chrono> <cstdint> <filesystem> <fstream> <functional> <map> <memory>
  <mutex> <optional> <string> <thread> <unordered_map> <vector>)
target_precompile_headers(exchange_core PRIVATE ${EXCHANGE_PCH_HEADERS})

if(EMBER_BUILD_TESTS)
  set(INSTALL_GTEST OFF CACHE INTERNAL "")
  set(gtest_force_shared_crt OFF CACHE INTERNAL "")
  add_subdirectory(${EMBER_THIRD_PARTY}/googletest ${CMAKE_BINARY_DIR}/googletest EXCLUDE_FROM_ALL)
  file(GLOB EXCHANGE_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/test/*.cpp)
  add_executable(ember_exchange_tests ${EXCHANGE_TESTS} test/stub/i18n-stub.cpp ${EMBER_CORE}/src/infra/modem/tcp-phone-line.cpp)
  target_link_libraries(ember_exchange_tests PRIVATE exchange_core GTest::gtest_main)
  target_include_directories(ember_exchange_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/test)
  target_precompile_headers(ember_exchange_tests PRIVATE <gtest/gtest.h> ${EXCHANGE_PCH_HEADERS})
  include(GoogleTest)
  gtest_discover_tests(ember_exchange_tests DISCOVERY_MODE PRE_TEST)
endif()
