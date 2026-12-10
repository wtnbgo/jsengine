# QuickJS-NG (JS エンジン) を上流から取得してビルドする
#
# 版は PocketJS (kzpocket) が検証しているものに合わせる: 上流 master の 3a50dc5 (2026-09-13、v0.16.2 より後)。
# kzpocket はここで作った qjs を使う (KZPOCKET_QUICKJS_TARGET=qjs)。同じプロセスに 2 つの QuickJS を入れない。
# 上流の CMakeLists は実行ファイルやテストまで作るので使わず、ライブラリの 4 ファイルだけをビルドする。
set(JSENGINE_QUICKJS_NG_TAG "3a50dc54ba1002d64fcc5fe2583ad8d3826b5571" CACHE STRING "QuickJS-NG git revision")

include(FetchContent)
FetchContent_Declare(
	quickjs_ng
	GIT_REPOSITORY https://github.com/quickjs-ng/quickjs.git
	GIT_TAG ${JSENGINE_QUICKJS_NG_TAG}
	SOURCE_SUBDIR _no_cmake_   # add_subdirectory させない
)
FetchContent_MakeAvailable(quickjs_ng)

set(_QJS ${quickjs_ng_SOURCE_DIR})
add_library(qjs STATIC
	${_QJS}/quickjs.c ${_QJS}/dtoa.c ${_QJS}/libregexp.c ${_QJS}/libunicode.c)
target_include_directories(qjs PUBLIC ${_QJS})
set_property(TARGET qjs PROPERTY C_STANDARD 11)
set_property(TARGET qjs PROPERTY POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(qjs PRIVATE _GNU_SOURCE)
if(WIN32)
	target_compile_definitions(qjs PRIVATE WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0601)
endif()
if(MSVC)
	target_compile_options(qjs PRIVATE /experimental:c11atomics /wd4018 /wd4244 /wd4267 /wd4996 /wd4146 /wd4098)
	target_compile_definitions(qjs PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
	target_compile_options(qjs PRIVATE -w -funsigned-char)
	target_link_libraries(qjs PUBLIC m ${CMAKE_DL_LIBS})
endif()
