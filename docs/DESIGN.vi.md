# Thiết kế DockPerf: Chơi cầm tay khi cắm nguồn với hiệu năng chế độ dock

[English](DESIGN.md) | [繁體中文](DESIGN.zh-TW.md) | Tiếng Việt

DockPerf giúp trò chơi Switch 2 đạt hiệu năng và chất lượng hình ảnh như khi ở chế độ dock trong lúc chơi cầm tay và cắm nguồn. Có hai mục tiêu:

1. **Ghi đè chế độ cho mọi trò chơi**: Không sửa tệp trò chơi, khiến trò chơi nhận là đang ở chế độ dock (hoặc cầm tay). Mặc định áp dụng cho mọi trò chơi, có thể đặt ngoại lệ cho từng trò chơi. Ghi đè chế độ dock chỉ có hiệu lực khi đang cắm nguồn, trò chơi đang ở tiền cảnh và xung nhịp đã được nâng lên mức của chế độ dock.
2. **Tách frontend và backend**: plugin kaiHEN chạy thường trú đảm nhiệm việc xử lý thực tế; frontend NRO hiển thị trạng thái và cho phép chỉnh sửa cài đặt ngay trên máy, không cần chỉnh INI thủ công.

## Ưu tiên cao nhất: giảm tối đa số lần khởi động lại

kaiHEN hiện chưa ổn định. Mọi thay đổi cần nạp lại kaiHEN đều đòi hỏi khởi động lại rồi chạy Kaihen, trong khi Kaihen thường khởi động thất bại và mất rất nhiều thời gian. **Mọi thiết kế và kiểm thử đều ưu tiên hoàn thành nhiều việc nhất có thể trong cùng một lần khởi động lại**; ưu tiên này cao hơn mọi cân nhắc khác.

### Những thay đổi nào cần khởi động lại

| Thay đổi | Thời điểm có hiệu lực | Cần khởi động lại |
|---|---|---|
| Backend `kaihen/plugins/dockperf.nso` | Được nạp khi Kaihen khởi động | **Có** |
| `kaihen/config/kaihen.ini` (ví dụ thêm trò chơi vào whitelist) | Được đọc khi HEN khởi động | **Có** |
| Module trong trò chơi `kaihen/bin/attach/subsdk` | Được đọc từ thẻ SD mỗi lần khởi chạy trò chơi | Không, chỉ cần khởi chạy lại trò chơi |
| Các bản mod trong `kaihen/contents/`, `exefs_patches/` | Được đọc mỗi lần khởi chạy trò chơi | Không |
| `dockperf.ini` | Được backend đọc lại mỗi lần lấy mẫu | Không. Nhưng muốn sửa tệp thủ công thì phải thoát trò chơi, nên trên thực tế thay đổi có hiệu lực vào lần khởi chạy trò chơi tiếp theo |
| Frontend `dockperf-ui.nro` | Được mở từ hbmenu mỗi lần chạy | Không |

Nguồn: `layeredfs/codefs_mount.cpp` của kaiHEN (kiểm tra `AttachModulePath` mỗi lần mount trò chơi), `layeredfs/README.md` và mục cấu hình trong `hen/README.md`.

### Các nguyên tắc rút ra từ đó

1. **Tích hợp sẵn đầy đủ chức năng vào backend, chọn hành vi bằng tệp cấu hình.** Backend là thành phần duy nhất cần khởi động lại máy khi thay thế, vì vậy mỗi phiên bản cần tích hợp sẵn các tính năng và phương án dự phòng cho lượt kiểm thử tiếp theo, được chọn bằng `dockperf.ini`. Khi phát hiện vấn đề trong lúc kiểm thử, hãy cố gắng giải quyết bằng cách đổi cài đặt thay vì thay backend.
2. **Logic nào có thể đặt trong module thì đặt trong module.** Thay module chỉ cần khởi chạy lại trò chơi. Hành vi của module vẫn do backend chỉ định qua phản hồi `ModuleRegister` theo `dockperf.ini`.
3. **Chuẩn bị sẵn phương án dự phòng**, chuyển đổi bằng cài đặt thay vì đợi đến khi thất bại mới sửa.
4. **Thiết lập môi trường ngay lần khởi động lại đầu tiên.** Cài backend và liệt kê các trò chơi cần kiểm thử trong whitelist của `kaihen.ini`; sau đó không sửa `kaihen.ini` trong các lượt kiểm thử.
5. **Backend tuyệt đối không được crash**, nếu crash thì phải khởi động lại. Trước khi kiểm thử trên máy thật, các bài kiểm thử trên máy phát triển phải bao quát mọi cài đặt và nhánh xử lý lỗi. Lệnh gọi dịch vụ thất bại chỉ được ghi vào log, không dừng chương trình; cũng không có cài đặt nào khiến backend kết thúc (`enabled = 0` tắt tính năng nhưng backend vẫn chạy).
6. **Mỗi lần kiểm thử, một bản log đầy đủ.** Ghi mọi hạng mục xác minh vào log để chỉ cần đọc log một lần sau khi kiểm thử là có thể đánh giá tất cả.
7. **Viết sẵn danh sách trước mỗi lần kiểm thử trên máy thật**: cài đặt cần đổi, các bước thao tác và log dự kiến; cố gắng hoàn thành trong cùng một lần khởi động lại.

### Cài đặt kiểm thử

Chỉ dùng phần `[test]` của `dockperf.ini` khi kiểm thử; không ghi phần này vào cấu hình chính thức.

