# DockPerf 設計：插電手持享用底座效能

[English](DESIGN.md) | 繁體中文

DockPerf 讓 Switch 2 遊戲在插電手持時，得到接底座時的效能與畫質。目標有兩個：

1. **通用的模式覆寫**：不改遊戲的檔案，讓遊戲以為自己在底座（或手持）模式。預設套用所有遊戲，個別遊戲可以設例外。底座覆寫只在插電、遊戲在前景、且時脈已拉到底座水準時生效。
2. **前後端分離**：常駐的 kaiHEN plugin 負責實際工作；NRO 前端在主機上顯示狀態、修改設定，不必手動改 INI。

## 最高前提：把重開機次數降到最低

kaiHEN 目前不穩定。凡是要重新載入 kaiHEN 的變更，都得重開機再執行 Kaihen，而 Kaihen 常常啟動失敗、非常耗時。**所有設計和測試都以「一次重開機做完最多事」為優先**，這一條優先於其他所有考量。

### 什麼變更要重開機

| 變更 | 何時生效 | 要重開機 |
|---|---|---|
| 後端 `kaihen/plugins/dockperf/dockperf.nso` | Kaihen 啟動時載入；kaiHEN 94ad64a5 起也可依要求重啟（`henRunPluginAction`，前端的 Plugins 頁），HEN reload 時也會重啟 | kaiHEN 94ad64a5 起不用：在 Plugins 頁重啟 |
| `kaihen/config/kaihen.ini`（例如白名單加一個遊戲） | HEN 啟動時讀取，kaiHEN 94ad64a5 起 HEN reload 時也會重讀 | kaiHEN 94ad64a5 起不用：在 Plugins 頁重新載入 HEN；否則**要** |
| 遊戲內模組 `kaihen/bin/attach/subsdk` | 每次啟動遊戲時從 SD 卡讀取 | 不用，重開遊戲即可 |
| `kaihen/contents/` 的 mod、`exefs_patches/` | 每次啟動遊戲時讀取 | 不用 |
| `dockperf.ini` | 後端每次取樣重新讀取 | 不用。但手動改檔要先關遊戲，所以實際上是下次開遊戲生效 |
| 前端 `dockperf-ui.nro` | 每次從 hbmenu 開啟 | 不用 |

來源：kaiHEN 的 `layeredfs/codefs_mount.cpp`（每次掛載遊戲時檢查 `AttachModulePath`）、`layeredfs/README.md`、`hen/README.md` 的設定一節。

### 由此而來的規則

1. **後端一次做齊，行為由設定檔切換。** 後端是唯一要重開機才能換的程式，所以每個版本都放進接下來的測試可能用到的功能和備案，用 `dockperf.ini` 選擇。測試發現問題時，盡量改設定解決，不換後端。
2. **能放進模組的邏輯就放進模組。** 換模組只要重開遊戲。模組的行為仍由後端在 `ModuleRegister` 回覆中依 `dockperf.ini` 下達。
3. **備案事先做好**，用設定切換，不等失敗了才改。
4. **第一次重開機就把環境設好。** 放上後端、在 `kaihen.ini` 的白名單列好要測的遊戲，之後的測試不再改 `kaihen.ini`。
5. **後端絕對不能當掉**，當掉就要重開機。上實機前，主機端測試涵蓋所有設定和錯誤路徑。服務呼叫失敗只記 log、不中止，也沒有會讓後端結束的設定（`enabled = 0` 關閉功能，但後端繼續執行）。只有 kaiHEN 要求時（停止、重啟或 HEN reload）才結束：後端接受這個要求（`pluginServiceAcceptExit`），先還原時脈、把模組的指令改回回報真實模式，再從 `main` 返回。不接受的話 kaiHEN 會直接結束它，時脈和 docked 回報都會留著。
6. **一次測試，一份完整的 log。** 每個驗證項目都寫進 log，測完讀一次 log 就能判斷所有項目。
7. **每次實機測試前先寫好清單**：要改的設定、操作步驟和預期的 log，盡量在同一次開機內跑完。

### 測試設定

`dockperf.ini` 的 `[test]` 區段只在測試時使用，正式設定不寫。

```ini
[test]
hook = spoof           ; none：不裝 hook，模組只做 attach
                       ; log：hook 回傳原值，只記錄呼叫次數
                       ; spoof：依策略覆寫
hook_method = auto     ; auto：jump slot 所在頁可寫就直接寫，否則用 kaihenWriteCode
                       ; slot：一律直接寫；code：一律用 kaihenWriteCode
spoof_op = 1           ; 是否覆寫 GetOperationMode
spoof_perf = 1         ; 是否覆寫 GetPerformanceMode
inject = 1             ; 是否插入通知 30/31
mailbox = dmnt         ; dmnt：後端用 ro:dmnt 寫信箱；poll：模組用 IPC 拉值，最多每秒一次
identify = ldr         ; ldr：後端用 ldr:dmnt 查 build ID；module：用模組回報的值
force_mode = none      ; none、docked、handheld：無視供電直接回報，用來單獨看遊戲反應
                       ; 時脈仍依供電決定，用電池時不會拉高
```

