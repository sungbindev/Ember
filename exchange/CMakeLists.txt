# ------------------------------------------------------------------------
# 名称：CMakeLists.txt
# 说明：Ember 仿真电话局服务端的构建入口：核心库 core（静态库 exchange.lib）、命令行程序 cli（ember-exchange）、Windows 窗口程序 win32（ember-exchange-win，只在 Windows 构建）。
# 作者：sungbin
# 邮箱：sungbin@3578.cn
# 日期：2026-12-14
# 备注：不链接整个 ember_core：核心库只编译 ember 核心里与电话线有关的几个源文件（线路协议、套接字、调制解调器），
#       spandsp 的构建目标与核心共用 core/third_party/spandsp/spandsp.cmake；Windows 与 Linux 都能构建；
#       Windows 静态链接 C++ 运行库，与核心一致；可执行文件与静态库都输出到构建目录的配置子目录（如 Release）里。
# ------------------------------------------------------------------------

cmake_minimum_required(VERSION 3.25)
cmake_policy(SET CMP0091 NEW)

project(ember_exchange LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

option(EMBER_BUILD_TESTS "构建测试" OFF)
set(EMBER_CORE ${CMAKE_CURRENT_SOURCE_DIR}/../core)
set(EMBER_THIRD_PARTY ${EMBER_CORE}/third_party)

# 启动时显示的构建时间：取配置工程的时刻（本机时间），只加在用到它的源文件上，免得每次配置后全部重编
string(TIMESTAMP EXCHANGE_BUILD_DATE "%Y-%m-%d")
string(TIMESTAMP EXCHANGE_BUILD_CLOCK "%H:%M:%S")
set(EXCHANGE_BUILD_DEFINITIONS "EXCHANGE_BUILD_DATE=\"${EXCHANGE_BUILD_DATE}\";EXCHANGE_BUILD_CLOCK=\"${EXCHANGE_BUILD_CLOCK}\"")

include(${EMBER_THIRD_PARTY}/spandsp/spandsp.cmake)

if(EMBER_BUILD_TESTS)
  enable_testing()
endif()
if(WIN32)
  enable_language(RC)
endif()

add_subdirectory(core)
add_subdirectory(cli)
if(WIN32)
  add_subdirectory(win32)
endif()
