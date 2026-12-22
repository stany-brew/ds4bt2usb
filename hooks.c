#include "ds4_proxy.h"
#include "ds4_protocol.h"
#include <setupapi.h>
#include <string.h>
#include <stdlib.h>

/* ---- ABI-exact HID structs (avoids MinGW vs MSVC <hidsdi.h> path quirks) ---- */
typedef struct _DS4_HIDD_ATTRIBUTES {
    ULONG  Size;
    USHORT VendorID;
    USHORT ProductID;
    USHORT VersionNumber;
} DS4_HIDD_ATTRIBUTES, *PDS4_HIDD_ATTRIBUTES;

typedef struct _DS4_HIDP_CAPS {
    USHORT Usage;
    USHORT UsagePage;
    USHORT InputReportByteLength;
    USHORT OutputReportByteLength;
    USHORT FeatureReportByteLength;
    USHORT Reserved[17];
    USHORT NumberLinkCollectionNodes;
    USHORT NumberInputButtonCaps;
    USHORT NumberInputValueCaps;
    USHORT NumberInputDataIndices;
    USHORT NumberOutputButtonCaps;
    USHORT NumberOutputValueCaps;
    USHORT NumberOutputDataIndices;
    USHORT NumberFeatureButtonCaps;
    USHORT NumberFeatureValueCaps;
    USHORT NumberFeatureDataIndices;
} DS4_HIDP_CAPS, *PDS4_HIDP_CAPS;

#define DS4_HIDP_STATUS_SUCCESS ((LONG)0x00110000)

typedef BOOLEAN (WINAPI *PFN_HidD_GetAttributes)(HANDLE, PDS4_HIDD_ATTRIBUTES);
typedef LONG    (WINAPI *PFN_HidP_GetCaps)(PVOID, PDS4_HIDP_CAPS);
typedef LONG    (WINAPI *PFN_HidP_GetValueCaps)(int, PVOID, PUSHORT, PVOID);
typedef BOOLEAN (WINAPI *PFN_HidD_GetFeature)(HANDLE, PVOID, ULONG);
typedef BOOLEAN (WINAPI *PFN_HidD_SetFeature)(HANDLE, PVOID, ULONG);
typedef BOOLEAN (WINAPI *PFN_HidD_GetInputReport)(HANDLE, PVOID, ULONG);
typedef BOOLEAN (WINAPI *PFN_HidD_SetOutputReport)(HANDLE, PVOID, ULONG);
typedef BOOLEAN (WINAPI *PFN_HidD_GetProductString)(HANDLE, PVOID, ULONG);
typedef BOOLEAN (WINAPI *PFN_HidD_GetManufacturerString)(HANDLE, PVOID, ULONG);
typedef BOOLEAN (WINAPI *PFN_HidD_GetSerialNumberString)(HANDLE, PVOID, ULONG);

typedef BOOL    (WINAPI *PFN_SetupDiGetDeviceInterfaceDetailW)(HDEVINFO, PSP_DEVICE_INTERFACE_DATA, PSP_DEVICE_INTERFACE_DETAIL_DATA_W, DWORD, PDWORD, PSP_DEVINFO_DATA);
typedef BOOL    (WINAPI *PFN_SetupDiGetDeviceInterfaceDetailA)(HDEVINFO, PSP_DEVICE_INTERFACE_DATA, PSP_DEVICE_INTERFACE_DETAIL_DATA_A, DWORD, PDWORD, PSP_DEVINFO_DATA);
typedef BOOL    (WINAPI *PFN_SetupDiGetDeviceRegistryPropertyW)(HDEVINFO, PSP_DEVINFO_DATA, DWORD, PDWORD, PBYTE, DWORD, PDWORD);

typedef HANDLE  (WINAPI *PFN_CreateFileW)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef HANDLE  (WINAPI *PFN_CreateFileA)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef BOOL    (WINAPI *PFN_ReadFile)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
typedef BOOL    (WINAPI *PFN_WriteFile)(HANDLE, LPCVOID, DWORD, LPDWORD, LPOVERLAPPED);
typedef BOOL    (WINAPI *PFN_CloseHandle)(HANDLE);
typedef BOOL    (WINAPI *PFN_GetOverlappedResult)(HANDLE, LPOVERLAPPED, LPDWORD, BOOL);
typedef BOOL    (WINAPI *PFN_GetOverlappedResultEx)(HANDLE, LPOVERLAPPED, LPDWORD, DWORD, BOOL);
typedef BOOL    (WINAPI *PFN_CancelIo)(HANDLE);
typedef BOOL    (WINAPI *PFN_CancelIoEx)(HANDLE, LPOVERLAPPED);
typedef FARPROC (WINAPI *PFN_GetProcAddress)(HMODULE, LPCSTR);
typedef HMODULE (WINAPI *PFN_LoadLibraryA)(LPCSTR);
typedef HMODULE (WINAPI *PFN_LoadLibraryW)(LPCWSTR);
typedef HMODULE (WINAPI *PFN_LoadLibraryExA)(LPCSTR, HANDLE, DWORD);
typedef HMODULE (WINAPI *PFN_LoadLibraryExW)(LPCWSTR, HANDLE, DWORD);

/* ---- Original function pointers ---- */
static PFN_HidD_GetAttributes                orig_HidD_GetAttributes;
static PFN_HidP_GetCaps                      orig_HidP_GetCaps;
static PFN_HidP_GetValueCaps                 orig_HidP_GetValueCaps;
static PFN_HidD_GetFeature                   orig_HidD_GetFeature;
static PFN_HidD_SetFeature                   orig_HidD_SetFeature;
static PFN_HidD_GetInputReport               orig_HidD_GetInputReport;
static PFN_HidD_SetOutputReport              orig_HidD_SetOutputReport;
static PFN_HidD_GetProductString             orig_HidD_GetProductString;
static PFN_HidD_GetManufacturerString        orig_HidD_GetManufacturerString;
static PFN_HidD_GetSerialNumberString        orig_HidD_GetSerialNumberString;
static PFN_SetupDiGetDeviceInterfaceDetailW  orig_SetupDiGetDeviceInterfaceDetailW;
static PFN_SetupDiGetDeviceInterfaceDetailA  orig_SetupDiGetDeviceInterfaceDetailA;
static PFN_SetupDiGetDeviceRegistryPropertyW orig_SetupDiGetDeviceRegistryPropertyW;
static PVOID                                 g_ldr_cookie = NULL;
static PFN_CreateFileW                       orig_CreateFileW;
static PFN_CreateFileA                       orig_CreateFileA;
static PFN_ReadFile                          orig_ReadFile;
static PFN_WriteFile                         orig_WriteFile;
static PFN_CloseHandle                       orig_CloseHandle;
static PFN_GetOverlappedResult               orig_GetOverlappedResult;
static PFN_GetOverlappedResultEx             orig_GetOverlappedResultEx;
static PFN_CancelIo                          orig_CancelIo;
static PFN_CancelIoEx                        orig_CancelIoEx;
static PFN_GetProcAddress                    orig_GetProcAddress;
static PFN_LoadLibraryA                      orig_LoadLibraryA;
static PFN_LoadLibraryW                      orig_LoadLibraryW;
static PFN_LoadLibraryExA                    orig_LoadLibraryExA;
static PFN_LoadLibraryExW                    orig_LoadLibraryExW;

/* ---- Path spoofing map ---- */
#define MAX_PATH_MAP 32
typedef struct ds4_path_entry_s {
    WCHAR spoofed[512];
    WCHAR real[512];
    bool  used;
} ds4_path_entry_t;

static CRITICAL_SECTION g_path_cs;
static ds4_path_entry_t g_path_map[MAX_PATH_MAP];

/* ---- Active DS4 BT device slots ---- */
#define MAX_DS4_DEVICES 8
typedef struct ds4_device_s {
    bool             active;
    HANDLE           handle;
    USHORT           vendor_id;
    USHORT           product_id;
    bool             is_dualsense;
    uint8_t          ds5_out_seq;
    bool             is_overlapped;
    DWORD            real_input_len;
    DWORD            real_output_len;

    uint8_t          cached_calib_usb[37];
    bool             has_cached_calib;

    CRITICAL_SECTION io_cs;
    HANDLE           reader_thread;
    HANDLE           stop_event;
    HANDLE           data_event;      /* auto-reset for sync reads */
    HANDLE           ov_done_event;   /* manual-reset for pending overlapped */

    uint8_t          latest_usb[DS4_USB_INPUT_LEN];
    bool             has_fresh;
    uint32_t         rx_count;
    uint32_t         tx_count;
    uint32_t         tx_rumble_logs;

    LPOVERLAPPED     pending_ov;
    uint8_t         *pending_buf;
    DWORD            pending_len;
} ds4_device_t;

static CRITICAL_SECTION g_dev_cs;
static ds4_device_t     g_devices[MAX_DS4_DEVICES];
static volatile LONG    g_active_count = 0;

/* ---- Small wide-string helpers (case-insensitive, CRT-light) ---- */
static WCHAR w_lower(WCHAR c) {
    return (c >= L'A' && c <= L'Z') ? (WCHAR)(c + 32) : c;
}

static const WCHAR *w_strstr_i(const WCHAR *hay, const WCHAR *needle) {
    if (!hay || !needle || !*needle) return NULL;
    for (const WCHAR *p = hay; *p; p++) {
        const WCHAR *a = p;
        const WCHAR *b = needle;
        while (*a && *b && w_lower(*a) == w_lower(*b)) { a++; b++; }
        if (!*b) return p;
    }
    return NULL;
}

static void w_replace_i_same_len(WCHAR *str, const WCHAR *from, const WCHAR *to) {
    size_t flen = lstrlenW(from);
    WCHAR *p;
    while ((p = (WCHAR *)w_strstr_i(str, from)) != NULL) {
        memcpy(p, to, flen * sizeof(WCHAR));
        str = p + flen;
    }
}

