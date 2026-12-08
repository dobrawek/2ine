/* Public domain. No rights reserved. Wholly AI-authored. */
/* ctldemo: one window with every PMCTLS control, filled with data, and a log of the
   notifications they send. Runs on OS/2 and on 2ine.

   PM registers the PMCTLS classes itself. Where a class is missing (2ine running the
   original PMCTLS.DLL as a guest module), the demo calls the DLL's registration entry
   points, imported by ordinal in the link step. "ctldemo /R" calls them regardless.

   Build with Open Watcom 2 (see docs/original-pmctls.md):
     wcc386 -za99 -bt=os2 -mf -5 -Ox ctldemo.c
     wlink system os2v2_pm name ctldemo.exe option stack=262144 file ctldemo.obj
           import RegisterNotebook PMCTLS.7 import RegisterValueSet PMCTLS.8
           import RegisterSlider PMCTLS.9 import RegisterContainer PMCTLS.10
           import RegisterSpinButton PMCTLS.11 import RegisterCircularSlider PMCTLS.23 */
#define INCL_WIN
#define INCL_GPI
#define INCL_DOS
#include <os2.h>
#include <stdio.h>
#include <string.h>

BOOL APIENTRY RegisterNotebook(VOID);       /* PMCTLS.7 */
BOOL APIENTRY RegisterValueSet(VOID);       /* PMCTLS.8 */
BOOL APIENTRY RegisterSlider(VOID);         /* PMCTLS.9 */
BOOL APIENTRY RegisterContainer(VOID);      /* PMCTLS.10 */
BOOL APIENTRY RegisterSpinButton(VOID);     /* PMCTLS.11 */
BOOL APIENTRY RegisterCircularSlider(VOID); /* PMCTLS.23 */

enum
{
    ID_FRAME = 1,
    ID_SLIDER = 101,
    ID_SPIN,
    ID_MONTH,
    ID_DIAL,
    ID_VALUESET,
    ID_CONTAINER,
    ID_NOTEBOOK,
    ID_LOG,
    ID_LABEL = 200,
    ID_PAGE = 300,
    CLIENT_WIDTH = 760,
    CLIENT_HEIGHT = 470,
    LOG_LINES = 200
};

typedef struct FILEREC
{
    RECORDCORE core;
    PSZ name;
    ULONG size;
    PSZ kind;
} FILEREC;

static const struct
{
    PSZ name;
    ULONG size;
    PSZ kind;
} Files[] = {
    {"CONFIG.SYS", 4312, "System"}, {"AUTOEXEC.BAT", 187, "Batch"},
    {"README", 10240, "Text"},      {"PMCTLS.DLL", 913331, "Library"},
    {"E.EXE", 68277, "Program"},    {"OS2.INI", 524288, "Profile"},
};

static PSZ Months[] = {"January", "February", "March",     "April",   "May",      "June",
                       "July",    "August",   "September", "October", "November", "December"};

static HAB Hab;
static HWND Log;

static VOID logLine(PSZ text)
{
    SHORT count = SHORT1FROMMR(WinSendMsg(Log, LM_QUERYITEMCOUNT, 0, 0));
    if (count >= LOG_LINES)
        WinSendMsg(Log, LM_DELETEITEM, MPFROMSHORT(0), 0);
    SHORT item = SHORT1FROMMR(WinSendMsg(Log, LM_INSERTITEM, MPFROMSHORT(LIT_END), MPFROMP(text)));
    WinSendMsg(Log, LM_SETTOPINDEX, MPFROMSHORT(item), 0);
}

static VOID ensureClass(PSZ class, BOOL(APIENTRY *registerClass)(VOID), PSZ name, BOOL force)
{
    CLASSINFO info;
    CHAR line[80];
    if (!force && WinQueryClassInfo(Hab, class, &info))
        return;
    sprintf(line, "%s: registered by the demo, result %lu", name, (ULONG)registerClass());
    if (Log)
        logLine(line);
}

static HWND label(HWND parent, PSZ text, LONG x, LONG y, LONG width)
{
    static ULONG next = ID_LABEL;
    return WinCreateWindow(parent, WC_STATIC, text, WS_VISIBLE | SS_TEXT | DT_LEFT | DT_BOTTOM, x,
                           y, width, 18, parent, HWND_TOP, next++, NULL, NULL);
}

