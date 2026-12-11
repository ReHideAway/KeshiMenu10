# 更新履歴

## 0.1.0 (2026-12-11)

- 初期バージョン。
- Windows 64bit（x64）専用の常駐ツールとして、`KeshiMenu10.exe` とフック DLL（`KeshiMenu10Hook.dll`）を用いた `SetWindowsHookExW`（`WH_CALLWNDPROC`）による `WM_INITMENUPOPUP` 同期介入方式を実装。
- `SetWinEventHook`（`WINEVENT_OUTOFCONTEXT`）により新規エクスプローラウィンドウを検知してフックを再適用する処理、およびタスクトレイメニュー（`Reload` / `Exit`）を実装。
- キーロガー誤判定を避けるため、Alt / Ctrl / Shift 等の修飾キー監視は行わずサブメニュー移動型を採用。
- `blocklist.json` の読み込み（`yyjson`、非再帰 `*` ワイルドカード、`"menu"` による削除およびサブメニュー移動、`"menus"` によるサブメニュー位置指定、更新日時による動的リロード）を実装。
- `KeshiMenu10.exe` のマニフェストに DPI Awareness（`PerMonitorV2`）を追加。
- メニュー文字列確認ツール `KeshiMenu10Inspector.exe` を実装。
- `blocklist.json` のテンプレートを追加し、GitHub Actions（MSVC x64）でビルドおよびタグ作成時の Release ZIP 自動公開を設定。
