#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef NTDDI_VERSION
#define NTDDI_VERSION 0x0A000002
#endif

#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <vssym32.h>

#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

namespace {

constexpr UINT IDI_APP = 101;
constexpr int IDC_STATUS_TOP = 1001;
constexpr int IDC_CHK_PAUSE = 1002;
constexpr int IDC_BTN_CLEAR = 1003;
constexpr int IDC_LIST = 1004;
constexpr int IDC_STATUS_BOTTOM = 1005;

constexpr int kMaxMenuDepth = 16;

struct MenuRow {
    int index = 0;
    int depth = 0;
    UINT id = 0;
    bool isSeparator = false;
    bool isGrayed = false;
    std::wstring rawLabel;
    std::wstring displayLabel;
};

HWND g_hWnd = nullptr;
HWND g_hStatusTop = nullptr;
HWND g_hChkPause = nullptr;
HWND g_hBtnClear = nullptr;
HWND g_hList = nullptr;
HWND g_hStatusBottom = nullptr;

HFONT g_hFont = nullptr;
HIMAGELIST g_hRowImageList = nullptr;
HTHEME g_hButtonTheme = nullptr;
HWINEVENTHOOK g_eventHook = nullptr;

UINT g_dpi = 96;
bool g_paused = false;
std::vector<MenuRow> g_rows;

int ScaleDpi(int value, UINT dpi)
{
    return MulDiv(value, static_cast<int>(dpi), 96);
}

void UpdateFontsAndTheme(UINT dpi)
{
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    HFONT newFont = nullptr;
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi)) {
        newFont = CreateFontIndirectW(&ncm.lfMessageFont);
    }
    if (!newFont) {
        newFont = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    }

    if (g_hFont) {
        DeleteObject(g_hFont);
        g_hFont = nullptr;
    }
    if (newFont != GetStockObject(DEFAULT_GUI_FONT)) {
        g_hFont = newFont;
    }

    const HWND controls[] = {g_hStatusTop, g_hChkPause, g_hBtnClear, g_hList, g_hStatusBottom};
    for (HWND ctrl : controls) {
        if (ctrl) {
            SendMessageW(ctrl, WM_SETFONT, reinterpret_cast<WPARAM>(newFont), TRUE);
        }
    }

    if (g_hList) {
        HIMAGELIST oldImgList = ListView_GetImageList(g_hList, LVSIL_SMALL);
        HIMAGELIST newImgList = ImageList_Create(1, ScaleDpi(24, dpi), ILC_COLOR32, 1, 0);
        if (newImgList) {
            ListView_SetImageList(g_hList, newImgList, LVSIL_SMALL);
            if (oldImgList && oldImgList == g_hRowImageList) {
                ImageList_Destroy(oldImgList);
            }
            g_hRowImageList = newImgList;
        }
    }

    if (g_hButtonTheme) {
        CloseThemeData(g_hButtonTheme);
        g_hButtonTheme = nullptr;
    }
    if (g_hWnd) {
        g_hButtonTheme = OpenThemeData(g_hWnd, L"BUTTON");
    }
}

void UpdateColumnWidthsForClient()
{
    if (!g_hList) {
        return;
    }

    RECT listRc{};
    GetClientRect(g_hList, &listRc);
    const int listClientWidth = listRc.right - listRc.left;
    const int fixedWidth =
        ListView_GetColumnWidth(g_hList, 0) +
        ListView_GetColumnWidth(g_hList, 1) +
        ListView_GetColumnWidth(g_hList, 2);
    int labelWidth = listClientWidth - fixedWidth;
    const int minLabelWidth = ScaleDpi(160, g_dpi);
    if (labelWidth < minLabelWidth) {
        labelWidth = minLabelWidth;
    }
    ListView_SetColumnWidth(g_hList, 3, labelWidth);
}