每個鍵都對應下面某個驗證項目或備案。改完後重開遊戲（或下一次取樣）就生效，不必重開機。

## 設計依據的事實

來自遊戲的反組譯和 kaiHEN 原始碼。

| 事實 | 來源 |
|---|---|
| 《Stellar Blade》匯入 `nn::oe::GetOperationMode`、`GetPerformanceMode`、`TryPopNotificationMessage`，以及模式變更通知的開關。另匯入 `GetCurrentGraphicsScale` 和對應的通知開關，語意尚未確認。 | `main` 的 PLT 匯入表 |
| 遊戲用 `GetPerformanceMode()` 選畫質設定檔：1（Boost）走底座分支，套 `SBSageConsoleQuality`；0 走手持分支，套 `SBSageHandheldQuality`。兩者都經由 cvar `dp.Override`。 | `0x04529700`、`0x04529810` |
| 遊戲處理系統通知 30（OperationModeChanged）和 31（PerformanceModeChanged），所以執行中可以切換模式。 | `0x08e1e3b4`、`0x08e1e3bc` |
| HEN 的 SM proxy 只服務 homebrew 和 plugin，遊戲用系統原本的 SM。**無法在服務層攔截遊戲的 applet 服務**，只能在遊戲程序內 hook。 | kaiHEN `hen/README.md` 的 SM proxy 一節 |
| LayeredFS 可以把模組加進遊戲：`contents/<程式 ID>/exefs/subsdk9` 會放到下一個空的 subsdk 編號。rtld 在遊戲 `main` 之前執行模組的初始化函式。 | kaiHEN `layeredfs/README.md`、`attach/README.md` |
| 遊戲內模組可以透過 SDK 自己的 `nn::sm` 開 `ldr:ro`、送 `kaihenAttachProcess`，之後能對自己的程序呼叫 `kaihenWriteCode`，也能用 `kaihenOpenHomebrewSession` 取得 HEN session。 | `libkaihen/include/kaihen.h` |
| HEN session 可以用 `henOpenPlugin` 打開任何發布 IPC 的 plugin。每個 plugin IPC 指令最多 64 位元組輸入、64 位元組輸出。 | `libkaihen/PLUGINS.md` |
| Plugin 可以用 `ro:dmnt` 讀寫遊戲的程式碼和靜態資料（不含 heap），前提是遊戲有 `ldr:ro` session。模組自己會開，所以 **`[modules] attach` 保持關閉**。 | `libkaihen/include/kaihen.h` |
| NRO 只能從 hbmenu 啟動，而 hbmenu 會取代遊戲。**前端執行時，遊戲一定已經關閉。** | 主機上的使用經驗 |
| 用 KaiVesper 玩 dump 的遊戲時，遊戲從 `contents/<宿主 ID>/` 執行，用的是**宿主的程式 ID**。同一個宿主可以輪流跑不同遊戲，所以**程式 ID 不能用來辨識遊戲**。 | KaiVesper 的 README |
| KaiVesper 替換 `main` 時，會為沒用到的 `subsdk0`～`9` 建 `.stub`。`.stub` 只把檔名從 ExeFS 檢視中移除，attach 模組仍放到最低的空編號，所以模組照樣會被加進遊戲。 | KaiVesper `kaihen_lfs.c`；kaiHEN `layeredfs/codefs_view.cpp` 的 `addCodeFsModule` |
| KaiVesper 保留宿主簽章的 `main.npdm`，遊戲能用哪些服務由**宿主**的權限決定。 | KaiVesper 的 README |
| KaiVesper 的 IPS32 補丁改的是 `exefs/sdk` 的 `FinishStartupLogo` 和 `MountTemporaryStorage`，和 DockPerf 改寫的 `main` 匯入表不重疊。 | KaiVesper 的 README |

## 為什麼用遊戲內模組，不用 IPS 補丁

| 做法 | 優點 | 缺點 |
|---|---|---|
| IPS32 補丁（按 build ID） | 不需要執行期程式碼，kaiHEN 直接支援。 | 每個遊戲、每個版本都要反組譯找位置。補丁是靜態的，**無法跟著插拔電源切換**。遊戲更新後就失效。 |
| 遊戲內模組 hook SDK 匯入 | 同一個模組適用所有呼叫 `nn::oe` 的遊戲。可以執行期切換。不改遊戲檔案。 | 要寫並維護一個在遊戲裡執行的模組。只在啟動時讀一次模式的遊戲，執行中切換對它無效。 |

