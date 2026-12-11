/* Public domain. No rights reserved. Wholly AI-authored. */
/* Window text is owned by its window; queries exclude the terminating NUL. */
#include "os2/include/private/pmwctlp.h"
#include "host/clipboard.h"
#include "emulator/abi.h"

enum
{
    DEFAULT_CODEPAGE = 437
};

/* Window text is in the queue's code page; the host takes UTF-8. The result is the
   caller's to free, or NULL when the text cannot be converted. */
char *lx_pm_host_title(const char *text)
{
    if (!text)
        return NULL;
    AnchorBlock *anchor = getAnchorBlockNoHAB();
    ULONG codepage = anchor ? anchor->message_queue.codepage : 0;
    if (!codepage)
        codepage =
            GProcessState.process_codepage ? GProcessState.process_codepage : DEFAULT_CODEPAGE;
    size_t size = 0;
    void *utf8 = lx_host_clipboard_text_utf8(codepage, text, strlen(text), &size);
    if (!utf8)
        return NULL;
    char *title = malloc(size + 1);
    if (title)
    {
        memcpy(title, utf8, size);
        title[size] = 0;
    }
    free(utf8);
    return title;
}

enum { WPM_TEXT = 1, WNDPARAMS_WIRE_SIZE = 28 };

typedef struct
{
    ULONG status, length;
    PSZ text;
    ULONG presentation_size;
    PVOID presentation;
    ULONG control_size;
    PVOID control;
} WindowParameters;

BOOL WinSetWindowText(HWND handle, PSZ text)
{
    AnchorBlock *anchor = getAnchorBlockNoHAB();
    Window *window = anchor ? getWindowFromHWND(anchor, handle) : NULL;
    if (!window || !text)
        return FALSE;
    size_t length = strlen(text);
    if (length > UINT32_MAX - WNDPARAMS_WIRE_SIZE - PM_GUEST_PAGE_SIZE)
        return FALSE;
    if (!isGuestProcedure(window->window_proc))
    {
        WindowParameters parameters = {WPM_TEXT, (ULONG)length, text, 0, NULL, 0, NULL};
        return sendMessage(window, WM_SETWINDOWPARAMS, &parameters, 0) != 0;
    }
    size_t size = (WNDPARAMS_WIRE_SIZE + length + PM_GUEST_PAGE_SIZE) &
                  ~(size_t)(PM_GUEST_PAGE_SIZE - 1);
    LxExecution *execution = GProcessState.execution;
    LxGuestMapping *mapping = lx_execution_map(execution, 0, size, LX_GUEST_READ | LX_GUEST_WRITE, 0);
    if (!mapping)
        return FALSE;
    uint8 *wire = lx_execution_mapping_host(mapping);
    uint32 address = lx_execution_mapping_address(mapping);
    memset(wire, 0, WNDPARAMS_WIRE_SIZE);
    lx_guest_store_u32(wire, WPM_TEXT);
    lx_guest_store_u32(wire + 4, (ULONG)length);
    lx_guest_store_u32(wire + 8, address + WNDPARAMS_WIRE_SIZE);
    memcpy(wire + WNDPARAMS_WIRE_SIZE, text, length + 1);
    BOOL result = sendMessage(window, WM_SETWINDOWPARAMS, (MPARAM)(uintptr_t)address, 0) != 0;
    lx_execution_unmap(execution, mapping);
    return result;
}

BOOL setWindowTextParameter(Window *window, MPARAM address)
{
    if (!address)
        return FALSE;
    char *copy;
    if (TWOINE_PORTABLE_LOADER && GProcessState.execution && (uintptr_t)address <= UINT32_MAX)
    {
        uint8 wire[WNDPARAMS_WIRE_SIZE];
        if (!controlRead(address, wire, sizeof wire) || lx_guest_load_u32(wire) != WPM_TEXT)
            return FALSE;
        copy = controlCopyText((MPARAM)(uintptr_t)lx_guest_load_u32(wire + 8));
    }
    else
    {
        const WindowParameters *params = address;
        if (params->status != WPM_TEXT || !params->text)
            return FALSE;
        copy = strdup(params->text);
    }
    if (!copy)
        return FALSE;
    HWND handle = window->hwnd;
    free(window->text);
    window->text = copy;
    if (window->parent == &desktop_window)
    {
        char *title = lx_pm_host_title(copy);
        lx_host_window_title(window->heavy.window, title ? title : copy);
        free(title);
    }
    HWND title = isFrameWindow(window) ? WinWindowFromID(handle, FID_TITLEBAR) : 0;
    if (title)
        WinSetWindowText(title, copy);
    WinInvalidateRect(handle, NULL, FALSE);
    controlTextChanged(window);
    return TRUE;
}

LONG WinQueryWindowTextLength(HWND handle)
{
    AnchorBlock *anchor = getAnchorBlockNoHAB();
    Window *window = anchor ? getWindowFromHWND(anchor, handle) : NULL;
    return window && window->text ? (LONG)strlen(window->text) : 0;
}

LONG WinQueryWindowText(HWND handle, LONG capacity, PCHAR output)
{
    AnchorBlock *anchor = getAnchorBlockNoHAB();
    Window *window = anchor ? getWindowFromHWND(anchor, handle) : NULL;
    if (!window || capacity <= 0 || !output)
        return 0;
    const char *text = window->text ? window->text : "";
    size_t size = strlen(text);
    if (size >= (size_t)capacity)
        size = (size_t)capacity - 1;
    memcpy(output, text, size);
    output[size] = 0;
    return (LONG)size;
}

BOOL WinSetDlgItemText(HWND dialog, ULONG id, PSZ text)
{
    return WinSetWindowText(WinWindowFromID(dialog, id), text);
}

LONG WinQueryDlgItemTextLength(HWND dialog, ULONG id)
{
    HWND child = WinWindowFromID(dialog, id);
    return child ? WinQueryWindowTextLength(child) : 0;
}

ULONG WinQueryDlgItemText(HWND dialog, ULONG id, LONG capacity, PCHAR output)
{
    return (ULONG)WinQueryWindowText(WinWindowFromID(dialog, id), capacity, output);
}
