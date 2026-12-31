# DockPerf 0.6.0 開發計劃

最低需求：kaiHEN 1.0.0。Overlay 另需 Ultrahand 2.7.1（nx-ovlloader 2.1.0）。只支援 Switch 2。

## 目標

1. 新增 Ultrahand overlay（`/switch/.overlays/dockperf.ovl`），在遊戲中查看 DockPerf 的狀態。最重要的是**遊戲
   目前收到的模式**：docked 或 handheld。
2. 在 overlay 裡切換目前遊戲的模式，以及 DockPerf 總開關。
3. 併入尚未發布的 0.5.1 修正：後端不再佔用 `pm:dmnt`，Ultrahand 的選單後方不再全黑（見 DESIGN「識別遊戲」）。

不在這一版：時脈調整（留在 `dockperf-ui.nro`）、常駐小視窗（同時只能開一個 overlay，會占住 Ultrahand）、
模式變更通知。

## 畫面

```
DockPerf                       0.6.0
┌──────────────────────────────────┐
│ DOCKED                           │  遊戲目前收到的模式
│ 由 DockPerf 指定                  │  來源，或沒有生效的原因
│ 主機：手持・充電中                 │
└──────────────────────────────────┘
 設定
 此遊戲的模式                 Docked   A：系統 → Docked → Handheld
 DockPerf                       開啟   A：開／關
 狀態
 效能提升                     作用中
 CPU / GPU       1100 / 1007 MHz
 記憶體                   3200 MHz
 SoC 溫度                   45.0°C
 遊戲模組                     已載入
```

- 介面有繁體中文和英文，依 Ultrahand 的 `default_lang` 選擇；`zh-tw` 以外都用英文。
- 沒有遊戲時，大字顯示主機的模式，不提供切換模式。
- 後端沒有執行時顯示原因，並提供「啟動 DockPerf」。

## 「目前模式」的定義

後端的 `report_op` 是它**要**模組回報的值，不等於遊戲收到的值：模組沒載入時照樣有值，啟動時是 `system` 的遊戲
則完全沒有安裝 hook。所以只有下列條件都成立時，遊戲收到的才是 DockPerf 指定的值，否則是主機的實際模式：

1. 模組已登記，而且至少裝好一個查詢模式的 hook。
2. 模組手上的命令（登記時的回覆，或最後一次成功寫進信箱的）不是 `PASSTHROUGH`。

設定的模式與遊戲收到的不同時，依序顯示第一個符合的原因：

| 原因 | 條件 |
|---|---|
| DockPerf 已關閉 | `[global] enabled = 0` |
| 模組未載入 | 模組沒有登記 |
| 需重開遊戲 | 模組登記了但沒有嘗試安裝 hook：啟動時的設定是 `system` |
| 此遊戲不支援 | 嘗試過，但沒有任何查詢模式的 hook |
| 溫度過高、提升失敗、未接電源 | 只有 `docked`，依此順序 |
| 套用中 | 其他情況 |

這是遊戲查詢時得到的值。遊戲有沒有因此切換畫質，要看遊戲：有些只在啟動時讀一次。

## 修改項目

### A. 協定（`common/dockperf/`）

`DockPerfStatus.flags` 新增位元，結構大小與 `DOCKPERF_PROTOCOL_VERSION` 都不變，**0.5.0 的 `core.nso` 仍可使用**：

| 位元 | 意義 |
|---|---|
| `RealKnown` | APM 有回答，`RealDocked` 才可信 |
| `Enabled` | `[global] enabled` |
| `HooksTried` | 模組嘗試過安裝 hook |
| `Hooked` | 至少裝好一個查詢模式的 hook |

原本的 `reserved` 改放 `game_op`、`game_perf`：模組手上實際的命令。寫入信箱失敗時，它會停在上一個值。

舊後端沒有這些資料，所以後端版本升到 4（0.5.1-test1 是 3），overlay 遇到較舊的後端就請使用者更新。

`mode.h`：把狀態換算成「目前模式、來源、原因」的純函式，後端不使用，overlay 與測試共用。

### B. 後端

- 設定上述位元。`game_op`、`game_perf` 在寫入信箱成功之後才更新。
- 0.5.1 的 `app.c`：從 HEN 取得執行中的程式。

### C. Overlay（`overlay/`）

- 用 libultrahand（submodule `third_party/libultrahand`，固定 commit），只提供 Switch 2 的建置。
- 經 `ldr:ro` → HEN → `henOpenPlugin("dockperf")` 連到後端，每 0.5 秒讀一次狀態。HEN session 用完就關。
- 切換模式：先讀出這個 build ID 的例外，只改 `mode`，其他欄位保留，再用 `SetProfile` 寫回。
- 總開關：先 `GetGlobal`，只改 `enabled`，再 `SetGlobal`。
- 啟動後端：`henRunPluginAction(Start)`，之後定時重新連線，不阻塞畫面。

### D. 打包、文件、版本

- `tools/release.sh` 多建置 `overlay/`，zip 加入 `sd/switch/.overlays/dockperf.ovl` 與 libultrahand 的授權檔
  （GPL-2.0；`libultra` 部分為 CC-BY-4.0，要標示作者）。
- GitHub workflow 本來就會抓 submodule。
- 安裝說明提醒：`.overlays` 是隱藏資料夾，`cp sd/switch/*` 不會複製到它。
- 版本號 0.6.0；README、DESIGN（中英）、TESTING。

## 主機測試

| # | 步驟 | 預期 |
|---|---|---|
| 1 | 在 Ultrahand 開啟 DockPerf，沒有遊戲 | 顯示 HANDHELD，右側看得到主畫面 |
| 2 | 設為 docked 的遊戲，手持插電 | DOCKED，由 DockPerf 指定；提升作用中 |
| 3 | 拔電 → 插回 | HANDHELD＋未接電源 → 回到 DOCKED |
| 4 | overlay 切到 Handheld，再切回 Docked | 1～2 秒內跟著改變，`dockperf.ini` 只有該遊戲的 `mode` 改變 |
| 5 | 設為 system 的遊戲，執行中切到 Docked | HANDHELD＋需重開遊戲；重開後為 DOCKED |
| 6 | 總開關關閉 → 開啟 | HANDHELD＋已關閉，時脈還原 → 恢復 |
| 7 | 放進底座 | DOCKED，來源是系統 |
| 8 | 停止 dockperf 後開 overlay，按啟動 | 顯示未執行 → 啟動後數秒內恢復 |
| 9 | 遊戲中反覆開關 overlay | 提升不中斷，log 沒有 `exit pid` |
| 10 | 不換 `core.nso`，沿用 0.5.0 的 | 以上都正常 |

## 退回 0.5.0

放回 0.5.0 的 `dockperf.nso` 與 `dockperf-ui.nro`、重啟外掛，刪除 `/switch/.overlays/dockperf.ovl`。
`dockperf.ini` 兩版通用。