static VOID createSlider(HWND parent)
{
    SLDCDATA data;
    CHAR text[8];
    USHORT tick;
    HWND slider;
    memset(&data, 0, sizeof data);
    data.cbSize = sizeof data;
    data.usScale1Increments = 11;
    label(parent, "Slider", 10, 445, 200);
    slider =
        WinCreateWindow(parent, WC_SLIDER, "",
                        WS_VISIBLE | WS_TABSTOP | SLS_HORIZONTAL | SLS_CENTER | SLS_PRIMARYSCALE1 |
                            SLS_HOMELEFT | SLS_BUTTONSLEFT | SLS_SNAPTOINCREMENT,
                        10, 385, 360, 58, parent, HWND_TOP, ID_SLIDER, &data, NULL);
    WinSendMsg(slider, SLM_SETTICKSIZE, MPFROM2SHORT(SMA_SETALLTICKS, 6), 0);
    for (tick = 0; tick <= 10; tick += 5)
    {
        sprintf(text, "%u", tick * 10);
        WinSendMsg(slider, SLM_SETSCALETEXT, MPFROMSHORT(tick), MPFROMP(text));
    }
    WinSendMsg(slider, SLM_SETSLIDERINFO, MPFROM2SHORT(SMA_SLIDERARMPOSITION, SMA_INCREMENTVALUE),
               MPFROMSHORT(4));
}

static VOID createSpinButtons(HWND parent)
{
    HWND spin;
    label(parent, "Spin buttons", 390, 445, 200);
    spin = WinCreateWindow(parent, WC_SPINBUTTON, "",
                           WS_VISIBLE | WS_TABSTOP | SPBS_MASTER | SPBS_NUMERICONLY |
                               SPBS_JUSTRIGHT | SPBS_FASTSPIN,
                           390, 414, 90, 26, parent, HWND_TOP, ID_SPIN, NULL, NULL);
    WinSendMsg(spin, SPBM_SETLIMITS, MPFROMLONG(100), MPFROMLONG(0));
    WinSendMsg(spin, SPBM_SETCURRENTVALUE, MPFROMLONG(42), 0);
    spin = WinCreateWindow(parent, WC_SPINBUTTON, "",
                           WS_VISIBLE | WS_TABSTOP | SPBS_MASTER | SPBS_READONLY | SPBS_JUSTLEFT,
                           490, 414, 125, 26, parent, HWND_TOP, ID_MONTH, NULL, NULL);
    WinSendMsg(spin, SPBM_SETARRAY, MPFROMP(Months), MPFROMSHORT(12));
    WinSendMsg(spin, SPBM_SETCURRENTVALUE, MPFROMLONG(11), 0);
}

static VOID createDial(HWND parent)
{
    HWND dial = WinCreateWindow(parent, WC_CIRCULARSLIDER, "Volume",
                                WS_VISIBLE | WS_TABSTOP | CSS_POINTSELECT | CSS_MIDPOINT, 630, 335,
                                120, 130, parent, HWND_TOP, ID_DIAL, NULL, NULL);
    WinSendMsg(dial, CSM_SETRANGE, MPFROMLONG(0), MPFROMLONG(100));
    WinSendMsg(dial, CSM_SETINCREMENT, MPFROMLONG(1), MPFROMLONG(10));
    WinSendMsg(dial, CSM_SETVALUE, MPFROMLONG(35), 0);
}

static VOID createValueSet(HWND parent)
{
    VSCDATA data;
    USHORT row, column;
    HWND set;
    data.cbSize = sizeof data;
    data.usRowCount = 2;
    data.usColumnCount = 8;
    label(parent, "Value set", 10, 362, 200);
    set = WinCreateWindow(parent, WC_VALUESET, "",
                          WS_VISIBLE | WS_TABSTOP | VS_COLORINDEX | VS_BORDER | VS_ITEMBORDER, 10,
                          270, 360, 90, parent, HWND_TOP, ID_VALUESET, &data, NULL);
    for (row = 1; row <= 2; row++)
        for (column = 1; column <= 8; column++)
            WinSendMsg(set, VM_SETITEM, MPFROM2SHORT(row, column),
                       MPFROMLONG((row - 1) * 8 + column - 1));
    WinSendMsg(set, VM_SELECTITEM, MPFROM2SHORT(1, 3), 0);
}