```ini
[test]
hook = spoof           ; none: không cài hook, module chỉ attach
                       ; log: hook trả về giá trị gốc, chỉ ghi lại số lần gọi
                       ; spoof: ghi đè theo chính sách
hook_method = auto     ; auto: ghi trực tiếp nếu trang chứa jump slot có thể ghi, nếu không dùng kaihenWriteCode
                       ; slot: luôn ghi trực tiếp; code: luôn dùng kaihenWriteCode
spoof_op = 1           ; có ghi đè GetOperationMode hay không
spoof_perf = 1         ; có ghi đè GetPerformanceMode hay không
inject = 1             ; có chèn thông báo 30/31 hay không
mailbox = dmnt         ; dmnt: backend dùng ro:dmnt để ghi mailbox; poll: module truy vấn giá trị qua IPC, nhiều nhất một lần mỗi giây
identify = ldr          ; ldr: backend dùng ldr:dmnt để tra build ID; module: dùng giá trị do module báo cáo
force_mode = none      ; none, docked, handheld: báo cáo bất kể nguồn điện, dùng để quan sát riêng phản ứng của trò chơi
                       ; xung nhịp vẫn tùy theo nguồn điện, không tăng khi dùng pin
```

Mỗi khóa tương ứng với một hạng mục xác minh hoặc phương án dự phòng bên dưới. Sau khi đổi, thay đổi có hiệu lực khi khởi chạy lại trò chơi (hoặc ở lần lấy mẫu tiếp theo); không cần khởi động lại máy.

## Các dữ kiện làm cơ sở cho thiết kế

Dựa trên kết quả phân tích ngược trò chơi và mã nguồn kaiHEN.

| Dữ kiện | Nguồn |
|---|---|
| Stellar Blade import `nn::oe::GetOperationMode`, `GetPerformanceMode`, `TryPopNotificationMessage` và các hàm bật/tắt thông báo thay đổi chế độ. Trò chơi cũng import `GetCurrentGraphicsScale` và hàm bật/tắt thông báo tương ứng; ý nghĩa chưa được xác nhận. | Bảng import PLT của `main` |
| Trò chơi dùng `GetPerformanceMode()` để chọn cấu hình chất lượng hình ảnh: 1 (Boost) đi theo nhánh chế độ dock và áp dụng `SBSageConsoleQuality`; 0 đi theo nhánh cầm tay và áp dụng `SBSageHandheldQuality`. Cả hai đều thông qua cvar `dp.Override`. | `0x04529700`, `0x04529810` |
| Trò chơi xử lý thông báo hệ thống 30 (OperationModeChanged) và 31 (PerformanceModeChanged), nên có thể chuyển chế độ khi đang chạy. | `0x08e1e3b4`, `0x08e1e3bc` |
| SM proxy của HEN chỉ phục vụ homebrew và plugin; trò chơi dùng SM gốc của hệ thống. **Không thể chặn các dịch vụ applet của trò chơi ở tầng dịch vụ**, chỉ có thể hook bên trong tiến trình trò chơi. | Phần SM proxy trong `hen/README.md` của kaiHEN |
| LayeredFS có thể thêm module vào trò chơi: `contents/<program ID>/exefs/subsdk9` sẽ được đặt vào slot subsdk trống tiếp theo. rtld chạy hàm khởi tạo của module trước `main` của trò chơi. | `layeredfs/README.md`, `attach/README.md` của kaiHEN |
| Module trong trò chơi có thể dùng `nn::sm` của SDK để mở `ldr:ro`, gửi `kaihenAttachProcess`, sau đó gọi `kaihenWriteCode` cho chính tiến trình của mình, đồng thời dùng `kaihenOpenHomebrewSession` để lấy HEN session. | `libkaihen/include/kaihen.h` |
| HEN session có thể dùng `henOpenPlugin` để mở bất kỳ plugin nào cung cấp IPC. Mỗi lệnh IPC của plugin nhận tối đa 64 byte đầu vào và trả tối đa 64 byte đầu ra. | `libkaihen/PLUGINS.md` |
| Plugin có thể dùng `ro:dmnt` để đọc và ghi mã lệnh cùng dữ liệu tĩnh của trò chơi (không gồm heap), với điều kiện trò chơi có session `ldr:ro`. Module tự mở session này, vì vậy **giữ `[modules] attach` ở trạng thái tắt**. | `libkaihen/include/kaihen.h` |
| Chỉ có thể khởi chạy NRO từ hbmenu, mà hbmenu sẽ thay thế trò chơi. **Khi frontend chạy, trò chơi chắc chắn đã đóng.** | Kinh nghiệm sử dụng trên máy |
| Khi chơi bản dump của trò chơi qua KaiVesper, trò chơi chạy từ `contents/<host ID>/` và dùng **program ID của host**. Một host có thể lần lượt chạy các trò chơi khác nhau, vì vậy **không thể dùng program ID để nhận diện trò chơi**. | README của KaiVesper |
| Khi KaiVesper thay `main`, nó tạo `.stub` cho các `subsdk0`–`9` không dùng đến. `.stub` chỉ ẩn tên tệp khỏi chế độ xem ExeFS; module attach vẫn được đặt vào vị trí trống có số nhỏ nhất, nên module vẫn được thêm vào trò chơi. | `kaihen_lfs.c` của KaiVesper; `addCodeFsModule` trong `layeredfs/codefs_view.cpp` của kaiHEN |
| KaiVesper giữ `main.npdm` mang chữ ký của host; quyền của **host** quyết định những dịch vụ mà trò chơi được phép sử dụng. | README của KaiVesper |
| Bản vá IPS32 của KaiVesper sửa `FinishStartupLogo` và `MountTemporaryStorage` trong `exefs/sdk`, không trùng với bảng import `main` mà DockPerf sửa. | README của KaiVesper |

## Vì sao dùng module trong trò chơi thay vì bản vá IPS

| Cách làm | Ưu điểm | Nhược điểm |
|---|---|---|
| Bản vá IPS32 (theo build ID) | Không cần chạy mã bổ sung trong lúc trò chơi đang chạy; kaiHEN hỗ trợ trực tiếp. | Phải dịch ngược để tìm vị trí cho từng trò chơi và từng phiên bản. Bản vá là tĩnh, **không thể chuyển đổi theo trạng thái cắm/rút nguồn**. Sẽ mất tác dụng khi trò chơi cập nhật. |
| Dùng module trong trò chơi để hook các hàm import từ SDK | Cùng một module dùng được cho mọi trò chơi gọi `nn::oe`. Có thể chuyển đổi khi trò chơi đang chạy. Không sửa tệp trò chơi. | Cần viết và duy trì module chạy bên trong trò chơi. Với trò chơi chỉ đọc chế độ một lần khi khởi chạy, việc chuyển chế độ trong lúc trò chơi đang chạy không có tác dụng. |