**決定**：用模組。IPS32 只留給模組處理不了的個別遊戲，例如不經 `nn::oe` 判斷模式的遊戲。

## 架構

```
                  SD 卡
                  kaihen/config/dockperf.ini   後端是唯一的寫入者
                  kaihen/logs/dockperf.log
                        ▲
                        │ 讀寫
 dockperf-ui.nro  IPC   │                    ro:dmnt 寫信箱
 前端          ───────▶ dockperf.nso    ─────────────────▶ 每個遊戲程序
 遊戲關閉時才能跑        常駐 plugin      ◀─────────────────   dockperf-hook
                        時脈、策略、       IPC（啟動時註冊）    hook nn::oe::*
                        設定、log
```

| 元件 | 形式 | 職責 |
|---|---|---|
| `dockperf` | kaiHEN plugin NSO，用 `pluginRuntimeInitializeWithService` 發布 IPC。 | 讀供電、前景、溫度、時脈。依各遊戲設定決定時脈和回報的模式。擁有設定檔和 log。服務前端和模組。 |
| `dockperf-hook` | 遊戲內模組（subsdk），取代 kaiHEN 的 attach 模組，由 LayeredFS 加進 `kaihen.ini` 白名單裡的 Switch 2 遊戲。寫法比照 attach：無啟動檔、`DT_INIT` 進入、不公開符號。 | 做 attach 的所有工作（attach、給 Status Monitor 的 CPU 負載取樣和 FPS 計數）。在遊戲 `main` 之前改寫匯入表，讓 `nn::oe` 的模式查詢回傳後端指定的值，並在模式改變時插入系統通知。 |
| `dockperf-ui` | NRO，從 hbmenu 啟動。 | 顯示狀態、編輯預設和各遊戲例外、安裝模組和編輯白名單、看 log。後端沒在跑時直接改設定檔。 |
| `common/dockperf/protocol.h` | 共用標頭 | IPC 指令、資料結構、信箱格式和版本號，三個元件共用。 |

SD 卡上的檔案：

| 檔案 | 位置 |
|---|---|
| 後端 | `sdmc:/kaihen/plugins/dockperf/dockperf.nso`，附 `toolbox.json` |
| 模組 | `sdmc:/kaihen/bin/attach/subsdk`（取代 kaiHEN 的 attach 模組） |
| 前端 | `sdmc:/switch/dockperf-ui.nro` |
| 設定檔 | `sdmc:/kaihen/config/dockperf.ini` |
| 玩過的遊戲 | `sdmc:/kaihen/config/dockperf-seen.ini` |
| Log | `sdmc:/kaihen/logs/dockperf.log` |

## 元件一　後端 `dockperf`

### 辨識遊戲

遊戲用 **`main` 模組的 build ID** 辨識，程式 ID 只作為輔助。

| 識別 | 來源 | 用途 |
|---|---|---|
| build ID | 後端用 `ldr:dmnt` 的 `GetProcessModuleInfo` 查遊戲的模組，取 `main`（位址最低的模組）build ID 的前 16 位元組。查不到時，模組讀 `main` 的 GNU build-id note，在 `ModuleRegister` 送出。 | 主要識別。每個遊戲、每個版本都不同，正常啟動和 KaiVesper 都適用，不需要模組。 |
| 程式 ID | `pm:dmnt` | 查不到 build ID 時使用。在 KaiVesper 下代表宿主，不代表遊戲。 |

後端把看過的 build ID 連同程式 ID、啟動次數和啟動順序記在 `dockperf-seen.ini`，前端用它列出遊戲。同一個 build ID 換宿主也視為同一個遊戲。

前端依序查遊戲名稱：

1. KaiVesper 的遊戲資料夾，比對 `exefs/main` 的 build ID：為 kaiHEN 搬移過的遊戲，透過 `sdmc:/vesper/kaihen_lfs_<宿主 ID>.cfg` 和 `sdmc:/kaihen/contents/<宿主 ID>/exefs/main` 找到；其他的在 `sdmc:/ns2jb-modloader/contents/*/games/*/`。名稱取 `vesper.info` 的 `title=`，沒有就用 cfg 的 `name=`，再沒有就用資料夾名稱。
2. 已安裝的遊戲：用程式 ID 查系統名稱。KaiVesper 宿主的 ID 除外，因為那是宿主的名稱，不是遊戲的。
3. 都查不到就顯示程式 ID。

### 設定檔

`sdmc:/kaihen/config/dockperf.ini`。時脈單位是 Hz，0 代表交給系統。