static bool is_ds4_bt_path_w(const WCHAR *path) {
    if (!path) return false;
    bool has_sony = (w_strstr_i(path, L"vid_054c") != NULL) ||
                    (w_strstr_i(path, L"vid&0002054c") != NULL) ||
                    (w_strstr_i(path, L"vid&054c") != NULL);
    bool has_pid  = (w_strstr_i(path, L"pid_05c4") != NULL) ||
                    (w_strstr_i(path, L"pid_09cc") != NULL) ||
                    (w_strstr_i(path, L"pid_0ce6") != NULL) ||
                    (w_strstr_i(path, L"pid_0df2") != NULL) ||
                    (w_strstr_i(path, L"pid&05c4") != NULL) ||
                    (w_strstr_i(path, L"pid&09cc") != NULL) ||
                    (w_strstr_i(path, L"pid&0ce6") != NULL) ||
                    (w_strstr_i(path, L"pid&0df2") != NULL);
    bool is_bt    = (w_strstr_i(path, L"bthenum") != NULL) ||
                    (w_strstr_i(path, L"bthhid") != NULL) ||
                    (w_strstr_i(path, L"00001124-0000-1000-8000-00805f9b34fb") != NULL) ||
                    (w_strstr_i(path, L"00001124") != NULL);
    return has_sony && has_pid && is_bt;
}

static bool path_mentions_sony(const WCHAR *path) {
    return path && (w_strstr_i(path, L"054c") != NULL);
}

static void apply_bt_path_spoof_w(WCHAR *str) {
    /* Same-length substitutions preserve caller buffer sizes and RequiredSize. */
    w_replace_i_same_len(str, L"bthenum", L"usbenum");
    w_replace_i_same_len(str, L"bthhid",  L"usbhid");
    w_replace_i_same_len(str,
        L"00001124-0000-1000-8000-00805f9b34fb",
        L"00000000-0000-0000-0000-000000000000");
    w_replace_i_same_len(str, L"vid&0002054c_pid&09cc", L"vid_054c&pid_09cc&usb");
    w_replace_i_same_len(str, L"vid&0002054c_pid&05c4", L"vid_054c&pid_05c4&usb");
    w_replace_i_same_len(str, L"vid&0002054c_pid&0ce6", L"vid_054c&pid_0ce6&usb");
    w_replace_i_same_len(str, L"vid&0002054c_pid&0df2", L"vid_054c&pid_0df2&usb");
}

static bool register_spoof_path_w(const WCHAR *real_path, WCHAR *out_spoof, size_t out_chars) {
    if (!g_cfg.spoof_device_path || !is_ds4_bt_path_w(real_path)) return false;

    size_t len = (size_t)lstrlenW(real_path);
    if (len + 1 > out_chars || len + 1 > 512) return false;

    lstrcpyW(out_spoof, real_path);
    apply_bt_path_spoof_w(out_spoof);

    bool is_new = true;
    EnterCriticalSection(&g_path_cs);
    int slot = -1;
    for (int i = 0; i < MAX_PATH_MAP; i++) {
        if (g_path_map[i].used && lstrcmpiW(g_path_map[i].real, real_path) == 0) {
            slot = i;
            is_new = false;
            break;
        }
        if (!g_path_map[i].used && slot < 0) slot = i;
    }
    if (slot >= 0) {
        lstrcpyW(g_path_map[slot].real, real_path);
        lstrcpyW(g_path_map[slot].spoofed, out_spoof);
        g_path_map[slot].used = true;
    }
    LeaveCriticalSection(&g_path_cs);

    if (is_new) {
        ds4_log("Spoofed DS4 BT path: %ls -> %ls", real_path, out_spoof);
    }
    return true;
}

static bool resolve_real_path_w(const WCHAR *in_path, WCHAR *out_real, size_t out_chars) {
    if (!in_path) return false;
    bool found = false;
    EnterCriticalSection(&g_path_cs);
    for (int i = 0; i < MAX_PATH_MAP; i++) {
        if (g_path_map[i].used && lstrcmpiW(g_path_map[i].spoofed, in_path) == 0) {
            if ((size_t)lstrlenW(g_path_map[i].real) + 1 <= out_chars) {
                lstrcpyW(out_real, g_path_map[i].real);
                found = true;
            }
            break;
        }
    }
    LeaveCriticalSection(&g_path_cs);
    return found;
}

/* ---- Device lookup ---- */
static ds4_device_t *find_device(HANDLE h) {
    if (!h || h == INVALID_HANDLE_VALUE || g_active_count == 0) return NULL;
    ds4_device_t *res = NULL;
    EnterCriticalSection(&g_dev_cs);
    for (int i = 0; i < MAX_DS4_DEVICES; i++) {
        if (g_devices[i].active && g_devices[i].handle == h) {
            res = &g_devices[i];
            break;
        }
    }
    LeaveCriticalSection(&g_dev_cs);
    return res;
}

/* ---- Send a 78-byte BT output report reliably ---- */
static bool send_bt_output_report(ds4_device_t *dev, const uint8_t bt_out[DS4_BT_OUTPUT_LEN]) {
    DWORD written = 0;
    BOOL ok = FALSE;

    if (dev->is_overlapped) {
        OVERLAPPED ov;
        ZeroMemory(&ov, sizeof(ov));
        ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (ov.hEvent) {
            ok = orig_WriteFile(dev->handle, bt_out, DS4_BT_OUTPUT_LEN, &written, &ov);
            if (!ok && GetLastError() == ERROR_IO_PENDING) {
                if (WaitForSingleObject(ov.hEvent, 250) == WAIT_OBJECT_0) {
                    ok = orig_GetOverlappedResult(dev->handle, &ov, &written, FALSE);
                } else if (orig_CancelIoEx) {
                    orig_CancelIoEx(dev->handle, &ov);
                }
            }
            orig_CloseHandle(ov.hEvent);
        }
    } else {
        ok = orig_WriteFile(dev->handle, bt_out, DS4_BT_OUTPUT_LEN, &written, NULL);
    }

    if (!ok && orig_HidD_SetOutputReport) {
        ok = orig_HidD_SetOutputReport(dev->handle, (PVOID)bt_out, DS4_BT_OUTPUT_LEN);
    }

    if (ok) {
        dev->tx_count++;
        bool has_rumble = dev->is_dualsense
            ? (bt_out[5] != 0 || bt_out[6] != 0)
            : (bt_out[6] != 0 || bt_out[7] != 0);
        if (dev->tx_count <= 5 || (has_rumble && dev->tx_rumble_logs < 10)) {
            if (has_rumble) dev->tx_rumble_logs++;
            if (dev->is_dualsense) {
                ds4_log("TX DS5 BT 0x31 #%u (seq=0x%02X f0=0x%02X f1=0x%02X R=%u L=%u RGB=%u,%u,%u)",
                    dev->tx_count, bt_out[1], bt_out[3], bt_out[4], bt_out[5], bt_out[6],
                    bt_out[47], bt_out[48], bt_out[49]);
            } else {
                ds4_log("TX BT 0x11 #%u (hw=0x%02X f0=0x%02X f1=0x%02X R=%u L=%u RGB=%u,%u,%u)",
                    dev->tx_count, bt_out[1], bt_out[3], bt_out[4], bt_out[6], bt_out[7],
                    bt_out[8], bt_out[9], bt_out[10]);
            }
        }
    } else {
        ds4_log("TX BT 0x%02X failed, err=%lu", bt_out[0], GetLastError());
    }
    return ok ? true : false;
}

/* ---- Background reader thread (reads BT 0x11 / 0x01 into internal 547-byte buffer) ---- */
static DWORD WINAPI ds4_reader_thread(LPVOID param) {
    ds4_device_t *dev = (ds4_device_t *)param;
    DWORD buf_size = dev->is_dualsense
        ? DS4_BT_INPUT_FULL_LEN
        : (dev->real_input_len > DS4_BT_MAX_REPORT_LEN ? dev->real_input_len : DS4_BT_MAX_REPORT_LEN);
    uint8_t *raw = (uint8_t *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, buf_size);
    if (!raw) return 1;

    HANDLE read_evt = NULL;
    if (dev->is_overlapped) {
        read_evt = CreateEventW(NULL, TRUE, FALSE, NULL);
    }

    ds4_log("Reader thread started for handle=%p (buf=%lu overlapped=%d)",
            dev->handle, buf_size, dev->is_overlapped ? 1 : 0);

    while (WaitForSingleObject(dev->stop_event, 0) != WAIT_OBJECT_0) {
        DWORD got = 0;
        BOOL ok = FALSE;

        if (dev->is_overlapped && read_evt) {
            ResetEvent(read_evt);
            OVERLAPPED ov;
            ZeroMemory(&ov, sizeof(ov));
            ov.hEvent = read_evt;
            ok = orig_ReadFile(dev->handle, raw, buf_size, &got, &ov);
            if (!ok) {
                DWORD err = GetLastError();
                if (err == ERROR_IO_PENDING) {
                    HANDLE waits[2] = { dev->stop_event, read_evt };
                    DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
                    if (wr == WAIT_OBJECT_0) {
                        if (orig_CancelIoEx) orig_CancelIoEx(dev->handle, &ov);
                        break;
                    }
                    if (wr == WAIT_OBJECT_0 + 1) {
                        ok = orig_GetOverlappedResult(dev->handle, &ov, &got, FALSE);
                    }
                } else {
                    ds4_log("BT ReadFile error=%lu, stopping reader", err);
                    break;
                }
            }
        } else {
            ok = orig_ReadFile(dev->handle, raw, buf_size, &got, NULL);
            if (!ok) {
                DWORD err = GetLastError();
                ds4_log("BT ReadFile(sync) error=%lu, stopping reader", err);
                break;
            }
        }

        if (!ok || got == 0) continue;

        /* Optional CRC check for full BT input report (DS4 0x11 or DualSense 0x31) */
        uint8_t full_id = dev->is_dualsense ? DS5_REPORT_BT_INPUT_FULL : DS4_REPORT_BT_INPUT_FULL;
        if (g_cfg.verify_crc && raw[0] == full_id && got >= DS4_BT_INPUT_FULL_LEN) {
            if (!ds4_verify_bt_crc(DS4_BT_CRC_SEED_INPUT, raw, DS4_BT_INPUT_FULL_LEN)) {
                continue;
            }
        }

        uint8_t usb[DS4_USB_INPUT_LEN];
        bool converted = dev->is_dualsense
            ? ds5_bt_input_to_usb(raw, got, usb)
            : ds4_bt_input_to_usb(raw, got, usb);
        if (!converted) continue;

        EnterCriticalSection(&dev->io_cs);
        memcpy(dev->latest_usb, usb, DS4_USB_INPUT_LEN);
        dev->has_fresh = true;
        dev->rx_count++;
        uint32_t rxn = dev->rx_count;

        if (dev->pending_ov != NULL && dev->pending_buf != NULL) {
            DWORD copy_len = dev->pending_len < DS4_USB_INPUT_LEN ? dev->pending_len : DS4_USB_INPUT_LEN;
            memcpy(dev->pending_buf, usb, copy_len);
            dev->pending_ov->Internal = 0; /* STATUS_SUCCESS */
            dev->pending_ov->InternalHigh = copy_len;
            HANDLE user_evt = dev->pending_ov->hEvent;
            dev->pending_ov = NULL;
            dev->pending_buf = NULL;
            dev->pending_len = 0;
            dev->has_fresh = false;
            SetEvent(dev->ov_done_event);
            if (user_evt) SetEvent(user_evt);
        } else {
            SetEvent(dev->data_event);
        }
        LeaveCriticalSection(&dev->io_cs);

        if (rxn == 1) {
            ds4_log("First RX report translated: BT id=0x%02X len=%lu -> USB 0x01 64B", raw[0], got);
        }
    }

    if (read_evt) orig_CloseHandle(read_evt);
    HeapFree(GetProcessHeap(), 0, raw);
    ds4_log("Reader thread exited for handle=%p", dev->handle);
    return 0;
}

