// Ids.h - Steuerelement- und Befehls-IDs
#pragma once

enum ControlId : int {
    IDC_LABEL = -1,

    // Wertefelder links (Gruppe "Position")
    IDC_VAL_LAT = 1001,
    IDC_VAL_LON,
    IDC_VAL_ALT,
    IDC_VAL_ACC,
    IDC_VAL_SPEED,
    IDC_VAL_HEADING,
    IDC_VAL_TIME,
    IDC_VAL_AGE,

    // Wertefelder rechts (Gruppe "Status und Quelle")
    IDC_VAL_STATUS = 1011,
    IDC_VAL_FIXCLASS,
    IDC_VAL_SOURCE,
    IDC_VAL_DOP,
    IDC_VAL_ACCESS,
    IDC_VAL_COUNT,

    IDC_CMB_INTERVAL = 1021,
    IDC_CHK_STRICT,

    IDC_LIST_HW = 1030,
    IDC_EDIT_LOG,
    IDC_STATUSBAR,

    // Befehle (Schaltflaechen, Menues, Tastenkuerzel)
    CMD_START = 1100,
    CMD_STOP,
    CMD_ONCE,
    CMD_CSV,
    CMD_GPX,
    CMD_RESCAN,
    CMD_CLEAR_TRACK,
    CMD_CLEAR_LOG,
    CMD_EXIT,
    CMD_THEME_XP,
    CMD_THEME_WIN7,
    CMD_THEME_CLASSIC,
    CMD_LOC_SETTINGS,
    CMD_ABOUT
};

constexpr int kFirstValueId = IDC_VAL_LAT;
constexpr int kLastValueId = IDC_VAL_COUNT;