```ini
[global]
enabled = 1              ; 0：只讀狀態，不改時脈也不覆寫模式
log = 1
interval_ms = 1000
soc_limit_c = 75         ; 達到就交還時脈並取消底座覆寫
soc_resume_c = 65

[default]                ; 所有遊戲
mode = docked            ; system | docked | handheld
gpu_hz = 1007250000
mem_hz = 3200000000
cpu_hz = 0
notify = 1               ; 1：執行中切換時插入系統通知；0：只在啟動時生效

[build.A1B2C3D4E5F60718293A4B5C6D7E8F90]  ; 例外：以 build ID 指定一個遊戲
notify = 0               ; 例外只寫和預設不同的欄位

[game.0100ABCD12340000]  ; 例外：以程式 ID 指定，適合正常安裝的遊戲
mode = system
```

- `[default]` 套用到每一個遊戲。例外只設定它寫出的欄位。
- 優先順序：`[build.<build ID>]` → `[game.<程式 ID>]` → `[default]`。前端新增例外一律用 build ID。
- 在 KaiVesper 下，`[game.<程式 ID>]` 會套用到**這個宿主跑的所有遊戲**。
- 沒有設定檔時，`[default]` 的模式是 `system`：裝好就和沒裝一樣，直到使用者打開。
- `mode = system` 的遊戲完全不介入：不改時脈，模組也不裝 hook。
- GPU、記憶體不超過實機量到的底座時脈，CPU 不超過系統回報的上限。有錯誤數值或錯誤行的區段整段不採用，log 會記錄是哪一行。
- `[global] diag = 1` 每次取樣都寫 log（平常只在事件、狀態改變和每分鐘心跳時寫）。

### 策略：何時覆寫、何時拉時脈

每次取樣，後端對**前景中的遊戲**套用它的設定（`[default]` 加上它的例外），決定兩件事：要不要拉時脈、要回報什麼模式。

| 實際狀態 | `mode = docked` | `mode = handheld` | `mode = system` |
|---|---|---|---|
| 插電手持、供電足夠、溫度正常 | 拉到設定時脈，讀回正確後才回報底座。 | 回報手持，不改時脈。 | 不介入。 |
| 電池手持 | 回報實際（手持），交還時脈。 | 回報手持。 | 不介入。 |
| 實際在底座 | 回報實際（底座），時脈交給系統。 | 回報手持，時脈交給系統。 | 不介入。 |
| 過熱、時脈寫入失敗 | 回報實際（手持），交還時脈。 | 回報手持。 | 不介入。 |
| 不在前景（HOME、睡眠） | 交還時脈。回報值不變，遊戲在背景不會讀。 | 不變。 | 不介入。 |

切換順序很重要：

- **進入底座覆寫**：先拉時脈並確認讀回，再改回報值，避免遊戲已換成底座畫質，GPU 還在 561 MHz。
- **離開底座覆寫**（拔電、過熱）：同一次取樣內先改回報值，再交還時脈。用電池時高 GPU 時脈會讓 CPU 減速，所以不等遊戲反應。
- **遊戲啟動**：很多遊戲只在啟動時讀一次模式，所以模組初始化時就向後端要答案。插電且設定為 `docked` 時，一開始就回報底座，時脈在啟動 boost 結束後才拉上去。載入畫面期間時脈稍低可以接受。

### 時脈控制

每次啟動遊戲後的第一次鎖定，要等 GPU 在 561 MHz 穩定 3 秒（啟動 boost 結束）；之後從 HOME、睡眠回來或重新插電時立即鎖定。系統改回時脈就重寫，過熱就交還，在底座時交給系統。

- CPU 同樣只在插電時套用。CPU 不受啟動 boost 的 561 MHz 判斷限制，讀值等於系統基準就寫入。
- 寫入失敗或讀回不符時，這次啟動不再嘗試，並取消底座覆寫。

### IPC 指令

Plugin 名稱就是檔名 `dockperf`。所有結構都放得進 64 位元組，固定小端、明確對齊。