static void ensure_hid_orig(void) {
    HMODULE hHid = GetModuleHandleW(L"hid.dll");
    if (!hHid || !orig_GetProcAddress) return;
    if (!orig_HidD_GetAttributes)         orig_HidD_GetAttributes         = (PFN_HidD_GetAttributes)orig_GetProcAddress(hHid, "HidD_GetAttributes");
    if (!orig_HidP_GetCaps)               orig_HidP_GetCaps               = (PFN_HidP_GetCaps)orig_GetProcAddress(hHid, "HidP_GetCaps");
    if (!orig_HidP_GetValueCaps)          orig_HidP_GetValueCaps          = (PFN_HidP_GetValueCaps)orig_GetProcAddress(hHid, "HidP_GetValueCaps");
    if (!orig_HidD_GetFeature)            orig_HidD_GetFeature            = (PFN_HidD_GetFeature)orig_GetProcAddress(hHid, "HidD_GetFeature");
    if (!orig_HidD_SetFeature)            orig_HidD_SetFeature            = (PFN_HidD_SetFeature)orig_GetProcAddress(hHid, "HidD_SetFeature");
    if (!orig_HidD_GetInputReport)        orig_HidD_GetInputReport        = (PFN_HidD_GetInputReport)orig_GetProcAddress(hHid, "HidD_GetInputReport");
    if (!orig_HidD_SetOutputReport)       orig_HidD_SetOutputReport       = (PFN_HidD_SetOutputReport)orig_GetProcAddress(hHid, "HidD_SetOutputReport");
    if (!orig_HidD_GetProductString)      orig_HidD_GetProductString      = (PFN_HidD_GetProductString)orig_GetProcAddress(hHid, "HidD_GetProductString");
    if (!orig_HidD_GetManufacturerString) orig_HidD_GetManufacturerString = (PFN_HidD_GetManufacturerString)orig_GetProcAddress(hHid, "HidD_GetManufacturerString");
    if (!orig_HidD_GetSerialNumberString) orig_HidD_GetSerialNumberString = (PFN_HidD_GetSerialNumberString)orig_GetProcAddress(hHid, "HidD_GetSerialNumberString");
}

