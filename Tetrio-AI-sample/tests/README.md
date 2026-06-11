# tests/ — 検証用ハーネス

「AI が画面中央の狭い範囲にしか積めず穴だらけになる」不具合の原因切り分けと
修正検証のために作成した、OpenCV / Win32 非依存の単体テスト群です。

## ビルド & 実行

```bash
cd tests
./build_tests.sh
```

各テストは `src/TetrisAI.cpp` をリンクし、Vision / Bridge 側のロジック
（座標変換・Plan・落下ミノ分離・対称ミノ認識）を移植して再現しています。

## テスト一覧

| ファイル | 目的 |
|----------|------|
| `coord_test.cpp`      | Vision↔AI 座標のラウンドトリップ（盤面ビット & 現在ミノ） |
| `plan_test.cpp`       | AI の bestMove に対する `PlanKeySequence` の到達性 |
| `e2e_test.cpp`        | 「現在ミノ認識 → Plan 起点」擬似エンドツーエンド。`-DUSE_BUGGY` で修正前後を比較 |
| `ghost_plan_test.cpp` | ゴースト/ハードドロップ着地位置の整合性 |
| `pipeline_test.cpp`   | 認識→変換→Plan の通し確認 |
| `vision_sep_test.cpp` | 落下中ピース分離（`SeparateFallingPiece` 相当）の挙動 |

## 調査結論（要約）

- **思考ルーチンは健全**（`./tetris_ai` 自己対戦・`--self-test` ともに良好）。
  → 「AI が弱い」説は否定。
- 不具合の本質は **思考結果が正しく操作へ反映されていない**こと（Theory 1）。
  - `bridge/integrated_main.cpp`: `PlanKeySequence` のマッチ条件から
    経路依存の `lastKick` 厳密一致を外し、回転キック着手への経路探索が
    失敗してハードドロップで中央に落ちる現象を解消。
  - `vision/BoardAnalyzer.cpp`: `MatchPieceShape` を対称ミノ
    （I/O/S/Z）対応に修正し、複数回転が同一セル集合になるケースで
    スポーン状態（rot=0・最上段）に最も近い候補を選ぶようにした。