| ID | 指令 | 輸入 | 輸出 | 呼叫者 |
|---|---|---|---|---|
| 0 | `GetVersion` | — | 協定版本、後端版本 | 全部 |
| 1 | `GetStatus` | — | 前景的程式 ID 和 build ID、供電、實際和回報的模式、CPU/GPU/記憶體讀值、SoC 溫度、鎖定狀態、模組是否註冊 | 前端 |
| 2 | `GetProfile` | 識別（種類和值，見下方）；種類 0 代表 `[default]` | 設定結構（下方） | 前端 |
| 3 | `SetProfile` | 設定結構 | 結果碼 | 前端 |
| 4 | `DeleteProfile` | 識別 | 結果碼 | 前端 |
| 5 | `GetProfileAt` | 索引 | 識別，超出範圍回 NotFound | 前端 |
| 6、7 | `GetGlobal`、`SetGlobal` | 全域設定 | 全域設定／結果碼 | 前端 |
| 8 | `GetClockRange` | 時脈（CPU/GPU/記憶體） | 最小值、最大值、允許上限 | 前端 |
| 9 | `GetLogInfo` | — | log 大小、是否開啟、遺失行數 | 前端 |
| 32 | `ModuleRegister` | 模組版本、信箱位址、`main` 的 build ID（備用；後端優先用 `ldr:dmnt` 查） | 協定版本、有效的 `mode`、初始回報值、`[test]` 的模組旗標（`hook`、`hook_method`、`spoof_*`、`inject`、`mailbox`） | 模組 |
| 33 | `ModuleReport` | 找到、裝好、失敗的 hook，經 `kaihenWriteCode` 寫入的 hook，模組數、改寫的 slot 數、最後的錯誤碼 | — | 模組（初始化結束時一次） |
| 34 | `ModulePoll` | 程序 ID | 信箱指令（序號、回報值、是否插入通知） | 模組（`[test] mailbox = poll` 時，最多每秒一次） |

設定結構（44 位元組）：

```c
typedef struct {
    u8  key_kind;    // 0 [default]、1 build ID、2 程式 ID
    u8  reserved0[7];
    u8  key[16];     // build ID 前 16 位元組，或程式 ID（前 8 位元組）
    u32 set_mask;    // 例外實際設定的欄位；其餘沿用 [default]
    u8  mode;        // 0 system, 1 docked, 2 handheld
    u8  notify;
    u16 reserved;
    u32 cpu_hz, gpu_hz, mem_hz;  // 0 = 系統決定
} DockPerfProfile;
```

`SetProfile` 先驗證，通過才寫入設定檔（寫到暫存檔再改名，斷電不會留下寫一半的檔案）。遊戲執行中時，新設定在下一次取樣生效。

## 元件二　遊戲內模組 `dockperf-hook`

### 安裝

SD 卡上只放一份，所有遊戲共用：**取代 kaiHEN 的 attach 模組** `sdmc:/kaihen/bin/attach/subsdk`，再用 `kaihen.ini` 的**白名單**指定要載入模組的遊戲：`[modules] attach = 0`，每個遊戲各加一個 `[game.<程式 ID>]` 區段設 `attach = 1`。LayeredFS 只把模組加進白名單裡、程式 ID 以 `04` 開頭的 64 位元遊戲。

```ini
[modules]
attach = 0                  ; 沒列出的遊戲都不載入模組

[game.<程式 ID，16 位十六進位>]
attach = 1                  ; DockPerf 要處理的遊戲
```

**不可列入白名單：啟動 Kaihen 的遊戲**（CivSwitchFS 用的《Civilization VII》）。2026-12-03 實測，全域 `attach = 1` 加上 DockPerf 模組時，CivSwitchFS 啟動 Kaihen 會讓 Civilization 崩潰；換回 kaiHEN 的模組並改回 `attach = 0` 就正常。全域打開也會讓每個遊戲（1.0.0 起包括 Switch 1 遊戲）都多載入一個模組，風險擴及所有遊戲，所以一律用白名單。**kaiHEN 94ad64a5 把 `[modules] attach` 的預設改成開啟**（`hen/source/config.hpp` 的 `modules_attach = true`），所以一定要寫明這一行：前端的模組頁在它開啟或未設定時以紅字顯示，按 A 寫入 `attach = 0`。

