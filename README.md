# tetrioAI-sample

TETR.IO (デスクトップ版) 向けの自作テトリス AI です。
**画面キャプチャ → 盤面認識 → AI 思考 → 自動入力** までを C++17 でフル実装しています。

```
画面キャプチャ → 盤面認識 → AI思考 → キー列生成 → 自動入力
(GDI/DXGI)     (OpenCV)   (Beam Search)  (BFS)     (SendInput)
```

- **AI コア**: ビームサーチ + 反復深化 + 並列展開 + Transposition Table
- **Vision**: OpenCV による TETR.IO 画面のリアルタイム解析 (盤面・NEXT・HOLD)
- **入力**: Windows `SendInput` による非同期キー送信
- **実行環境**: Windows 10 / 11

> 本体のソース・詳細ドキュメントは [`Tetrio-AI-sample/`](./Tetrio-AI-sample/) 以下にあります。
> 各モジュールの仕様・全コマンドライン引数・トラブルシューティングは
> [`Tetrio-AI-sample/README.md`](./Tetrio-AI-sample/README.md) を参照してください。

---

## ビルド方法 (Windows)

すべて Windows 上でビルドします。全機能を使うなら **方法 1**、AI の思考だけ試すなら **方法 2** が手軽です。

### 事前準備

| 必要なもの | 入手方法 |
|---|---|
| Visual Studio 2019 以降 | [visualstudio.microsoft.com](https://visualstudio.microsoft.com/) から「C++ によるデスクトップ開発」をインストール |
| CMake 3.16+ | Visual Studio に同梱 (個別コンポーネント「C++ CMake ツール」)、または [cmake.org](https://cmake.org/download/) |
| OpenCV 4.x | [opencv.org](https://opencv.org/releases/) のプリビルド、または vcpkg |

> 方法 2 (AI 単体) だけなら OpenCV は不要です。

### 方法 1: CMake 統合ビルド (推奨 / 全機能)

OpenCV + Vision + AI + 自動入力をすべてビルドします。
**Developer Command Prompt for VS (x64)** を開いて以下を実行します。

```cmd
:: リポジトリ直下に移動
cd Tetrio-AI-sample

:: ビルドディレクトリを作成して構成 (OpenCV パスは環境に合わせて変更)
mkdir build && cd build
cmake .. -G "Visual Studio 17 2022" -A x64 -DOpenCV_DIR="C:\opencv\build"

:: Release ビルド
cmake --build . --config Release --parallel
```

実行ファイルは `Tetrio-AI-sample\build\Release\` に生成されます
(`tetris_integrated.exe` / `tetris_vision.exe` / `tetris_ai.exe` / `calibration_tool.exe`)。

**vcpkg で OpenCV を導入する場合**:
```cmd
vcpkg install opencv4:x64-windows
cd Tetrio-AI-sample
mkdir build && cd build
cmake .. -G "Visual Studio 17 2022" -A x64 ^
  -DCMAKE_TOOLCHAIN_FILE="C:\vcpkg\scripts\buildsystems\vcpkg.cmake"
cmake --build . --config Release --parallel
```

> Visual Studio 2019 の場合は `-G "Visual Studio 16 2019"` を指定してください。

### 方法 2: AI 単体ビルド (OpenCV 不要)

AI 思考ルーチンだけをビルドします。**Developer Command Prompt for VS** で:

```cmd
cd Tetrio-AI-sample
build.bat
```

MinGW (g++) を使う場合:
```cmd
cd Tetrio-AI-sample
build.bat mingw
```

ビルド後、`Tetrio-AI-sample\tetris_ai.exe` が生成されます。

```cmd
:: 自己対戦デモ
tetris_ai.exe

:: セルフテスト
tetris_ai.exe --self-test
```

---

## 動作方法 (概要)

TETR.IO デスクトップ版を起動した状態で統合実行ファイルを起動します。

```cmd
:: 初回はキャリブレーションで盤面位置を設定
tetris_integrated.exe --calibrate

:: キー送信せずログだけ確認 (安全に動作チェック)
tetris_integrated.exe --dry-input

:: 通常起動
tetris_integrated.exe
```

全コマンドライン引数・ホットキー・キャリブレーション手順・AI 仕様の詳細は
[`Tetrio-AI-sample/README.md`](./Tetrio-AI-sample/README.md) を参照してください。

---

## トラブルシューティング (よくある点)

- **MSVC で日本語コメント起因のエラー (C2059 等)**: ソースは UTF-8。`/utf-8` フラグが必要です (CMakeLists.txt に設定済み)。
- **OpenCV が見つからない**: `cmake .. -DOpenCV_DIR="C:\opencv\build"` でパスを明示してください。
- **盤面認識がずれる**: 実行中に `c` キー、または `--calibrate` で再キャリブレーション。
- **キー入力が届かない**: 管理者権限で実行し、TETR.IO をフォアグラウンドにしてください。

詳細は [`Tetrio-AI-sample/README.md`](./Tetrio-AI-sample/README.md) のトラブルシューティングを参照してください。
