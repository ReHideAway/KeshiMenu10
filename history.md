# 更新履歴

## 1.1.0 (2026-12-18)

- `explorer.exe` のスレッドへのフック管理で、TID に加えて所有者 PID とスレッド作成時刻（`GetThreadTimes`）も照合するように変更し、TID 再利用時に古いフックが残る不具合を修正。
- トレイメニューの `Reload` 実行時に既存フックをすべて解除してから張り直すように変更。

## 1.0.0 (2026-12-18)

- タスクトレイ右クリックメニューの 2 番目に `Open Config Folder` を追加。
- メニュー項目の確認ツールとして、GUI 版 `KeshiMenu10InspectorGUI.exe`を追加。

## 0.1.0 (2026-12-11)

- 初期バージョン。
- Windows 64bit（x64）専用の常駐ツールとして、`KeshiMenu10.exe` とフック DLL（`KeshiMenu10Hook.dll`）を用いた `SetWindowsHookExW`（`WH_CALLWNDPROC`）による `WM_INITMENUPOPUP` 同期介入方式を実装。
- `SetWinEventHook`（`WINEVENT_OUTOFCONTEXT`）により新規エクスプローラウィンドウを検知してフックを再適用する処理、およびタスクトレイメニュー（`Reload` / `Exit`）を実装。
- alphaで実装した修飾キーによるメニュー切替はキーロガー誤判定を避けるためサブメニュー移動型に変更。
- `blocklist.json` の読み込み（`yyjson`、非再帰 `*` ワイルドカード、`"menu"` による削除およびサブメニュー移動、`"menus"` によるサブメニュー位置指定、更新日時による動的リロード）を実装。
- `KeshiMenu10.exe` のマニフェストに DPI Awareness（`PerMonitorV2`）を追加。
- メニュー文字列確認ツール `KeshiMenu10Inspector.exe` を実装。
- `blocklist.json` のテンプレートを追加し、GitHub Actions（MSVC x64）でビルドおよびタグ作成時の Release ZIP 自動公開を設定。