| 項目 | 說明 |
|---|---|
| 為什麼能取代 attach | kaiHEN 的 attach 模組開 `ldr:ro`、送 `kaihenAttachProcess`，讓 RO 持有遊戲的程序 handle。DockPerf 模組不論後端有沒有回應都先做這件事，所以金手指等依賴 attach 的 plugin 照常可用。MOD0 的欄位比照 SDK 自己的模組，和 1.0.0 起的 attach 相同。 |
| CPU 負載和 FPS | 94ad64a5 的 attach 還有 CPU 負載取樣和 FPS 計數，Status Monitor 在模組可寫資料區的開頭依 magic 找這兩個區塊（CPU 負載在 0，FPS 在 0x100）。kaiHEN 1.0.0 把兩者都移除：plugin 可以跑在所有核心上，自己就能讀閒置時間；FPS 則交給 plugin 自己的遊戲模組（Lite Salt）。DockPerf 模組保留 94ad64a5 的版本（`source/sampler.c`、`source/fps.c`）給舊版 Status Monitor 用，`hook.ld` 把 `kaihenBlocks` 放在 `.data` 最前面、信箱之前。 |
| 安裝 | 前端先把 kaiHEN 的 `subsdk` 保留成 `subsdk.kaihen`，再寫入 DockPerf 模組，並把選定的遊戲加入白名單（全域 `attach` 保持 0）。HEN 在啟動或重新載入時讀 `kaihen.ini`。HEN 最多保留 64 個遊戲區段。 |
| 移除 | 前端把 `subsdk.kaihen` 放回去。94ad64a5 時期的安裝沒有備份（那一版 kaiHEN 在旁邊就有自己的檔案），這時改為複製 `subsdk_fps`。`subsdk` 已經是 kaiHEN 的模組時不做任何變更。 |
| 更新 kaiHEN 之後 | kaiHEN 的發行包（包括 KaiVesper-Prep 產生的 KaiVesper 版 kaiHEN）會覆蓋 `bin/attach/subsdk`。每一版 DockPerf 模組的檔案裡都有未壓縮的 plugin 名稱 `dockperf`（`hook/Makefile` 會檢查），前端靠它分辨自己和 kaiHEN 的模組，並提示重新安裝。重新安裝會取代較舊的 `subsdk.kaihen`，所以「還原」放回去的一定是目前這版 kaiHEN 的模組，不會是更早版本留下的。 |
| 1.0.0 起的替代做法 | `henAddGameModules` 讓執行中的 plugin 把自己資料夾裡的模組加進遊戲，排在 kaiHEN 的模組之後，不必取代 `subsdk`。目前還沒採用。 |
| 白名單的粒度 | 以程式 ID 為單位。KaiVesper 的遊戲用宿主的程式 ID，列入一個宿主等於它跑的所有遊戲都載入模組；其中不想處理的遊戲設 `[build.<build ID>] mode = system`，模組照樣載入但不裝 hook。不在白名單的遊戲不載入模組，依賴 attach 的 plugin 在那些遊戲裡也無法使用。 |

備案：若實機上取代 attach 不可行，改由前端把同一個檔案複製到每個遊戲的 `contents/<程式 ID>/exefs/subsdk9`。KaiVesper 切換遊戲時會整個搬移 `contents/<宿主 ID>/`，所以 KaiVesper 的遊戲要放進遊戲自己資料夾的 `exefs/`。

只支援 kaiHEN 內建的 LayeredFS（20261201.1 以後）。KaiVesper 舊的 FS 熱切換（`fs_installer.c`）是另一套機制，未確認會加入 attach 模組。

### 初始化（在遊戲 `main` 之前）

1. 透過 SDK 的弱匯入 `nn::sm::Initialize`、`GetServiceHandle`、`Finalize` 開 `ldr:ro`，送 `kaihenAttachProcess`，做法和 kaiHEN 的 attach 模組相同。沒有這些匯入就直接返回，遊戲照常執行。
2. 用 `kaihenOpenHomebrewSession` 取得 HEN session，`henOpenPlugin("dockperf")` 連到後端。後端不在時不裝 hook 就返回。
3. 呼叫 `ModuleRegister` 取得這個遊戲的設定。後端用 `ldr:dmnt` 查 build ID；模組也一併送出從 `main` 的 GNU build-id note 讀到的值。`mode = system` 就到此為止，只做 attach。
4. 走訪遊戲已載入的所有模組（從自己的位址用 `svcQueryMemory` 找出每個可執行區段，讀 MOD0），在每個模組的 `DT_JMPREL` 裡找下表的函式，把 jump slot 改指向模組自己的函式，原值留著呼叫原函式。
5. 把初始模式寫進信箱，再回報裝好的 hook（`ModuleReport`）。之後由後端直接寫信箱。

只改 jump slot（資料）不改程式碼，風險最小。`hook_method = auto` 時，slot 所在頁可寫就直接寫；唯讀（RELRO）就用 `kaihenWriteCode`，它可以寫自己程序的唯讀區段。`ModuleReport` 回報每個 hook 走哪條路。

模組讀符號表時，每次讀取都限制在記憶體區段和 `DT_STRSZ` 範圍內，MOD0 的偏移視為有號數。

### Hook 清單

| SDK 函式 | 處理 |
|---|---|
| `nn::oe::GetOperationMode()` | 信箱有指定值時回傳它（0 手持、1 底座），否則呼叫原函式。 |
| `nn::oe::GetPerformanceMode()` | 同上（0 Normal、1 Boost）。《Stellar Blade》靠這個選畫質。 |
| `nn::oe::TryPopNotificationMessage(u32*)` | 信箱序號比已送出的新時，先依序回傳 30 和 31，再呼叫原函式。 |
| `nn::oe::PopNotificationMessage()` | 同上。這個函式會阻塞，只能在遊戲下一次呼叫時插入，見風險。 |
| `nn::apm::GetPerformanceMode()` | 遊戲有匯入時：同 `nn::oe` 版本。 |
| `nn::oe::SetOperationModeChangedNotificationEnabled(bool)`、`SetPerformanceModeChangedNotificationEnabled(bool)` | 記下遊戲的設定再呼叫原函式。遊戲關掉的通知不插入。 |