**Quyết định**: dùng module. Chỉ dùng IPS32 cho từng trò chơi mà module không xử lý được, ví dụ trò chơi không dựa vào `nn::oe` để xác định chế độ.

## Kiến trúc

```
                            Thẻ SD
                            kaihen/config/dockperf.ini   Backend là thành phần duy nhất ghi tệp
                            kaihen/logs/dockperf.log
                            ▲
                            │ đọc/ghi
 dockperf-ui.nro            │                             ro:dmnt ghi mailbox
 frontend ───── IPC ──────▶ dockperf.nso               ────────────────────────────────▶  từng tiến trình trò chơi
 Khi trò chơi đã đóng       plugin thường trú          ◀────────────────────────────────  dockperf-hook
                            xung nhịp, chính sách,        IPC (đăng ký lúc khởi chạy)     hook nn::oe::*
                            cài đặt, log
```

| Thành phần | Hình thức | Trách nhiệm |
|---|---|---|
| `dockperf` | Plugin NSO của kaiHEN, cung cấp IPC bằng `pluginRuntimeInitializeWithService`. | Đọc nguồn điện, trạng thái tiền cảnh, nhiệt độ và xung nhịp. Quyết định xung nhịp và chế độ báo cáo theo cài đặt của từng trò chơi. Quản lý tệp cấu hình và log. Phục vụ frontend và module. |
| `dockperf-hook` | Module trong trò chơi (subsdk), thay thế module attach của kaiHEN, được LayeredFS thêm vào các trò chơi Switch 2 nằm trong whitelist của `kaihen.ini`. Cách viết tương tự attach: không có tệp khởi động, dùng `DT_INIT` làm điểm vào, không xuất symbol. | Sửa bảng import trước `main` của trò chơi để truy vấn chế độ `nn::oe` trả về giá trị do backend chỉ định, đồng thời chèn thông báo hệ thống khi chế độ thay đổi. |
| `dockperf-ui` | NRO, khởi chạy từ hbmenu. | Hiển thị trạng thái; chỉnh sửa mặc định và ngoại lệ cho từng trò chơi; cài module và chỉnh sửa whitelist; xem log. Khi backend không chạy thì sửa trực tiếp tệp cấu hình. |
| `common/dockperf/protocol.h` | Header dùng chung | Lệnh IPC, cấu trúc dữ liệu, định dạng mailbox và số phiên bản được ba thành phần dùng chung. |

Các tệp trên thẻ SD:

| Tệp | Vị trí |
|---|---|
| Backend | `sdmc:/kaihen/plugins/dockperf.nso` |
| Module | `sdmc:/kaihen/bin/attach/subsdk` (thay module attach của kaiHEN) |
| Frontend | `sdmc:/switch/dockperf-ui.nro` |
| Tệp cấu hình | `sdmc:/kaihen/config/dockperf.ini` |
| Trò chơi đã chơi | `sdmc:/kaihen/config/dockperf-seen.ini` |
| Log | `sdmc:/kaihen/logs/dockperf.log` |

## Thành phần một: Backend `dockperf`

### Nhận diện trò chơi

Nhận diện trò chơi bằng **build ID của module `main`**, program ID chỉ dùng để hỗ trợ.

| Định danh | Nguồn | Công dụng |
|---|---|---|
| build ID | Backend dùng `GetProcessModuleInfo` của `ldr:dmnt` để tra module của trò chơi, lấy 16 byte đầu trong build ID của module `main` (module có địa chỉ thấp nhất). Nếu không tìm thấy, module đọc GNU build-id note của `main` rồi gửi trong `ModuleRegister`. | Định danh chính; mỗi trò chơi và phiên bản có build ID riêng, dùng được cho cả khởi chạy bình thường lẫn KaiVesper, không cần module. |
| program ID | `pm:dmnt` | Dùng khi không tìm thấy build ID. Trong KaiVesper, đây là ID của host chứ không phải trò chơi. |

Backend ghi các build ID từng được ghi nhận cùng program ID, số lần khởi chạy và thứ tự khởi chạy vào `dockperf-seen.ini`; frontend dùng dữ liệu này để liệt kê trò chơi. Build ID giống nhau vẫn được xem là cùng một trò chơi dù đổi host.

Frontend tra tên trò chơi theo thứ tự:

1. Thư mục trò chơi KaiVesper, đối chiếu build ID của `exefs/main`: với trò chơi đã được di chuyển để dùng với kaiHEN, tìm qua `sdmc:/vesper/kaihen_lfs_<host ID>.cfg` và `sdmc:/kaihen/contents/<host ID>/exefs/main`; các trò chơi khác nằm trong `sdmc:/ns2jb-modloader/contents/*/games/*/`. Lấy tên từ `title=` trong `vesper.info`; nếu không có thì dùng `name=` trong cfg, nếu vẫn không có thì dùng tên thư mục.
2. Trò chơi đã cài đặt: dùng program ID để tra tên trò chơi do hệ thống cung cấp. Không áp dụng cách này cho ID của host KaiVesper, vì tên hệ thống trả về là tên host, không phải tên trò chơi.
3. Nếu không tra được thì hiển thị program ID.

### Tệp cấu hình

`sdmc:/kaihen/config/dockperf.ini`. Đơn vị xung nhịp là Hz; 0 nghĩa là để hệ thống quyết định.