/* ---- Register newly opened DS4 BT handle ---- */
static void try_track_ds4_handle(HANDLE h, const WCHAR *path, DWORD access, DWORD flags) {
    if (!h || h == INVALID_HANDLE_VALUE) return;
    ensure_hid_orig();
    if (!orig_HidD_GetAttributes) return;

    DS4_HIDD_ATTRIBUTES attr;
    ZeroMemory(&attr, sizeof(attr));
    attr.Size = sizeof(attr);
    if (!orig_HidD_GetAttributes(h, &attr)) return;
    if (!sony_is_vid_pid(attr.VendorID, attr.ProductID)) return;

    bool is_ds5   = ds5_is_vid_pid(attr.VendorID, attr.ProductID);
    bool looks_bt = is_ds4_bt_path_w(path);
    DWORD in_len = DS4_BT_MAX_REPORT_LEN;
    DWORD out_len = DS4_BT_OUTPUT_LEN;

    if (!looks_bt) {
        ds4_log("Ignoring non-BT Sony handle=%p (VID=%04X PID=%04X access=0x%lX path=%ls)",
                h, attr.VendorID, attr.ProductID, access, path ? path : L"?");
        return;
    }

    bool can_read  = (access & GENERIC_READ) != 0;
    bool can_write = (access & GENERIC_WRITE) != 0;

    EnterCriticalSection(&g_dev_cs);
    int slot = -1;
    for (int i = 0; i < MAX_DS4_DEVICES; i++) {
        if (!g_devices[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        LeaveCriticalSection(&g_dev_cs);
        ds4_log("No free device slots for Sony BT handle=%p", h);
        return;
    }

    ds4_device_t *dev = &g_devices[slot];
    ZeroMemory(dev, sizeof(*dev));
    InitializeCriticalSection(&dev->io_cs);
    dev->active = true;
    dev->handle = h;
    dev->vendor_id = attr.VendorID;
    dev->product_id = attr.ProductID;
    dev->is_dualsense = is_ds5;
    dev->is_overlapped = (flags & FILE_FLAG_OVERLAPPED) != 0;
    dev->real_input_len = in_len;
    dev->real_output_len = out_len;
    dev->stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    dev->data_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    dev->ov_done_event = CreateEventW(NULL, TRUE, TRUE, NULL);
    InterlockedIncrement(&g_active_count);
    LeaveCriticalSection(&g_dev_cs);

    ds4_log("TRACKED %s BT handle=%p VID=%04X PID=%04X access=0x%lX overlapped=%d",
            is_ds5 ? "DS5" : "DS4", h, attr.VendorID, attr.ProductID, access, dev->is_overlapped ? 1 : 0);

    /* Query BT Feature Report 0x05 (41B) to enable full 0x11 (DS4) or 0x31 (DS5) BT reporting. */
    if (orig_HidD_GetFeature) {
        uint8_t bt_calib[64];
        ZeroMemory(bt_calib, sizeof(bt_calib));
        bt_calib[0] = DS4_REPORT_BT_CALIB;
        if (orig_HidD_GetFeature(h, bt_calib, 41)) {
            if (is_ds5) {
                ds4_log("Enabled full DS5 BT 0x31 mode via Feature 0x05");
            } else if (ds4_bt_calib_to_usb(bt_calib, 41, dev->cached_calib_usb, sizeof(dev->cached_calib_usb))) {
                dev->has_cached_calib = true;
                ds4_log("Enabled full BT 0x11 mode via Feature 0x05 and cached USB 0x02 calibration");
            }
        } else {
            ds4_log("Feature 0x05 query failed err=%lu (handle=%p access=0x%lX)", GetLastError(), h, access);
        }
    }

    if (can_write && g_cfg.set_initial_led) {
        uint8_t led_pkt[DS4_BT_OUTPUT_LEN];
        if (is_ds5) {
            ds5_build_bt_output(0, 0,
                (uint8_t)g_cfg.led_r, (uint8_t)g_cfg.led_g, (uint8_t)g_cfg.led_b,
                dev->ds5_out_seq++, led_pkt);
        } else {
            ds4_build_bt_output(0, 0,
                (uint8_t)g_cfg.led_r, (uint8_t)g_cfg.led_g, (uint8_t)g_cfg.led_b,
                0, 0, 0x02, led_pkt);
        }
        send_bt_output_report(dev, led_pkt);
    }

    if (can_read) {
        dev->reader_thread = CreateThread(NULL, 0, ds4_reader_thread, dev, 0, NULL);
    } else {
        ds4_log("Metadata-only handle=%p (no GENERIC_READ); skipping reader thread", h);
    }
}

static void untrack_ds4_handle(HANDLE h) {
    if (g_active_count == 0) return;
    ds4_device_t *dev = NULL;
    EnterCriticalSection(&g_dev_cs);
    for (int i = 0; i < MAX_DS4_DEVICES; i++) {
        if (g_devices[i].active && g_devices[i].handle == h) {
            dev = &g_devices[i];
            dev->active = false;
            InterlockedDecrement(&g_active_count);
            break;
        }
    }
    LeaveCriticalSection(&g_dev_cs);
    if (!dev) return;

    ds4_log("Closing tracked DS4 BT handle=%p (rx=%u tx=%u)", h, dev->rx_count, dev->tx_count);
    SetEvent(dev->stop_event);
    if (orig_CancelIoEx) orig_CancelIoEx(h, NULL);
    if (dev->reader_thread) {
        WaitForSingleObject(dev->reader_thread, 500);
        orig_CloseHandle(dev->reader_thread);
    }
    if (dev->stop_event) orig_CloseHandle(dev->stop_event);
    if (dev->data_event) orig_CloseHandle(dev->data_event);
    if (dev->ov_done_event) orig_CloseHandle(dev->ov_done_event);
    DeleteCriticalSection(&dev->io_cs);
}

/* ================= HOOK IMPLEMENTATIONS ================= */

static BOOL WINAPI hook_SetupDiGetDeviceInterfaceDetailW(
    HDEVINFO devs, PSP_DEVICE_INTERFACE_DATA data,
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W detail, DWORD size,
    PDWORD req_size, PSP_DEVINFO_DATA info)
{
    BOOL ok = orig_SetupDiGetDeviceInterfaceDetailW(devs, data, detail, size, req_size, info);
    if (ok && detail) {
        static int s_sony_detail_logs = 0;
        if (path_mentions_sony(detail->DevicePath) && s_sony_detail_logs < 4) {
            ds4_log("SetupDiDetailW saw Sony path: %ls", detail->DevicePath);
            s_sony_detail_logs++;
        }
        if (g_cfg.spoof_device_path) {
            WCHAR spoof[512];
            if (register_spoof_path_w(detail->DevicePath, spoof, 512)) {
                lstrcpyW(detail->DevicePath, spoof);
            }
        }
    }
    return ok;
}

static BOOL WINAPI hook_SetupDiGetDeviceInterfaceDetailA(
    HDEVINFO devs, PSP_DEVICE_INTERFACE_DATA data,
    PSP_DEVICE_INTERFACE_DETAIL_DATA_A detail, DWORD size,
    PDWORD req_size, PSP_DEVINFO_DATA info)
{
    BOOL ok = orig_SetupDiGetDeviceInterfaceDetailA(devs, data, detail, size, req_size, info);
    if (ok && detail && g_cfg.spoof_device_path) {
        WCHAR real_w[512], spoof_w[512];
        if (MultiByteToWideChar(CP_ACP, 0, detail->DevicePath, -1, real_w, 512) > 0) {
            if (register_spoof_path_w(real_w, spoof_w, 512)) {
                WideCharToMultiByte(CP_ACP, 0, spoof_w, -1, detail->DevicePath, lstrlenA(detail->DevicePath) + 1, NULL, NULL);
            }
        }
    }
    return ok;
}

static HANDLE WINAPI hook_CreateFileW(
    LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa,
    DWORD disp, DWORD flags, HANDLE tmpl)
{
    WCHAR real_path[512];
    LPCWSTR use_name = name;
    bool was_spoofed = false;
    if (resolve_real_path_w(name, real_path, 512)) {
        use_name = real_path;
        was_spoofed = true;
    }

    HANDLE h = orig_CreateFileW(use_name, access, share, sa, disp, flags, tmpl);
    if (path_mentions_sony(use_name) || was_spoofed) {
        ds4_log("CreateFileW h=%p access=0x%lX share=0x%lX flags=0x%lX err=%lu spoofed=%d path=%ls",
                h, access, share, flags, (h == INVALID_HANDLE_VALUE ? GetLastError() : 0), was_spoofed ? 1 : 0, use_name ? use_name : L"?");
    }
    if (h != INVALID_HANDLE_VALUE && (was_spoofed || is_ds4_bt_path_w(use_name))) {
        try_track_ds4_handle(h, use_name, access, flags);
    }
    return h;
}

static HANDLE WINAPI hook_CreateFileA(
    LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa,
    DWORD disp, DWORD flags, HANDLE tmpl)
{
    WCHAR name_w[512];
    if (name && MultiByteToWideChar(CP_ACP, 0, name, -1, name_w, 512) > 0) {
        WCHAR real_w[512];
        if (resolve_real_path_w(name_w, real_w, 512)) {
            HANDLE h = orig_CreateFileW(real_w, access, share, sa, disp, flags, tmpl);
            ds4_log("CreateFileA(spoof) h=%p access=0x%lX flags=0x%lX path=%ls", h, access, flags, real_w);
            if (h != INVALID_HANDLE_VALUE) try_track_ds4_handle(h, real_w, access, flags);
            return h;
        }
        HANDLE h = orig_CreateFileA(name, access, share, sa, disp, flags, tmpl);
        if (h != INVALID_HANDLE_VALUE && is_ds4_bt_path_w(name_w)) {
            try_track_ds4_handle(h, name_w, access, flags);
        }
        return h;
    }
    return orig_CreateFileA(name, access, share, sa, disp, flags, tmpl);
}

static BOOL WINAPI hook_SetupDiGetDeviceRegistryPropertyW(
    HDEVINFO devs, PSP_DEVINFO_DATA info, DWORD prop, PDWORD reg_type,
    PBYTE buf, DWORD buf_size, PDWORD req_size)
{
    BOOL ok = orig_SetupDiGetDeviceRegistryPropertyW(devs, info, prop, reg_type, buf, buf_size, req_size);
    if (ok && buf && reg_type && g_cfg.spoof_device_path) {
        if (*reg_type == REG_SZ || *reg_type == REG_MULTI_SZ) {
            WCHAR *w = (WCHAR *)buf;
            size_t chars = buf_size / sizeof(WCHAR);
            bool hit = false;
            size_t i = 0;
            while (i < chars) {
                if (w[i] == 0) {
                    if (*reg_type == REG_SZ) break;
                    if (i + 1 < chars && w[i + 1] == 0) break;
                    i++;
                    continue;
                }
                if (w_strstr_i(w + i, L"054c") || w_strstr_i(w + i, L"bthenum") || w_strstr_i(w + i, L"00001124")) {
                    if (prop == SPDRP_ENUMERATOR_NAME &&
                        (lstrcmpiW(w + i, L"BTHENUM") == 0 || lstrcmpiW(w + i, L"BTH") == 0 || lstrcmpiW(w + i, L"BTHLEDEVICE") == 0)) {
                        lstrcpyW(w + i, L"USB");
                        hit = true;
                        ds4_log("Spoofed SPDRP_ENUMERATOR_NAME -> USB");
                    } else if (w_strstr_i(w + i, L"bthenum") || w_strstr_i(w + i, L"bthhid") || w_strstr_i(w + i, L"00001124") || w_strstr_i(w + i, L"vid&0002054c")) {
                        apply_bt_path_spoof_w(w + i);
                        hit = true;
                    }
                }
                while (i < chars && w[i] != 0) i++;
                i++;
            }
            if (hit) {
                ds4_log("Spoofed registry prop=%lu -> %ls", prop, (WCHAR *)buf);
            }
        }
    }
    return ok;
}

static BOOLEAN WINAPI hook_HidD_SetFeature(HANDLE h, PVOID buf, ULONG len) {
    ds4_device_t *dev = find_device(h);
    if (dev && buf && len > 0) {
        const uint8_t *b = (const uint8_t *)buf;
        uint8_t id = b[0];
        /* USB-only DS4 feature 0x14 (17B) / DS5 feature 0x08 (48B):
         * On BT we already switched to full 0x11 / 0x31 mode via Feature 0x05.
         * Accept cleanly so libScePad proceeds to calibration + ReadFile. */
        if ((!dev->is_dualsense && id == 0x14 && len == 0x11) ||
            (dev->is_dualsense && id == 0x08 && len == 0x30)) {
            ds4_log("HidD_SetFeature(0x%02X, %luB) emulated OK on %s BT handle=%p",
                    id, len, dev->is_dualsense ? "DS5" : "DS4", h);
            return TRUE;
        }
        BOOLEAN ok = orig_HidD_SetFeature(h, buf, len);
        ds4_log("HidD_SetFeature id=0x%02X len=%lu ok=%d err=%lu on DS4 BT handle=%p",
                id, len, ok ? 1 : 0, ok ? 0 : GetLastError(), h);
        return ok;
    }
    return orig_HidD_SetFeature(h, buf, len);
}

static BOOLEAN WINAPI hook_HidD_GetProductString(HANDLE h, PVOID buf, ULONG len) {
    BOOLEAN ok = orig_HidD_GetProductString(h, buf, len);
    if (ok && buf && find_device(h)) {
        ds4_log("HidD_GetProductString -> %ls", (WCHAR *)buf);
    }
    return ok;
}

static BOOLEAN WINAPI hook_HidD_GetManufacturerString(HANDLE h, PVOID buf, ULONG len) {
    BOOLEAN ok = orig_HidD_GetManufacturerString(h, buf, len);
    if (ok && buf && find_device(h)) {
        ds4_log("HidD_GetManufacturerString -> %ls", (WCHAR *)buf);
    }
    return ok;
}

static BOOLEAN WINAPI hook_HidD_GetSerialNumberString(HANDLE h, PVOID buf, ULONG len) {
    BOOLEAN ok = orig_HidD_GetSerialNumberString(h, buf, len);
    if (ok && buf && find_device(h)) {
        ds4_log("HidD_GetSerialNumberString -> %ls", (WCHAR *)buf);
    }
    return ok;
}

static BOOLEAN WINAPI hook_HidD_GetAttributes(HANDLE h, PDS4_HIDD_ATTRIBUTES attr) {
    BOOLEAN ok = orig_HidD_GetAttributes(h, attr);
    if (ok && attr && sony_is_vid_pid(attr->VendorID, attr->ProductID)) {
        ds4_device_t *dev = find_device(h);
        USHORT orig_ver = attr->VersionNumber;
        if (dev != NULL) {
            if (!dev->is_dualsense && g_cfg.force_pid != 0) {
                attr->ProductID = (USHORT)g_cfg.force_pid;
            }
            if (g_cfg.force_version != 0 && attr->VersionNumber == 0x0000) {
                attr->VersionNumber = (USHORT)g_cfg.force_version;
            }
        }
        ds4_log("HidD_GetAttributes h=%p VID=%04X PID=%04X ver=%04X->%04X tracked=%d",
                h, attr->VendorID, attr->ProductID, orig_ver, attr->VersionNumber, dev ? 1 : 0);
    }
    return ok;
}

/* 72-byte HIDP_VALUE_CAPS layout on Windows x64 */
typedef struct _DS4_HIDP_VALUE_CAPS {
    USHORT  UsagePage;
    UCHAR   ReportID;
    BOOLEAN IsAlias;
    USHORT  BitField;
    USHORT  LinkCollection;
    USHORT  LinkUsage;
    USHORT  LinkUsagePage;
    BOOLEAN IsRange;
    BOOLEAN IsStringRange;
    BOOLEAN IsDesignatorRange;
    BOOLEAN IsAbsolute;
    BOOLEAN HasNull;
    UCHAR   Reserved;
    USHORT  BitSize;
    USHORT  ReportCount;
    USHORT  Reserved2[5];
    ULONG   UnitsExp;
    ULONG   Units;
    LONG    LogicalMin;
    LONG    LogicalMax;
    LONG    PhysicalMin;
    LONG    PhysicalMax;
    USHORT  Usage;
    USHORT  UsageMax;
    USHORT  StringMin;
    USHORT  StringMax;
    USHORT  DesignatorMin;
    USHORT  DesignatorMax;
    USHORT  DataIndexMin;
    USHORT  DataIndexMax;
} DS4_HIDP_VALUE_CAPS;

static LONG WINAPI hook_HidP_GetValueCaps(int type, PVOID caps, PUSHORT len, PVOID pp) {
    LONG st = orig_HidP_GetValueCaps(type, caps, len, pp);
    if (st == DS4_HIDP_STATUS_SUCCESS && type == 2 /* HidP_Feature */ && caps && len && g_cfg.spoof_device_path) {
        DS4_HIDP_VALUE_CAPS *vc = (DS4_HIDP_VALUE_CAPS *)caps;
        USHORT count = *len;
        bool spoofed_bt = false;
        for (USHORT i = 0; i < count; i++) {
            /* DS4: Hide BT marker (0xFF04, ReportID=0x06, Count=0x34, Usage=0x27) so libScePad won't reject it */
            if (vc[i].UsagePage == 0xFF04 && vc[i].ReportID == 0x06 &&
                vc[i].ReportCount == 0x34 && vc[i].Usage == 0x27) {
                vc[i].UsagePage = 0xFF00;
                spoofed_bt = true;
            }
            /* DS4: Remap BT 0xA3 (0xFF04, Usage=0x25) -> USB 0xA3 (0xFF80, Usage=0x43) */
            if (vc[i].UsagePage == 0xFF04 && vc[i].ReportID == 0xA3 &&
                vc[i].ReportCount == 0x30) {
                vc[i].UsagePage = 0xFF80;
                vc[i].Usage = 0x43;
                spoofed_bt = true;
            }
            /* DualSense: BT exposes 0xFF80 for Feature 0x20 (firmware) and 0x05 (calib);
             * libScePad.dll expects UsagePage=0xFF00 (USB descriptor). */
            if (vc[i].UsagePage == 0xFF80 &&
                ((vc[i].ReportID == 0x20 && vc[i].ReportCount == 0x3F && vc[i].Usage == 0x26) ||
                 (vc[i].ReportID == 0x05 && vc[i].ReportCount == 0x28))) {
                vc[i].UsagePage = 0xFF00;
                spoofed_bt = true;
            }
        }
        if (spoofed_bt) {
            ds4_log("Spoofed HidP_GetValueCaps(Feature): remapped BT caps -> USB mode (n=%u)", count);
        }
    }
    return st;
}

static LONG WINAPI hook_HidP_GetCaps(PVOID preparsed, PDS4_HIDP_CAPS caps) {
    LONG st = orig_HidP_GetCaps(preparsed, caps);
    if (st == DS4_HIDP_STATUS_SUCCESS && caps) {
        if (caps->UsagePage == 0x01 && caps->Usage == 0x05 && caps->InputReportByteLength > DS4_USB_INPUT_LEN) {
            static int s_caps_logs = 0;
            USHORT target_out = (caps->InputReportByteLength == DS4_BT_INPUT_FULL_LEN)
                ? DS5_USB_OUTPUT_LEN   /* DualSense BT: In=78 Out=547 Feat=547 -> USB 64/48/64 */
                : DS4_USB_OUTPUT_LEN;  /* DS4 BT:       In=547 Out=547 Feat=64 -> USB 64/32/64 */
            if (s_caps_logs < 6) {
                ds4_log("Spoofed HidP_GetCaps: (%u/%u/%u) -> (64/%u/64)",
                        caps->InputReportByteLength, caps->OutputReportByteLength, caps->FeatureReportByteLength, target_out);
                s_caps_logs++;
            }
            caps->InputReportByteLength = DS4_USB_INPUT_LEN;
            caps->OutputReportByteLength = target_out;
            caps->FeatureReportByteLength = DS4_USB_FEATURE_LEN;
        }
    }
    return st;
}

static BOOLEAN WINAPI hook_HidD_GetFeature(HANDLE h, PVOID buf, ULONG len) {
    ds4_device_t *dev = find_device(h);
    if (!dev || !buf || len == 0) {
        return orig_HidD_GetFeature(h, buf, len);
    }

    uint8_t *b = (uint8_t *)buf;
    uint8_t id = b[0];

    /* DualSense uses native Feature 0x05 (calib), 0x09 (MAC), and 0x20 (firmware) over BT. */
    if (dev->is_dualsense) {
        BOOLEAN ok = orig_HidD_GetFeature(h, buf, len);
        ds4_log("DS5 HidD_GetFeature id=0x%02X len=%lu ok=%d err=%lu h=%p",
                id, len, ok ? 1 : 0, ok ? 0 : GetLastError(), h);
        return ok;
    }

    /* USB 0xA3 (firmware/date info, 49B): try native 0xA3 first, fall back to BT 0x06 (53B) */
    if (id == 0xA3) {
        if (orig_HidD_GetFeature(h, buf, len)) {
            uint16_t fw = (len >= 0x25) ? (uint16_t)(b[0x23] | ((uint16_t)b[0x24] << 8)) : 0;
            if (fw >= 0x3100) {
                ds4_log("Served native Feature 0xA3 (len=%lu fw=0x%04X)", len, fw);
                return TRUE;
            }
        }
        uint8_t bt_f06[64];
        ZeroMemory(bt_f06, sizeof(bt_f06));
        bt_f06[0] = 0x06;
        if (orig_HidD_GetFeature(h, bt_f06, 0x35)) {
            ULONG copy_len = len < 0x31 ? len : 0x31;
            memcpy(b, bt_f06, copy_len);
            b[0] = 0xA3;
            ds4_log("Translated Feature 0x06 -> 0xA3 (len=%lu fw=0x%02X%02X)", len, b[0x24], b[0x23]);
            return TRUE;
        }
        ds4_log("Feature 0xA3/0x06 failed err=%lu", GetLastError());
    }

    /* USB 0x02 (calibration) -> BT 0x05 (41 bytes) translated */
    if (id == DS4_REPORT_USB_CALIB) {
        if (dev->has_cached_calib) {
            ULONG copy_len = len < sizeof(dev->cached_calib_usb) ? len : (ULONG)sizeof(dev->cached_calib_usb);
            memcpy(b, dev->cached_calib_usb, copy_len);
            ds4_log("Served translated Feature 0x02 (from cached BT 0x05, len=%lu)", len);
            return TRUE;
        }
        uint8_t bt_calib[64];
        ZeroMemory(bt_calib, sizeof(bt_calib));
        bt_calib[0] = DS4_REPORT_BT_CALIB;
        if (orig_HidD_GetFeature(h, bt_calib, 41) &&
            ds4_bt_calib_to_usb(bt_calib, 41, b, len)) {
            ds4_log("Translated Feature 0x05 -> 0x02 on demand");
            return TRUE;
        }
    }

    /* USB 0x12 (MAC) -> BT 0x09 (20 bytes with CRC-32; try 20, 64, 16) translated */
    if (id == DS4_REPORT_USB_MAC) {
        static const ULONG try_lens[] = { 20, 64, 16 };
        uint8_t bt_mac[64];
        for (int t = 0; t < 3; t++) {
            ZeroMemory(bt_mac, sizeof(bt_mac));
            bt_mac[0] = DS4_REPORT_BT_MAC;
            if (orig_HidD_GetFeature(h, bt_mac, try_lens[t]) &&
                ds4_bt_mac_to_usb(bt_mac, try_lens[t], b, len)) {
                ds4_log("Translated Feature 0x09 (len=%lu) -> 0x12 (mac=%02X:%02X:%02X:%02X:%02X:%02X)",
                        try_lens[t], b[6], b[5], b[4], b[3], b[2], b[1]);
                return TRUE;
            }
            ds4_log("BT Feature 0x09 (len=%lu) failed err=%lu", try_lens[t], GetLastError());
        }
        /* Fallback: parse MAC from HidD_GetSerialNumberString (e.g. "a4-ae-11-77-aa-90") */
        if (orig_HidD_GetSerialNumberString) {
            WCHAR serial[128];
            ZeroMemory(serial, sizeof(serial));
            if (orig_HidD_GetSerialNumberString(h, serial, sizeof(serial))) {
                uint8_t mac[6];
                int nib = 0, val = 0;
                int cnt = 0;
                for (int i = 0; serial[i] && cnt < 6; i++) {
                    WCHAR c = serial[i];
                    int d = -1;
                    if (c >= L'0' && c <= L'9') d = c - L'0';
                    else if (c >= L'a' && c <= L'f') d = c - L'a' + 10;
                    else if (c >= L'A' && c <= L'F') d = c - L'A' + 10;
                    if (d >= 0) {
                        val = (val << 4) | d;
                        if (++nib == 2) {
                            mac[cnt++] = (uint8_t)val;
                            nib = 0;
                            val = 0;
                        }
                    }
                }
                if (cnt == 6 && len >= 7) {
                    ZeroMemory(b, len < 16 ? len : 16);
                    b[0] = DS4_REPORT_USB_MAC;
                    /* DS4 MAC in 0x12 is little-endian (reversed) */
                    for (int i = 0; i < 6; i++) b[1 + i] = mac[5 - i];
                    if (len >= 10) { b[7] = 0x08; b[8] = 0x25; b[9] = 0x00; }
                    ds4_log("Synthesized Feature 0x12 from serial=%ls", serial);
                    return TRUE;
                }
            }
        }
    }

    BOOLEAN ok = orig_HidD_GetFeature(h, buf, len);
    ds4_log("HidD_GetFeature passthrough id=0x%02X len=%lu ok=%d err=%lu h=%p",
            id, len, ok ? 1 : 0, ok ? 0 : GetLastError(), h);
    return ok;
}

static BOOLEAN WINAPI hook_HidD_GetInputReport(HANDLE h, PVOID buf, ULONG len) {
    ds4_device_t *dev = find_device(h);
    if (!dev || !buf || len == 0) {
        return orig_HidD_GetInputReport(h, buf, len);
    }

    EnterCriticalSection(&dev->io_cs);
    if (dev->rx_count > 0) {
        ULONG copy_len = len < DS4_USB_INPUT_LEN ? len : DS4_USB_INPUT_LEN;
        memcpy(buf, dev->latest_usb, copy_len);
        LeaveCriticalSection(&dev->io_cs);
        return TRUE;
    }
    LeaveCriticalSection(&dev->io_cs);
    return orig_HidD_GetInputReport(h, buf, len);
}

static BOOLEAN WINAPI hook_HidD_SetOutputReport(HANDLE h, PVOID buf, ULONG len) {
    ds4_device_t *dev = find_device(h);
    if (!dev || !buf || len == 0) {
        return orig_HidD_SetOutputReport(h, buf, len);
    }
    const uint8_t *b = (const uint8_t *)buf;
    if (dev->is_dualsense && b[0] == DS5_REPORT_USB_OUTPUT && len >= 2) {
        uint8_t bt_out[DS4_BT_OUTPUT_LEN];
        if (ds5_usb_output_to_bt(b, len, dev->ds5_out_seq++, bt_out)) {
            return send_bt_output_report(dev, bt_out) ? TRUE : FALSE;
        }
    } else if (!dev->is_dualsense && b[0] == DS4_REPORT_USB_OUTPUT && len >= 11) {
        uint8_t bt_out[DS4_BT_OUTPUT_LEN];
        if (ds4_usb_output_to_bt(b, len, bt_out)) {
            return send_bt_output_report(dev, bt_out) ? TRUE : FALSE;
        }
    }
    return orig_HidD_SetOutputReport(h, buf, len);
}

static BOOL WINAPI hook_ReadFile(HANDLE h, LPVOID buf, DWORD len, LPDWORD read, LPOVERLAPPED ov) {
    ds4_device_t *dev = find_device(h);
    if (!dev) {
        return orig_ReadFile(h, buf, len, read, ov);
    }

    if (ov != NULL) {
        EnterCriticalSection(&dev->io_cs);
        if (dev->has_fresh) {
            DWORD copy_len = len < DS4_USB_INPUT_LEN ? len : DS4_USB_INPUT_LEN;
            memcpy(buf, dev->latest_usb, copy_len);
            dev->has_fresh = false;
            ov->Internal = 0;
            ov->InternalHigh = copy_len;
            if (read) *read = copy_len;
            if (ov->hEvent) SetEvent(ov->hEvent);
            LeaveCriticalSection(&dev->io_cs);
            return TRUE;
        }
        ResetEvent(dev->ov_done_event);
        if (ov->hEvent) ResetEvent(ov->hEvent);
        ov->Internal = 0x00000103; /* STATUS_PENDING */
        ov->InternalHigh = 0;
        dev->pending_ov = ov;
        dev->pending_buf = (uint8_t *)buf;
        dev->pending_len = len;
        LeaveCriticalSection(&dev->io_cs);
        SetLastError(ERROR_IO_PENDING);
        return FALSE;
    }

    /* Synchronous read */
    EnterCriticalSection(&dev->io_cs);
    bool have = dev->has_fresh;
    LeaveCriticalSection(&dev->io_cs);
    if (!have) {
        HANDLE waits[2] = { dev->stop_event, dev->data_event };
        DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (wr != WAIT_OBJECT_0 + 1) {
            if (read) *read = 0;
            SetLastError(ERROR_OPERATION_ABORTED);
            return FALSE;
        }
    }
    EnterCriticalSection(&dev->io_cs);
    DWORD copy_len = len < DS4_USB_INPUT_LEN ? len : DS4_USB_INPUT_LEN;
    memcpy(buf, dev->latest_usb, copy_len);
    dev->has_fresh = false;
    uint32_t rxn = dev->rx_count;
    LeaveCriticalSection(&dev->io_cs);
    if (read) *read = copy_len;
    if (rxn == 1 || rxn == 2) {
        ds4_log("Game ReadFile(sync) got USB 0x01 (%lu bytes, id=0x%02X LX=%u LY=%u)",
                copy_len, ((uint8_t *)buf)[0], ((uint8_t *)buf)[1], ((uint8_t *)buf)[2]);
    }
    return TRUE;
}

static BOOL WINAPI hook_WriteFile(HANDLE h, LPCVOID buf, DWORD len, LPDWORD written, LPOVERLAPPED ov) {
    ds4_device_t *dev = find_device(h);
    if (!dev || !buf || len == 0) {
        return orig_WriteFile(h, buf, len, written, ov);
    }

    const uint8_t *b = (const uint8_t *)buf;
    bool handled = false;
    uint8_t bt_out[DS4_BT_OUTPUT_LEN];
    if (dev->is_dualsense && b[0] == DS5_REPORT_USB_OUTPUT && len >= 2) {
        handled = ds5_usb_output_to_bt(b, len, dev->ds5_out_seq++, bt_out);
    } else if (!dev->is_dualsense && b[0] == DS4_REPORT_USB_OUTPUT && len >= 11) {
        handled = ds4_usb_output_to_bt(b, len, bt_out);
    }
    if (handled) {
        bool ok = send_bt_output_report(dev, bt_out);
        if (written) *written = ok ? len : 0;
        if (ov) {
            ov->Internal = ok ? 0 : 0xC0000001;
            ov->InternalHigh = ok ? len : 0;
            if (ov->hEvent) SetEvent(ov->hEvent);
        }
        return ok ? TRUE : FALSE;
    }
    return orig_WriteFile(h, buf, len, written, ov);
}

static BOOL WINAPI hook_GetOverlappedResult(HANDLE h, LPOVERLAPPED ov, LPDWORD transferred, BOOL wait) {
    ds4_device_t *dev = find_device(h);
    if (!dev || !ov) {
        return orig_GetOverlappedResult(h, ov, transferred, wait);
    }

    EnterCriticalSection(&dev->io_cs);
    bool is_ours = (dev->pending_ov == ov);
    LeaveCriticalSection(&dev->io_cs);

    if (is_ours) {
        if (!wait) {
            SetLastError(ERROR_IO_INCOMPLETE);
            return FALSE;
        }
        HANDLE waits[2] = { dev->stop_event, ov->hEvent ? ov->hEvent : dev->ov_done_event };
        DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (wr == WAIT_OBJECT_0) {
            SetLastError(ERROR_OPERATION_ABORTED);
            return FALSE;
        }
    }

    if (transferred) *transferred = (DWORD)ov->InternalHigh;
    if (ov->Internal == 0xC0000120) {
        SetLastError(ERROR_OPERATION_ABORTED);
        return FALSE;
    }
    if (ov->Internal == 0x00000103) {
        SetLastError(ERROR_IO_INCOMPLETE);
        return FALSE;
    }
    return TRUE;
}

static BOOL WINAPI hook_GetOverlappedResultEx(HANDLE h, LPOVERLAPPED ov, LPDWORD transferred, DWORD timeout, BOOL alertable) {
    ds4_device_t *dev = find_device(h);
    if (!dev || !ov) {
        return orig_GetOverlappedResultEx(h, ov, transferred, timeout, alertable);
    }

    EnterCriticalSection(&dev->io_cs);
    bool is_ours = (dev->pending_ov == ov);
    LeaveCriticalSection(&dev->io_cs);

    if (is_ours) {
        HANDLE ev = ov->hEvent ? ov->hEvent : dev->ov_done_event;
        DWORD wr = WaitForSingleObjectEx(ev, timeout, alertable);
        if (wr == WAIT_TIMEOUT) {
            SetLastError(WAIT_TIMEOUT);
            return FALSE;
        }
        if (wr == WAIT_IO_COMPLETION) {
            SetLastError(WAIT_IO_COMPLETION);
            return FALSE;
        }
    }
    return hook_GetOverlappedResult(h, ov, transferred, FALSE);
}

static void cancel_pending_ov(ds4_device_t *dev, LPOVERLAPPED ov) {
    EnterCriticalSection(&dev->io_cs);
    if (dev->pending_ov != NULL && (ov == NULL || dev->pending_ov == ov)) {
        HANDLE ev = dev->pending_ov->hEvent;
        dev->pending_ov->Internal = 0xC0000120; /* STATUS_CANCELLED */
        dev->pending_ov->InternalHigh = 0;
        dev->pending_ov = NULL;
        dev->pending_buf = NULL;
        dev->pending_len = 0;
        SetEvent(dev->ov_done_event);
        if (ev) SetEvent(ev);
    }
    LeaveCriticalSection(&dev->io_cs);
}

static BOOL WINAPI hook_CancelIo(HANDLE h) {
    ds4_device_t *dev = find_device(h);
    if (dev) {
        cancel_pending_ov(dev, NULL);
        return TRUE;
    }
    return orig_CancelIo(h);
}

static BOOL WINAPI hook_CancelIoEx(HANDLE h, LPOVERLAPPED ov) {
    ds4_device_t *dev = find_device(h);
    if (dev) {
        cancel_pending_ov(dev, ov);
        return TRUE;
    }
    return orig_CancelIoEx(h, ov);
}

static BOOL WINAPI hook_CloseHandle(HANDLE h) {
    if (g_active_count > 0 && find_device(h) != NULL) {
        void *ret = __builtin_return_address(0);
        HMODULE owner = NULL;
        WCHAR modname[MAX_PATH] = {0};
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               (LPCWSTR)ret, &owner) && owner) {
            GetModuleFileNameW(owner, modname, MAX_PATH);
            ds4_log("CloseHandle(DS4) caller=%ls+0x%llX",
                    modname, (unsigned long long)((uintptr_t)ret - (uintptr_t)owner));
        } else {
            ds4_log("CloseHandle(DS4) caller=%p", ret);
        }
    }
    untrack_ds4_handle(h);
    return orig_CloseHandle(h);
}

