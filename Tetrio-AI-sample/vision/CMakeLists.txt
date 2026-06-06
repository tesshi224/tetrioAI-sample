# ============================================================================
# CMakeLists.txt — Tetris Vision Module (Phase 1)
# ============================================================================
# ■ 前提:
#   - OpenCV 4.x がインストール済み
#   - Windows (GDI BitBlt 使用)
#
# ■ ビルド手順:
#   mkdir build && cd build
#   cmake .. -G "Visual Studio 17 2022"    # or your generator
#   cmake --build . --config Release
#
# ■ OpenCV パス指定 (環境に合わせて変更):
#   cmake .. -DOpenCV_DIR="C:/opencv/build"
#
# ■ vcpkg 使用の場合:
#   cmake .. -DCMAKE_TOOLCHAIN_FILE="C:/vcpkg/scripts/buildsystems/vcpkg.cmake"
# ============================================================================
cmake_minimum_required(VERSION 3.15)
project(TetrisVision LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# MSVC: ソースファイルを UTF-8 として読む (BOM なし UTF-8 の日本語コメント対応)
if(MSVC)
    add_compile_options(/utf-8 /EHsc)
endif()

# ---- OpenCV ----
find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs highgui)
message(STATUS "OpenCV version: ${OpenCV_VERSION}")
message(STATUS "OpenCV libs: ${OpenCV_LIBS}")

# ---- ソースファイル ----
set(VISION_SOURCES
    ScreenCapturer.cpp
    BoardAnalyzer.cpp
    DebugVisualizer.cpp
)

set(VISION_HEADERS
    ScreenConfig.h
    ScreenCapturer.h
    BoardAnalyzer.h
    DebugVisualizer.h
)

# ---- メイン実行ファイル ----
add_executable(tetris_vision
    vision_main.cpp
    ${VISION_SOURCES}
    ${VISION_HEADERS}
)

target_include_directories(tetris_vision PRIVATE ${OpenCV_INCLUDE_DIRS})
target_link_libraries(tetris_vision PRIVATE ${OpenCV_LIBS})

# Windows GDI リンク
if(WIN32)
    target_link_libraries(tetris_vision PRIVATE
        gdi32
        user32
        dwmapi
    )
endif()

# ---- ライブラリ版（思考ルーチンから呼べるように）----
add_library(tetris_vision_lib STATIC
    ${VISION_SOURCES}
    ${VISION_HEADERS}
)

target_include_directories(tetris_vision_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(tetris_vision_lib PUBLIC ${OpenCV_INCLUDE_DIRS})
target_link_libraries(tetris_vision_lib PUBLIC ${OpenCV_LIBS})

if(WIN32)
    target_link_libraries(tetris_vision_lib PUBLIC
        gdi32
        user32
        dwmapi
    )
endif()

# ---- テンプレート画像ディレクトリをビルド先にコピー ----
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/templates")
    add_custom_command(TARGET tetris_vision POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/templates"
            "$<TARGET_FILE_DIR:tetris_vision>/templates"
        COMMENT "Copying template images..."
    )
endif()

# ---- キャリブレーションツール ----
add_executable(calibration_tool
    calibration_tool.cpp
)

target_include_directories(calibration_tool PRIVATE ${OpenCV_INCLUDE_DIRS})
target_link_libraries(calibration_tool PRIVATE ${OpenCV_LIBS})

if(WIN32)
    target_link_libraries(calibration_tool PRIVATE
        gdi32
        user32
    )
endif()

message(STATUS "TetrisVision configured successfully")