void LayoutControls()
{
    if (!g_hWnd) {
        return;
    }

    RECT rc{};
    GetClientRect(g_hWnd, &rc);
    const int width = rc.right - rc.left;
    const int height = rc.bottom - rc.top;

    const int margin = ScaleDpi(8, g_dpi);
    const int gap = ScaleDpi(8, g_dpi);
    const int topHeight = ScaleDpi(26, g_dpi);
    const int bottomHeight = ScaleDpi(22, g_dpi);
    const int btnWidth = ScaleDpi(76, g_dpi);
    const int chkWidth = ScaleDpi(86, g_dpi);

    const int rightControlsWidth = chkWidth + gap + btnWidth;
    int topLabelWidth = width - margin * 2 - rightControlsWidth - gap;
    if (topLabelWidth < ScaleDpi(100, g_dpi)) {
        topLabelWidth = ScaleDpi(100, g_dpi);
    }

    MoveWindow(g_hStatusTop, margin, margin + ScaleDpi(3, g_dpi), topLabelWidth, topHeight - ScaleDpi(3, g_dpi), TRUE);
    MoveWindow(g_hChkPause, width - margin - rightControlsWidth, margin, chkWidth, topHeight, TRUE);
    MoveWindow(g_hBtnClear, width - margin - btnWidth, margin, btnWidth, topHeight, TRUE);

    const int listTop = margin + topHeight + gap;
    int listHeight = height - listTop - margin - bottomHeight - gap;
    if (listHeight < ScaleDpi(80, g_dpi)) {
        listHeight = ScaleDpi(80, g_dpi);
    }
    MoveWindow(g_hList, margin, listTop, width - margin * 2, listHeight, TRUE);

    const int bottomTop = listTop + listHeight + gap;
    MoveWindow(g_hStatusBottom, margin, bottomTop, width - margin * 2, bottomHeight, TRUE);

    UpdateColumnWidthsForClient();
}

void SetBottomStatus(const std::wstring& text)
{
    if (g_hStatusBottom) {
        SetWindowTextW(g_hStatusBottom, text.c_str());
    }
}

void SetTopStatus(const std::wstring& text)
{
    if (g_hStatusTop) {
        SetWindowTextW(g_hStatusTop, text.c_str());
    }
}

bool CopyTextToClipboard(HWND owner, const std::wstring& text)
{
    if (!OpenClipboard(owner)) {
        return false;
    }

    if (!EmptyClipboard()) {
        CloseClipboard();
        return false;
    }

    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hMem) {
        CloseClipboard();
        return false;
    }

    void* dst = GlobalLock(hMem);
    if (!dst) {
        GlobalFree(hMem);
        CloseClipboard();
        return false;
    }
    wmemcpy(static_cast<wchar_t*>(dst), text.c_str(), text.size() + 1);
    GlobalUnlock(hMem);

    if (!SetClipboardData(CF_UNICODETEXT, hMem)) {
        GlobalFree(hMem);
        CloseClipboard();
        return false;
    }

    CloseClipboard();
    return true;
}

std::wstring EscapeJsonString(const std::wstring& input)
{
    std::wstring out;
    out.reserve(input.size());
    for (wchar_t ch : input) {
        switch (ch) {
        case L'\\':
            out += L"\\\\";
            break;
        case L'"':
            out += L"\\\"";
            break;
        case L'\b':
            out += L"\\b";
            break;
        case L'\f':
            out += L"\\f";
            break;
        case L'\n':
            out += L"\\n";
            break;
        case L'\r':
            out += L"\\r";
            break;
        case L'\t':
            out += L"\\t";
            break;
        default:
            if (static_cast<unsigned int>(ch) < 0x20u) {
                wchar_t buf[7] = {};
                swprintf_s(buf, L"\\u%04x", static_cast<unsigned int>(ch));
                out += buf;
            } else {
                out.push_back(ch);
            }
            break;
        }
    }
    return out;
}

std::wstring FormatBlockListEntry(const std::wstring& label)
{
    return L"    { \"menu\":\"\", \"text\": \"" + EscapeJsonString(label) + L"\" },";
}