```ini
[global]
enabled = 1              ; 0: chỉ đọc trạng thái, không đổi xung nhịp và không ghi đè chế độ
log = 1
interval_ms = 1000
soc_limit_c = 75         ; Khi đạt ngưỡng, trả quyền điều khiển xung nhịp và hủy ghi đè chế độ dock
soc_resume_c = 65

[default]                ; Mọi trò chơi
mode = docked            ; system | docked | handheld
gpu_hz = 1007250000
mem_hz = 3200000000
cpu_hz = 0
notify = 1               ; 1: chèn thông báo hệ thống khi chuyển chế độ lúc trò chơi đang chạy; 0: chỉ có hiệu lực lúc khởi chạy

[build.A1B2C3D4E5F60718293A4B5C6D7E8F90]  ; Ngoại lệ: chỉ định trò chơi bằng build ID
notify = 0               ; Ngoại lệ chỉ ghi các trường khác với mặc định

[game.0100ABCD12340000]  ; Ngoại lệ: chỉ định bằng program ID, phù hợp với trò chơi cài bình thường
mode = system
```

- `[default]` áp dụng cho mọi trò chơi. Mỗi ngoại lệ chỉ ghi đè các trường được khai báo trong ngoại lệ đó.
- Thứ tự ưu tiên: `[build.<build ID>]` → `[game.<program ID>]` → `[default]`. Frontend luôn dùng build ID khi thêm ngoại lệ.
- Trong KaiVesper, `[game.<program ID>]` áp dụng cho **mọi trò chơi chạy trên host này**.
- Khi chưa có tệp cấu hình, chế độ của `[default]` là `system`: sau khi cài, hệ thống vẫn hoạt động như chưa cài cho đến khi người dùng bật tính năng.
- Trò chơi có `mode = system` hoàn toàn không bị can thiệp: không đổi xung nhịp, module cũng không cài hook.
- Xung nhịp GPU và bộ nhớ không vượt quá xung nhịp chế độ dock đo được trên máy thật; CPU không vượt quá giới hạn hệ thống báo cáo. Nếu một phần cấu hình chứa giá trị hoặc dòng không hợp lệ thì bỏ qua toàn bộ phần đó; log sẽ ghi rõ dòng nào.
- `[global] diag = 1` ghi log ở mỗi lần lấy mẫu (bình thường chỉ ghi khi có sự kiện, thay đổi trạng thái và heartbeat mỗi phút).

### Chính sách: khi nào ghi đè, khi nào tăng xung nhịp

Ở mỗi lần lấy mẫu, backend áp dụng cài đặt của **trò chơi đang ở tiền cảnh** (`[default]` cùng ngoại lệ của trò chơi đó) để quyết định hai việc: có tăng xung nhịp hay không và sẽ báo cáo chế độ nào.

| Trạng thái thực tế | `mode = docked` | `mode = handheld` | `mode = system` |
|---|---|---|---|
| Cầm tay đang cắm nguồn, nguồn điện đủ, nhiệt độ bình thường | Tăng lên xung nhịp đã cấu hình; chỉ báo cáo chế độ dock sau khi đọc lại và xác nhận đúng. | Báo cáo chế độ cầm tay, không đổi xung nhịp. | Không can thiệp. |
| Cầm tay dùng pin | Báo cáo chế độ thực tế (cầm tay), trả quyền điều khiển xung nhịp. | Báo cáo chế độ cầm tay. | Không can thiệp. |
| Thực tế đang ở chế độ dock | Báo cáo chế độ thực tế (dock), để hệ thống điều khiển xung nhịp. | Báo cáo chế độ cầm tay, để hệ thống điều khiển xung nhịp. | Không can thiệp. |
| Quá nhiệt, ghi xung nhịp thất bại | Báo cáo chế độ thực tế (cầm tay), trả quyền điều khiển xung nhịp. | Báo cáo chế độ cầm tay. | Không can thiệp. |
| Không ở tiền cảnh (HOME, ngủ) | Trả quyền điều khiển xung nhịp. Giá trị báo cáo không đổi; trò chơi chạy nền sẽ không đọc. | Không đổi. | Không can thiệp. |

Thứ tự chuyển đổi rất quan trọng:

- **Bật ghi đè chế độ dock**: tăng xung nhịp rồi xác nhận bằng cách đọc lại, sau đó mới đổi giá trị báo cáo để tránh trò chơi đã chuyển sang chất lượng hình ảnh chế độ dock trong khi GPU vẫn ở 561 MHz.
- **Tắt ghi đè chế độ dock** (rút nguồn, quá nhiệt): đổi giá trị báo cáo trước rồi trả quyền điều khiển xung nhịp trong cùng lần lấy mẫu. Xung nhịp GPU cao khi dùng pin sẽ làm CPU chậm lại, vì vậy không đợi trò chơi phản ứng.
- **Khởi chạy trò chơi**: nhiều trò chơi chỉ đọc chế độ một lần lúc khởi chạy, nên module yêu cầu giá trị từ backend ngay khi khởi tạo. Khi đang cắm nguồn và cấu hình là `docked`, báo cáo chế độ dock ngay từ đầu; xung nhịp được tăng sau khi startup boost kết thúc. Có thể chấp nhận xung nhịp hơi thấp khi đang hiển thị màn hình tải.

### Điều khiển xung nhịp

Sau mỗi lần khởi chạy trò chơi, lần khóa xung nhịp đầu tiên phải đợi GPU ổn định ở 561 MHz trong 3 giây (startup boost kết thúc); sau đó khi quay lại từ HOME hoặc trạng thái ngủ, hay cắm nguồn lại, thì khóa ngay. Nếu hệ thống khôi phục xung nhịp gốc thì ghi lại giá trị đã cấu hình; khi quá nhiệt thì trả quyền điều khiển; trong chế độ dock thì để hệ thống quyết định.

- Việc khóa xung nhịp CPU cũng chỉ được áp dụng khi đang cắm nguồn. CPU không bị giới hạn bởi điều kiện 561 MHz của startup boost; ghi giá trị khi xung nhịp đọc được bằng xung nhịp cơ sở của hệ thống.
- Nếu ghi thất bại hoặc đọc lại không khớp, không thử lại trong lần khởi chạy đó và hủy ghi đè chế độ dock.

### Lệnh IPC