`GetDefaultDisplayResolution` 和 `GetCurrentGraphicsScale` 不 hook：簽名未確認，猜錯會讓遊戲崩潰。

只改**匯入**的 slot：本模組有定義的符號（SDK 自己的參照）不動。呼叫原函式時走模組自己的弱匯入，不讀被改的 slot，所以不受 rtld 延遲綁定影響。

Hook 函式只讀信箱，不做 IPC、不配置記憶體、不加鎖。遊戲可能每格都呼叫這些函式。

### 信箱

模組 `.data` 裡的固定結構。後端用 `kaihenWriteApplicationMemory` 寫入，不經 IPC，所以切換延遲只有一次取樣間隔。

```c
typedef struct {
    u32 seq;          // 每次改變加一
    u8 report_op;     // 0xFF = 原值，0 手持，1 底座
    u8 report_perf;   // 0xFF = 原值，0 Normal，1 Boost
    u8 notify;        // 序號改變時插入 30、31
    u8 reserved;
} DockPerfMailboxCommand;   // 8 位元組，在信箱偏移 8

typedef struct {
    u32 magic;        // 'DKPF'
    u16 version, size;
    DockPerfMailboxCommand command;   // 後端寫
    // 以下模組寫、後端讀，記進 log
    u32 calls[7];                     // 每個 hook 的呼叫次數
    s32 real_op, real_perf;           // 系統最後回報的原始值，-1 = 尚未呼叫
    u32 delivered_seq;                // 已插入通知的序號
    u32 injected;                     // 插入的訊息數
    u32 op_notify, perf_notify;       // 遊戲最後設定的通知開關，0xFF = 沒設過
} DockPerfMailbox;
```

指令是 8 位元組、對齊 8：後端一次寫完，模組用一次 64 位元讀取，不會讀到寫一半的值。註冊回覆帶初始指令和序號，所以模組一啟動就回報正確的模式。

## 元件三　前端 `dockperf-ui`

### 技術選擇

libnx 的文字主控台（`consoleInit`）加按鍵選單，相依最少，ounce-devkit 已支援。主控台字型只有 ASCII，所以介面用英文，遊戲名稱只保留 ASCII 字元。要顯示中文等文字，得改成 framebuffer 介面加字型繪製（例如用 `pl` 讀系統共享字型，前提是 Switch 2 homebrew 能用），列為之後的工作。

### 畫面

| 畫面 | 內容 |
|---|---|
| Status | 後端版本、供電、前景、時脈讀值、溫度、鎖定狀態、模組。 |
| Default settings | `[default]` 的模式、時脈和 `notify`。大部分使用者只需要改這一頁。 |
| Games | 玩過的遊戲（`dockperf-seen.ini`），最新的在前，名稱依「辨識遊戲」一節查。 |
| 遊戲頁 | 每個欄位選「default」或自訂：模式（system / docked / handheld）、CPU/GPU/記憶體時脈、`notify`；以及是否在白名單。時脈只提供實機讀過的值（CPU 1523.2、1702.4 MHz，GPU 1007.25 MHz，記憶體 3200 MHz）或 `system`，讓鎖定時的讀回檢查能讀到寫入的值。 |
| Module and whitelist | `bin/attach/subsdk` 是不是這版的模組（比對 build ID）、安裝、還原 kaiHEN 的模組；白名單逐遊戲切換，來源是已列入的、玩過的、已安裝的遊戲和 KaiVesper 宿主。不提供全域開關，全域 attach 打開時只顯示警告。 |
| Plugins | kaiHEN 的 plugin 資料夾，依啟動順序列出，附各自的狀態（`henGetPluginProcess`）和 `plugin-status.txt` 的說明；啟動、停止、重啟、強制停止（`henRunPluginAction`，再用 `henGetPluginActionStatus` 追蹤結果）；切換 `flags/manual.flag`；重新載入 HEN（`henReloadFromApplication`）。對 DockPerf 自己操作時，前端會先關掉和後端的 session，完成後再重開。HEN 重新載入後，app 的所有 session 都失效，所以只提示從 HOME 關閉軟體。 |
| Log | log 的最後幾行。 |

前端只透過 IPC 改設定，後端是設定檔的唯一寫入者。後端沒在跑時，前端直接改 `dockperf.ini`。後端協定版本不同時，前端只讀不寫。

## 實機驗證

第一次實機測試用 `[test] hook = log` 驗證以下項目（S1～S6），每項的備案都已內建、用設定切換。