void CopyRowLabel(int rowIndex)
{
    if (rowIndex < 0 || static_cast<size_t>(rowIndex) >= g_rows.size()) {
        return;
    }

    const MenuRow& row = g_rows[static_cast<size_t>(rowIndex)];
    if (row.isSeparator || row.rawLabel.empty()) {
        return;
    }

    const std::wstring entry = FormatBlockListEntry(row.rawLabel);
    if (CopyTextToClipboard(g_hWnd, entry)) {
        SetBottomStatus(L"コピーしました: " + entry);
    } else {
        SetBottomStatus(L"クリップボードへのコピーに失敗しました");
    }
}

void CollectMenuItems(HMENU hMenu, int depth, std::vector<MenuRow>& out)
{
    if (!hMenu || depth > kMaxMenuDepth) {
        return;
    }

    const int count = GetMenuItemCount(hMenu);
    if (count <= 0) {
        return;
    }

    const std::wstring indent(static_cast<size_t>(depth) * 2, L' ');

    for (int i = 0; i < count; ++i) {
        MENUITEMINFOW mii{};
        mii.cbSize = sizeof(mii);
        mii.fMask = MIIM_ID | MIIM_STRING | MIIM_STATE | MIIM_FTYPE | MIIM_SUBMENU;

        wchar_t buf[1024] = {};
        mii.dwTypeData = buf;
        mii.cch = static_cast<UINT>(_countof(buf));

        if (!GetMenuItemInfoW(hMenu, i, TRUE, &mii)) {
            continue;
        }

        MenuRow row;
        row.index = i;
        row.depth = depth;

        if (mii.fType & MFT_SEPARATOR) {
            row.isSeparator = true;
            row.id = 0;
            row.displayLabel = indent + L"-------- (separator)";
            out.push_back(std::move(row));
            continue;
        }

        row.isGrayed = (mii.fState & MFS_GRAYED) != 0;
        row.id = mii.wID;
        row.rawLabel = buf;
        row.displayLabel = indent + buf;
        out.push_back(std::move(row));

        if (mii.hSubMenu) {
            CollectMenuItems(mii.hSubMenu, depth + 1, out);
        }
    }
}