Tên plugin chính là tên tệp `dockperf`. Mỗi cấu trúc đều có kích thước không quá 64 byte, dùng thứ tự byte little-endian và căn chỉnh tường minh.

| ID | Lệnh | Đầu vào | Đầu ra | Bên gọi |
|---|---|---|---|---|
| 0 | `GetVersion` | — | Phiên bản giao thức, phiên bản backend | Tất cả |
| 1 | `GetStatus` | — | Program ID và build ID của trò chơi đang ở tiền cảnh, nguồn điện, chế độ thực tế và chế độ báo cáo, các giá trị xung nhịp CPU/GPU/bộ nhớ đọc được, nhiệt độ SoC, trạng thái khóa, module đã đăng ký hay chưa | Frontend |
| 2 | `GetProfile` | Định danh (loại và giá trị, xem bên dưới); loại 0 nghĩa là `[default]` | Cấu trúc cài đặt (bên dưới) | Frontend |
| 3 | `SetProfile` | Cấu trúc cài đặt | Mã kết quả | Frontend |
| 4 | `DeleteProfile` | Định danh | Mã kết quả | Frontend |
| 5 | `GetProfileAt` | Chỉ mục | Định danh; nếu ngoài phạm vi thì trả về NotFound | Frontend |
| 6, 7 | `GetGlobal`, `SetGlobal` | Cài đặt toàn cục | Cài đặt toàn cục / mã kết quả | Frontend |
| 8 | `GetClockRange` | Xung nhịp (CPU/GPU/bộ nhớ) | Giá trị nhỏ nhất, lớn nhất, giới hạn cho phép | Frontend |
| 9 | `GetLogInfo` | — | Kích thước log, trạng thái bật/tắt, số dòng bị mất | Frontend |
| 32 | `ModuleRegister` | Phiên bản module, địa chỉ mailbox, build ID của `main` (dự phòng; backend ưu tiên tra qua `ldr:dmnt`) | Phiên bản giao thức, `mode` có hiệu lực, giá trị báo cáo ban đầu, các cờ module trong `[test]` (`hook`, `hook_method`, `spoof_*`, `inject`, `mailbox`) | Module |
| 33 | `ModuleReport` | Hook tìm thấy, đã cài, thất bại; hook được ghi bằng `kaihenWriteCode`; số module; số slot đã sửa; mã lỗi cuối cùng | — | Module (một lần sau khi khởi tạo xong) |
| 34 | `ModulePoll` | ID tiến trình | Lệnh mailbox (số thứ tự, giá trị báo cáo, có chèn thông báo hay không) | Module (tối đa một lần mỗi giây khi `[test] mailbox = poll`) |

Cấu trúc cài đặt (44 byte):

```c
typedef struct {
    u8  key_kind;    // 0 [default], 1 build ID, 2 program ID
    u8  reserved0[7];
    u8  key[16];     // 16 byte đầu của build ID hoặc program ID (8 byte đầu)
    u32 set_mask;    // Các trường mà ngoại lệ thực sự thiết lập; trường còn lại kế thừa từ [default]
    u8  mode;        // 0 system, 1 docked, 2 handheld
    u8  notify;
    u16 reserved;
    u32 cpu_hz, gpu_hz, mem_hz;  // 0 = do hệ thống quyết định
} DockPerfProfile;
```

`SetProfile` kiểm tra tính hợp lệ của dữ liệu trước rồi mới ghi vào tệp cấu hình (ghi vào tệp tạm rồi đổi tên để khi mất điện không để lại tệp bị ghi dang dở). Nếu trò chơi đang chạy, cài đặt mới có hiệu lực ở lần lấy mẫu tiếp theo.

## Thành phần hai: Module trong trò chơi `dockperf-hook`

### Cài đặt

Chỉ lưu một bản trên thẻ SD, dùng chung cho mọi trò chơi: **thay module attach của kaiHEN** tại `sdmc:/kaihen/bin/attach/subsdk`, rồi dùng **whitelist** trong `kaihen.ini` để chỉ định các trò chơi cần nạp module: `[modules] attach = 0`, thêm riêng phần cấu hình `[game.<program ID>]` với `attach = 1` cho từng trò chơi. LayeredFS chỉ thêm module vào trò chơi 64 bit nằm trong whitelist có program ID bắt đầu bằng `04`.

```ini
[modules]
attach = 0                  ; Trò chơi không được liệt kê sẽ không nạp module

[game.<program ID, 16 hex digits>]
attach = 1                  ; Trò chơi DockPerf sẽ xử lý
```

**Không được thêm vào whitelist: trò chơi dùng để khởi chạy Kaihen** (Civilization VII dùng với CivSwitchFS). Kiểm thử thực tế ngày 2026-12-03 cho thấy khi bật `attach = 1` toàn cục cùng module DockPerf, Civilization bị crash khi CivSwitchFS khởi chạy Kaihen; thay lại module của kaiHEN và đặt `attach = 0` thì hoạt động bình thường. Bật toàn cục còn nạp thêm một module vào mọi trò chơi, khiến mọi trò chơi đều chịu rủi ro, vì vậy luôn dùng whitelist.

| Hạng mục | Mô tả |
|---|---|
| Vì sao có thể thay attach | Module attach của kaiHEN chỉ làm một việc: mở `ldr:ro`, gửi `kaihenAttachProcess` để RO giữ handle tiến trình của trò chơi. Module DockPerf làm việc này ngay từ bước đầu, vì vậy các plugin phụ thuộc vào attach, chẳng hạn plugin cheat, vẫn hoạt động như cũ. |
| Cài đặt | Frontend sao lưu tệp gốc của kaiHEN thành `subsdk.kaihen`, rồi ghi module DockPerf vào `sdmc:/kaihen/bin/attach/subsdk` và thêm các trò chơi đã chọn vào whitelist (giữ `attach` toàn cục ở 0). HEN đọc `kaihen.ini` khi khởi động, vì vậy phải khởi động lại máy rồi chạy lại Kaihen. HEN giữ tối đa 64 phần cấu hình trò chơi. |
| Gỡ cài đặt | Frontend khôi phục tệp sao lưu. |
| Sau khi cập nhật kaiHEN | Gói phát hành kaiHEN (kể cả bản kaiHEN cho KaiVesper do KaiVesper-Prep tạo ra) sẽ ghi đè `bin/attach/subsdk`. Frontend so sánh build ID của tệp với module được tích hợp sẵn; nếu khác nhau sẽ nhắc cài đặt lại. |
| Phạm vi áp dụng của whitelist | Dựa trên program ID. Trò chơi KaiVesper dùng program ID của host; thêm một host vào whitelist đồng nghĩa mọi trò chơi chạy trên đó đều nạp module. Với trò chơi không muốn xử lý, đặt `[build.<build ID>] mode = system`; module vẫn được nạp nhưng không cài hook. Trò chơi không có trong whitelist sẽ không nạp module; các plugin phụ thuộc vào attach cũng không dùng được trong những trò chơi đó. |