/* ---- Hook lookup table ---- */
typedef struct hook_entry_s {
    const char *name;
    void       *hook_fn;
} hook_entry_t;

static FARPROC WINAPI hook_GetProcAddress(HMODULE mod, LPCSTR proc_name);
static HMODULE WINAPI hook_LoadLibraryA(LPCSTR name);
static HMODULE WINAPI hook_LoadLibraryW(LPCWSTR name);
static HMODULE WINAPI hook_LoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags);
static HMODULE WINAPI hook_LoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags);

static const hook_entry_t g_hook_table[] = {
    { "HidD_GetAttributes",               (void *)hook_HidD_GetAttributes },
    { "HidP_GetCaps",                     (void *)hook_HidP_GetCaps },
    { "HidP_GetValueCaps",                (void *)hook_HidP_GetValueCaps },
    { "HidD_GetFeature",                  (void *)hook_HidD_GetFeature },
    { "HidD_SetFeature",                  (void *)hook_HidD_SetFeature },
    { "HidD_GetInputReport",              (void *)hook_HidD_GetInputReport },
    { "HidD_SetOutputReport",             (void *)hook_HidD_SetOutputReport },
    { "HidD_GetProductString",            (void *)hook_HidD_GetProductString },
    { "HidD_GetManufacturerString",       (void *)hook_HidD_GetManufacturerString },
    { "HidD_GetSerialNumberString",       (void *)hook_HidD_GetSerialNumberString },
    { "SetupDiGetDeviceInterfaceDetailW", (void *)hook_SetupDiGetDeviceInterfaceDetailW },
    { "SetupDiGetDeviceInterfaceDetailA", (void *)hook_SetupDiGetDeviceInterfaceDetailA },
    { "SetupDiGetDeviceRegistryPropertyW",(void *)hook_SetupDiGetDeviceRegistryPropertyW },
    { "CreateFileW",                      (void *)hook_CreateFileW },
    { "CreateFileA",                      (void *)hook_CreateFileA },
    { "ReadFile",                         (void *)hook_ReadFile },
    { "WriteFile",                        (void *)hook_WriteFile },
    { "CloseHandle",                      (void *)hook_CloseHandle },
    { "GetOverlappedResult",              (void *)hook_GetOverlappedResult },
    { "GetOverlappedResultEx",            (void *)hook_GetOverlappedResultEx },
    { "CancelIo",                         (void *)hook_CancelIo },
    { "CancelIoEx",                       (void *)hook_CancelIoEx },
    { "GetProcAddress",                   (void *)hook_GetProcAddress },
    { "LoadLibraryA",                     (void *)hook_LoadLibraryA },
    { "LoadLibraryW",                     (void *)hook_LoadLibraryW },
    { "LoadLibraryExA",                   (void *)hook_LoadLibraryExA },
    { "LoadLibraryExW",                   (void *)hook_LoadLibraryExW },
    { NULL, NULL }
};

