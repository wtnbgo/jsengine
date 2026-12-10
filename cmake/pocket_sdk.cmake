# PocketJS の C SDK を用意する (JSENGINE_USE_POCKET)
#
# 探す順:
#   1. JSENGINE_POCKET_SDK_DIR が指す作成済みの SDK
#   2. ビルドフォルダに前回作った SDK (${CMAKE_BINARY_DIR}/pocket-sdk)
#   3. PocketJS のソース (POCKETJS_DIR、 既定 ../pocketjs。 無ければ GitHub の wamsoft/pocketjs の
#      JSENGINE_POCKETJS_TAG を取る) から `bun tools/pocket.ts sdk build` で作る。 bun と cargo (Rust) が要る
# どれも駄目なら警告を出して JSENGINE_USE_POCKET を OFF にする (PocketUI の無いビルドになる)。
#
# 結果: JSENGINE_POCKET_SDK_RESOLVED に SDK のフォルダ (見つからなければ空)

set(JSENGINE_POCKET_SDK_RESOLVED "")

function(_jsengine_pocket_triple out)
	if(WIN32)
		if(CMAKE_SIZEOF_VOID_P EQUAL 8)
			set(t "x86_64-pc-windows-msvc")
		endif()
	elseif(APPLE)
		if(CMAKE_OSX_ARCHITECTURES MATCHES "x86_64" OR (NOT CMAKE_OSX_ARCHITECTURES AND CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "x86_64"))
			set(t "x86_64-apple-darwin")
		else()
			set(t "aarch64-apple-darwin")
		endif()
	elseif(ANDROID)
		if(ANDROID_ABI STREQUAL "arm64-v8a")
			set(t "aarch64-linux-android")
		elseif(ANDROID_ABI STREQUAL "x86_64")
			set(t "x86_64-linux-android")
		endif()
	elseif(UNIX)
		if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
			set(t "aarch64-unknown-linux-gnu")
		else()
			set(t "x86_64-unknown-linux-gnu")
		endif()
	endif()
	set(${out} "${t}" PARENT_SCOPE)
endfunction()

function(_jsengine_pocket_sdk_ok dir out)
	if(dir AND EXISTS "${dir}/sdk-manifest.json" AND EXISTS "${dir}/lib/cmake/Pocket/PocketConfig.cmake")
		set(${out} TRUE PARENT_SCOPE)
	else()
		set(${out} FALSE PARENT_SCOPE)
	endif()
endfunction()

set(_pocket_built "${CMAKE_BINARY_DIR}/pocket-sdk")

_jsengine_pocket_sdk_ok("${JSENGINE_POCKET_SDK_DIR}" _ok)
if(_ok)
	set(JSENGINE_POCKET_SDK_RESOLVED "${JSENGINE_POCKET_SDK_DIR}")
else()
	if(JSENGINE_POCKET_SDK_DIR)
		message(WARNING "PocketJS SDK: ${JSENGINE_POCKET_SDK_DIR} is not an SDK (sdk-manifest.json missing)")
	endif()
	_jsengine_pocket_sdk_ok("${_pocket_built}" _ok)
	if(_ok)
		set(JSENGINE_POCKET_SDK_RESOLVED "${_pocket_built}")
	endif()
endif()

if(NOT JSENGINE_POCKET_SDK_RESOLVED)
	_jsengine_pocket_triple(_triple)
	find_program(JSENGINE_BUN bun)
	find_program(JSENGINE_CARGO cargo HINTS "$ENV{HOME}/.cargo/bin" "$ENV{USERPROFILE}/.cargo/bin")
	if(NOT _triple)
		message(WARNING "PocketJS SDK: no SDK target for this platform; building without PocketUI")
	elseif(NOT JSENGINE_BUN OR NOT JSENGINE_CARGO)
		message(WARNING "PocketJS SDK: bun and cargo (Rust) are needed to build the SDK "
			"(or pass -DJSENGINE_POCKET_SDK_DIR=<sdk>); building without PocketUI")
	else()
		# PocketJS のソース
		if(EXISTS "${POCKETJS_DIR}/tools/pocket.ts")
			set(_pocket_src "${POCKETJS_DIR}")
		else()
			message(STATUS "PocketJS: ${POCKETJS_DIR} not found, fetching wamsoft/pocketjs@${JSENGINE_POCKETJS_TAG}")
			FetchContent_Declare(pocketjs
				GIT_REPOSITORY https://github.com/wamsoft/pocketjs.git
				GIT_TAG ${JSENGINE_POCKETJS_TAG}
				GIT_SHALLOW TRUE
				SOURCE_SUBDIR _no_cmake_)   # 取るだけ (add_subdirectory しない)
			FetchContent_MakeAvailable(pocketjs)
			set(_pocket_src "${pocketjs_SOURCE_DIR}")
		endif()
		if(NOT EXISTS "${_pocket_src}/node_modules")
			message(STATUS "PocketJS: bun install")
			execute_process(COMMAND "${JSENGINE_BUN}" install --frozen-lockfile
				WORKING_DIRECTORY "${_pocket_src}" RESULT_VARIABLE _r)
			if(NOT _r EQUAL 0)
				execute_process(COMMAND "${JSENGINE_BUN}" install WORKING_DIRECTORY "${_pocket_src}" RESULT_VARIABLE _r)
			endif()
		endif()
		message(STATUS "PocketJS SDK: building ${_triple} from ${_pocket_src} (first time takes a few minutes)")
		execute_process(
			COMMAND "${JSENGINE_BUN}" tools/pocket.ts sdk build --triple ${_triple} --out "${_pocket_built}"
			WORKING_DIRECTORY "${_pocket_src}"
			RESULT_VARIABLE _r
			OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
		_jsengine_pocket_sdk_ok("${_pocket_built}" _ok)
		if(_r EQUAL 0 AND _ok)
			set(JSENGINE_POCKET_SDK_RESOLVED "${_pocket_built}")
		else()
			message(WARNING "PocketJS SDK build failed (${_r}); building without PocketUI\n${_out}")
			file(REMOVE_RECURSE "${_pocket_built}")
		endif()
	endif()
endif()

if(JSENGINE_POCKET_SDK_RESOLVED)
	message(STATUS "PocketJS SDK: ${JSENGINE_POCKET_SDK_RESOLVED}")
endif()