static VOID createContainer(HWND parent)
{
    CNRINFO info;
    FIELDINFO *field, *first;
    FIELDINFOINSERT fieldInsert;
    RECORDINSERT insert;
    FILEREC *record, *firstRecord;
    ULONG i;
    HWND container;
    label(parent, "Container", 390, 362, 200);
    container = WinCreateWindow(parent, WC_CONTAINER, "",
                                WS_VISIBLE | WS_TABSTOP | CCS_SINGLESEL | CCS_READONLY, 390, 204,
                                230, 156, parent, HWND_TOP, ID_CONTAINER, NULL, NULL);

    first = field =
        (FIELDINFO *)PVOIDFROMMR(WinSendMsg(container, CM_ALLOCDETAILFIELDINFO, MPFROMSHORT(3), 0));
    if (field)
    {
        field->flData = CFA_STRING | CFA_HORZSEPARATOR | CFA_SEPARATOR;
        field->flTitle = CFA_FITITLEREADONLY;
        field->pTitleData = "Name";
        field->offStruct = FIELDOFFSET(FILEREC, name);
        field = field->pNextFieldInfo;
        field->flData = CFA_ULONG | CFA_RIGHT | CFA_HORZSEPARATOR | CFA_SEPARATOR;
        field->flTitle = CFA_FITITLEREADONLY | CFA_RIGHT;
        field->pTitleData = "Size";
        field->offStruct = FIELDOFFSET(FILEREC, size);
        field = field->pNextFieldInfo;
        field->flData = CFA_STRING | CFA_HORZSEPARATOR;
        field->flTitle = CFA_FITITLEREADONLY;
        field->pTitleData = "Kind";
        field->offStruct = FIELDOFFSET(FILEREC, kind);
        memset(&fieldInsert, 0, sizeof fieldInsert);
        fieldInsert.cb = sizeof fieldInsert;
        fieldInsert.pFieldInfoOrder = (PFIELDINFO)CMA_FIRST;
        fieldInsert.fInvalidateFieldInfo = TRUE;
        fieldInsert.cFieldInfoInsert = 3;
        WinSendMsg(container, CM_INSERTDETAILFIELDINFO, MPFROMP(first), MPFROMP(&fieldInsert));
    }

    memset(&info, 0, sizeof info);
    info.cb = sizeof info;
    info.pszCnrTitle = "Files";
    info.flWindowAttr = CV_DETAIL | CA_DETAILSVIEWTITLES | CA_CONTAINERTITLE | CA_TITLESEPARATOR;
    WinSendMsg(container, CM_SETCNRINFO, MPFROMP(&info),
               MPFROMLONG(CMA_FLWINDOWATTR | CMA_CNRTITLE));

    firstRecord = record = (FILEREC *)PVOIDFROMMR(
        WinSendMsg(container, CM_ALLOCRECORD, MPFROMLONG(sizeof(FILEREC) - sizeof(RECORDCORE)),
                   MPFROMSHORT(sizeof Files / sizeof Files[0])));
    for (i = 0; record && i < sizeof Files / sizeof Files[0]; i++)
    {
        record->core.pszIcon = record->core.pszText = record->core.pszName = Files[i].name;
        record->name = Files[i].name;
        record->size = Files[i].size;
        record->kind = Files[i].kind;
        record = (FILEREC *)record->core.preccNextRecord;
    }
    if (firstRecord)
    {
        memset(&insert, 0, sizeof insert);
        insert.cb = sizeof insert;
        insert.pRecordOrder = (PRECORDCORE)CMA_END;
        insert.zOrder = CMA_TOP;
        insert.fInvalidateRecord = TRUE;
        insert.cRecordsInsert = sizeof Files / sizeof Files[0];
        WinSendMsg(container, CM_INSERTRECORD, MPFROMP(firstRecord), MPFROMP(&insert));
    }
}

static VOID createNotebook(HWND parent)
{
    static const struct
    {
        PSZ tab, status, body;
    } pages[] = {
        {"General", "Page 1 of 3", "The General page.\nEach page is a static text window."},
        {"Colors", "Page 2 of 3", "The Colors page."},
        {"Fonts", "Page 3 of 3", "The Fonts page."},
    };

    ULONG i;
    HWND book;
    label(parent, "Notebook", 10, 245, 200);
    book = WinCreateWindow(parent, WC_NOTEBOOK, "",
                           WS_VISIBLE | WS_TABSTOP | BKS_SPIRALBIND | BKS_MAJORTABRIGHT |
                               BKS_BACKPAGESBR | BKS_STATUSTEXTLEFT | BKS_TABTEXTCENTER,
                           10, 30, 360, 212, parent, HWND_TOP, ID_NOTEBOOK, NULL, NULL);
    WinSendMsg(book, BKM_SETDIMENSIONS, MPFROM2SHORT(80, 26), MPFROMSHORT(BKA_MAJORTAB));
    WinSendMsg(book, BKM_SETDIMENSIONS, MPFROM2SHORT(21, 21), MPFROMSHORT(BKA_PAGEBUTTON));
    for (i = 0; i < sizeof pages / sizeof pages[0]; i++)
    {
        ULONG page = LONGFROMMR(
            WinSendMsg(book, BKM_INSERTPAGE, 0,
                       MPFROM2SHORT(BKA_MAJOR | BKA_STATUSTEXTON | BKA_AUTOPAGESIZE, BKA_LAST)));
        HWND body = WinCreateWindow(book, WC_STATIC, pages[i].body,
                                    SS_TEXT | DT_LEFT | DT_TOP | DT_WORDBREAK, 0, 0, 0, 0, book,
                                    HWND_TOP, ID_PAGE + i, NULL, NULL);
        WinSendMsg(book, BKM_SETTABTEXT, MPFROMLONG(page), MPFROMP(pages[i].tab));
        WinSendMsg(book, BKM_SETSTATUSLINETEXT, MPFROMLONG(page), MPFROMP(pages[i].status));
        WinSendMsg(book, BKM_SETPAGEWINDOWHWND, MPFROMLONG(page), MPFROMHWND(body));
    }
}