Phương án dự phòng: nếu không thể thay attach trên máy thật, frontend sẽ chép cùng tệp đó vào `contents/<program ID>/exefs/subsdk9` của từng trò chơi. Khi KaiVesper chuyển sang trò chơi khác, nó di chuyển toàn bộ `contents/<host ID>/`, vì vậy với trò chơi chạy qua KaiVesper, cần đặt tệp module trong thư mục `exefs/` của chính trò chơi đó.

Chỉ hỗ trợ LayeredFS tích hợp trong kaiHEN (từ phiên bản 20261201.1 trở đi). FS hot-swap cũ của KaiVesper (`fs_installer.c`) là cơ chế khác; chưa xác nhận được cơ chế này có thêm module attach hay không.

### Khởi tạo (trước `main` của trò chơi)

1. Dùng các weak import `nn::sm::Initialize`, `GetServiceHandle`, `Finalize` của SDK để mở `ldr:ro`, gửi `kaihenAttachProcess`, giống module attach của kaiHEN. Nếu các import này không tồn tại, hàm khởi tạo trả về ngay; trò chơi vẫn chạy bình thường.
2. Dùng `kaihenOpenHomebrewSession` để lấy HEN session, gọi `henOpenPlugin("dockperf")` để kết nối backend. Nếu backend không chạy thì trả về mà không cài hook.
3. Gọi `ModuleRegister` để lấy cài đặt của trò chơi này. Backend tra build ID bằng `ldr:dmnt`; module cũng gửi giá trị đọc từ GNU build-id note của `main`. Nếu `mode = system` thì dừng tại đây, chỉ thực hiện attach.
4. Duyệt tất cả module đã nạp của trò chơi (dùng `svcQueryMemory` từ địa chỉ của chính module để tìm từng vùng thực thi, đọc MOD0), tìm các hàm trong bảng dưới đây ở `DT_JMPREL` của từng module, đổi jump slot để trỏ đến các hàm hook của `dockperf-hook`, đồng thời giữ lại giá trị ban đầu để gọi hàm gốc.
5. Ghi chế độ ban đầu vào mailbox, rồi báo cáo các hook đã cài (`ModuleReport`). Sau đó backend ghi thẳng vào mailbox.

Chỉ sửa jump slot (dữ liệu), không sửa mã lệnh, là phương án ít rủi ro nhất. Với `hook_method = auto`, nếu trang chứa slot có thể ghi thì ghi trực tiếp; nếu chỉ đọc (RELRO) thì dùng `kaihenWriteCode`, hàm này có thể ghi vào vùng chỉ đọc trong chính tiến trình. `ModuleReport` báo cáo đường xử lý được dùng cho từng hook.

Mỗi lần đọc bảng symbol, module giới hạn phạm vi đọc trong vùng nhớ và `DT_STRSZ`; coi các độ lệch trong MOD0 là số có dấu.

### Danh sách hook

| Hàm SDK | Cách xử lý |
|---|---|
| `nn::oe::GetOperationMode()` | Nếu mailbox chỉ định giá trị thì trả về giá trị đó (0 cầm tay, 1 dock); nếu không thì gọi hàm gốc. |
| `nn::oe::GetPerformanceMode()` | Tương tự (0 Normal, 1 Boost). Stellar Blade dùng hàm này để chọn chất lượng hình ảnh. |
| `nn::oe::TryPopNotificationMessage(u32*)` | Nếu số thứ tự trong mailbox mới hơn số thứ tự tương ứng với các thông báo đã gửi gần nhất, lần lượt trả về 30 và 31 trước, sau đó mới gọi hàm gốc. |
| `nn::oe::PopNotificationMessage()` | Tương tự. Đây là hàm chặn (blocking), chỉ có thể chèn thông báo ở lần trò chơi gọi tiếp theo; xem phần rủi ro. |
| `nn::apm::GetPerformanceMode()` | Nếu trò chơi có import hàm này: xử lý như phiên bản `nn::oe`. |
| `nn::oe::SetOperationModeChangedNotificationEnabled(bool)`, `SetPerformanceModeChangedNotificationEnabled(bool)` | Ghi nhớ cài đặt của trò chơi rồi gọi hàm gốc. Không chèn thông báo mà trò chơi đã tắt. |

Không hook `GetDefaultDisplayResolution` và `GetCurrentGraphicsScale`: chưa xác nhận chữ ký hàm; đoán sai sẽ làm trò chơi crash.

Chỉ sửa slot được **import**: không đụng đến symbol do module này định nghĩa (tham chiếu của chính SDK). Khi gọi hàm gốc, dùng weak import của module này, không đọc slot đã sửa, nên không bị ảnh hưởng bởi lazy binding của rtld.

Các hàm hook chỉ đọc mailbox, không gọi IPC, không cấp phát bộ nhớ và không dùng khóa đồng bộ. Trò chơi có thể gọi các hàm này trong từng khung hình.

### Mailbox

Cấu trúc cố định nằm trong `.data` của module. Backend dùng `kaihenWriteApplicationMemory` để ghi, không qua IPC, nên độ trễ chuyển đổi tối đa bằng một chu kỳ lấy mẫu.

