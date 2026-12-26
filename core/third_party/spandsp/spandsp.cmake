# ------------------------------------------------------------------------
# 名称：spandsp.cmake
# 说明：spandsp 的构建目标 ember_spandsp，核心库（modem-hayes）与电话局程序（exchange）共用。
# 作者：sungbin
# 邮箱：sungbin@3578.cn
# 日期：2026-12-14
# 备注：使用前要先设置 EMBER_THIRD_PARTY（指向 core/third_party）；源码、许可与来源见同目录的 third-party.json。
# ------------------------------------------------------------------------

# 调制解调器的线路信号：只编译 V.21、V.22、V.22bis 调制解调、按键拨号音与信号音用到的源文件（msvc 目录是 MSVC 兼容头），
# 头文件对使用者可见（modem-hayes 与电话局程序都用），静态链接时导出宏两侧一致。
add_library(ember_spandsp STATIC
  ${EMBER_THIRD_PARTY}/spandsp/src/alloc.c
  ${EMBER_THIRD_PARTY}/spandsp/src/async.c
  ${EMBER_THIRD_PARTY}/spandsp/src/bit_operations.c
  ${EMBER_THIRD_PARTY}/spandsp/src/complex_filters.c
  ${EMBER_THIRD_PARTY}/spandsp/src/complex_vector_float.c
  ${EMBER_THIRD_PARTY}/spandsp/src/complex_vector_int.c
  ${EMBER_THIRD_PARTY}/spandsp/src/dds_float.c
  ${EMBER_THIRD_PARTY}/spandsp/src/dds_int.c
  ${EMBER_THIRD_PARTY}/spandsp/src/dtmf.c
  ${EMBER_THIRD_PARTY}/spandsp/src/fsk.c
  ${EMBER_THIRD_PARTY}/spandsp/src/logging.c
  ${EMBER_THIRD_PARTY}/spandsp/src/math_fixed.c
  ${EMBER_THIRD_PARTY}/spandsp/src/modem_connect_tones.c
  ${EMBER_THIRD_PARTY}/spandsp/src/power_meter.c
  ${EMBER_THIRD_PARTY}/spandsp/src/queue.c
  ${EMBER_THIRD_PARTY}/spandsp/src/tone_detect.c
  ${EMBER_THIRD_PARTY}/spandsp/src/tone_generate.c
  ${EMBER_THIRD_PARTY}/spandsp/src/v22bis_rx.c
  ${EMBER_THIRD_PARTY}/spandsp/src/v22bis_tx.c
  ${EMBER_THIRD_PARTY}/spandsp/src/vector_float.c
  ${EMBER_THIRD_PARTY}/spandsp/src/vector_int.c)
if(MSVC)
  target_sources(ember_spandsp PRIVATE ${EMBER_THIRD_PARTY}/spandsp/msvc/gettimeofday.c)
  target_include_directories(ember_spandsp SYSTEM PUBLIC ${EMBER_THIRD_PARTY}/spandsp/msvc ${EMBER_THIRD_PARTY}/spandsp/src)
  target_compile_definitions(ember_spandsp PRIVATE _CRT_SECURE_NO_WARNINGS __inline__=__inline)
else()
  target_include_directories(ember_spandsp SYSTEM PUBLIC ${EMBER_THIRD_PARTY}/spandsp/posix ${EMBER_THIRD_PARTY}/spandsp/src)
endif()
target_include_directories(ember_spandsp SYSTEM PRIVATE ${EMBER_THIRD_PARTY}/spandsp/generated)
target_compile_definitions(ember_spandsp PUBLIC HAVE_CONFIG_H LIBSPANDSP_EXPORTS)
set_target_properties(ember_spandsp PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
if(MSVC)
  target_compile_options(ember_spandsp PRIVATE /W0)
else()
  target_compile_options(ember_spandsp PRIVATE -w)
endif()
if(WIN32)
  target_link_libraries(ember_spandsp PUBLIC ws2_32)
endif()