static void *lookup_hook(const char *name) {
    if (!name || (uintptr_t)name <= 0xFFFF) return NULL;
    for (int i = 0; g_hook_table[i].name != NULL; i++) {
        if (strcmp(name, g_hook_table[i].name) == 0) {
            return g_hook_table[i].hook_fn;
        }
    }
    return ds4_bridge_lookup(name);
}

static FARPROC WINAPI hook_GetProcAddress(HMODULE mod, LPCSTR proc_name) {
    FARPROC real = orig_GetProcAddress(mod, proc_name);
    if (!real) return NULL;
    void *hk = lookup_hook(proc_name);
    if (hk) {
        if (strcmp(proc_name, "HidD_GetAttributes") == 0 && !orig_HidD_GetAttributes) orig_HidD_GetAttributes = (PFN_HidD_GetAttributes)real;
        else if (strcmp(proc_name, "HidP_GetCaps") == 0 && !orig_HidP_GetCaps) orig_HidP_GetCaps = (PFN_HidP_GetCaps)real;
        else if (strcmp(proc_name, "HidP_GetValueCaps") == 0 && !orig_HidP_GetValueCaps) orig_HidP_GetValueCaps = (PFN_HidP_GetValueCaps)real;
        else if (strcmp(proc_name, "HidD_GetFeature") == 0 && !orig_HidD_GetFeature) orig_HidD_GetFeature = (PFN_HidD_GetFeature)real;
        else if (strcmp(proc_name, "HidD_SetFeature") == 0 && !orig_HidD_SetFeature) orig_HidD_SetFeature = (PFN_HidD_SetFeature)real;
        else if (strcmp(proc_name, "HidD_GetInputReport") == 0 && !orig_HidD_GetInputReport) orig_HidD_GetInputReport = (PFN_HidD_GetInputReport)real;
        else if (strcmp(proc_name, "HidD_SetOutputReport") == 0 && !orig_HidD_SetOutputReport) orig_HidD_SetOutputReport = (PFN_HidD_SetOutputReport)real;
        else if (strcmp(proc_name, "HidD_GetProductString") == 0 && !orig_HidD_GetProductString) orig_HidD_GetProductString = (PFN_HidD_GetProductString)real;
        else if (strcmp(proc_name, "HidD_GetManufacturerString") == 0 && !orig_HidD_GetManufacturerString) orig_HidD_GetManufacturerString = (PFN_HidD_GetManufacturerString)real;
        else if (strcmp(proc_name, "HidD_GetSerialNumberString") == 0 && !orig_HidD_GetSerialNumberString) orig_HidD_GetSerialNumberString = (PFN_HidD_GetSerialNumberString)real;
        else if (strcmp(proc_name, "SetupDiGetDeviceInterfaceDetailW") == 0 && !orig_SetupDiGetDeviceInterfaceDetailW) orig_SetupDiGetDeviceInterfaceDetailW = (PFN_SetupDiGetDeviceInterfaceDetailW)real;
        else if (strcmp(proc_name, "SetupDiGetDeviceInterfaceDetailA") == 0 && !orig_SetupDiGetDeviceInterfaceDetailA) orig_SetupDiGetDeviceInterfaceDetailA = (PFN_SetupDiGetDeviceInterfaceDetailA)real;
        else if (strcmp(proc_name, "SetupDiGetDeviceRegistryPropertyW") == 0 && !orig_SetupDiGetDeviceRegistryPropertyW) orig_SetupDiGetDeviceRegistryPropertyW = (PFN_SetupDiGetDeviceRegistryPropertyW)real;
        return (FARPROC)hk;
    }
    return real;
}