void PopulateListView()
{
    if (!g_hList) {
        return;
    }

    SendMessageW(g_hList, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(g_hList);

    for (size_t i = 0; i < g_rows.size(); ++i) {
        const MenuRow& row = g_rows[i];

        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = static_cast<int>(i);
        item.iSubItem = 0;
        wchar_t emptyBuf[] = L"";
        item.pszText = emptyBuf;
        ListView_InsertItem(g_hList, &item);

        wchar_t idxBuf[16] = {};
        swprintf_s(idxBuf, L"%02d", row.index);
        ListView_SetItemText(g_hList, static_cast<int>(i), 1, idxBuf);

        wchar_t idBuf[32] = {};
        if (!row.isSeparator) {
            swprintf_s(idBuf, L"%u", row.id);
        }
        ListView_SetItemText(g_hList, static_cast<int>(i), 2, idBuf);

        std::wstring label = row.displayLabel;
        ListView_SetItemText(g_hList, static_cast<int>(i), 3, label.empty() ? emptyBuf : &label[0]);
    }

    SendMessageW(g_hList, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_hList, nullptr, TRUE);
}

void ClearInspectorTable()
{
    g_rows.clear();
    if (g_hList) {
        ListView_DeleteAllItems(g_hList);
    }
    SetTopStatus(L"右クリックしてメニューを検出してください");
    SetBottomStatus(L"クリアしました");
}

void CALLBACK WinEventProc(
    HWINEVENTHOOK /*hWinEventHook*/,
    DWORD event,
    HWND hwnd,
    LONG /*idObject*/,
    LONG /*idChild*/,
    DWORD /*dwEventThread*/,
    DWORD /*dwmsEventTime*/)
{
    if (event != EVENT_SYSTEM_MENUPOPUPSTART || g_paused || !g_hWnd) {
        return;
    }

    DWORD_PTR msgResult = 0;
    if (!SendMessageTimeoutW(hwnd, MN_GETHMENU, 0, 0, SMTO_ABORTIFHUNG, 200, &msgResult)) {
        return;
    }

    HMENU hMenu = reinterpret_cast<HMENU>(msgResult);
    if (!hMenu || !IsMenu(hMenu)) {
        return;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);

    wchar_t winClass[256] = {};
    GetClassNameW(hwnd, winClass, static_cast<int>(_countof(winClass)));

    std::vector<MenuRow> captured;
    CollectMenuItems(hMenu, 0, captured);

    g_rows = std::move(captured);
    PopulateListView();

    wchar_t topBuf[512] = {};
    swprintf_s(
        topBuf,
        L"Class: %ls | PID: %lu | 項目数: %zu",
        winClass[0] ? winClass : L"(unknown)",
        pid,
        g_rows.size());
    SetTopStatus(topBuf);
    SetBottomStatus(L"メニューを検出しました");
}

LRESULT HandleListCustomDraw(NMLVCUSTOMDRAW* cd)
{
    switch (cd->nmcd.dwDrawStage) {
    case CDDS_PREPAINT:
        return CDRF_NOTIFYITEMDRAW;

    case CDDS_ITEMPREPAINT:
        return CDRF_NOTIFYSUBITEMDRAW;

    case CDDS_ITEMPREPAINT | CDDS_SUBITEM: {
        const size_t itemIdx = static_cast<size_t>(cd->nmcd.dwItemSpec);
        if (itemIdx >= g_rows.size()) {
            return CDRF_DODEFAULT;
        }
        const MenuRow& row = g_rows[itemIdx];
        const bool isSelected =
            (ListView_GetItemState(g_hList, static_cast<int>(itemIdx), LVIS_SELECTED) & LVIS_SELECTED) != 0;

        if (cd->iSubItem == 0) {
            RECT cellRc = cd->nmcd.rc;
            cellRc.right = cellRc.left + ListView_GetColumnWidth(g_hList, 0);

            HBRUSH bgBrush = nullptr;
            if (isSelected) {
                bgBrush = GetSysColorBrush(GetFocus() == g_hList ? COLOR_HIGHLIGHT : COLOR_BTNFACE);
            } else {
                bgBrush = GetSysColorBrush(COLOR_WINDOW);
            }
            FillRect(cd->nmcd.hdc, &cellRc, bgBrush);

            if (!row.isSeparator && !row.rawLabel.empty()) {
                RECT btnRc = cellRc;
                InflateRect(&btnRc, -ScaleDpi(4, g_dpi), -ScaleDpi(2, g_dpi));
                if (btnRc.right > btnRc.left && btnRc.bottom > btnRc.top) {
                    if (g_hButtonTheme) {
                        DrawThemeBackground(g_hButtonTheme, cd->nmcd.hdc, BP_PUSHBUTTON, PBS_NORMAL, &btnRc, nullptr);
                    } else {
                        DrawFrameControl(cd->nmcd.hdc, &btnRc, DFC_BUTTON, DFCS_BUTTONPUSH);
                    }

                    const int oldBk = SetBkMode(cd->nmcd.hdc, TRANSPARENT);
                    const COLORREF oldColor = SetTextColor(cd->nmcd.hdc, GetSysColor(COLOR_BTNTEXT));
                    HGDIOBJ oldFont = g_hFont ? SelectObject(cd->nmcd.hdc, g_hFont) : nullptr;

                    DrawTextW(cd->nmcd.hdc, L"Copy", -1, &btnRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

                    if (oldFont) {
                        SelectObject(cd->nmcd.hdc, oldFont);
                    }
                    SetTextColor(cd->nmcd.hdc, oldColor);
                    SetBkMode(cd->nmcd.hdc, oldBk);
                }
            }
            return CDRF_SKIPDEFAULT;
        }

        if (!isSelected && (row.isSeparator || row.isGrayed)) {
            cd->clrText = GetSysColor(COLOR_GRAYTEXT);
            return CDRF_NEWFONT;
        }
        return CDRF_DODEFAULT;
    }
    }

    return CDRF_DODEFAULT;
}

void InitializeControls(HWND hWnd, HINSTANCE hInstance)
{
    g_dpi = GetDpiForWindow(hWnd);
    if (g_dpi == 0) {
        g_dpi = 96;
    }

    g_hStatusTop = CreateWindowExW(
        0,
        L"STATIC",
        L"右クリックしてメニューを検出してください",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS,
        0, 0, 0, 0,
        hWnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATUS_TOP)),
        hInstance,
        nullptr);

    g_hChkPause = CreateWindowExW(
        0,
        L"BUTTON",
        L"一時停止",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        0, 0, 0, 0,
        hWnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHK_PAUSE)),
        hInstance,
        nullptr);

    g_hBtnClear = CreateWindowExW(
        0,
        L"BUTTON",
        L"クリア",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        0, 0, 0, 0,
        hWnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_CLEAR)),
        hInstance,
        nullptr);

    g_hList = CreateWindowExW(
        0,
        WC_LISTVIEWW,
        L"",
        WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP |
            LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_SHAREIMAGELISTS,
        0, 0, 0, 0,
        hWnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LIST)),
        hInstance,
        nullptr);

    ListView_SetExtendedListViewStyle(
        g_hList,
        LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);

    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;

    wchar_t colCopy[] = L"Copy";
    col.fmt = LVCFMT_CENTER;
    col.cx = ScaleDpi(64, g_dpi);
    col.pszText = colCopy;
    ListView_InsertColumn(g_hList, 0, &col);

    wchar_t colIndex[] = L"#";
    col.fmt = LVCFMT_RIGHT;
    col.cx = ScaleDpi(48, g_dpi);
    col.pszText = colIndex;
    ListView_InsertColumn(g_hList, 1, &col);

    wchar_t colId[] = L"ID";
    col.fmt = LVCFMT_RIGHT;
    col.cx = ScaleDpi(80, g_dpi);
    col.pszText = colId;
    ListView_InsertColumn(g_hList, 2, &col);

    wchar_t colLabel[] = L"ラベル";
    col.fmt = LVCFMT_LEFT;
    col.cx = ScaleDpi(500, g_dpi);
    col.pszText = colLabel;
    ListView_InsertColumn(g_hList, 3, &col);

    g_hStatusBottom = CreateWindowExW(
        0,
        L"STATIC",
        L"準備完了",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS,
        0, 0, 0, 0,
        hWnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATUS_BOTTOM)),
        hInstance,
        nullptr);

    UpdateFontsAndTheme(g_dpi);
    LayoutControls();
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_CREATE: {
        g_hWnd = hWnd;
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        InitializeControls(hWnd, cs->hInstance);
        return 0;
    }

    case WM_SIZE:
        LayoutControls();
        return 0;

    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
        mmi->ptMinTrackSize.x = ScaleDpi(420, g_dpi);
        mmi->ptMinTrackSize.y = ScaleDpi(260, g_dpi);
        return 0;
    }

    case WM_DPICHANGED: {
        g_dpi = HIWORD(wParam);
        if (g_dpi == 0) {
            g_dpi = 96;
        }
        UpdateFontsAndTheme(g_dpi);
        ListView_SetColumnWidth(g_hList, 0, ScaleDpi(64, g_dpi));
        ListView_SetColumnWidth(g_hList, 1, ScaleDpi(48, g_dpi));
        ListView_SetColumnWidth(g_hList, 2, ScaleDpi(80, g_dpi));

        const auto* suggestedRc = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(
            hWnd,
            nullptr,
            suggestedRc->left,
            suggestedRc->top,
            suggestedRc->right - suggestedRc->left,
            suggestedRc->bottom - suggestedRc->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
        LayoutControls();
        return 0;
    }

    case WM_CTLCOLORSTATIC: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        SetBkMode(hdc, TRANSPARENT);
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_BTNFACE));
    }

    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);
        if (id == IDC_CHK_PAUSE && code == BN_CLICKED) {
            g_paused = (SendMessageW(g_hChkPause, BM_GETCHECK, 0, 0) == BST_CHECKED);
            SetBottomStatus(g_paused ? L"一時停止中" : L"監視を再開しました");
            return 0;
        }
        if (id == IDC_BTN_CLEAR && code == BN_CLICKED) {
            ClearInspectorTable();
            return 0;
        }
        break;
    }

    case WM_NOTIFY: {
        const auto* nmhdr = reinterpret_cast<const NMHDR*>(lParam);
        if (nmhdr->idFrom == static_cast<UINT_PTR>(IDC_LIST)) {
            if (nmhdr->code == NM_CUSTOMDRAW) {
                return HandleListCustomDraw(reinterpret_cast<NMLVCUSTOMDRAW*>(lParam));
            }
            if (nmhdr->code == NM_CLICK) {
                const auto* nmia = reinterpret_cast<const NMITEMACTIVATE*>(lParam);
                if (nmia->iItem >= 0 && nmia->iSubItem == 0) {
                    CopyRowLabel(nmia->iItem);
                }
                return 0;
            }
            if (nmhdr->code == LVN_KEYDOWN) {
                const auto* lvkd = reinterpret_cast<const NMLVKEYDOWN*>(lParam);
                if (lvkd->wVKey == 'C' && (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
                    const int sel = ListView_GetNextItem(g_hList, -1, LVNI_SELECTED);
                    if (sel >= 0) {
                        CopyRowLabel(sel);
                    }
                }
                return 0;
            }
        }
        break;
    }

    case WM_DESTROY:
        if (g_eventHook) {
            UnhookWinEvent(g_eventHook);
            g_eventHook = nullptr;
        }
        if (g_hButtonTheme) {
            CloseThemeData(g_hButtonTheme);
            g_hButtonTheme = nullptr;
        }
        if (g_hFont) {
            DeleteObject(g_hFont);
            g_hFont = nullptr;
        }
        if (g_hRowImageList) {
            ImageList_Destroy(g_hRowImageList);
            g_hRowImageList = nullptr;
        }
        g_hWnd = nullptr;
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow)
{
    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    HICON hAppIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hIcon = hAppIcon;
    wc.hIconSm = hAppIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(static_cast<INT_PTR>(COLOR_BTNFACE + 1));
    wc.lpszClassName = L"KeshiMenu10InspectorGUIWnd";

    if (!RegisterClassExW(&wc)) {
        return 1;
    }

    const int initW = ScaleDpi(760, 96);
    const int initH = ScaleDpi(520, 96);

    HWND hWnd = CreateWindowExW(
        0,
        L"KeshiMenu10InspectorGUIWnd",
        L"KeshiMenu10 Inspector GUI",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        initW,
        initH,
        nullptr,
        nullptr,
        hInstance,
        nullptr);
    if (!hWnd) {
        return 1;
    }

    // Adjust initial window size to current monitor DPI after creation.
    const UINT initialDpi = GetDpiForWindow(hWnd);
    if (initialDpi != 0 && initialDpi != 96) {
        SetWindowPos(
            hWnd,
            nullptr,
            0,
            0,
            ScaleDpi(760, initialDpi),
            ScaleDpi(520, initialDpi),
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    g_eventHook = SetWinEventHook(
        EVENT_SYSTEM_MENUPOPUPSTART,
        EVENT_SYSTEM_MENUPOPUPSTART,
        nullptr,
        WinEventProc,
        0,
        0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (!g_eventHook) {
        MessageBoxW(
            hWnd,
            L"SetWinEventHook の初期化に失敗しました。",
            L"KeshiMenu10 Inspector GUI",
            MB_OK | MB_ICONERROR);
        DestroyWindow(hWnd);
        return 1;
    }

    ShowWindow(hWnd, nCmdShow);
    UpdateWindow(hWnd);

    MSG msg{};
    BOOL bRet = 0;
    while ((bRet = GetMessageW(&msg, nullptr, 0, 0)) != 0) {
        if (bRet == -1) {
            break;
        }
        if (!IsDialogMessageW(hWnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    return static_cast<int>(msg.wParam);
}