static PSZ controlName(USHORT id)
{
    switch (id)
    {
        case ID_SLIDER:
            return "slider";
        case ID_SPIN:
            return "spin button";
        case ID_MONTH:
            return "month spin button";
        case ID_DIAL:
            return "circular slider";
        case ID_VALUESET:
            return "value set";
        case ID_CONTAINER:
            return "container";
        case ID_NOTEBOOK:
            return "notebook";
    }
    return NULL;
}

static MRESULT EXPENTRY clientProc(HWND hwnd, ULONG msg, MPARAM mp1, MPARAM mp2)
{
    switch (msg)
    {
        case WM_CONTROL:
        {
            PSZ name = controlName(SHORT1FROMMP(mp1));
            CHAR line[96];
            if (name && Log)
            {
                sprintf(line, "%s: notification %u, mp2 %08lx", name, SHORT2FROMMP(mp1),
                        (ULONG)mp2);
                logLine(line);
            }
            return 0;
        }
        case WM_PAINT:
        {
            RECTL area;
            HPS ps = WinBeginPaint(hwnd, NULLHANDLE, &area);
            WinFillRect(ps, &area, SYSCLR_DIALOGBACKGROUND);
            WinEndPaint(ps);
            return 0;
        }
    }
    return WinDefWindowProc(hwnd, msg, mp1, mp2);
}

int main(int argc, char **argv)
{
    ULONG flags = FCF_TITLEBAR | FCF_SYSMENU | FCF_MINBUTTON | FCF_DLGBORDER | FCF_TASKLIST;
    BOOL force = argc > 1 && (!strcmp(argv[1], "/R") || !strcmp(argv[1], "/r"));
    RECTL area;
    HWND frame, client;
    HMQ queue;
    QMSG message;

    Hab = WinInitialize(0);
    queue = WinCreateMsgQueue(Hab, 0);
    WinRegisterClass(Hab, "CtlDemo", clientProc, 0, 0);
    frame = WinCreateStdWindow(HWND_DESKTOP, 0, &flags, "CtlDemo", "PMCTLS control demo", 0,
                               NULLHANDLE, ID_FRAME, &client);
    if (!frame)
        return 1;

    Log = WinCreateWindow(client, WC_LISTBOX, "", WS_VISIBLE | WS_TABSTOP | LS_NOADJUSTPOS, 390, 30,
                          360, 150, client, HWND_TOP, ID_LOG, NULL, NULL);
    label(client, "Notifications", 390, 182, 200);
    ensureClass(WC_SLIDER, RegisterSlider, "WC_SLIDER", force);
    ensureClass(WC_SPINBUTTON, RegisterSpinButton, "WC_SPINBUTTON", force);
    ensureClass(WC_CIRCULARSLIDER, RegisterCircularSlider, "WC_CIRCULARSLIDER", force);
    ensureClass(WC_VALUESET, RegisterValueSet, "WC_VALUESET", force);
    ensureClass(WC_CONTAINER, RegisterContainer, "WC_CONTAINER", force);
    ensureClass(WC_NOTEBOOK, RegisterNotebook, "WC_NOTEBOOK", force);

    createSlider(client);
    createSpinButtons(client);
    createDial(client);
    createValueSet(client);
    createContainer(client);
    createNotebook(client);

    area.xLeft = 60;
    area.yBottom = 60;
    area.xRight = area.xLeft + CLIENT_WIDTH;
    area.yTop = area.yBottom + CLIENT_HEIGHT;
    WinCalcFrameRect(frame, &area, FALSE);
    WinSetWindowPos(frame, HWND_TOP, area.xLeft, area.yBottom, area.xRight - area.xLeft,
                    area.yTop - area.yBottom, SWP_MOVE | SWP_SIZE | SWP_SHOW | SWP_ACTIVATE);

    while (WinGetMsg(Hab, &message, NULLHANDLE, 0, 0))
        WinDispatchMsg(Hab, &message);
    WinDestroyWindow(frame);
    WinDestroyMsgQueue(queue);
    WinTerminate(Hab);
    return 0;
}