static HMODULE WINAPI hook_LoadLibraryA(LPCSTR name) {
    HMODULE m = orig_LoadLibraryA(name);
    if (m && g_cfg.hook_loaded_modules) ds4_hooks_patch_module(m);
    return m;
}
static HMODULE WINAPI hook_LoadLibraryW(LPCWSTR name) {
    HMODULE m = orig_LoadLibraryW(name);
    if (m && g_cfg.hook_loaded_modules) ds4_hooks_patch_module(m);
    return m;
}
static HMODULE WINAPI hook_LoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags) {
    HMODULE m = orig_LoadLibraryExA(name, file, flags);
    if (m && g_cfg.hook_loaded_modules && !(flags & (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE))) {
        ds4_hooks_patch_module(m);
    }
    return m;
}
static HMODULE WINAPI hook_LoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags) {
    HMODULE m = orig_LoadLibraryExW(name, file, flags);
    if (m && g_cfg.hook_loaded_modules && !(flags & (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE))) {
        ds4_hooks_patch_module(m);
    }
    return m;
}

/* ---- IAT patcher ---- */
static bool is_system_module(HMODULE mod) {
    WCHAR path[MAX_PATH];
    if (GetModuleFileNameW(mod, path, MAX_PATH) == 0) return true;
    WCHAR win[MAX_PATH];
    UINT wlen = GetWindowsDirectoryW(win, MAX_PATH);
    if (wlen > 0 && (size_t)lstrlenW(path) >= wlen) {
        WCHAR saved = path[wlen];
        path[wlen] = 0;
        bool eq = (lstrcmpiW(path, win) == 0);
        path[wlen] = saved;
        if (eq) return true;
    }
    return false;
}

/* .NET Framework runtime: resolves every P/Invoke target through its own GetProcAddress import. */
static bool is_clr_module(HMODULE mod) {
    return mod == GetModuleHandleW(L"clr.dll") || mod == GetModuleHandleW(L"mscorwks.dll");
}

void ds4_hooks_patch_module(HMODULE mod) {
    if (!mod || mod == g_self_module) return;

    /* System modules stay untouched, except that in the CLR we redirect GetProcAddress (only),
     * so that native functions called by C# games via DllImport get our hooks too. */
    bool gpa_only = false;
    if (is_system_module(mod)) {
        if (!is_clr_module(mod)) return;
        gpa_only = true;
    }

    BYTE *base = (BYTE *)mod;
    PIMAGE_DOS_HEADER dos = (PIMAGE_DOS_HEADER)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    PIMAGE_NT_HEADERS nt = (PIMAGE_NT_HEADERS)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return;

    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress || !dir.Size) return;

    PIMAGE_IMPORT_DESCRIPTOR imp = (PIMAGE_IMPORT_DESCRIPTOR)(base + dir.VirtualAddress);
    int patched = 0;

    for (; imp->Name; imp++) {
        if (!imp->OriginalFirstThunk || !imp->FirstThunk) continue;
        PIMAGE_THUNK_DATA orig_t = (PIMAGE_THUNK_DATA)(base + imp->OriginalFirstThunk);
        PIMAGE_THUNK_DATA iat_t  = (PIMAGE_THUNK_DATA)(base + imp->FirstThunk);

        for (; orig_t->u1.AddressOfData; orig_t++, iat_t++) {
            if (IMAGE_SNAP_BY_ORDINAL(orig_t->u1.Ordinal)) continue;
            PIMAGE_IMPORT_BY_NAME ibn = (PIMAGE_IMPORT_BY_NAME)(base + orig_t->u1.AddressOfData);
            const char *fn = (const char *)ibn->Name;
            void *hk = lookup_hook(fn);
            if (!hk) continue;
            if (gpa_only && strcmp(fn, "GetProcAddress") != 0) continue;

            void **slot = (void **)&iat_t->u1.Function;
            if (*slot == hk) continue;

            /* Capture real target if not already resolved */
            if (strcmp(fn, "HidD_GetAttributes") == 0 && !orig_HidD_GetAttributes) orig_HidD_GetAttributes = (PFN_HidD_GetAttributes)*slot;
            else if (strcmp(fn, "HidP_GetCaps") == 0 && !orig_HidP_GetCaps) orig_HidP_GetCaps = (PFN_HidP_GetCaps)*slot;
            else if (strcmp(fn, "HidP_GetValueCaps") == 0 && !orig_HidP_GetValueCaps) orig_HidP_GetValueCaps = (PFN_HidP_GetValueCaps)*slot;
            else if (strcmp(fn, "HidD_GetFeature") == 0 && !orig_HidD_GetFeature) orig_HidD_GetFeature = (PFN_HidD_GetFeature)*slot;
            else if (strcmp(fn, "HidD_SetFeature") == 0 && !orig_HidD_SetFeature) orig_HidD_SetFeature = (PFN_HidD_SetFeature)*slot;
            else if (strcmp(fn, "HidD_GetInputReport") == 0 && !orig_HidD_GetInputReport) orig_HidD_GetInputReport = (PFN_HidD_GetInputReport)*slot;
            else if (strcmp(fn, "HidD_SetOutputReport") == 0 && !orig_HidD_SetOutputReport) orig_HidD_SetOutputReport = (PFN_HidD_SetOutputReport)*slot;
            else if (strcmp(fn, "HidD_GetProductString") == 0 && !orig_HidD_GetProductString) orig_HidD_GetProductString = (PFN_HidD_GetProductString)*slot;
            else if (strcmp(fn, "HidD_GetManufacturerString") == 0 && !orig_HidD_GetManufacturerString) orig_HidD_GetManufacturerString = (PFN_HidD_GetManufacturerString)*slot;
            else if (strcmp(fn, "HidD_GetSerialNumberString") == 0 && !orig_HidD_GetSerialNumberString) orig_HidD_GetSerialNumberString = (PFN_HidD_GetSerialNumberString)*slot;
            else if (strcmp(fn, "SetupDiGetDeviceInterfaceDetailW") == 0 && !orig_SetupDiGetDeviceInterfaceDetailW) orig_SetupDiGetDeviceInterfaceDetailW = (PFN_SetupDiGetDeviceInterfaceDetailW)*slot;
            else if (strcmp(fn, "SetupDiGetDeviceInterfaceDetailA") == 0 && !orig_SetupDiGetDeviceInterfaceDetailA) orig_SetupDiGetDeviceInterfaceDetailA = (PFN_SetupDiGetDeviceInterfaceDetailA)*slot;
            else if (strcmp(fn, "SetupDiGetDeviceRegistryPropertyW") == 0 && !orig_SetupDiGetDeviceRegistryPropertyW) orig_SetupDiGetDeviceRegistryPropertyW = (PFN_SetupDiGetDeviceRegistryPropertyW)*slot;

            DWORD old_prot = 0;
            if (VirtualProtect(slot, sizeof(void *), PAGE_READWRITE, &old_prot)) {
                *slot = hk;
                VirtualProtect(slot, sizeof(void *), old_prot, &old_prot);
                patched++;
            }
        }
    }

    if (patched > 0) {
        WCHAR mname[MAX_PATH];
        GetModuleFileNameW(mod, mname, MAX_PATH);
        ds4_log("Patched %d IAT entries in %ls", patched, mname);
    }
}