```c
typedef struct {
    u32 seq;          // Tăng một mỗi lần thay đổi
    u8 report_op;     // 0xFF = giá trị gốc, 0 cầm tay, 1 dock
    u8 report_perf;   // 0xFF = giá trị gốc, 0 Normal, 1 Boost
    u8 notify;        // Chèn 30, 31 khi số thứ tự thay đổi
    u8 reserved;
} DockPerfMailboxCommand;   // 8 byte, tại offset 8 của mailbox

typedef struct {
    u32 magic;        // 'DKPF'
    u16 version, size;
    DockPerfMailboxCommand command;   // Backend ghi
    // Các trường bên dưới do module ghi, backend đọc và đưa vào log
    u32 calls[7];                     // Số lần gọi của từng hook
    s32 real_op, real_perf;           // Giá trị gốc hệ thống trả về lần cuối, -1 = chưa gọi
    u32 delivered_seq;                // Số thứ tự của lệnh mà các thông báo tương ứng đã được chèn
    u32 injected;                     // Số thông báo đã chèn
    u32 op_notify, perf_notify;       // Trạng thái bật/tắt thông báo do trò chơi thiết lập gần nhất, 0xFF = chưa đặt
} DockPerfMailbox;
```

Lệnh có kích thước 8 byte và được căn chỉnh theo biên 8 byte: backend ghi toàn bộ trong một lần, module đọc bằng một phép đọc 64 bit duy nhất, nhờ đó tránh đọc phải dữ liệu đang được ghi dở. Phản hồi đăng ký có lệnh và số thứ tự ban đầu, do đó module báo cáo đúng chế độ ngay khi khởi tạo.

## Thành phần ba: Frontend `dockperf-ui`

### Lựa chọn công nghệ

Dùng giao diện console dạng văn bản của libnx (`consoleInit`) cùng menu điều khiển bằng nút bấm để giảm số lượng phụ thuộc; được ounce-devkit hỗ trợ. Phông chữ của console chỉ hỗ trợ các ký tự ASCII nên giao diện dùng tiếng Anh, tên trò chơi chỉ giữ ký tự ASCII. Muốn hiển thị chữ Hán hoặc các ký tự ngoài ASCII khác thì phải đổi sang giao diện framebuffer có bộ kết xuất phông chữ (ví dụ dùng `pl` để đọc phông chữ dùng chung của hệ thống, nếu homebrew trên Switch 2 dùng được). Tính năng này được đưa vào kế hoạch phát triển sau.

### Màn hình

| Màn hình | Nội dung |
|---|---|
| Status | Phiên bản backend, nguồn điện, trò chơi đang ở tiền cảnh, các giá trị xung nhịp đọc được, nhiệt độ, trạng thái khóa và module. |
| Default settings | Chế độ, xung nhịp và `notify` trong `[default]`. Hầu hết người dùng chỉ cần chỉnh trang này. |
| Games | Các trò chơi đã chơi (`dockperf-seen.ini`), trò chơi được chạy gần đây nhất ở trên cùng; tên được tra theo phần “Nhận diện trò chơi”. |
| Trang trò chơi | Với mỗi trường, chọn “default” hoặc giá trị tùy chỉnh: chế độ (system / docked / handheld), xung nhịp CPU/GPU/bộ nhớ, `notify`; đồng thời chọn có đưa trò chơi vào whitelist hay không. Chỉ cung cấp các giá trị xung nhịp đã đọc được trên máy thật (CPU 1523.2 hoặc 1702.4 MHz; GPU 1007.25 MHz; bộ nhớ 3200 MHz) hoặc `system`, để khi khóa xung nhịp, phép kiểm tra bằng cách đọc lại xác nhận đúng giá trị đã ghi. |
| Module and whitelist | Kiểm tra `bin/attach/subsdk` có phải module của phiên bản này không (so sánh build ID), cài đặt, khôi phục module kaiHEN; bật/tắt whitelist theo từng trò chơi; danh sách lấy từ các trò chơi đã được đưa vào whitelist, các trò chơi đã chơi, các trò chơi đã cài đặt và các host KaiVesper. Không có tùy chọn bật/tắt toàn cục; chỉ hiển thị cảnh báo khi attach toàn cục đang bật. |
| Log | Các dòng cuối của log. |

Frontend chỉ sửa cài đặt qua IPC; backend là thành phần duy nhất ghi tệp cấu hình. Khi backend không chạy, frontend sửa trực tiếp `dockperf.ini`. Nếu phiên bản giao thức của backend không khớp với frontend, frontend chỉ đọc, không ghi.

## Xác minh trên máy thật

Lần kiểm thử đầu tiên trên máy thật đã dùng `[test] hook = log` để xác minh các hạng mục sau (S1–S6); phương án dự phòng của từng mục đã được tích hợp sẵn và có thể chọn bằng cài đặt.

| # | Hạng mục xác minh | Phương án dự phòng |
|---|---|---|
| S1 | Module thay `bin/attach/subsdk` được nạp vào trò chơi và khởi tạo; cần kiểm tra cả trò chơi KaiVesper nạp lẫn trò chơi khởi chạy bình thường. | Chuyển sang `exefs/subsdk9` riêng cho từng trò chơi; nếu vẫn không được thì kiểm tra LayeredFS hoặc chuyển sang IPS32. |
| S2 | Module mở được `ldr:ro`, lấy được HEN session và kết nối backend bằng `henOpenPlugin`. Trong KaiVesper, quyền đến từ `main.npdm` của host, vì vậy phải kiểm tra với host thực tế. | Backend tìm mailbox trong bộ nhớ trò chơi dựa vào giá trị magic, không cần đăng ký qua IPC (chỉ cần đổi module). |
| S3 | Jump slot của `main` có thể ghi và không bị lazy binding của rtld ghi đè. | `hook_method = code`. |
| S4 | Backend đọc và ghi được mailbox bằng `ro:dmnt`. | `mailbox = poll`. |
| S5 | Build ID của `main` tra được bằng `ldr:dmnt` khớp với header của `exefs/main` trong bản dump của trò chơi (offset 0x40), và vẫn khớp khi đổi host. | `identify = module`. |
| S6 | Giá trị gốc của `GetOperationMode`, `GetPerformanceMode` khi ở chế độ cầm tay, cắm nguồn và dock, cùng số lần gọi của từng hook. | Chỉ ghi nhận số liệu. |

