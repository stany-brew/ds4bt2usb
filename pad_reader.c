#include "pad_reader.h"
#include <setupapi.h>
#include <hidsdi.h>
#include <string.h>
#include <wchar.h>

void pad_close(pad_t *p) {
    if (p->h != INVALID_HANDLE_VALUE) CloseHandle(p->h);
    if (p->ev) CloseHandle(p->ev);
    p->h = INVALID_HANDLE_VALUE;
    p->ev = NULL;
}

pad_status_t pad_open(pad_t *p) {
    memset(p, 0, sizeof(*p));
    p->h = INVALID_HANDLE_VALUE;
    GUID guid;
    HidD_GetHidGuid(&guid);
    HDEVINFO devs = SetupDiGetClassDevsW(&guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devs == INVALID_HANDLE_VALUE) return PAD_NOT_FOUND;

    DWORD open_err = 0;
    for (DWORD i = 0;; i++) {
        SP_DEVICE_INTERFACE_DATA ifd = { .cbSize = sizeof(ifd) };
        if (!SetupDiEnumDeviceInterfaces(devs, NULL, &guid, i, &ifd)) break;
        union { SP_DEVICE_INTERFACE_DETAIL_DATA_W d; BYTE raw[1200]; } det;
        memset(&det, 0, sizeof(det));
        det.d.cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(devs, &ifd, &det.d, sizeof(det) - sizeof(WCHAR), NULL, NULL)) continue;

        HANDLE q = CreateFileW(det.d.DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (q == INVALID_HANDLE_VALUE) continue;
        HIDD_ATTRIBUTES attr = { .Size = sizeof(attr) };
        PHIDP_PREPARSED_DATA pp = NULL;
        HIDP_CAPS caps = { 0 };
        BOOLEAN ok = HidD_GetAttributes(q, &attr);
        if (ok && HidD_GetPreparsedData(q, &pp)) {
            HidP_GetCaps(pp, &caps);
            HidD_FreePreparsedData(pp);
        }
        CloseHandle(q);
        if (!ok || !sony_is_vid_pid(attr.VendorID, attr.ProductID)) continue;
        if (caps.UsagePage != 1 || (caps.Usage != 5 && caps.Usage != 4)) continue;

        bool ds5 = ds5_is_vid_pid(attr.VendorID, attr.ProductID);
        if (p->h != INVALID_HANDLE_VALUE && !ds5) continue; /* a DualSense wins over a DualShock 4 */

        HANDLE h = CreateFileW(det.d.DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        if (h == INVALID_HANDLE_VALUE)
            h = CreateFileW(det.d.DevicePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        if (h == INVALID_HANDLE_VALUE) { open_err = GetLastError(); continue; }

        if (p->h != INVALID_HANDLE_VALUE) CloseHandle(p->h);
        p->h = h;
        p->ds5 = ds5;
        p->pid = attr.ProductID;
        CharLowerW(det.d.DevicePath);
        p->bt = wcsstr(det.d.DevicePath, L"00001124") != NULL;
        if (ds5) break;
    }
    SetupDiDestroyDeviceInfoList(devs);

    if (p->h == INVALID_HANDLE_VALUE) {
        p->error = open_err;
        return open_err ? PAD_BUSY : PAD_NOT_FOUND;
    }
    HidD_SetNumInputBuffers(p->h, 512);
    if (p->bt) {
        /* Reading the calibration switches the pad to full reports, which carry the sensor clock. */
        uint8_t calib[64] = { DS4_REPORT_BT_CALIB };
        HidD_GetFeature(p->h, calib, 41);
    }
    p->ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (p->ev) return PAD_OK;
    pad_close(p);
    return PAD_NOT_FOUND;
}

int pad_read(pad_t *p, uint8_t usb[DS4_USB_INPUT_LEN], bool *full, DWORD timeout_ms) {
    OVERLAPPED ov = { .hEvent = p->ev };
    DWORD got = 0;
    ResetEvent(p->ev);
    if (!ReadFile(p->h, p->raw, sizeof(p->raw), NULL, &ov) && GetLastError() != ERROR_IO_PENDING) return -1;
    if (WaitForSingleObject(p->ev, timeout_ms) != WAIT_OBJECT_0) CancelIoEx(p->h, &ov);
    if (!GetOverlappedResult(p->h, &ov, &got, TRUE)) return GetLastError() == ERROR_OPERATION_ABORTED ? 0 : -1;

    if (p->bt) {
        bool ok = p->ds5 ? ds5_bt_input_to_usb(p->raw, got, usb) : ds4_bt_input_to_usb(p->raw, got, usb);
        if (!ok) return 0;
        *full = p->raw[0] != DS4_REPORT_BT_INPUT_SHORT;
    } else {
        if (got < DS4_USB_INPUT_LEN || p->raw[0] != DS4_REPORT_USB_INPUT) return 0;
        memcpy(usb, p->raw, DS4_USB_INPUT_LEN);
        *full = true;
    }
    return 1;
}

void pad_flush(pad_t *p) { HidD_FlushQueue(p->h); }

bool pad_cross_pressed(const pad_t *p, const uint8_t *usb, bool full) {
    return (usb[p->ds5 && full ? 8 : 5] & 0x20) != 0;
}
