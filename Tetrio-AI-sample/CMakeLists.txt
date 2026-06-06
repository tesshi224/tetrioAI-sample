# ============================================================================
# CMakeLists.txt — Tetris AI 統合ビルドシステム
# ============================================================================
# ■ プロジェクト構成:
#   src/      : AI思考ルーチン (TetrisAI)
#   vision/   : OpenCV画面認識モジュール (ScreenCapturer, BoardAnalyzer, etc.)
#   bridge/   : Vision ↔ AI 変換ブリッジ (VisionBridge)
#
# ■ ビルドターゲット:
#   tetris_ai           : AI思考ルーチン単体デモ (OpenCV不要)
#   tetris_vision        : Vision単体テスト (OpenCV必要)
#   tetris_integrated    : 統合実行ファイル (OpenCV + AI)
#   calibration_tool     : ROIキャリブレーションツール
#   tetris_ai_lib        : AI静的ライブラリ
#   tetris_vision_lib    : Vision静的ライブラリ
#
# ■ ビルド手順:
#   mkdir build && cd build
#   cmake .. -G "Visual Studio 17 2022" [-DOpenCV_DIR="C:/opencv/build"]
#   cmake --build . --config Release
#
# ■ vcpkg 使用の場合:
#   cmake .. -DCMAKE_TOOLCHAIN_FILE="C:/vcpkg/scripts/buildsystems/vcpkg.cmake"
# ============================================================================
cmake_minimum_required(VERSION 3.15)
project(TetrisAI VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# MSVC: ソースファイルを UTF-8 として読む (BOM なし UTF-8 の日本語コメント対応)
if(MSVC)
    add_compile_options(/utf-8 /EHsc)
endif()

# ============================================================================
# オプション
# ============================================================================
option(BUILD_VISION "Build OpenCV vision module (requires OpenCV)" ON)
option(BUILD_INTEGRATED "Build integrated AI+Vision executable" ON)

# ============================================================================
# AI 思考ルーチン (OpenCV 不要)
# ============================================================================
set(AI_SOURCES
    src/TetrisAI.cpp
)
set(AI_HEADERS
    src/TetrisAI.h
)

# -- AI 静的ライブラリ --
add_library(tetris_ai_lib STATIC
    ${AI_SOURCES}
    ${AI_HEADERS}
)
target_include_directories(tetris_ai_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

# -- AI 単体デモ --
add_executable(tetris_ai
    src/main.cpp
    ${AI_SOURCES}
    ${AI_HEADERS}
)
target_include_directories(tetris_ai PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

message(STATUS "TetrisAI core configured")

# ============================================================================
# Vision モジュール (OpenCV 必要)
# ============================================================================
if(BUILD_VISION)
    find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs highgui)
    message(STATUS "OpenCV version: ${OpenCV_VERSION}")
    message(STATUS "OpenCV libs: ${OpenCV_LIBS}")

    set(VISION_SOURCES
        vision/ScreenConfig.cpp
        vision/ScreenCapturer.cpp
        vision/BoardAnalyzer.cpp
        vision/DebugVisualizer.cpp
        vision/DXGICapturer.cpp
        vision/ICapturer.cpp
    )
    set(VISION_HEADERS
        vision/ScreenConfig.h
        vision/ScreenCapturer.h
        vision/BoardAnalyzer.h
        vision/DebugVisualizer.h
        vision/ICapturer.h
        vision/DXGICapturer.h
    )

    # -- Vision 静的ライブラリ --
    add_library(tetris_vision_lib STATIC
        ${VISION_SOURCES}
        ${VISION_HEADERS}
    )
    target_include_directories(tetris_vision_lib PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/vision
        ${OpenCV_INCLUDE_DIRS}
    )
    target_link_libraries(tetris_vision_lib PUBLIC ${OpenCV_LIBS})
    if(WIN32)
        target_link_libraries(tetris_vision_lib PUBLIC gdi32 user32 dwmapi d3d11 dxgi)
    endif()

    # -- Vision 単体テスト --
    add_executable(tetris_vision
        vision/vision_main.cpp
        ${VISION_SOURCES}
        ${VISION_HEADERS}
    )
    target_include_directories(tetris_vision PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/vision
        ${OpenCV_INCLUDE_DIRS}
    )
    target_link_libraries(tetris_vision PRIVATE ${OpenCV_LIBS})
    if(WIN32)
        target_link_libraries(tetris_vision PRIVATE gdi32 user32 dwmapi d3d11 dxgi)
    endif()

    # -- キャリブレーションツール --
    add_executable(calibration_tool
        vision/calibration_tool.cpp
        vision/ScreenConfig.cpp
        vision/ScreenConfig.h
    )
    target_include_directories(calibration_tool PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/vision
        ${OpenCV_INCLUDE_DIRS}
    )
    target_link_libraries(calibration_tool PRIVATE ${OpenCV_LIBS})
    if(WIN32)
        target_link_libraries(calibration_tool PRIVATE gdi32 user32)
    endif()

    # テンプレート画像コピー
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vision/templates")
        add_custom_command(TARGET tetris_vision POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/vision/templates"
                "$<TARGET_FILE_DIR:tetris_vision>/templates"
            COMMENT "Copying template images..."
        )
    endif()

    message(STATUS "TetrisVision configured")

    # ================================================================
    # 統合ビルド (Vision + AI + Bridge)
    # ================================================================
    if(BUILD_INTEGRATED)
        set(BRIDGE_SOURCES
            bridge/VisionBridge.cpp
            bridge/InputWorker.cpp
        )
        set(BRIDGE_HEADERS
            bridge/VisionBridge.h
            bridge/InputWorker.h
        )

        add_executable(tetris_integrated
            bridge/integrated_main.cpp
            ${BRIDGE_SOURCES}
            ${BRIDGE_HEADERS}
            ${AI_SOURCES}
            ${AI_HEADERS}
            ${VISION_SOURCES}
            ${VISION_HEADERS}
        )

        target_include_directories(tetris_integrated PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src
            ${CMAKE_CURRENT_SOURCE_DIR}/vision
            ${CMAKE_CURRENT_SOURCE_DIR}/bridge
            ${OpenCV_INCLUDE_DIRS}
        )
        target_link_libraries(tetris_integrated PRIVATE ${OpenCV_LIBS})
        if(WIN32)
            target_link_libraries(tetris_integrated PRIVATE gdi32 user32 dwmapi d3d11 dxgi)
        endif()

        # テンプレート画像コピー
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vision/templates")
            add_custom_command(TARGET tetris_integrated POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                    "${CMAKE_CURRENT_SOURCE_DIR}/vision/templates"
                    "$<TARGET_FILE_DIR:tetris_integrated>/templates"
                COMMENT "Copying template images for integrated build..."
            )
        endif()

        message(STATUS "TetrisIntegrated configured")
    endif()
else()
    message(STATUS "Vision module disabled (BUILD_VISION=OFF)")
endif()

message(STATUS "Project configured successfully")
