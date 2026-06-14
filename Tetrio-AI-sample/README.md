# Tetris AI for TETR.IO

TETR.IO デスクトップ版向けのテトリス AI。画面キャプチャ、盤面認識、ビームサーチ AI 思考、自動入力までのフルパイプラインを C++17 で実装しています。

## 目次

- [概要](#概要)
- [ファイル構成](#ファイル構成)
- [必要環境](#必要環境)
- [ビルド方法 (Windows)](#ビルド方法-windows)
- [動作方法](#動作方法)
- [トラブルシューティング](#トラブルシューティング)
- [アーキテクチャ](#アーキテクチャ)
- [AI 仕様](#ai-仕様)
- [開発状況](#開発状況)

---

## 概要

```
画面キャプチャ → 盤面認識 → AI思考 → キー列生成 → 自動入力
(GDI/DXGI)     (OpenCV)   (Beam Search)  (BFS)     (SendInput)
```

- **AI コア**: ビームサーチ + 反復深化 + 並列展開 + Transposition Table
- **Vision**: OpenCV による TETR.IO 画面のリアルタイム解析 (盤面・NEXT・HOLD)
- **入力**: Windows `SendInput` による非同期キー送信 (SPSC キュー)
- **対象ゲーム**: TETR.IO (デスクトップ版)
- **実行環境**: Windows 10 / 11

---

## ファイル構成

```
.
├── CMakeLists.txt              # 統合ビルドシステム
├── build.sh                    # Linux AI 単体ビルド (GCC)
├── build.bat                   # Windows AI 単体ビルド (MSVC/MinGW)
├── build_integrated.bat        # Windows 統合ビルド (CMake)
├── README.md
│
├── src/                        # AI 思考ルーチン (OpenCV 不要)
│   ├── TetrisAI.h              # 全クラス・構造体・定数定義
│   ├── TetrisAI.cpp            # 盤面・SRS・評価・展開・探索の実装
│   └── main.cpp                # AI 単体デモ (自己対戦 + セルフテスト)
│
├── vision/                     # OpenCV 画面認識モジュール (Windows 専用)
│   ├── CMakeLists.txt          # Vision 単体ビルド用
│   ├── ScreenConfig.h/.cpp     # ROI 座標・閾値パラメータ管理
│   ├── ScreenCapturer.h/.cpp   # GDI BitBlt/PrintWindow キャプチャ
│   ├── DXGICapturer.h/.cpp     # DXGI Desktop Duplication キャプチャ
│   ├── ICapturer.h/.cpp        # キャプチャ抽象インターフェース + ファクトリ
│   ├── BoardAnalyzer.h/.cpp    # 画像 → 10x20 グリッド + NEXT/HOLD 識別
│   ├── DebugVisualizer.h/.cpp  # デバッグ用オーバーレイ描画
│   ├── vision_main.cpp         # Vision 単体テスト
│   └── calibration_tool.cpp    # ROI キャリブレーションツール
│
├── bridge/                     # Vision ↔ AI 統合レイヤー
│   ├── VisionBridge.h/.cpp     # BoardState → GameState 変換・差分追跡
│   ├── InputWorker.h/.cpp      # 非同期入力ワーカー (SendInput SPSC キュー)
│   └── integrated_main.cpp     # 統合メインループ
│
└── ref/                        # 参考ソースコード (解析用)
```

---

## 必要環境

### 統合ビルド (Windows — 全機能)

| 項目 | 要件 |
|---|---|
| OS | Windows 10/11 |
| コンパイラ | Visual Studio 2019+ (MSVC v142 以降) |
| C++ 標準 | C++17 |
| OpenCV | 4.x |
| CPU | 4 コア以上推奨 (並列ビームサーチ) |

### AI 単体ビルド (クロスプラットフォーム — OpenCV 不要)

| 項目 | 要件 |
|---|---|
| コンパイラ | GCC 8+ / Clang 7+ / MSVC 2019+ (C++17) |
| 依存 | 標準ライブラリのみ |

---

## ビルド方法 (Windows)

本プロジェクトは **Windows 上でのビルド** を前提としています。
全機能 (画面キャプチャ + 認識 + AI + 自動入力) を使う場合は **方法 1 (CMake 統合ビルド)**、
AI 思考ルーチンだけを試したい場合は **方法 2 (AI 単体ビルド)** を使ってください。

### 事前準備

| 必要なもの | 入手方法 |
|---|---|
| Visual Studio 2019 以降 | [visualstudio.microsoft.com](https://visualstudio.microsoft.com/) から「C++ によるデスクトップ開発」ワークロードを選択してインストール |
| CMake 3.16+ | Visual Studio インストーラに同梱 (個別コンポーネント「C++ CMake ツール」)、または [cmake.org](https://cmake.org/download/) |
| OpenCV 4.x | [opencv.org](https://opencv.org/releases/) のプリビルド、または後述の vcpkg |

> 方法 2 (AI 単体) だけなら OpenCV は不要です。

---

### 方法 1: CMake 統合ビルド (推奨 / 全機能)

OpenCV + Vision + AI + 自動入力をすべてビルドします。

**手順 (Developer Command Prompt for VS / x64 Native Tools Command Prompt を開く)**:

```cmd
:: 1. リポジトリ直下に移動
cd Tetrio-AI-sample

:: 2. ビルドディレクトリを作成
mkdir build
cd build

:: 3. OpenCV のパスを指定して CMake を構成
::    (C:\opencv\build は OpenCV を展開したパスに合わせて変更)
cmake .. -G "Visual Studio 17 2022" -A x64 -DOpenCV_DIR="C:\opencv\build"

:: 4. Release ビルド
cmake --build . --config Release --parallel
```

ビルド成功後、実行ファイルは `build\Release\` に生成されます
(`tetris_integrated.exe` / `tetris_vision.exe` / `tetris_ai.exe` / `calibration_tool.exe`)。

> Visual Studio 2019 を使う場合は `-G "Visual Studio 16 2019"` を指定してください。

#### バッチファイルを使う場合

```cmd
:: build_integrated.bat 内の OPENCV_DIR を環境に合わせて編集してから実行
build_integrated.bat
```

#### vcpkg で OpenCV を導入する場合

OpenCV を手動で用意せず、vcpkg に任せる方法です。

```cmd
:: vcpkg で OpenCV をインストール
vcpkg install opencv4:x64-windows

:: ツールチェインファイルを指定して構成
cd Tetrio-AI-sample
mkdir build && cd build
cmake .. -G "Visual Studio 17 2022" -A x64 ^
  -DCMAKE_TOOLCHAIN_FILE="C:\vcpkg\scripts\buildsystems\vcpkg.cmake"
cmake --build . --config Release --parallel
```

#### CMake オプション

| オプション | デフォルト | 説明 |
|---|---|---|
| `BUILD_VISION` | ON | OpenCV Vision モジュールをビルド |
| `BUILD_INTEGRATED` | ON | 統合実行ファイルをビルド (BUILD_VISION=ON 時のみ) |

AI 単体だけを CMake でビルドしたい場合:
```cmd
cmake .. -G "Visual Studio 17 2022" -A x64 -DBUILD_VISION=OFF
cmake --build . --config Release --parallel
```

---

### 方法 2: AI 単体ビルド (OpenCV 不要)

AI 思考ルーチンのみをビルドします。OpenCV / Windows API に依存しないため最も手軽です。

**MSVC (Developer Command Prompt for VS で実行)**:
```cmd
cd Tetrio-AI-sample
build.bat
```

**MinGW (g++ が PATH にある状態)**:
```cmd
cd Tetrio-AI-sample
build.bat mingw
```

`build.bat` が無い環境や手動でコンパイルする場合は、`src` フォルダで直接:
```cmd
cd Tetrio-AI-sample\src
cl /EHsc /O2 /std:c++17 /utf-8 main.cpp TetrisAI.cpp /Fe:..\tetris_ai.exe
```

> 日本語 Windows の MSVC では `/utf-8` フラグが必須です (詳細はトラブルシューティング参照)。

ビルド後、`tetris_ai.exe` が生成されます。

---

### (参考) Linux / macOS での AI 単体ビルド

AI コアはクロスプラットフォームなので、Linux / macOS でも GCC / Clang でビルドできます
(Vision / 自動入力は Windows 専用)。

```bash
cd Tetrio-AI-sample
./build.sh
```

---

### ビルドターゲット一覧

| ターゲット | 説明 | OpenCV | Windows |
|---|---|---|---|
| `tetris_ai` | AI 単体デモ (自己対戦 + セルフテスト) | 不要 | 不要 |
| `tetris_vision` | Vision 単体テスト (キャプチャ+解析+表示) | 必要 | 必要 |
| `tetris_integrated` | 統合パイプライン (全機能) | 必要 | 必要 |
| `calibration_tool` | ROI キャリブレーションツール | 必要 | 必要 |

---

## 動作方法

### 1. AI 単体デモ

OpenCV・Windows 不要。AI の思考性能を確認できます。

```bash
# 自己対戦デモ (100 手)
./tetris_ai

# セルフテスト (回帰テスト)
./tetris_ai --self-test
```

自己対戦では以下を表示:
- 各手の配置・スコア・探索深さ・ノード数・思考時間
- テトリス / T-Spin / Perfect Clear の発生
- 20 手ごとの盤面スナップショット

### 2. 統合パイプライン (TETR.IO 自動操作)

TETR.IO を起動した状態で実行します。

```cmd
:: 基本起動 (デフォルト設定)
tetris_integrated.exe

:: パラメータ指定
tetris_integrated.exe --beam 300 --depth 16 --time 800

:: AI 無効 (Vision のみテスト)
tetris_integrated.exe --no-ai

:: 入力を送信せずログだけ確認 (安全)
tetris_integrated.exe --dry-input

:: 入力送信を無効化
tetris_integrated.exe --no-input
```

#### コマンドライン引数

| 引数 | デフォルト | 説明 |
|---|---|---|
| `--title <name>` | `"TETR.IO"` | キャプチャ対象のウィンドウタイトル |
| `--interval <ms>` | 33 | キャプチャ間隔 (ms) |
| `--beam <int>` | 200 | AI ビーム幅 |
| `--depth <int>` | 12 | AI 最大探索深さ |
| `--time <ms>` | 500 | AI 思考制限時間 (ms) |
| `--no-ai` | - | AI を無効化 (Vision のみ) |
| `--no-debug` | - | デバッグ描画を無効化 |
| `--no-input` | - | キー入力送信を無効化 |
| `--input` | - | キー入力送信を有効化 |
| `--dry-input` | - | ドライラン (キー送信せずログのみ) |
| `--input-tap <ms>` | 12 | 各キーの押下時間 (ms) |
| `--input-gap <ms>` | 10 | キー間のインターバル (ms) |
| `--fps <Hz>` | 60 | フレームレート (Handling 計算用) |
| `--dasf <frames>` | 7.7 | DAS (Delayed Auto Shift) フレーム数 |
| `--arrf <frames>` | 2.0 | ARR (Auto Repeat Rate) フレーム数 |
| `--dcdf <frames>` | 2.0 | DCD (DAS Cut Delay) フレーム数 |
| `--sdf <factor>` | 40.0 | SDF (Soft Drop Factor) 倍率 |
| `--config <file>` | `tetris_config.yaml` | ROI 設定ファイルのパス |
| `--calibrate` | - | 起動時にキャリブレーションモードに入る |

#### ランタイムホットキー

| キー | 機能 |
|---|---|
| `q` / `ESC` | 終了 |
| `a` | AI ON/OFF 切替 |
| `k` | 入力送信 ON/OFF 切替 |
| `m` | ドライラン/ライブ切替 |
| `g` | グリッド線表示切替 |
| `r` | ROI 枠表示切替 |
| `d` | デバッグ描画切替 |
| `p` | スクリーンショット保存 |
| `c` | ROI キャリブレーションモード |
| `Space` | 一時停止/再開 |

#### 初回セットアップ (ROI キャリブレーション)

初回起動時はコンフィグファイルが存在しないため、以下の順序で盤面位置を検出します:

1. **自動検出**: エッジ解析で盤面の枠を自動検出。成功すれば NEXT/HOLD も自動推定
2. **手動キャリブレーション**: 自動検出に失敗した場合、キャプチャ画像が表示される
   - 盤面の **左上** をクリック
   - 盤面の **右下** をクリック
   - NEXT/HOLD は盤面位置から自動推定
3. キャリブレーション結果は `tetris_config.yaml` に保存され、次回以降は自動読み込み

盤面認識がずれている場合は、実行中に `c` キーで再キャリブレーションできます。

```cmd
:: 強制的にキャリブレーションモードで起動
tetris_integrated.exe --calibrate

:: カスタムコンフィグファイルを使用
tetris_integrated.exe --config my_config.yaml
```

#### 推奨ワークフロー

1. 初回は `--calibrate` で起動し、盤面位置を正確に設定
2. `--dry-input` で起動し、AI の盤面認識とキー列生成が正しいか確認
3. 問題なければ `--dry-input` を外して実動作
4. 入力タイミングが合わない場合は `--input-tap` / `--input-gap` を調整

### 3. Vision 単体テスト

TETR.IO の画面認識だけを確認したい場合に使用します。

```cmd
:: TETR.IO を起動してから実行
tetris_vision.exe

:: 別のウィンドウを対象にする場合
tetris_vision.exe --title "Puyo Puyo Tetris"
```

### 4. ROI キャリブレーション

盤面領域の座標ズレを修正する場合に使用します。

```cmd
:: スクリーンショットを撮影
tetris_vision.exe --screenshot capture.png

:: キャリブレーションツールで座標確認・調整
calibration_tool.exe capture.png
```

---

## トラブルシューティング

### MSVC で大量のコンパイルエラーが出る (C2059, C2447, C4819 等)

ソースファイルは UTF-8 (BOM なし) で保存されています。日本語 Windows の MSVC はデフォルトで Shift-JIS としてソースを読むため、日本語コメントが誤読されエラーが連鎖します。

**対処**: CMakeLists.txt に `/utf-8` と `/EHsc` フラグが設定されていることを確認してください (既に設定済み):
```cmake
if(MSVC)
    add_compile_options(/utf-8 /EHsc)
endif()
```

手動で cl を呼ぶ場合は `/utf-8` `/EHsc` フラグを付けてください:
```cmd
cl /EHsc /O2 /std:c++17 /utf-8 main.cpp TetrisAI.cpp
```

### C4819 警告が消えない / CMake 変更が反映されない

CMake キャッシュが古い設定を保持していると、`CMakeLists.txt` を変更してもフラグが反映されないことがあります。

**対処**: `build/` ディレクトリを完全削除してクリーンリビルドしてください:
```cmd
rmdir /s /q build
mkdir build && cd build
cmake .. -G "Visual Studio 17 2022" -DOpenCV_DIR="C:\opencv\build"
cmake --build . --config Release --parallel
```

### 盤面・NEXT・HOLD の認識がずれている

ROI (Region of Interest) の座標がゲーム画面と一致していない可能性があります。

**対処**:
1. `c` キーを押して再キャリブレーション
2. または `--calibrate` フラグ付きで再起動
3. キャリブレーション画面で盤面の左上→右下をクリック
4. 結果は `tetris_config.yaml` に自動保存

```cmd
:: 強制キャリブレーション
tetris_integrated.exe --calibrate
```

TETR.IO の設定変更（ウィンドウサイズ・フルスクリーン切替・UI スケール等）を行った場合は再キャリブレーションが必要です。

### OpenCV が見つからない

```cmd
:: OpenCV のビルドディレクトリを明示的に指定
cmake .. -DOpenCV_DIR="C:\opencv\build"

:: vcpkg を使っている場合
cmake .. -DCMAKE_TOOLCHAIN_FILE="C:\vcpkg\scripts\buildsystems\vcpkg.cmake"
```

### TETR.IO のウィンドウが検出されない

- TETR.IO デスクトップ版 (Electron アプリ) が起動していることを確認
- ブラウザ版は非対応 (ウィンドウキャプチャが正しく動作しない)
- ウィンドウタイトルが異なる場合は `--title` で指定:
  ```cmd
  tetris_integrated.exe --title "TETR.IO"
  ```

### キー入力が TETR.IO に届かない

- 管理者権限で実行してください (SendInput は権限昇格が必要な場合がある)
- TETR.IO がフォアグラウンドにあることを確認
- まず `--dry-input` でキー列が正しく生成されているか確認
- `--input-tap` / `--input-gap` の値を大きくしてみる (デフォルト: 12ms / 10ms)

### AI 単体ビルドのみ必要 (OpenCV 不要)

Vision / Windows API に依存しない AI コアだけをビルドできます:
```cmd
:: Windows
build.bat

:: Linux
./build.sh
```

---

## アーキテクチャ

### パイプライン全体像

```
ScreenCapturer ──→ BoardAnalyzer ──→ VisionBridge ──→ BeamSearchAI
(GDI/DXGI)         (OpenCV)          (変換+差分)       (並列ビームサーチ)
                                                           │
                                                           ▼
                                                     PlanKeySequence
                                                     (BFS 経路探索)
                                                           │
                                                           ▼
                                                      InputWorker ──→ TETR.IO
                                                    (SPSC Queue)     (SendInput)
```

### AI 探索 (BeamSearchAI)

- **ビームサーチ** + 反復深化 (iterative deepening)
- **並列展開**: depth 2 以降で `std::thread` によるマルチスレッド化。ビームをチャンクに分割し、各スレッドが独立に子ノードを生成。合流後に Transposition Table でフィルタ
- **BFS 配置展開**: SRS 壁蹴りを含む全到達可能位置の列挙。固定サイズリングバッファ + `thread_local` フラット配列によるゼロヒープアロケーション
- **評価関数**: 地形評価 (穴・凹凸・高さ) + 行動評価 (テトリス・T-Spin・PC・REN・BtB) + T-Slot 検出 + パリティ判定

### 入力パイプライン (InputWorker)

- **SPSC キュー**: `std::deque` + `std::mutex` + `std::condition_variable`
- **キー列生成**: BFS で現在のピース位置から目標配置への最短操作シーケンスを算出。BFS が失敗した場合はフォールバック (回転差分 + 横移動差分) を使用
- **非同期送信**: `Submit()` は即座に戻り、ワーカースレッドがバックグラウンドで送信
- **フォアグラウンド強制**: `AttachThreadInput` + ALT プレフィックスハックで `SetForegroundWindow` の制限を回避
- **Windows SendInput**: `KEYEVENTF_EXTENDEDKEY` を矢印キーに適用。TETR.IO のデフォルトキー配置に対応

### キャプチャバックエンド

| バックエンド | 方式 | 速度 | 互換性 |
|---|---|---|---|
| DXGI | Desktop Duplication (GPU 直接) | 1-3ms | Windows 8+ |
| GDI | PrintWindow / BitBlt | 8-12ms | 全 Windows |

`ScreenConfig.captureBackend` で選択可能 (`"auto"`, `"dxgi"`, `"gdi"`)。デフォルトは `"auto"` (DXGI を試行し、失敗時 GDI へフォールバック)。

### TETR.IO キーマッピング (デフォルト)

| 操作 | キー | VK コード |
|---|---|---|
| 左移動 | Left Arrow | `VK_LEFT` |
| 右移動 | Right Arrow | `VK_RIGHT` |
| ソフトドロップ | Down Arrow | `VK_DOWN` |
| ハードドロップ | Space | `VK_SPACE` |
| 右回転 (CW) | Up Arrow / X | `VK_UP` |
| 左回転 (CCW) | Z | `'Z'` |
| 180 度回転 | A | `'A'` |
| ホールド | C | `'C'` |

---
起動フロー

起動 → コンフィグ読み込み?
  ├─ 成功 → そのまま使用
  └─ 失敗 → 自動検出試行
       ├─ 成功 → 保存して使用
       └─ 失敗 → 手動キャリブレーション → 保存して使用
使い方: 初回は tetris_integrated.exe --calibrate で起動し、TETR.IO のゲーム画面でボードの角をクリックしてください。以降は自動で設定が読み込まれます。

## AI 仕様

### 探索パラメータ

| パラメータ | デフォルト | 説明 |
|---|---|---|
| beamWidth | 200-320 | ビーム幅 (大きいほど強いが遅い) |
| maxDepth | 12-16 | 最大探索深さ |
| timeLimitMs | 500-1800 | 思考制限時間 |
| minBeamWidth | 96 | ビーム幅の下限 (反復深化用) |
| beamDecayStartDepth | 9 | ビーム幅を減衰させ始める深さ |

### 評価関数 (主要パラメータ)

**地形評価**:

| 項目 | 概要 |
|---|---|
| maxHeight | 最大高さペナルティ |
| bumpiness | 凹凸 (高さ差の合計) ペナルティ |
| holePenalty | 穴の数ペナルティ |
| coverPenalty | 穴の上のブロック数ペナルティ |
| wellBonus | テトリス用井戸 (深い列) ボーナス |
| tSlotReadyBonus | T-Spin 可能地形ボーナス |

**行動評価**:

| アクション | スコア傾向 |
|---|---|
| Single | 微小ペナルティ |
| Double / Triple | 小〜中ボーナス |
| Quad (テトリス) | 大ボーナス |
| T-Spin Double/Triple | 最大ボーナス |
| Perfect Clear | 特大ボーナス |
| Back-to-Back | 追加ボーナス |
| REN (コンボ) | コンボ数に比例 |

### 性能目安 (参考値)

| 設定 | ノード数/手 | 探索深さ | 思考時間 |
|---|---|---|---|
| beam=200, depth=12 | ~190K | 12-13 | ~500ms |
| beam=320, depth=16 | 600K-1M+ | 14-16 | ~1800ms |

---

## 開発状況

| フェーズ | 状態 | 内容 |
|---|---|---|
| AI 思考ルーチン | 完了 | ビームサーチ + 評価関数 + SRS + T-Spin 判定 |
| Phase 1: Vision | 完了 | OpenCV 画面認識 (GDI/DXGI キャプチャ → 盤面解析) |
| Phase 2: Bridge | 完了 | BoardState → GameState 変換 + 差分追跡 |
| Phase 3: AI 強化 | 完了 | BFS 到達可能展開 + ゼロアロケーション BFS |
| Phase 4: 自動入力 | 完了 | InputWorker (非同期 SPSC) + BFS キー列生成 + SendInput |
| Phase 5: 並列化 | 完了 | マルチスレッドビーム展開 + Transposition Table |

### 今後の拡張候補

- 重み自動最適化 (自己対戦 / 強化学習)
- 開幕テンプレート (定石) 対応
- Perfect Clear 専用探索
- 4-wide combo 構築
- DT 砲地形認識