/* The load notification only covers DLLs loaded after us. If the game pulled this proxy in through
 * another DLL (SDL2.dll loads XInput at runtime), that DLL is already mapped and has to be patched
 * explicitly. */
static void patch_already_loaded_modules(HMODULE k32) {
    typedef BOOL (WINAPI *PFN_EnumProcessModules)(HANDLE, HMODULE *, DWORD, LPDWORD);
    PFN_EnumProcessModules enum_mods =
        (PFN_EnumProcessModules)GetProcAddress(k32, "K32EnumProcessModules");
    if (!enum_mods) return;

    static HMODULE mods[1024];
    DWORD needed = 0;
    if (!enum_mods(GetCurrentProcess(), mods, sizeof(mods), &needed)) {
        ds4_log("EnumProcessModules failed err=%lu", GetLastError());
        return;
    }
    if (needed > sizeof(mods)) needed = sizeof(mods);
    for (DWORD i = 0; i < needed / sizeof(HMODULE); i++) {
        if (mods[i] != GetModuleHandleW(NULL)) ds4_hooks_patch_module(mods[i]);
    }
}

void ds4_hooks_init(void) {
    InitializeCriticalSection(&g_path_cs);
    InitializeCriticalSection(&g_dev_cs);

    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    if (k32) {
        orig_GetProcAddress         = (PFN_GetProcAddress)GetProcAddress(k32, "GetProcAddress");
        orig_CreateFileW            = (PFN_CreateFileW)GetProcAddress(k32, "CreateFileW");
        orig_CreateFileA            = (PFN_CreateFileA)GetProcAddress(k32, "CreateFileA");
        orig_ReadFile               = (PFN_ReadFile)GetProcAddress(k32, "ReadFile");
        orig_WriteFile              = (PFN_WriteFile)GetProcAddress(k32, "WriteFile");
        orig_CloseHandle            = (PFN_CloseHandle)GetProcAddress(k32, "CloseHandle");
        orig_GetOverlappedResult    = (PFN_GetOverlappedResult)GetProcAddress(k32, "GetOverlappedResult");
        orig_GetOverlappedResultEx  = (PFN_GetOverlappedResultEx)GetProcAddress(k32, "GetOverlappedResultEx");
        orig_CancelIo               = (PFN_CancelIo)GetProcAddress(k32, "CancelIo");
        orig_CancelIoEx             = (PFN_CancelIoEx)GetProcAddress(k32, "CancelIoEx");
        orig_LoadLibraryA           = (PFN_LoadLibraryA)GetProcAddress(k32, "LoadLibraryA");
        orig_LoadLibraryW           = (PFN_LoadLibraryW)GetProcAddress(k32, "LoadLibraryW");
        orig_LoadLibraryExA         = (PFN_LoadLibraryExA)GetProcAddress(k32, "LoadLibraryExA");
        orig_LoadLibraryExW         = (PFN_LoadLibraryExW)GetProcAddress(k32, "LoadLibraryExW");
    }

    HMODULE hid = GetModuleHandleW(L"hid.dll");
    if (hid && orig_GetProcAddress) {
        orig_HidD_GetAttributes   = (PFN_HidD_GetAttributes)orig_GetProcAddress(hid, "HidD_GetAttributes");
        orig_HidP_GetCaps         = (PFN_HidP_GetCaps)orig_GetProcAddress(hid, "HidP_GetCaps");
        orig_HidD_GetFeature      = (PFN_HidD_GetFeature)orig_GetProcAddress(hid, "HidD_GetFeature");
        orig_HidD_SetFeature      = (PFN_HidD_SetFeature)orig_GetProcAddress(hid, "HidD_SetFeature");
        orig_HidD_GetInputReport  = (PFN_HidD_GetInputReport)orig_GetProcAddress(hid, "HidD_GetInputReport");
        orig_HidD_SetOutputReport = (PFN_HidD_SetOutputReport)orig_GetProcAddress(hid, "HidD_SetOutputReport");
    }

    HMODULE setup = GetModuleHandleW(L"setupapi.dll");
    if (setup && orig_GetProcAddress) {
        orig_SetupDiGetDeviceInterfaceDetailW = (PFN_SetupDiGetDeviceInterfaceDetailW)orig_GetProcAddress(setup, "SetupDiGetDeviceInterfaceDetailW");
        orig_SetupDiGetDeviceInterfaceDetailA = (PFN_SetupDiGetDeviceInterfaceDetailA)orig_GetProcAddress(setup, "SetupDiGetDeviceInterfaceDetailA");
        orig_SetupDiGetDeviceRegistryPropertyW = (PFN_SetupDiGetDeviceRegistryPropertyW)orig_GetProcAddress(setup, "SetupDiGetDeviceRegistryPropertyW");
    }

    /* Register ntdll DLL load notification to catch delay-loaded modules like libScePad.dll */
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (ntdll && g_cfg.hook_loaded_modules) {
        typedef struct _DS4_UNICODE_STRING {
            USHORT Length;
            USHORT MaximumLength;
            PWSTR  Buffer;
        } DS4_UNICODE_STRING;
        typedef struct _DS4_LDR_DLL_LOADED_NOTIFICATION_DATA {
            ULONG Flags;
            const DS4_UNICODE_STRING *FullDllName;
            const DS4_UNICODE_STRING *BaseDllName;
            PVOID DllBase;
            ULONG SizeOfImage;
        } DS4_LDR_DLL_LOADED_NOTIFICATION_DATA;
        typedef union _DS4_LDR_DLL_NOTIFICATION_DATA {
            DS4_LDR_DLL_LOADED_NOTIFICATION_DATA Loaded;
        } DS4_LDR_DLL_NOTIFICATION_DATA;
        typedef VOID (CALLBACK *PFN_LDR_CB)(ULONG, const DS4_LDR_DLL_NOTIFICATION_DATA *, PVOID);
        typedef LONG (NTAPI *PFN_LdrRegisterDllNotification)(ULONG, PFN_LDR_CB, PVOID, PVOID *);

        PFN_LdrRegisterDllNotification reg = (PFN_LdrRegisterDllNotification)GetProcAddress(ntdll, "LdrRegisterDllNotification");
        if (reg) {
            /* Forward declaration below via static helper */
            extern VOID CALLBACK ds4_dll_notify_cb(ULONG reason, const void *data, PVOID ctx);
            if (reg(0, (PFN_LDR_CB)ds4_dll_notify_cb, NULL, &g_ldr_cookie) == 0) {
                ds4_log("Registered LdrRegisterDllNotification");
            }
        }
    }

    /* Patch the host executable immediately (no LoadLibrary under loader lock). */
    HMODULE exe = GetModuleHandleW(NULL);
    ds4_hooks_patch_module(exe);
    if (k32 && g_cfg.hook_loaded_modules) patch_already_loaded_modules(k32);
}

VOID CALLBACK ds4_dll_notify_cb(ULONG reason, const void *data, PVOID ctx) {
    (void)ctx;
    if (reason != 1 /* LDR_DLL_NOTIFICATION_REASON_LOADED */ || !data) return;
    DWORD saved_err = GetLastError();
    typedef struct _N_US { USHORT Length, MaxLength; PWSTR Buffer; } N_US;
    typedef struct _N_LD { ULONG Flags; const N_US *Full; const N_US *Base; PVOID DllBase; ULONG Size; } N_LD;
    const N_LD *ld = (const N_LD *)data;
    if (ld->DllBase && g_cfg.hook_loaded_modules) {
        ds4_hooks_patch_module((HMODULE)ld->DllBase);
    }
    SetLastError(saved_err);
}

void ds4_hooks_shutdown(bool process_terminating) {
    if (process_terminating) return;
    if (g_ldr_cookie) {
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (ntdll) {
            typedef LONG (NTAPI *PFN_LdrUnregisterDllNotification)(PVOID);
            PFN_LdrUnregisterDllNotification unreg = (PFN_LdrUnregisterDllNotification)GetProcAddress(ntdll, "LdrUnregisterDllNotification");
            if (unreg) unreg(g_ldr_cookie);
        }
        g_ldr_cookie = NULL;
    }
    for (int i = 0; i < MAX_DS4_DEVICES; i++) {
        if (g_devices[i].active) {
            untrack_ds4_handle(g_devices[i].handle);
        }
    }
    DeleteCriticalSection(&g_dev_cs);
    DeleteCriticalSection(&g_path_cs);
}
