# DockPerf 0.5.0 修改計劃

最低需求：kaiHEN 1.0.0（放棄 94ad64a5 以前的版本）。分支：`game-modules`。

## 目標

1. 不再覆蓋 kaiHEN 的 `bin/attach/subsdk`，改由後端用 `henAddGameModules` 掛載遊戲內模組。
2. 模組只留 DockPerf 自己的工作，拿掉為舊版 Status Monitor 保留的核心取樣與 FPS。
3. 刪除開發期的測試開關與 `sb-clockdiag` 遷移。

4. 用 `exceptions.txt` 決定哪些遊戲不載入模組，不再需要 `kaihen.ini` 白名單（見「追加」）。

不在這一版：CPU 負載記錄、當機報告頁、UltraHand 前端。

## 新架構

```
遊戲啟動
 ├─ sdmc:/kaihen/bin/attach/subsdk              kaiHEN 原廠模組，DockPerf 不再碰它
 └─ sdmc:/kaihen/plugins/dockperf/core.nso      DockPerf 模組，後端執行中才會載入
```

- 後端開 HEN session 並登記資料夾 `/kaihen/plugins/dockperf`。session 開著，登記就有效；外掛結束，
  kaiHEN 就取消登記。
- kaiHEN 只替「會載入 attach 的遊戲」加外掛模組，所以舊的 `kaihen.ini` 白名單仍然有效。
- 每個遊戲多用一個 `subsdk` 空位（共 10 個）。《劍星》自帶 3 個，加上這兩個是 5 個。

## 修改項目

### A. 協定升到版本 2（`common/dockperf/protocol.h`）

| 項目 | 改動 |
|---|---|
| `DOCKPERF_PROTOCOL_VERSION` | 1 → 2 |
| `DockPerfStatus` | 新增 `modules_rc`：登記模組資料夾的結果，0 為成功 |
| `DockPerfGlobal` | 刪 `diag` |
| `DockPerfModuleReply` | 刪 `flags`、`hook_method`；`mode = system` 就是不裝 hook |
| `DockPerfModuleReport` | 刪 `kind` |
| 指令 34 `ModulePoll`、`DockPerfModuleFlag_*`、`DockPerfHookMethod`、`DockPerfReport_*` | 刪除 |

**升版是必要的安全措施。** 忘了還原 `subsdk` 時，0.4.0 的舊模組會和 `core.nso` 一起載入並互相 hook，
可能讓遊戲在拔電後仍以為是底座模式。後端拒絕協定 1 的註冊，舊模組就只做 attach、不裝 hook。

### B. 後端

- `Services` 新增 HEN session：`ldr:ro` → `kaihenAttachProcess` → `kaihenOpenHomebrewSession` →
  `henAddGameModules`。在發出 ready 之後、取樣迴圈裡做，失敗就每次取樣重試，結果改變時才寫 log。
  剛重啟時舊登記可能還在（`AlreadyInitialized`），重試即可；`UNKNOWN_COMMAND`（kaiHEN 太舊）不重試。
- 登記失敗不影響時脈控制。
- 啟動時在 log 記錄 `core.nso` 是否存在。
- 刪除 `[test]`、`diag`、`sb-clockdiag` 的遷移與警告；保留「沒有設定檔就建立預設值」。
- 舊 `dockperf.ini` 裡的 `[test]` 與 `diag` 會被忽略，不影響其他設定，下次存檔時消失。

### C. 遊戲內模組

- 輸出改名 `core.nso`；刪 `sampler.c/.h`、`fps.c/.h` 與 `hook.ld` 的 `.data.kaihen_cpu`。
- 刪除輪詢與各旗標判斷，hook 只讀信箱。
- 保留自己的 `ldr:ro` session：取得 HEN session 和 `kaihenWriteCode` 都需要它。
- 寫入 slot 固定用原本的 `auto`：頁面可寫就直接寫，否則走 `kaihenWriteCode`。

### D. 前端

- 刪 Install，不再內嵌模組（`module_blob.s`）。
- Module 頁顯示：`core.nso` 是否存在、後端登記結果、`bin/attach/subsdk` 是誰的。
- 保留 Restore，用來清掉 0.4.0 以前留下的模組；偵測到時，主選單也會提醒。
- 刪除 94ad64a5 的 `subsdk_fps` 備援。
- 白名單與 `[modules] attach`：見「追加」。

### E. 打包與文件

- `core.nso` 放進 zip 的 `sd/kaihen/plugins/dockperf/`，刪 `module/`。
- README（含從 0.4.0 升級）、DESIGN（中英）、TESTING、release notes、版本號 0.5.0。

## 追加：改用 `exceptions.txt`

主機測試確認：`attach` 用預設值、`exceptions.txt` 排除《文明帝國 VII》時，冷開機啟動 kaiHEN 正常。因此：

- 後端登記資料夾前，先確認 `exceptions.txt` 有 `X0100C3601518C000`，沒有就補上；補不上就不登記。
- Module 頁列出遊戲與載入狀態，切換時改寫 `exceptions.txt`，下次開遊戲生效；《文明帝國 VII》不能切換。
- `kaihen.ini` 的全域與各遊戲 `attach` 只顯示、不修改；被它關閉的遊戲會標明原因。
- 遊戲頁的 Module 改為只顯示狀態。

## Commit 順序

1. 本計劃
2. 刪除測試開關與 `sb-clockdiag` 遷移（協定 2）
3. 模組拿掉取樣與 FPS
4. 改用 `henAddGameModules`（後端、模組改名、前端、打包）
5. 文件與版本號
6. 改用 `exceptions.txt`（後端、前端、文件）

每個 commit 都要能編譯並通過 `tests/run.sh`。

## 主機測試

| # | 步驟 | 預期 |
|---|---|---|
| 1 | 還原 `subsdk` 後開機，啟動 kaiHEN | 文明帝國正常，`plugin-status.txt` 有 dockperf |
| 2 | 《劍星》手持插電 → 拔電 → 插回 | 底座畫質 → 手持 → 底座 |
| 3 | FFR 同上 | 同上，且 aoc 修正仍有效 |
| 4 | Plugins 頁停止 dockperf，開遊戲 | 遊戲正常，沒有 DockPerf 模組 |
| 5 | 重新啟動 dockperf，開遊戲 | 模組再次註冊 |
| 6 | 重載 HEN，開遊戲 | 模組仍會註冊 |
| 7 | 故意留著 0.4.0 的 `subsdk` | 只有 `core.nso` 註冊，拔電會切回手持 |
| 8 | 刪掉 `exceptions.txt`，重啟 dockperf | 檔案自動重建，內含文明帝國那一行 |
| 9 | 在 Module 頁排除《劍星》，開遊戲；再改回來 | 排除時沒有模組註冊，改回後恢復 |

## 退回 0.4.0

**要先把 `kaihen.ini` 白名單放回去**（`[modules] attach = 0`），否則 0.4.0 的模組會進入文明帝國。

放回 0.4.0 的 `plugins/dockperf/` 與 `dockperf-ui.nro`，重啟外掛，再用 0.4.0 前端 Install。
留下的 `core.nso` 沒有後端登記就不會載入。`dockperf.ini` 兩版通用。
