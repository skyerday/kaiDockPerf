// The overlay's texts, in English and Traditional Chinese.
#pragma once

struct Text {
    const char *no_game, *by_dockperf, *by_system;
    const char *console_docked, *console_handheld, *console_unknown, *plugged, *battery;
    const char *settings, *game_mode, *no_game_value, *state;
    const char *modes[3]; // DockPerfMode
    const char *on, *off;
    const char *hold, *holding, *not_holding, *hot, *failed;
    const char *memory, *temperature, *module, *module_on, *module_off, *module_system, *module_no_hooks;
    const char *reasons[9]; // DockPerfReason
    const char *stopped, *stopped_hint, *no_hen, *outdated, *outdated_hint;
    const char *start, *starting, *start_failed, *save_failed;
};

inline constexpr Text text_en = {
    .no_game = "No game is running",
    .by_dockperf = "Set by DockPerf",
    .by_system = "The console's own mode",
    .console_docked = "Console: in the dock",
    .console_handheld = "Console: handheld",
    .console_unknown = "Console: unknown",
    .plugged = "plugged in",
    .battery = "on battery",
    .settings = "Settings",
    .game_mode = "This game's mode",
    .no_game_value = "No game",
    .state = "Status",
    .modes = { "System", "Docked", "Handheld" },
    .on = "On",
    .off = "Off",
    .hold = "Docked clocks",
    .holding = "Held",
    .not_holding = "Not held",
    .hot = "Too hot",
    .failed = "Failed",
    .memory = "Memory",
    .temperature = "SoC temperature",
    .module = "Game module",
    .module_on = "Active",
    .module_off = "Not loaded",
    .module_system = "Loaded, idle",
    .module_no_hooks = "Not supported",
    .reasons = {
        "",
        "DockPerf is turned off",
        "Module not loaded: restart the game",
        "Restart the game to apply",
        "This game never asks for its mode",
        "Too hot: back to handheld",
        "Could not raise the clocks",
        "Plug in the charger for docked",
        "Applying...",
    },
    .stopped = "DockPerf is not running",
    .stopped_hint = "Start it below",
    .no_hen = "kaiHEN did not answer",
    .outdated = "Update DockPerf's plugin",
    .outdated_hint = "dockperf.nso does not match this overlay",
    .start = "Start DockPerf",
    .starting = "Starting...",
    .start_failed = "Could not start",
    .save_failed = "Could not save",
};

inline constexpr Text text_zh_tw = {
    .no_game = "沒有執行中的遊戲",
    .by_dockperf = "由 DockPerf 指定",
    .by_system = "主機的實際模式",
    .console_docked = "主機：在底座上",
    .console_handheld = "主機：手持",
    .console_unknown = "主機：未知",
    .plugged = "已接電源",
    .battery = "使用電池",
    .settings = "設定",
    .game_mode = "此遊戲的模式",
    .no_game_value = "沒有遊戲",
    .state = "狀態",
    .modes = { "系統", "Docked", "Handheld" },
    .on = "開啟",
    .off = "關閉",
    .hold = "效能提升",
    .holding = "作用中",
    .not_holding = "未作用",
    .hot = "溫度過高",
    .failed = "失敗",
    .memory = "記憶體",
    .temperature = "SoC 溫度",
    .module = "遊戲模組",
    .module_on = "作用中",
    .module_off = "未載入",
    .module_system = "已載入，未啟用",
    .module_no_hooks = "不支援",
    .reasons = {
        "",
        "DockPerf 已關閉",
        "模組未載入，請重開遊戲",
        "需重開遊戲才會生效",
        "此遊戲不會查詢模式",
        "溫度過高，已改回手持",
        "無法提升時脈",
        "接上電源才會是 Docked",
        "套用中…",
    },
    .stopped = "DockPerf 沒有執行",
    .stopped_hint = "可以在下方啟動",
    .no_hen = "無法連到 kaiHEN",
    .outdated = "請更新 DockPerf 外掛",
    .outdated_hint = "dockperf.nso 與這個 overlay 版本不合",
    .start = "啟動 DockPerf",
    .starting = "啟動中…",
    .start_failed = "無法啟動",
    .save_failed = "無法儲存",
};