| # | 驗證項目 | 備案 |
|---|---|---|
| S1 | 取代 `bin/attach/subsdk` 的模組會被加進遊戲並初始化，KaiVesper 載入的遊戲和正常啟動的遊戲都要測。 | 改用每個遊戲的 `exefs/subsdk9`；仍不行就查 LayeredFS 或改用 IPS32。 |
| S2 | 模組能開 `ldr:ro`、取得 HEN session、用 `henOpenPlugin` 連到後端。KaiVesper 下權限來自宿主的 `main.npdm`，所以要用實際的宿主測。 | 後端在遊戲記憶體中用 magic 找信箱，不靠 IPC 註冊（只需換模組）。 |
| S3 | `main` 的 jump slot 可寫，且不會被 rtld 的延遲綁定蓋掉。 | `hook_method = code`。 |
| S4 | 後端能用 `ro:dmnt` 讀寫信箱。 | `mailbox = poll`。 |
| S5 | `ldr:dmnt` 查到的 `main` build ID 和 dump 的 `exefs/main` 標頭（偏移 0x40）一致，換宿主也一致。 | `identify = module`。 |
| S6 | 手持、插電、底座時 `GetOperationMode`、`GetPerformanceMode` 的原始值，以及各 hook 的呼叫次數。 | 只是資料。 |

用 KaiVesper 跑《Stellar Blade》，不裝畫質 mod，插電手持時會套用底座畫質設定檔，拔電切回手持畫質，插回又變回底座畫質。已實測鎖定 19 分鐘、最高 49.6 °C，更長時間的遊玩還沒測。測試步驟見 [TESTING.md](TESTING.md)。

## 之後可做（需另外驗證）

- **遊戲中熱鍵**：模組 hook `nn::hid::GetNpadState`，偵測組合鍵後通知後端切換模式。這是遊戲執行中改設定的唯一方式，因為 NRO 不能和遊戲同時執行。
- **幀率量測**：模組 hook `nn::vi::GetLatestFrameNumber` 或 `ListFrameHistory` 計算幀率，回報給後端寫進 log，補上目前量不到幀率的缺口。
- **相容性清單**：PC 端工具掃描遊戲的匯入表，列出它用了哪些模式相關函式，預估模組是否有效。
- **供電防抖動**：供電狀態穩定約 2 秒才切換，避免接觸不良時反覆切換。
- **前端**：全域設定頁，以及能顯示非 ASCII 文字的 framebuffer 介面。

## 風險

| 風險 | 影響 | 對策 |
|---|---|---|
| 遊戲在底座模式下改用不同的操控或介面（例如不接受附在主機上的 Joy-Con、關閉觸控）。 | 覆寫後無法操作。 | 逐遊戲實測；設 `mode = system` 即可回復。 |
| 遊戲用 `PopNotificationMessage` 阻塞等待，或等通知事件而不是輪詢。 | 執行中切換不會立刻生效。 | 這類遊戲設 `notify = 0`，只在啟動時生效。 |
| 遊戲只在啟動時讀一次模式。 | 拔電後仍是底座畫質，但時脈已降。 | 這類遊戲建議插電遊玩，或拔電時接受較低幀率。 |
| `GetCurrentGraphicsScale` 是 Switch 2 新 API，語意不明。 | 某些遊戲可能靠它決定解析度。 | 不 hook。若某遊戲覆寫後畫質沒變，再反組譯它的用法。 |
| 模組出錯會讓遊戲當機。 | 只影響白名單裡的遊戲。啟動 Kaihen 的遊戲若載入模組會崩潰（已發生在 CivSwitchFS 的 Civilization）。 | 用白名單、全域 `attach = 0`，不列入啟動 Kaihen 的遊戲。模組只改 jump slot，hook 不做 IPC；後端或 HEN 不在、或設定為 `system` 時不裝 hook。單一遊戲移出白名單即可；全部回復只要放回 kaiHEN 的模組。 |
| 更新 kaiHEN 或重建 KaiVesper 版 kaiHEN 會覆蓋 `bin/attach/subsdk`。 | 畫質覆寫失效，時脈仍會調整。 | 前端比對 build ID 並提示重新安裝。 |
| 所有遊戲預設 `docked`。 | 有些遊戲在底座模式下異常。 | 首次安裝的預設是 `system`；打開後用逐遊戲例外排除有問題的遊戲。 |
| KaiVesper 的宿主缺少 `ldr:ro` 權限。 | 模組連不到後端，畫質覆寫無效，時脈仍會調整。 | 用實際宿主驗證；換一個權限完整的宿主（KaiVesper 的 Hosts 頁會標示）。 |
| 前端和後端協定版本不同。 | 設定錯亂。 | `GetVersion` 和信箱都有版本號，不符時前端只讀不寫。 |
| 插電手持長時間鎖在底座時脈。 | 溫度、供電。 | 溫度保護；已實測 19 分鐘最高 49.6 °C，更長時間還沒測。 |