Chạy Stellar Blade bằng KaiVesper, không cài mod chất lượng hình ảnh; khi chơi cầm tay có cắm nguồn, trò chơi áp dụng cấu hình chất lượng hình ảnh chế độ dock. Rút nguồn thì trò chơi chuyển về chất lượng hình ảnh cầm tay, cắm nguồn lại thì trở về chất lượng hình ảnh chế độ dock. Đã kiểm thử khóa xung nhịp trong 19 phút, nhiệt độ cao nhất 49.6 °C; chưa kiểm thử chơi lâu hơn. Xem các bước kiểm thử trong [TESTING.md](TESTING.md).

## Việc có thể làm sau (cần xác minh riêng)

- **Hotkey trong trò chơi**: module hook `nn::hid::GetNpadState`, phát hiện tổ hợp phím rồi thông báo backend chuyển chế độ. Đây là cách duy nhất để thay đổi cài đặt khi trò chơi đang chạy vì NRO không thể chạy đồng thời với trò chơi.
- **Đo tốc độ khung hình**: module hook `nn::vi::GetLatestFrameNumber` hoặc `ListFrameHistory` để tính tốc độ khung hình, báo cáo cho backend ghi vào log, bổ sung dữ liệu tốc độ khung hình hiện chưa đo được.
- **Danh sách tương thích**: công cụ trên PC quét bảng import của trò chơi, liệt kê các hàm liên quan đến chế độ mà trò chơi dùng và dự đoán module có hiệu quả hay không.
- **Chống dao động trạng thái nguồn điện**: chỉ chuyển đổi sau khi trạng thái nguồn điện ổn định khoảng 2 giây, tránh chuyển đổi liên tục khi tiếp xúc kém.
- **Frontend**: trang cài đặt toàn cục và giao diện framebuffer có thể hiển thị ký tự ngoài ASCII.

## Rủi ro

| Rủi ro | Ảnh hưởng | Biện pháp |
|---|---|---|
| Trò chơi đổi cách điều khiển hoặc giao diện ở chế độ dock (ví dụ không nhận Joy-Con gắn vào máy, tắt cảm ứng). | Không thể điều khiển sau khi ghi đè. | Kiểm thử từng trò chơi; đặt `mode = system` để khôi phục. |
| Trò chơi chờ bằng lệnh gọi chặn `PopNotificationMessage` hoặc chờ sự kiện thông báo thay vì thăm dò (polling). | Chuyển đổi khi đang chạy không có hiệu lực ngay. | Đặt `notify = 0` cho trò chơi đó để chỉ có hiệu lực lúc khởi chạy. |
| Trò chơi chỉ đọc chế độ một lần lúc khởi chạy. | Sau khi rút nguồn, trò chơi vẫn giữ chất lượng hình ảnh chế độ dock nhưng xung nhịp đã giảm. | Khuyến nghị chơi trò chơi này khi cắm nguồn, hoặc chấp nhận tốc độ khung hình thấp hơn khi rút nguồn. |
| `GetCurrentGraphicsScale` là API mới của Switch 2, chưa rõ ý nghĩa. | Một số trò chơi có thể dùng hàm này để quyết định độ phân giải. | Không hook. Nếu chất lượng hình ảnh không đổi sau khi ghi đè ở một trò chơi nào đó, hãy dịch ngược đoạn mã sử dụng hàm đó trong trò chơi. |
| Module lỗi sẽ làm trò chơi crash. | Chỉ ảnh hưởng đến trò chơi trong whitelist. Trò chơi dùng để khởi chạy Kaihen sẽ crash nếu nạp module (đã xảy ra với Civilization của CivSwitchFS). | Dùng whitelist, giữ `attach = 0` toàn cục, không thêm trò chơi khởi chạy Kaihen. Module chỉ sửa jump slot, hook không gọi IPC; nếu backend hoặc HEN không chạy, hoặc cài đặt là `system`, thì không cài hook. Có thể bỏ riêng trò chơi khỏi whitelist; muốn khôi phục toàn bộ chỉ cần trả lại module kaiHEN. |
| Cập nhật kaiHEN hoặc dựng lại kaiHEN cho KaiVesper sẽ ghi đè `bin/attach/subsdk`. | Ghi đè chất lượng hình ảnh mất tác dụng, xung nhịp vẫn được điều chỉnh. | Frontend so sánh build ID và nhắc cài đặt lại. |
| Mặc định mọi trò chơi đều dùng `docked`. | Một số trò chơi có thể gặp lỗi ở chế độ dock. | Giá trị mặc định sau lần cài đầu tiên là `system`; sau khi bật, dùng ngoại lệ từng trò chơi để loại trừ trò chơi có vấn đề. |
| Host của KaiVesper thiếu quyền `ldr:ro`. | Module không kết nối được backend, ghi đè chất lượng hình ảnh không có tác dụng nhưng xung nhịp vẫn được điều chỉnh. | Xác minh bằng host thực tế; đổi sang host có đầy đủ quyền (trang Hosts của KaiVesper sẽ đánh dấu). |
| Phiên bản giao thức frontend và backend không khớp. | Cài đặt có thể không chính xác. | `GetVersion` và mailbox đều có số phiên bản; nếu không khớp, frontend chỉ đọc, không ghi. |
| Duy trì xung nhịp chế độ dock trong thời gian dài khi chơi cầm tay và cắm nguồn. | Nhiệt độ, nguồn điện. | Cơ chế bảo vệ quá nhiệt; đã kiểm thử 19 phút với nhiệt độ cao nhất 49.6 °C, chưa kiểm thử lâu hơn. |
