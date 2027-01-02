# ------------------------------------------------------------------------
# 名称：CMakeLists.txt
# 说明：电话局的 Windows 窗口程序 ember-exchange-win（带程序图标与版本资源），静态链接核心库 exchange。
# 作者：sungbin
# 邮箱：sungbin@3578.cn
# 日期：2026-12-14
# ------------------------------------------------------------------------

add_executable(ember-exchange-win WIN32 exchange-window.cpp resources/exchange.rc)
target_link_libraries(ember-exchange-win PRIVATE exchange_core)
# 单独的宏定义与预编译头的编译参数不一致，这个文件不使用预编译头
set_source_files_properties(exchange-window.cpp PROPERTIES COMPILE_DEFINITIONS "${EXCHANGE_BUILD_DEFINITIONS}" SKIP_PRECOMPILE_HEADERS ON)
