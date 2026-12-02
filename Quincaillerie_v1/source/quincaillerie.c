/*
 * Quincaillerie - Gestion de stock, ventes et achats  (v1.0)
 * Win32 + GDI/GDI+ + SQLite integre : aucune DLL externe.
 * Windows 7 / 8 / 10 / 11 - 32 et 64 bits.  Base : quincaillerie.db
 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define _WIN32_WINNT 0x0601
#define _WIN32_IE    0x0600
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "sqlite3.h"

/* ---------- GDI+ (API "flat") ---------- */
typedef void *GpGraphics;
typedef void *GpImage;
typedef struct { UINT32 Version; void *Callback; BOOL NoThread; BOOL NoCodecs; } GpStartupInput;
int WINAPI GdiplusStartup(ULONG_PTR *token, const GpStartupInput *in, void *out);
void WINAPI GdiplusShutdown(ULONG_PTR token);
int WINAPI GdipCreateFromHDC(HDC dc, GpGraphics *g);
int WINAPI GdipDeleteGraphics(GpGraphics g);
int WINAPI GdipSetInterpolationMode(GpGraphics g, int mode);
int WINAPI GdipSetPixelOffsetMode(GpGraphics g, int mode);
int WINAPI GdipCreateBitmapFromScan0(int w, int h, int stride, int fmt, BYTE *scan0, GpImage *bmp);
int WINAPI GdipDrawImageRectI(GpGraphics g, GpImage img, int x, int y, int w, int h);

enum { IMG_LOGO = 0, IMG_DASH, IMG_PROD, IMG_CAT, IMG_FOUR, IMG_VENTE, IMG_ACHAT, IMG_QUIT, IMG_COUNT };
enum { PG_DASH = 0, PG_PROD, PG_CAT, PG_FOUR, PG_VENTE, PG_ACHAT, PG_COUNT };

#define B_NEW   501
#define B_EDIT  502
#define B_DEL   503
#define B_VIEW  504
#define B_ADJ   505
#define ID_SEARCH 520
#define ID_FILTER 521
#define ID_LIST   530
#define ID_TIMER  1
#define BTN_NEW  1u
#define BTN_EDIT 2u
#define BTN_DEL  4u
#define BTN_VIEW 8u
#define BTN_ADJ  16u

#define S(x) MulDiv((x), g_dpi, 96)
#define COL_SIDE     RGB(27, 38, 59)
#define COL_SIDE_SEL RGB(44, 62, 95)
#define COL_SIDE_HOT RGB(35, 50, 78)
#define COL_ACC      RGB(230, 126, 34)
#define COL_BG       RGB(241, 244, 248)
#define COL_TXT      RGB(33, 43, 54)
#define COL_MUTED    RGB(112, 124, 140)
#define COL_LINE     RGB(222, 228, 238)

static sqlite3 *g_db;
static int g_dpi = 96, g_page = PG_DASH, g_hot = -1;
static wchar_t g_dbpath[MAX_PATH + 16];
static wchar_t g_msg[160] = L"";
static ULONG_PTR g_gdip;
static struct { int w, h; GpImage bmp; } g_img[IMG_COUNT];
extern const unsigned char *const g_imgdata[];

static HWND hMain, hList, hSearch, hFilter, hB[5];
static HFONT fText, fBold, fTitle, fSub, fNav, fSmall, fKpi, fBtn, fLogo, fTotal;

static RECT rcNav[7], rcSide, rcHead, rcStatus, rcCard[4];
static int g_listTop, g_cardsTop, g_dashTitleY, sideW, headH, statH;

/* indicateurs du tableau de bord */
static struct { int nProd, nLow, nVentesJour; double stockVal, caJour, benMois, achMois; } dv;

static void RefreshAll(void);

/* ================= utilitaires ================= */
static void Trim(wchar_t *s)
{
    size_t n = wcslen(s), i = 0;
    while (n > 0 && (s[n-1] == L' ' || s[n-1] == L'\t' || s[n-1] == L'\r' || s[n-1] == L'\n')) s[--n] = 0;
    while (s[i] == L' ' || s[i] == L'\t') i++;
    if (i) memmove(s, s + i, (wcslen(s + i) + 1) * sizeof(wchar_t));
}

static void FmtMoney(wchar_t *out, int n, double v, int group)
{
    wchar_t tmp[64], res[96], *dot;
    int neg = v < 0, ilen, o = 0, i;
    if (neg) v = -v;
    _snwprintf(tmp, 63, L"%.2f", v); tmp[63] = 0;
    dot = wcschr(tmp, L'.');
    ilen = dot ? (int)(dot - tmp) : (int)wcslen(tmp);
    if (neg) res[o++] = L'-';
    for (i = 0; i < ilen; i++) {
        int rem = ilen - 1 - i;
        res[o++] = tmp[i];
        if (group && rem > 0 && rem % 3 == 0) res[o++] = L' ';
    }
    if (dot) { res[o++] = L','; wcscpy(res + o, dot + 1); } else res[o] = 0;
    wcsncpy(out, res, n - 1); out[n - 1] = 0;
}

static void FmtQty(wchar_t *out, int n, double v)
{
    wchar_t tmp[64], *p;
    _snwprintf(tmp, 63, L"%.3f", v); tmp[63] = 0;
    p = tmp + wcslen(tmp);
    while (p > tmp && p[-1] == L'0') *--p = 0;
    if (p > tmp && p[-1] == L'.') *--p = 0;
    for (p = tmp; *p; p++) if (*p == L'.') *p = L',';
    wcsncpy(out, tmp, n - 1); out[n - 1] = 0;
}

static int ParseNum(const wchar_t *in, double *out)
{
    wchar_t s[64], *e, *c, *d = s;
    double v;
    for (c = (wchar_t *)in; *c && d < s + 62; c++) {
        if (*c == L' ' || *c == 0xA0) continue;
        *d++ = (*c == L',') ? L'.' : *c;
    }
    *d = 0;
    if (!s[0]) return 0;
    v = wcstod(s, &e);
    if (*e || v < 0 || v > 1e12) return 0;
    *out = v;
    return 1;
}

static void SetMsg(const wchar_t *t)
{
    wcsncpy(g_msg, t, 159); g_msg[159] = 0;
    InvalidateRect(hMain, &rcStatus, FALSE);
}

/* ================= SQLite ================= */
static int DbExec(const char *sql)
{
    char *err = NULL;
    int rc = sqlite3_exec(g_db, sql, NULL, NULL, &err);
    if (err) sqlite3_free(err);
    return rc == SQLITE_OK;
}

static sqlite3_stmt *Prep(const char *sql)
{
    sqlite3_stmt *s = NULL;
    if (sqlite3_prepare_v2(g_db, sql, -1, &s, NULL) != SQLITE_OK) return NULL;
    return s;
}

static const wchar_t *Col(sqlite3_stmt *s, int c)
{
    const wchar_t *t = (const wchar_t *)sqlite3_column_text16(s, c);
    return t ? t : L"";
}

static double Scalar(const char *sql)
{
    sqlite3_stmt *s = Prep(sql);
    double v = 0;
    if (!s) return 0;
    if (sqlite3_step(s) == SQLITE_ROW) v = sqlite3_column_double(s, 0);
    sqlite3_finalize(s);
    return v;
}

static void InitPath(void)
{
    wchar_t *slash;
    FILE *t;
    GetModuleFileNameW(NULL, g_dbpath, MAX_PATH);
    slash = wcsrchr(g_dbpath, L'\\');
    if (slash) slash[1] = 0;
    wcscat(g_dbpath, L"quincaillerie.db");
    t = _wfopen(g_dbpath, L"ab");
    if (t) { fclose(t); return; }
    {
        wchar_t app[MAX_PATH];
        if (GetEnvironmentVariableW(L"APPDATA", app, MAX_PATH)) {
            _snwprintf(g_dbpath, MAX_PATH, L"%s\\Quincaillerie", app);
            CreateDirectoryW(g_dbpath, NULL);
            _snwprintf(g_dbpath, MAX_PATH, L"%s\\Quincaillerie\\quincaillerie.db", app);
        }
    }
}

static int DbOpen(void)
{
    if (sqlite3_open16(g_dbpath, &g_db) != SQLITE_OK) return 0;
    sqlite3_busy_timeout(g_db, 3000);
    if (!DbExec(
        "CREATE TABLE IF NOT EXISTS categories(id INTEGER PRIMARY KEY AUTOINCREMENT, nom TEXT NOT NULL UNIQUE COLLATE NOCASE);"
        "CREATE TABLE IF NOT EXISTS fournisseurs(id INTEGER PRIMARY KEY AUTOINCREMENT, nom TEXT NOT NULL, telephone TEXT NOT NULL DEFAULT '', adresse TEXT NOT NULL DEFAULT '');"
        "CREATE TABLE IF NOT EXISTS produits(id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " code TEXT NOT NULL UNIQUE COLLATE NOCASE, designation TEXT NOT NULL, categorie_id INTEGER NOT NULL DEFAULT 0,"
        " unite TEXT NOT NULL DEFAULT 'Pièce', prix_achat REAL NOT NULL DEFAULT 0, prix_vente REAL NOT NULL DEFAULT 0,"
        " stock REAL NOT NULL DEFAULT 0, seuil REAL NOT NULL DEFAULT 0, emplacement TEXT NOT NULL DEFAULT '');"
        "CREATE TABLE IF NOT EXISTS ventes(id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " date_vente TEXT NOT NULL DEFAULT (datetime('now','localtime')), client TEXT NOT NULL DEFAULT '',"
        " remise REAL NOT NULL DEFAULT 0, total REAL NOT NULL, benefice REAL NOT NULL);"
        "CREATE TABLE IF NOT EXISTS lignes_vente(id INTEGER PRIMARY KEY AUTOINCREMENT, vente_id INTEGER NOT NULL,"
        " produit_id INTEGER, code TEXT, designation TEXT, qte REAL NOT NULL, prix_achat REAL NOT NULL, prix_vente REAL NOT NULL);"
        "CREATE TABLE IF NOT EXISTS achats(id INTEGER PRIMARY KEY AUTOINCREMENT,"
        " date_achat TEXT NOT NULL DEFAULT (datetime('now','localtime')), fournisseur_id INTEGER NOT NULL DEFAULT 0,"
        " fournisseur_nom TEXT NOT NULL DEFAULT '', total REAL NOT NULL);"
        "CREATE TABLE IF NOT EXISTS lignes_achat(id INTEGER PRIMARY KEY AUTOINCREMENT, achat_id INTEGER NOT NULL,"
        " produit_id INTEGER, code TEXT, designation TEXT, qte REAL NOT NULL, prix_achat REAL NOT NULL);"
        "CREATE INDEX IF NOT EXISTS ix_lv ON lignes_vente(vente_id);"
        "CREATE INDEX IF NOT EXISTS ix_la ON lignes_achat(achat_id);"
        "CREATE INDEX IF NOT EXISTS ix_pc ON produits(categorie_id);")) return 0;
    if (Scalar("SELECT COUNT(*) FROM categories") == 0) {
        DbExec("INSERT INTO categories(nom) VALUES('Outillage à main'),('Outillage électroportatif'),"
               "('Visserie et fixation'),('Plomberie et sanitaire'),('Électricité'),('Peinture et revêtements'),"
               "('Serrurerie et sécurité'),('Matériaux de construction'),('Jardin et extérieur'),('Quincaillerie générale');");
    }
    return 1;
}

static int CategoryId(const wchar_t *name, int create)
{
    sqlite3_stmt *s = Prep("SELECT id FROM categories WHERE nom=?1 COLLATE NOCASE");
    int id = 0;
    if (!s) return 0;
    sqlite3_bind_text16(s, 1, name, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(s) == SQLITE_ROW) id = sqlite3_column_int(s, 0);
    sqlite3_finalize(s);
    if (!id && create) {
        s = Prep("INSERT INTO categories(nom) VALUES(?1)");
        if (s) {
            sqlite3_bind_text16(s, 1, name, -1, SQLITE_TRANSIENT);
            if (sqlite3_step(s) == SQLITE_DONE) id = (int)sqlite3_last_insert_rowid(g_db);
            sqlite3_finalize(s);
        }
    }
    return id;
}

/* ================= images ================= */
static void LoadImages(void)
{
    int id;
    for (id = 0; id < IMG_COUNT; id++) {
        const DWORD *p = (const DWORD *)g_imgdata[id];
        size_t bytes;
        BYTE *copy;
        g_img[id].w = (int)p[0]; g_img[id].h = (int)p[1];
        bytes = (size_t)g_img[id].w * g_img[id].h * 4;
        copy = (BYTE *)malloc(bytes);
        if (!copy) continue;
        memcpy(copy, p + 2, bytes);
        GdipCreateBitmapFromScan0(g_img[id].w, g_img[id].h, g_img[id].w * 4, 0xE200B, copy, &g_img[id].bmp);
    }
}

static void DrawImg(HDC dc, int id, int x, int y, int w, int h)
{
    GpGraphics g;
    if (id < 0 || id >= IMG_COUNT || !g_img[id].bmp) return;
    if (GdipCreateFromHDC(dc, &g) != 0) return;
    GdipSetInterpolationMode(g, 7);
    GdipSetPixelOffsetMode(g, 4);
    GdipDrawImageRectI(g, g_img[id].bmp, x, y, w, h);
    GdipDeleteGraphics(g);
}

/* ================= fenetres modales (communs) ================= */
static HWND hDlg;

static BOOL CALLBACK SetFontProc(HWND h, LPARAM lp)
{
    SendMessageW(h, WM_SETFONT, (WPARAM)lp, TRUE);
    return TRUE;
}

static HWND DMk(const wchar_t *cls, const wchar_t *txt, DWORD st, DWORD ex, int x, int y, int w, int h, int id)
{
    return CreateWindowExW(ex, cls, txt, WS_CHILD | WS_VISIBLE | st, S(x), S(y), S(w), S(h),
                           hDlg, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
}

static void RegisterDlgClass(const wchar_t *name, WNDPROC proc)
{
    WNDCLASSEXW wc;
    if (GetClassInfoExW(GetModuleHandleW(NULL), name, &wc)) return;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = name;
    RegisterClassExW(&wc);
}

static HWND MakeDlg(const wchar_t *cls, const wchar_t *title, int cw, int chh)
{
    RECT rc, rm;
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    rc.left = 0; rc.top = 0; rc.right = S(cw); rc.bottom = S(chh);
    AdjustWindowRect(&rc, style, FALSE);
    GetWindowRect(hMain, &rm);
    return CreateWindowExW(WS_EX_DLGMODALFRAME, cls, title, style,
        rm.left + ((rm.right - rm.left) - (rc.right - rc.left)) / 2,
        rm.top + ((rm.bottom - rm.top) - (rc.bottom - rc.top)) / 2,
        rc.right - rc.left, rc.bottom - rc.top, hMain, NULL, GetModuleHandleW(NULL), NULL);
}

static void RunModal(HWND dlg, int *done, void (*enter)(void))
{
    MSG msg;
    EnableWindow(hMain, FALSE);
    ShowWindow(dlg, SW_SHOW);
    while (!*done) {
        BOOL r = GetMessageW(&msg, NULL, 0, 0);
        if (r <= 0) { if (r == 0) PostQuitMessage((int)msg.wParam); break; }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) { *done = 1; continue; }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN && enter) { enter(); continue; }
        if (IsDialogMessageW(dlg, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    EnableWindow(hMain, TRUE);
    DestroyWindow(dlg);
    hDlg = NULL;
    SetForegroundWindow(hMain);
    SetFocus(hMain);
}

static int g_warned;
static void Warn(const wchar_t *t) { g_warned = 1; MessageBoxW(hDlg ? hDlg : hMain, t, L"Quincaillerie", MB_ICONWARNING); }

/* ================= formulaire generique ================= */
typedef struct { const wchar_t *label; int kind; const wchar_t *opts; int wide; } Field;
/* kind : 0 texte, 1 liste deroulante, 2 liste editable */
typedef int (*SaveFn)(wchar_t v[][160], wchar_t *err, void *ctx);

#define F_OK 701
#define F_CANCEL 702
#define F_FIRST 710
static HWND fH[16], fErr;
static int fN, fDone, fResult;
static SaveFn fSave;
static void *fCtx;
static wchar_t (*fVals)[160];

static void FormTrySave(void)
{
    wchar_t err[200];
    int i, r;
    for (i = 0; i < fN; i++) { GetWindowTextW(fH[i], fVals[i], 159); Trim(fVals[i]); }
    err[0] = 0;
    r = fSave(fVals, err, fCtx);
    if (r == -1) { fResult = 1; fDone = 1; return; }
    SetWindowTextW(fErr, err);
    if (r >= 0 && r < fN) { SetFocus(fH[r]); SendMessageW(fH[r], EM_SETSEL, 0, -1); }
}

static LRESULT CALLBACK FormProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_COMMAND:
        if (LOWORD(w) == F_OK) { FormTrySave(); return 0; }
        if (LOWORD(w) == F_CANCEL) { fDone = 1; return 0; }
        break;
    case WM_CTLCOLORSTATIC:
        if ((HWND)l == fErr) {
            SetTextColor((HDC)w, RGB(192, 57, 43));
            SetBkColor((HDC)w, GetSysColor(COLOR_BTNFACE));
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }
        break;
    case WM_CLOSE: fDone = 1; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void FormEnter(void)
{
    if (GetFocus() == GetDlgItem(hDlg, F_CANCEL)) { fDone = 1; return; }
    FormTrySave();
}

static int FormDialog(const wchar_t *title, const Field *f, int n, int ncols, wchar_t v[][160], SaveFn save, void *ctx)
{
    int colW = 270, gap = 20, rowH = 66, i, col = 0, row = 0, cw, ch, rowsTotal;
    int px[16], py[16], pw[16];
    RegisterDlgClass(L"QForm", FormProc);
    for (i = 0; i < n; i++) {
        if (f[i].wide && ncols > 1) {
            if (col != 0) { col = 0; row++; }
            px[i] = 24; py[i] = 16 + row * rowH; pw[i] = ncols * colW + (ncols - 1) * gap;
            row++; col = 0;
        } else {
            px[i] = 24 + col * (colW + gap); py[i] = 16 + row * rowH; pw[i] = colW;
            col++; if (col == ncols) { col = 0; row++; }
        }
    }
    if (col != 0) row++;
    rowsTotal = row;
    cw = 48 + ncols * colW + (ncols - 1) * gap;
    ch = 16 + rowsTotal * rowH + 26 + 64;
    hDlg = MakeDlg(L"QForm", title, cw, ch);
    if (!hDlg) return 0;
    for (i = 0; i < n; i++) {
        DMk(L"STATIC", f[i].label, 0, 0, px[i], py[i], pw[i], 20, 0);
        if (f[i].kind == 0)
            fH[i] = DMk(L"EDIT", v[i], WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, px[i], py[i] + 22, pw[i], 30, F_FIRST + i);
        else {
            fH[i] = DMk(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | (f[i].kind == 1 ? CBS_DROPDOWNLIST : CBS_DROPDOWN | CBS_AUTOHSCROLL),
                        0, px[i], py[i] + 22, pw[i], 240, F_FIRST + i);
        }
    }
    fErr = DMk(L"STATIC", L"", 0, 0, 24, 16 + rowsTotal * rowH + 2, cw - 48, 22, 0);
    DMk(L"BUTTON", L"Enregistrer", WS_TABSTOP | BS_DEFPUSHBUTTON, 0, cw - 24 - 150 - 12 - 120, ch - 58, 150, 42, F_OK);
    DMk(L"BUTTON", L"Annuler", WS_TABSTOP | BS_PUSHBUTTON, 0, cw - 24 - 120, ch - 58, 120, 42, F_CANCEL);
    EnumChildWindows(hDlg, SetFontProc, (LPARAM)fText);
    for (i = 0; i < n; i++) {
        if (f[i].kind == 0) { SendMessageW(fH[i], EM_SETLIMITTEXT, 120, 0); continue; }
        if (f[i].opts) {
            wchar_t buf[4096], *p, *q;
            wcsncpy(buf, f[i].opts, 4095); buf[4095] = 0;
            for (p = buf; p && *p; p = q) {
                q = wcschr(p, L'|');
                if (q) *q++ = 0;
                if (*p) SendMessageW(fH[i], CB_ADDSTRING, 0, (LPARAM)p);
            }
        }
        if (f[i].kind == 1) {
            int k = (int)SendMessageW(fH[i], CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)v[i]);
            SendMessageW(fH[i], CB_SETCURSEL, k == CB_ERR ? 0 : k, 0);
        } else {
            SendMessageW(fH[i], CB_LIMITTEXT, 120, 0);
            SetWindowTextW(fH[i], v[i]);
        }
    }
    fN = n; fVals = v; fSave = save; fCtx = ctx; fDone = 0; fResult = 0;
    SetFocus(fH[0]);
    SendMessageW(fH[0], EM_SETSEL, 0, -1);
    RunModal(hDlg, &fDone, FormEnter);
    return fResult;
}

/* ---------- formulaire produit ---------- */
static wchar_t g_catOpts[4096];

static void BuildCatOpts(void)
{
    sqlite3_stmt *s = Prep("SELECT nom FROM categories ORDER BY nom COLLATE NOCASE");
    g_catOpts[0] = 0;
    if (!s) return;
    while (sqlite3_step(s) == SQLITE_ROW) {
        const wchar_t *t = Col(s, 0);
        if (wcslen(g_catOpts) + wcslen(t) + 2 >= 4095) break;
        if (g_catOpts[0]) wcscat(g_catOpts, L"|");
        wcscat(g_catOpts, t);
    }
    sqlite3_finalize(s);
}

static int ProductSave(wchar_t v[][160], wchar_t *err, void *ctx)
{
    int id = *(int *)ctx, cid = 0, rc;
    double pa, pv, st = 0, se = 0;
    sqlite3_stmt *s;
    if (!v[0][0]) { wcscpy(err, L"Le code-bar / la référence est obligatoire."); return 0; }
    if (!v[1][0]) { wcscpy(err, L"La désignation est obligatoire."); return 1; }
    if (!ParseNum(v[4], &pa)) { wcscpy(err, L"Prix d'achat invalide (exemple : 1250,50)."); return 4; }
    if (!ParseNum(v[5], &pv)) { wcscpy(err, L"Prix de vente invalide (exemple : 1500,00)."); return 5; }
    if (v[6][0] && !ParseNum(v[6], &st)) { wcscpy(err, L"Quantité en stock invalide."); return 6; }
    if (v[7][0] && !ParseNum(v[7], &se)) { wcscpy(err, L"Seuil d'alerte invalide."); return 7; }
    if (v[2][0]) cid = CategoryId(v[2], 1);
    s = Prep(id ? "UPDATE produits SET code=?1,designation=?2,categorie_id=?3,unite=?4,prix_achat=?5,prix_vente=?6,stock=?7,seuil=?8,emplacement=?9 WHERE id=?10"
                : "INSERT INTO produits(code,designation,categorie_id,unite,prix_achat,prix_vente,stock,seuil,emplacement) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9)");
    if (!s) { wcscpy(err, L"Erreur de base de données."); return -2; }
    sqlite3_bind_text16(s, 1, v[0], -1, SQLITE_TRANSIENT);
    sqlite3_bind_text16(s, 2, v[1], -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(s, 3, cid);
    sqlite3_bind_text16(s, 4, v[3][0] ? v[3] : L"Pièce", -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(s, 5, pa); sqlite3_bind_double(s, 6, pv);
    sqlite3_bind_double(s, 7, st); sqlite3_bind_double(s, 8, se);
    sqlite3_bind_text16(s, 9, v[8], -1, SQLITE_TRANSIENT);
    if (id) sqlite3_bind_int(s, 10, id);
    rc = sqlite3_step(s);
    sqlite3_finalize(s);
    if (rc == SQLITE_CONSTRAINT) { wcscpy(err, L"Ce code-bar / cette référence existe déjà."); return 0; }
    if (rc != SQLITE_DONE) { wcscpy(err, L"Impossible d'enregistrer le produit."); return -2; }
    return -1;
}

static void ProductForm(int id)
{
    static const Field F[9] = {
        { L"Code-bar / Référence *", 0, NULL, 0 }, { L"Désignation *", 0, NULL, 1 },
        { L"Catégorie", 2, g_catOpts, 0 },
        { L"Unité de vente", 2, L"Pièce|Mètre|Kg|Litre|Boîte|Sac|Rouleau|Paire|Lot|Carton|Barre|Tube", 0 },
        { L"Prix d'achat (DA) *", 0, NULL, 0 }, { L"Prix de vente (DA) *", 0, NULL, 0 },
        { L"Quantité en stock", 0, NULL, 0 }, { L"Seuil d'alerte (stock bas)", 0, NULL, 0 },
        { L"Emplacement (rayon / allée)", 0, NULL, 1 } };
    wchar_t v[16][160];
    Field ff[9];
    int i, ok;
    memset(v, 0, sizeof v);
    BuildCatOpts();
    memcpy(ff, F, sizeof ff);
    ff[2].opts = g_catOpts;
    if (id) {
        sqlite3_stmt *s = Prep("SELECT p.code,p.designation,COALESCE(c.nom,''),p.unite,p.prix_achat,p.prix_vente,p.stock,p.seuil,p.emplacement "
                               "FROM produits p LEFT JOIN categories c ON c.id=p.categorie_id WHERE p.id=?1");
        if (!s) return;
        sqlite3_bind_int(s, 1, id);
        if (sqlite3_step(s) != SQLITE_ROW) { sqlite3_finalize(s); return; }
        wcsncpy(v[0], Col(s, 0), 159); wcsncpy(v[1], Col(s, 1), 159); wcsncpy(v[2], Col(s, 2), 159); wcsncpy(v[3], Col(s, 3), 159);
        FmtMoney(v[4], 160, sqlite3_column_double(s, 4), 0); FmtMoney(v[5], 160, sqlite3_column_double(s, 5), 0);
        FmtQty(v[6], 160, sqlite3_column_double(s, 6)); FmtQty(v[7], 160, sqlite3_column_double(s, 7));
        wcsncpy(v[8], Col(s, 8), 159);
        sqlite3_finalize(s);
    } else { wcscpy(v[3], L"Pièce"); wcscpy(v[6], L"0"); wcscpy(v[7], L"5"); }
    (void)i;
    ok = FormDialog(id ? L"Modifier le produit" : L"Nouveau produit", ff, 9, 2, v, ProductSave, &id);
    if (ok) { RefreshAll(); SetMsg(id ? L"Produit modifié." : L"Produit ajouté."); }
}

/* ---------- formulaire categorie ---------- */
static int CategorySave(wchar_t v[][160], wchar_t *err, void *ctx)
{
    int id = *(int *)ctx, rc;
    wchar_t *c;
    sqlite3_stmt *s;
    for (c = v[0]; *c; c++) if (*c == L'|' || *c == L';') *c = L' ';
    Trim(v[0]);
    if (!v[0][0]) { wcscpy(err, L"Le nom de la catégorie est obligatoire."); return 0; }
    s = Prep(id ? "UPDATE categories SET nom=?1 WHERE id=?2" : "INSERT INTO categories(nom) VALUES(?1)");
    if (!s) { wcscpy(err, L"Erreur de base de données."); return -2; }
    sqlite3_bind_text16(s, 1, v[0], -1, SQLITE_TRANSIENT);
    if (id) sqlite3_bind_int(s, 2, id);
    rc = sqlite3_step(s); sqlite3_finalize(s);
    if (rc == SQLITE_CONSTRAINT) { wcscpy(err, L"Cette catégorie existe déjà."); return 0; }
    return rc == SQLITE_DONE ? -1 : -2;
}

static void CategoryForm(int id)
{
    static const Field F[1] = { { L"Nom de la catégorie *", 0, NULL, 0 } };
    wchar_t v[16][160];
    memset(v, 0, sizeof v);
    if (id) {
        sqlite3_stmt *s = Prep("SELECT nom FROM categories WHERE id=?1");
        if (!s) return;
        sqlite3_bind_int(s, 1, id);
        if (sqlite3_step(s) == SQLITE_ROW) wcsncpy(v[0], Col(s, 0), 159);
        sqlite3_finalize(s);
    }
    if (FormDialog(id ? L"Modifier la catégorie" : L"Nouvelle catégorie", F, 1, 1, v, CategorySave, &id)) {
        RefreshAll(); SetMsg(id ? L"Catégorie modifiée." : L"Catégorie ajoutée.");
    }
}

/* ---------- formulaire fournisseur ---------- */
static int SupplierSave(wchar_t v[][160], wchar_t *err, void *ctx)
{
    int id = *(int *)ctx, rc;
    sqlite3_stmt *s;
    if (!v[0][0]) { wcscpy(err, L"Le nom du fournisseur est obligatoire."); return 0; }
    s = Prep(id ? "UPDATE fournisseurs SET nom=?1,telephone=?2,adresse=?3 WHERE id=?4"
                : "INSERT INTO fournisseurs(nom,telephone,adresse) VALUES(?1,?2,?3)");
    if (!s) { wcscpy(err, L"Erreur de base de données."); return -2; }
    sqlite3_bind_text16(s, 1, v[0], -1, SQLITE_TRANSIENT);
    sqlite3_bind_text16(s, 2, v[1], -1, SQLITE_TRANSIENT);
    sqlite3_bind_text16(s, 3, v[2], -1, SQLITE_TRANSIENT);
    if (id) sqlite3_bind_int(s, 4, id);
    rc = sqlite3_step(s); sqlite3_finalize(s);
    return rc == SQLITE_DONE ? -1 : -2;
}

static void SupplierForm(int id)
{
    static const Field F[3] = { { L"Nom du fournisseur *", 0, NULL, 0 }, { L"Téléphone", 0, NULL, 0 }, { L"Adresse", 0, NULL, 0 } };
    wchar_t v[16][160];
    memset(v, 0, sizeof v);
    if (id) {
        sqlite3_stmt *s = Prep("SELECT nom,telephone,adresse FROM fournisseurs WHERE id=?1");
        if (!s) return;
        sqlite3_bind_int(s, 1, id);
        if (sqlite3_step(s) == SQLITE_ROW) { wcsncpy(v[0], Col(s, 0), 159); wcsncpy(v[1], Col(s, 1), 159); wcsncpy(v[2], Col(s, 2), 159); }
        sqlite3_finalize(s);
    }
    if (FormDialog(id ? L"Modifier le fournisseur" : L"Nouveau fournisseur", F, 3, 1, v, SupplierSave, &id)) {
        RefreshAll(); SetMsg(id ? L"Fournisseur modifié." : L"Fournisseur ajouté.");
    }
}

/* ---------- ajustement de stock (inventaire) ---------- */
static int AdjustSave(wchar_t v[][160], wchar_t *err, void *ctx)
{
    double q;
    sqlite3_stmt *s;
    int rc;
    if (!ParseNum(v[0], &q)) { wcscpy(err, L"Quantité invalide."); return 0; }
    s = Prep("UPDATE produits SET stock=?1 WHERE id=?2");
    if (!s) return -2;
    sqlite3_bind_double(s, 1, q); sqlite3_bind_int(s, 2, *(int *)ctx);
    rc = sqlite3_step(s); sqlite3_finalize(s);
    return rc == SQLITE_DONE ? -1 : -2;
}

static void AdjustStock(int id)
{
    static const Field F[1] = { { L"Nouvelle quantité en stock (inventaire) *", 0, NULL, 0 } };
    wchar_t v[16][160];
    sqlite3_stmt *s = Prep("SELECT stock FROM produits WHERE id=?1");
    memset(v, 0, sizeof v);
    if (!s) return;
    sqlite3_bind_int(s, 1, id);
    if (sqlite3_step(s) == SQLITE_ROW) FmtQty(v[0], 160, sqlite3_column_double(s, 0));
    sqlite3_finalize(s);
    if (FormDialog(L"Ajuster le stock", F, 1, 1, v, AdjustSave, &id)) { RefreshAll(); SetMsg(L"Stock ajusté."); }
}

/* ================= document : vente / achat ================= */
#define X_SEARCH 601
#define X_LIST   602
#define X_QTY    603
#define X_PRICE  604
#define X_ADD    605
#define X_LINES  606
#define X_REMOVE 607
#define X_PARTY  608
#define X_REMISE 609
#define X_UPD    610
#define X_TOTAL  611
#define X_INFO   612
#define X_OK     613
#define X_CANCEL 614
#define X_SUB    615

typedef struct { int pid; wchar_t code[32], name[128]; double qty, price, cost; } Line;
static Line g_lines[300];
static int nL, dSale, dDone, dSaved, dSelId;
static double dSelBuy, dSelSell, dSelStock;
static wchar_t dSelCode[32], dSelName[128];
static HWND xSearch, xList, xQty, xPrice, xLines, xParty, xRemise, xUpd, xTotal, xInfo, xSub, xCancel;

static void DocTotals(void)
{
    double sum = 0, cost = 0, remise = 0, total;
    wchar_t t[200], a[48], b[48];
    int i;
    for (i = 0; i < nL; i++) { sum += g_lines[i].qty * g_lines[i].price; cost += g_lines[i].qty * g_lines[i].cost; }
    if (dSale && xRemise) {
        wchar_t r[64];
        GetWindowTextW(xRemise, r, 63);
        if (!ParseNum(r, &remise)) remise = 0;
        if (remise > sum) remise = sum;
    }
    total = sum - remise;
    FmtMoney(a, 48, total, 1);
    _snwprintf(t, 199, L"TOTAL : %s DA", a); t[199] = 0;
    SetWindowTextW(xTotal, t);
    if (dSale) {
        FmtMoney(a, 48, sum, 1); FmtMoney(b, 48, total - cost, 1);
        _snwprintf(t, 199, L"Sous-total : %s DA     Bénéfice estimé : %s DA", a, b);
    } else {
        _snwprintf(t, 199, L"%d ligne(s)", nL);
    }
    t[199] = 0;
    SetWindowTextW(xSub, t);
}

static void DocRefreshLines(void)
{
    int i;
    ListView_DeleteAllItems(xLines);
    for (i = 0; i < nL; i++) {
        LVITEMW it;
        wchar_t b[48];
        memset(&it, 0, sizeof it);
        it.mask = LVIF_TEXT | LVIF_PARAM; it.iItem = i; it.pszText = g_lines[i].code; it.lParam = i;
        ListView_InsertItem(xLines, &it);
        ListView_SetItemText(xLines, i, 1, g_lines[i].name);
        FmtQty(b, 48, g_lines[i].qty);  ListView_SetItemText(xLines, i, 2, b);
        FmtMoney(b, 48, g_lines[i].price, 1); ListView_SetItemText(xLines, i, 3, b);
        FmtMoney(b, 48, g_lines[i].qty * g_lines[i].price, 1); ListView_SetItemText(xLines, i, 4, b);
    }
}

static void DocFillList(void)
{
    wchar_t q[128], pat[140];
    sqlite3_stmt *s;
    GetWindowTextW(xSearch, q, 127); Trim(q);
    _snwprintf(pat, 139, L"%%%s%%", q); pat[139] = 0;
    SendMessageW(xList, WM_SETREDRAW, FALSE, 0);
    SendMessageW(xList, LB_RESETCONTENT, 0, 0);
    s = Prep("SELECT id,code,designation,stock FROM produits WHERE code LIKE ?1 OR designation LIKE ?1 ORDER BY designation COLLATE NOCASE LIMIT 300");
    if (s) {
        sqlite3_bind_text16(s, 1, pat, -1, SQLITE_TRANSIENT);
        while (sqlite3_step(s) == SQLITE_ROW) {
            wchar_t line[320], st[40];
            int idx;
            FmtQty(st, 40, sqlite3_column_double(s, 3));
            _snwprintf(line, 319, L"%s  -  %s   (stock : %s)", Col(s, 1), Col(s, 2), st); line[319] = 0;
            idx = (int)SendMessageW(xList, LB_ADDSTRING, 0, (LPARAM)line);
            SendMessageW(xList, LB_SETITEMDATA, idx, sqlite3_column_int(s, 0));
        }
        sqlite3_finalize(s);
    }
    SendMessageW(xList, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(xList, NULL, TRUE);
}

static int DocSelectById(int id)
{
    sqlite3_stmt *s = Prep("SELECT code,designation,prix_achat,prix_vente,stock,unite FROM produits WHERE id=?1");
    wchar_t t[200], a[48], b[48], p[48];
    if (!s) return 0;
    sqlite3_bind_int(s, 1, id);
    if (sqlite3_step(s) != SQLITE_ROW) { sqlite3_finalize(s); return 0; }
    dSelId = id;
    wcsncpy(dSelCode, Col(s, 0), 31); dSelCode[31] = 0;
    wcsncpy(dSelName, Col(s, 1), 127); dSelName[127] = 0;
    dSelBuy = sqlite3_column_double(s, 2); dSelSell = sqlite3_column_double(s, 3); dSelStock = sqlite3_column_double(s, 4);
    sqlite3_finalize(s);
    FmtQty(a, 48, dSelStock);
    FmtMoney(p, 48, dSale ? dSelSell : dSelBuy, 0);
    SetWindowTextW(xPrice, p);
    SetWindowTextW(xQty, L"1");
    if (dSale) { FmtMoney(b, 48, dSelBuy, 1); _snwprintf(t, 199, L"Stock : %s   |   Prix d'achat : %s DA", a, b); }
    else       { FmtMoney(b, 48, dSelSell, 1); _snwprintf(t, 199, L"Stock actuel : %s   |   Prix de vente : %s DA", a, b); }
    t[199] = 0;
    SetWindowTextW(xInfo, t);
    return 1;
}

static void DocPick(void)
{
    int sel = (int)SendMessageW(xList, LB_GETCURSEL, 0, 0);
    if (sel == LB_ERR) return;
    DocSelectById((int)SendMessageW(xList, LB_GETITEMDATA, sel, 0));
}

static void DocAddLine(void)
{
    wchar_t a[64], b[64];
    double qty, price, already = 0;
    int i, found = -1;
    if (dSelId <= 0) { Warn(L"Sélectionnez d'abord un produit dans la liste."); return; }
    GetWindowTextW(xQty, a, 63); GetWindowTextW(xPrice, b, 63);
    if (!ParseNum(a, &qty) || qty <= 0) { Warn(L"Quantité invalide."); SetFocus(xQty); return; }
    if (!ParseNum(b, &price)) { Warn(L"Prix unitaire invalide."); SetFocus(xPrice); return; }
    for (i = 0; i < nL; i++) if (g_lines[i].pid == dSelId) { found = i; already = g_lines[i].qty; }
    if (dSale && qty + already > dSelStock + 1e-9) {
        wchar_t m[200], st[40];
        FmtQty(st, 40, dSelStock);
        _snwprintf(m, 199, L"Stock insuffisant : %s disponible(s) pour « %s ».", st, dSelName); m[199] = 0;
        Warn(m); SetFocus(xQty); return;
    }
    if (found >= 0) { g_lines[found].qty += qty; g_lines[found].price = price; }
    else {
        Line *L;
        if (nL >= 300) { Warn(L"Nombre maximum de lignes atteint."); return; }
        L = &g_lines[nL++];
        L->pid = dSelId; wcscpy(L->code, dSelCode); wcscpy(L->name, dSelName);
        L->qty = qty; L->price = price; L->cost = dSale ? dSelBuy : price;
    }
    DocRefreshLines(); DocTotals();
    dSelId = 0;
    SetWindowTextW(xInfo, L"");
    SetWindowTextW(xSearch, L"");
    SetWindowTextW(xQty, L"1");
    SetFocus(xSearch);
}

static void DocRemove(void)
{
    int sel = ListView_GetNextItem(xLines, -1, LVNI_SELECTED), i;
    if (sel < 0) { Warn(L"Sélectionnez une ligne à retirer."); return; }
    for (i = sel; i < nL - 1; i++) g_lines[i] = g_lines[i + 1];
    nL--;
    DocRefreshLines(); DocTotals();
}

static int DocSaveSale(void)
{
    double sum = 0, cost = 0, remise = 0;
    wchar_t cl[160], r[64];
    int i, vid;
    sqlite3_stmt *s;
    for (i = 0; i < nL; i++) { sum += g_lines[i].qty * g_lines[i].price; cost += g_lines[i].qty * g_lines[i].cost; }
    GetWindowTextW(xRemise, r, 63);
    if (r[0] && !ParseNum(r, &remise)) { Warn(L"Remise invalide."); SetFocus(xRemise); return 0; }
    if (remise > sum) { Warn(L"La remise dépasse le total de la vente."); SetFocus(xRemise); return 0; }
    GetWindowTextW(xParty, cl, 159); Trim(cl);
    if (!DbExec("BEGIN")) return 0;
    s = Prep("INSERT INTO ventes(client,remise,total,benefice) VALUES(?1,?2,?3,?4)");
    if (!s) { DbExec("ROLLBACK"); return 0; }
    sqlite3_bind_text16(s, 1, cl, -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(s, 2, remise); sqlite3_bind_double(s, 3, sum - remise); sqlite3_bind_double(s, 4, sum - remise - cost);
    if (sqlite3_step(s) != SQLITE_DONE) { sqlite3_finalize(s); DbExec("ROLLBACK"); return 0; }
    sqlite3_finalize(s);
    vid = (int)sqlite3_last_insert_rowid(g_db);
    for (i = 0; i < nL; i++) {
        int ok = 0;
        s = Prep("UPDATE produits SET stock=stock-?1 WHERE id=?2 AND stock>=?1-0.000001");
        if (s) {
            sqlite3_bind_double(s, 1, g_lines[i].qty); sqlite3_bind_int(s, 2, g_lines[i].pid);
            ok = sqlite3_step(s) == SQLITE_DONE && sqlite3_changes(g_db) == 1;
            sqlite3_finalize(s);
        }
        if (!ok) {
            wchar_t m[240];
            DbExec("ROLLBACK");
            _snwprintf(m, 239, L"Stock insuffisant ou produit supprimé : « %s ». La vente n'a pas été enregistrée.", g_lines[i].name); m[239] = 0;
            Warn(m); return 0;
        }
        ok = 0;
        s = Prep("INSERT INTO lignes_vente(vente_id,produit_id,code,designation,qte,prix_achat,prix_vente) VALUES(?1,?2,?3,?4,?5,?6,?7)");
        if (s) {
            sqlite3_bind_int(s, 1, vid); sqlite3_bind_int(s, 2, g_lines[i].pid);
            sqlite3_bind_text16(s, 3, g_lines[i].code, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text16(s, 4, g_lines[i].name, -1, SQLITE_TRANSIENT);
            sqlite3_bind_double(s, 5, g_lines[i].qty); sqlite3_bind_double(s, 6, g_lines[i].cost); sqlite3_bind_double(s, 7, g_lines[i].price);
            ok = sqlite3_step(s) == SQLITE_DONE;
            sqlite3_finalize(s);
        }
        if (!ok) { DbExec("ROLLBACK"); return 0; }
    }
    if (!DbExec("COMMIT")) { DbExec("ROLLBACK"); return 0; }
    return 1;
}

static int DocSavePurchase(void)
{
    double sum = 0;
    int i, aid, supId, upd, sel;
    wchar_t supName[160];
    sqlite3_stmt *s;
    for (i = 0; i < nL; i++) sum += g_lines[i].qty * g_lines[i].price;
    sel = (int)SendMessageW(xParty, CB_GETCURSEL, 0, 0);
    supId = sel > 0 ? (int)SendMessageW(xParty, CB_GETITEMDATA, sel, 0) : 0;
    supName[0] = 0;
    if (sel > 0) GetWindowTextW(xParty, supName, 159);
    upd = SendMessageW(xUpd, BM_GETCHECK, 0, 0) == BST_CHECKED;
    if (!DbExec("BEGIN")) return 0;
    s = Prep("INSERT INTO achats(fournisseur_id,fournisseur_nom,total) VALUES(?1,?2,?3)");
    if (!s) { DbExec("ROLLBACK"); return 0; }
    sqlite3_bind_int(s, 1, supId); sqlite3_bind_text16(s, 2, supName, -1, SQLITE_TRANSIENT); sqlite3_bind_double(s, 3, sum);
    if (sqlite3_step(s) != SQLITE_DONE) { sqlite3_finalize(s); DbExec("ROLLBACK"); return 0; }
    sqlite3_finalize(s);
    aid = (int)sqlite3_last_insert_rowid(g_db);
    for (i = 0; i < nL; i++) {
        int ok = 0;
        s = Prep(upd ? "UPDATE produits SET stock=stock+?1, prix_achat=?3 WHERE id=?2" : "UPDATE produits SET stock=stock+?1 WHERE id=?2");
        if (s) {
            sqlite3_bind_double(s, 1, g_lines[i].qty); sqlite3_bind_int(s, 2, g_lines[i].pid);
            if (upd) sqlite3_bind_double(s, 3, g_lines[i].price);
            ok = sqlite3_step(s) == SQLITE_DONE && sqlite3_changes(g_db) == 1;
            sqlite3_finalize(s);
        }
        if (!ok) { DbExec("ROLLBACK"); Warn(L"Un produit de la liste n'existe plus. L'achat n'a pas été enregistré."); return 0; }
        ok = 0;
        s = Prep("INSERT INTO lignes_achat(achat_id,produit_id,code,designation,qte,prix_achat) VALUES(?1,?2,?3,?4,?5,?6)");
        if (s) {
            sqlite3_bind_int(s, 1, aid); sqlite3_bind_int(s, 2, g_lines[i].pid);
            sqlite3_bind_text16(s, 3, g_lines[i].code, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text16(s, 4, g_lines[i].name, -1, SQLITE_TRANSIENT);
            sqlite3_bind_double(s, 5, g_lines[i].qty); sqlite3_bind_double(s, 6, g_lines[i].price);
            ok = sqlite3_step(s) == SQLITE_DONE;
            sqlite3_finalize(s);
        }
        if (!ok) { DbExec("ROLLBACK"); return 0; }
    }
    if (!DbExec("COMMIT")) { DbExec("ROLLBACK"); return 0; }
    return 1;
}

static void DocSave(void)
{
    int ok;
    if (nL == 0) { Warn(dSale ? L"Ajoutez au moins un produit à la vente." : L"Ajoutez au moins un produit à l'achat."); SetFocus(xSearch); return; }
    g_warned = 0;
    ok = dSale ? DocSaveSale() : DocSavePurchase();
    if (ok) { dSaved = 1; dDone = 1; }
    else if (!g_warned) Warn(L"Impossible d'enregistrer le document dans la base de données.");
}

static LRESULT CALLBACK DocProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_COMMAND: {
        int id = LOWORD(w), code = HIWORD(w);
        if (id == X_SEARCH && code == EN_CHANGE) { if (xList) DocFillList(); return 0; }
        if (id == X_REMISE && code == EN_CHANGE) { if (xTotal) DocTotals(); return 0; }
        if (id == X_LIST) {
            if (code == LBN_SELCHANGE) DocPick();
            else if (code == LBN_DBLCLK) { DocPick(); DocAddLine(); }
            return 0;
        }
        if (id == X_ADD) { DocAddLine(); return 0; }
        if (id == X_REMOVE) { DocRemove(); return 0; }
        if (id == X_OK) { DocSave(); return 0; }
        if (id == X_CANCEL) { dDone = 1; return 0; }
        break;
    }
    case WM_CLOSE: dDone = 1; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void DocEnter(void)
{
    HWND f = GetFocus();
    if (f == xSearch) {
        wchar_t q[128];
        sqlite3_stmt *s;
        int id = 0;
        GetWindowTextW(xSearch, q, 127); Trim(q);
        if (!q[0]) return;
        s = Prep("SELECT id FROM produits WHERE code=?1 COLLATE NOCASE");
        if (s) {
            sqlite3_bind_text16(s, 1, q, -1, SQLITE_TRANSIENT);
            if (sqlite3_step(s) == SQLITE_ROW) id = sqlite3_column_int(s, 0);
            sqlite3_finalize(s);
        }
        if (id && DocSelectById(id)) { DocAddLine(); return; }    /* lecture douchette : ajout direct */
        if (SendMessageW(xList, LB_GETCOUNT, 0, 0) > 0) {
            SendMessageW(xList, LB_SETCURSEL, 0, 0);
            DocPick();
            SetFocus(xQty); SendMessageW(xQty, EM_SETSEL, 0, -1);
        }
        return;
    }
    if (f == xQty || f == xPrice || f == xList) { DocAddLine(); return; }
    if (f == xCancel) { dDone = 1; return; }
    DocSave();
}

static void DocDialog(int sale)
{
    static const wchar_t *hdr[5] = { L"Code", L"Désignation", L"Qté", L"Prix unit.", L"Total" };
    static const int pct[5] = { 18, 36, 12, 17, 17 };
    LVCOLUMNW col;
    int i;
    dSale = sale; nL = 0; dSelId = 0; dDone = 0; dSaved = 0; xRemise = NULL; xUpd = NULL; xList = NULL; xTotal = NULL;
    RegisterDlgClass(L"QDoc", DocProc);
    hDlg = MakeDlg(L"QDoc", sale ? L"Nouvelle vente" : L"Nouvel achat", 900, 560);
    if (!hDlg) return;

    DMk(L"STATIC", L"Produit  (nom ou code-bar) :", 0, 0, 16, 14, 380, 20, 0);
    xSearch = DMk(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, 16, 36, 380, 30, X_SEARCH);
    xList = DMk(L"LISTBOX", L"", WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, WS_EX_CLIENTEDGE, 16, 74, 380, 206, X_LIST);
    DMk(L"STATIC", L"Quantité :", 0, 0, 16, 292, 110, 20, 0);
    DMk(L"STATIC", L"Prix unitaire (DA) :", 0, 0, 140, 292, 160, 20, 0);
    xQty = DMk(L"EDIT", L"1", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, 16, 314, 110, 30, X_QTY);
    xPrice = DMk(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, 140, 314, 150, 30, X_PRICE);
    DMk(L"BUTTON", L"Ajouter", WS_TABSTOP | BS_PUSHBUTTON, 0, 304, 314, 92, 30, X_ADD);
    xInfo = DMk(L"STATIC", L"", 0, 0, 16, 352, 380, 22, X_INFO);

    DMk(L"STATIC", sale ? L"Lignes de la vente :" : L"Lignes de l'achat :", 0, 0, 416, 14, 468, 20, 0);
    xLines = DMk(WC_LISTVIEWW, L"", WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS, WS_EX_CLIENTEDGE, 416, 36, 468, 300, X_LINES);
    DMk(L"BUTTON", L"Retirer la ligne", WS_TABSTOP | BS_PUSHBUTTON, 0, 416, 344, 170, 32, X_REMOVE);

    if (sale) {
        DMk(L"STATIC", L"Client (facultatif) :", 0, 0, 16, 392, 300, 20, 0);
        xParty = DMk(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, 16, 414, 300, 30, X_PARTY);
        DMk(L"STATIC", L"Remise (DA) :", 0, 0, 332, 392, 130, 20, 0);
        xRemise = DMk(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, 332, 414, 120, 30, X_REMISE);
    } else {
        sqlite3_stmt *s;
        DMk(L"STATIC", L"Fournisseur :", 0, 0, 16, 392, 300, 20, 0);
        xParty = DMk(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, 0, 16, 414, 436, 240, X_PARTY);
        xUpd = DMk(L"BUTTON", L"Mettre à jour le prix d'achat des produits", WS_TABSTOP | BS_AUTOCHECKBOX, 0, 16, 454, 436, 24, X_UPD);
        SendMessageW(xUpd, BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(xParty, CB_SETITEMDATA, SendMessageW(xParty, CB_ADDSTRING, 0, (LPARAM)L"(Aucun fournisseur)"), 0);
        s = Prep("SELECT id,nom FROM fournisseurs ORDER BY nom COLLATE NOCASE");
        if (s) {
            while (sqlite3_step(s) == SQLITE_ROW) {
                int idx = (int)SendMessageW(xParty, CB_ADDSTRING, 0, (LPARAM)Col(s, 1));
                SendMessageW(xParty, CB_SETITEMDATA, idx, sqlite3_column_int(s, 0));
            }
            sqlite3_finalize(s);
        }
        SendMessageW(xParty, CB_SETCURSEL, 0, 0);
    }
    xTotal = DMk(L"STATIC", L"", SS_RIGHT, 0, 480, 396, 404, 36, X_TOTAL);
    xSub = DMk(L"STATIC", L"", SS_RIGHT, 0, 480, 436, 404, 22, X_SUB);
    DMk(L"BUTTON", sale ? L"Valider la vente" : L"Valider l'achat", WS_TABSTOP | BS_DEFPUSHBUTTON, 0, 560, 496, 200, 44, X_OK);
    xCancel = DMk(L"BUTTON", L"Annuler", WS_TABSTOP | BS_PUSHBUTTON, 0, 776, 496, 108, 44, X_CANCEL);

    EnumChildWindows(hDlg, SetFontProc, (LPARAM)fText);
    SendMessageW(xTotal, WM_SETFONT, (WPARAM)fTotal, TRUE);
    ListView_SetExtendedListViewStyle(xLines, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    memset(&col, 0, sizeof col);
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;
    for (i = 0; i < 5; i++) {
        col.pszText = (LPWSTR)hdr[i]; col.iSubItem = i;
        col.fmt = i >= 2 ? LVCFMT_RIGHT : LVCFMT_LEFT;
        col.cx = S(444) * pct[i] / 100;
        ListView_InsertColumn(xLines, i, &col);
    }
    SendMessageW(xSearch, EM_SETLIMITTEXT, 100, 0);
    DocFillList();
    DocTotals();
    SetFocus(xSearch);
    RunModal(hDlg, &dDone, DocEnter);
    xList = NULL; xTotal = NULL; xRemise = NULL;
    if (dSaved) { RefreshAll(); SetMsg(sale ? L"Vente enregistrée." : L"Achat enregistré."); }
}

/* ================= pages ================= */
typedef struct {
    const wchar_t *title, *sub, *newLbl, *delLbl;
    int ncols;
    const wchar_t *cols[10];
    int pct[10];
    const char *align;
    unsigned btns;
} PageSpec;

static const PageSpec g_pg[PG_COUNT] = {
    { L"Tableau de bord", L"Vue d'ensemble de votre quincaillerie", L"", L"", 6,
      { L"Code", L"Désignation", L"Catégorie", L"Stock", L"Seuil", L"Emplacement" }, { 14, 34, 20, 9, 9, 14 }, "LLLRRL", 0 },
    { L"Produits", L"Inventaire classé par catégories : prix, stock et emplacement en rayon", L"Nouveau produit", L"Supprimer", 9,
      { L"Code-bar / Réf.", L"Désignation", L"Catégorie", L"Unité", L"Prix achat", L"Prix vente", L"Stock", L"Seuil", L"Emplacement" },
      { 12, 24, 14, 7, 10, 10, 8, 6, 9 }, "LLLLRRRRL", BTN_NEW | BTN_EDIT | BTN_ADJ | BTN_DEL },
    { L"Catégories", L"Organisez votre inventaire par familles de produits", L"Nouvelle catégorie", L"Supprimer", 3,
      { L"Catégorie", L"Nombre de produits", L"Valeur du stock (DA)" }, { 50, 22, 28 }, "LRR", BTN_NEW | BTN_EDIT | BTN_DEL },
    { L"Fournisseurs", L"Vos fournisseurs et le total de vos achats", L"Nouveau fournisseur", L"Supprimer", 4,
      { L"Fournisseur", L"Téléphone", L"Adresse", L"Total des achats (DA)" }, { 28, 16, 34, 22 }, "LLLR", BTN_NEW | BTN_EDIT | BTN_DEL },
    { L"Ventes", L"Historique des ventes, remises et bénéfices", L"Nouvelle vente", L"Annuler la vente", 7,
      { L"N°", L"Date", L"Client", L"Articles", L"Remise (DA)", L"Total (DA)", L"Bénéfice (DA)" }, { 8, 18, 25, 10, 13, 13, 13 }, "RLLRRRR", BTN_NEW | BTN_VIEW | BTN_DEL },
    { L"Achats", L"Réapprovisionnements auprès de vos fournisseurs", L"Nouvel achat", L"Annuler l'achat", 5,
      { L"N°", L"Date", L"Fournisseur", L"Articles", L"Total (DA)" }, { 9, 20, 37, 14, 20 }, "RLLRR", BTN_NEW | BTN_VIEW | BTN_DEL }
};

static void LAdd(int row, int n, const wchar_t **cells, int id)
{
    LVITEMW it;
    int c;
    memset(&it, 0, sizeof it);
    it.mask = LVIF_TEXT | LVIF_PARAM; it.iItem = row; it.pszText = (LPWSTR)cells[0]; it.lParam = id;
    ListView_InsertItem(hList, &it);
    for (c = 1; c < n; c++) ListView_SetItemText(hList, row, c, (LPWSTR)cells[c]);
}

static void DashRefresh(void)
{
    dv.nProd = (int)Scalar("SELECT COUNT(*) FROM produits");
    dv.nLow = (int)Scalar("SELECT COUNT(*) FROM produits WHERE stock<=seuil");
    dv.stockVal = Scalar("SELECT COALESCE(SUM(stock*prix_achat),0) FROM produits");
    dv.caJour = Scalar("SELECT COALESCE(SUM(total),0) FROM ventes WHERE date(date_vente)=date('now','localtime')");
    dv.nVentesJour = (int)Scalar("SELECT COUNT(*) FROM ventes WHERE date(date_vente)=date('now','localtime')");
    dv.benMois = Scalar("SELECT COALESCE(SUM(benefice),0) FROM ventes WHERE strftime('%Y-%m',date_vente)=strftime('%Y-%m','now','localtime')");
    dv.achMois = Scalar("SELECT COALESCE(SUM(total),0) FROM achats WHERE strftime('%Y-%m',date_achat)=strftime('%Y-%m','now','localtime')");
}

static void RefreshList(void)
{
    wchar_t q[128], pat[140], b[10][64];
    const wchar_t *cells[10];
    sqlite3_stmt *s = NULL;
    int row = 0, fsel = 0, fcat = 0, i;
    char sql[1400];
    GetWindowTextW(hSearch, q, 127); Trim(q);
    _snwprintf(pat, 139, L"%%%s%%", q); pat[139] = 0;

    SendMessageW(hList, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(hList);
    switch (g_page) {
    case PG_DASH:
        s = Prep("SELECT p.id,p.code,p.designation,COALESCE(c.nom,''),p.stock,p.seuil,p.emplacement FROM produits p "
                 "LEFT JOIN categories c ON c.id=p.categorie_id WHERE p.stock<=p.seuil ORDER BY (p.stock-p.seuil), p.designation COLLATE NOCASE LIMIT 300");
        if (s) while (sqlite3_step(s) == SQLITE_ROW) {
            cells[0] = Col(s, 1); cells[1] = Col(s, 2); cells[2] = Col(s, 3);
            FmtQty(b[3], 64, sqlite3_column_double(s, 4)); cells[3] = b[3];
            FmtQty(b[4], 64, sqlite3_column_double(s, 5)); cells[4] = b[4];
            cells[5] = Col(s, 6);
            LAdd(row++, 6, cells, sqlite3_column_int(s, 0));
        }
        break;
    case PG_PROD:
        fsel = (int)SendMessageW(hFilter, CB_GETCURSEL, 0, 0);
        if (fsel >= 2) fcat = (int)SendMessageW(hFilter, CB_GETITEMDATA, fsel, 0);
        strcpy(sql, "SELECT p.id,p.code,p.designation,COALESCE(c.nom,''),p.unite,p.prix_achat,p.prix_vente,p.stock,p.seuil,p.emplacement "
                    "FROM produits p LEFT JOIN categories c ON c.id=p.categorie_id "
                    "WHERE (p.code LIKE ?1 OR p.designation LIKE ?1 OR p.emplacement LIKE ?1 OR c.nom LIKE ?1)");
        if (fsel == 1) strcat(sql, " AND p.stock<=p.seuil");
        else if (fsel >= 2) strcat(sql, " AND p.categorie_id=?2");
        strcat(sql, " ORDER BY c.nom COLLATE NOCASE, p.designation COLLATE NOCASE LIMIT 5000");
        s = Prep(sql);
        if (s) {
            sqlite3_bind_text16(s, 1, pat, -1, SQLITE_TRANSIENT);
            if (fsel >= 2) sqlite3_bind_int(s, 2, fcat);
            while (sqlite3_step(s) == SQLITE_ROW) {
                cells[0] = Col(s, 1); cells[1] = Col(s, 2); cells[2] = Col(s, 3); cells[3] = Col(s, 4);
                FmtMoney(b[4], 64, sqlite3_column_double(s, 5), 1); cells[4] = b[4];
                FmtMoney(b[5], 64, sqlite3_column_double(s, 6), 1); cells[5] = b[5];
                FmtQty(b[6], 64, sqlite3_column_double(s, 7)); cells[6] = b[6];
                FmtQty(b[7], 64, sqlite3_column_double(s, 8)); cells[7] = b[7];
                cells[8] = Col(s, 9);
                LAdd(row++, 9, cells, sqlite3_column_int(s, 0));
            }
        }
        break;
    case PG_CAT:
        s = Prep("SELECT c.id,c.nom,COUNT(p.id),COALESCE(SUM(p.stock*p.prix_achat),0) FROM categories c LEFT JOIN produits p ON p.categorie_id=c.id "
                 "WHERE c.nom LIKE ?1 GROUP BY c.id ORDER BY c.nom COLLATE NOCASE");
        if (s) {
            sqlite3_bind_text16(s, 1, pat, -1, SQLITE_TRANSIENT);
            while (sqlite3_step(s) == SQLITE_ROW) {
                cells[0] = Col(s, 1);
                _snwprintf(b[1], 63, L"%d", sqlite3_column_int(s, 2)); cells[1] = b[1];
                FmtMoney(b[2], 64, sqlite3_column_double(s, 3), 1); cells[2] = b[2];
                LAdd(row++, 3, cells, sqlite3_column_int(s, 0));
            }
        }
        break;
    case PG_FOUR:
        s = Prep("SELECT f.id,f.nom,f.telephone,f.adresse,COALESCE((SELECT SUM(total) FROM achats WHERE fournisseur_id=f.id),0) FROM fournisseurs f "
                 "WHERE f.nom LIKE ?1 OR f.telephone LIKE ?1 OR f.adresse LIKE ?1 ORDER BY f.nom COLLATE NOCASE");
        if (s) {
            sqlite3_bind_text16(s, 1, pat, -1, SQLITE_TRANSIENT);
            while (sqlite3_step(s) == SQLITE_ROW) {
                cells[0] = Col(s, 1); cells[1] = Col(s, 2); cells[2] = Col(s, 3);
                FmtMoney(b[3], 64, sqlite3_column_double(s, 4), 1); cells[3] = b[3];
                LAdd(row++, 4, cells, sqlite3_column_int(s, 0));
            }
        }
        break;
    case PG_VENTE:
        s = Prep("SELECT v.id,strftime('%d/%m/%Y %H:%M',v.date_vente),v.client,COALESCE((SELECT SUM(qte) FROM lignes_vente WHERE vente_id=v.id),0),v.remise,v.total,v.benefice "
                 "FROM ventes v WHERE v.client LIKE ?1 OR strftime('%d/%m/%Y',v.date_vente) LIKE ?1 OR CAST(v.id AS TEXT) LIKE ?1 ORDER BY v.id DESC LIMIT 2000");
        if (s) {
            sqlite3_bind_text16(s, 1, pat, -1, SQLITE_TRANSIENT);
            while (sqlite3_step(s) == SQLITE_ROW) {
                _snwprintf(b[0], 63, L"%d", sqlite3_column_int(s, 0)); cells[0] = b[0];
                cells[1] = Col(s, 1); cells[2] = Col(s, 2);
                FmtQty(b[3], 64, sqlite3_column_double(s, 3)); cells[3] = b[3];
                FmtMoney(b[4], 64, sqlite3_column_double(s, 4), 1); cells[4] = b[4];
                FmtMoney(b[5], 64, sqlite3_column_double(s, 5), 1); cells[5] = b[5];
                FmtMoney(b[6], 64, sqlite3_column_double(s, 6), 1); cells[6] = b[6];
                LAdd(row++, 7, cells, sqlite3_column_int(s, 0));
            }
        }
        break;
    case PG_ACHAT:
        s = Prep("SELECT a.id,strftime('%d/%m/%Y %H:%M',a.date_achat),a.fournisseur_nom,COALESCE((SELECT SUM(qte) FROM lignes_achat WHERE achat_id=a.id),0),a.total "
                 "FROM achats a WHERE a.fournisseur_nom LIKE ?1 OR strftime('%d/%m/%Y',a.date_achat) LIKE ?1 OR CAST(a.id AS TEXT) LIKE ?1 ORDER BY a.id DESC LIMIT 2000");
        if (s) {
            sqlite3_bind_text16(s, 1, pat, -1, SQLITE_TRANSIENT);
            while (sqlite3_step(s) == SQLITE_ROW) {
                _snwprintf(b[0], 63, L"%d", sqlite3_column_int(s, 0)); cells[0] = b[0];
                cells[1] = Col(s, 1); cells[2] = Col(s, 2);
                FmtQty(b[3], 64, sqlite3_column_double(s, 3)); cells[3] = b[3];
                FmtMoney(b[4], 64, sqlite3_column_double(s, 4), 1); cells[4] = b[4];
                LAdd(row++, 5, cells, sqlite3_column_int(s, 0));
            }
        }
        break;
    }
    if (s) sqlite3_finalize(s);
    SendMessageW(hList, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hList, NULL, TRUE);
    (void)i;
    _snwprintf(pat, 139, L"%d élément(s) affiché(s)", row); pat[139] = 0;
    SetMsg(pat);
}

static void FillFilter(void)
{
    wchar_t keep[160];
    sqlite3_stmt *s;
    int k;
    keep[0] = 0;
    k = (int)SendMessageW(hFilter, CB_GETCURSEL, 0, 0);
    if (k > 1) SendMessageW(hFilter, CB_GETLBTEXT, k, (LPARAM)keep);
    SendMessageW(hFilter, CB_RESETCONTENT, 0, 0);
    SendMessageW(hFilter, CB_ADDSTRING, 0, (LPARAM)L"Toutes les catégories");
    SendMessageW(hFilter, CB_ADDSTRING, 0, (LPARAM)L"Stock bas / rupture");
    s = Prep("SELECT id,nom FROM categories ORDER BY nom COLLATE NOCASE");
    if (s) {
        while (sqlite3_step(s) == SQLITE_ROW) {
            int idx = (int)SendMessageW(hFilter, CB_ADDSTRING, 0, (LPARAM)Col(s, 1));
            SendMessageW(hFilter, CB_SETITEMDATA, idx, sqlite3_column_int(s, 0));
        }
        sqlite3_finalize(s);
    }
    k = keep[0] ? (int)SendMessageW(hFilter, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)keep) : 0;
    SendMessageW(hFilter, CB_SETCURSEL, k == CB_ERR ? 0 : k, 0);
}

static void RefreshAll(void)
{
    DashRefresh();
    if (g_page == PG_PROD) FillFilter();
    RefreshList();
    InvalidateRect(hMain, NULL, FALSE);
}

static int TextW(HFONT f, const wchar_t *t)
{
    HDC dc = GetDC(hMain);
    HFONT old = (HFONT)SelectObject(dc, f);
    SIZE sz;
    GetTextExtentPoint32W(dc, t, (int)wcslen(t), &sz);
    SelectObject(dc, old);
    ReleaseDC(hMain, dc);
    return sz.cx;
}

static void Layout(int W, int H)
{
    static const int order[5] = { 0, 1, 3, 4, 2 };
    static const unsigned mask[5] = { BTN_NEW, BTN_EDIT, BTN_DEL, BTN_VIEW, BTN_ADJ };
    const PageSpec *pg = &g_pg[g_page];
    int cx0, cw, ty, th, x, i, listW, listH, used, R, fw = 0, sw;
    if (!hList) return;
    sideW = S(224); headH = S(84); statH = S(30);
    SetRect(&rcSide, 0, 0, sideW, H);
    SetRect(&rcHead, sideW, 0, W, headH);
    SetRect(&rcStatus, sideW, H - statH, W, H);
    for (i = 0; i < 6; i++) SetRect(&rcNav[i], 0, S(112) + i * S(48), sideW, S(112) + (i + 1) * S(48));
    SetRect(&rcNav[6], 0, H - S(70), sideW, H - S(70) + S(48));

    cx0 = sideW + S(24); cw = W - cx0 - S(24);
    ty = headH + S(18); th = S(38);

    x = cx0; used = 0;
    for (i = 0; i < 5; i++) {
        int k = order[i];
        if (pg->btns & mask[k]) {
            wchar_t t[80];
            int bw;
            GetWindowTextW(hB[k], t, 79);
            bw = TextW(fBtn, t) + S(40);
            MoveWindow(hB[k], x, ty, bw, th, TRUE);
            ShowWindow(hB[k], SW_SHOW);
            x += bw + S(8); used = x - cx0;
        } else ShowWindow(hB[k], SW_HIDE);
    }
    if (g_page == PG_DASH) {
        ShowWindow(hSearch, SW_HIDE); ShowWindow(hFilter, SW_HIDE);
        {
            int gap = S(16), cwid = (cw - 3 * gap) / 4;
            g_cardsTop = headH + S(20);
            for (i = 0; i < 4; i++) SetRect(&rcCard[i], cx0 + i * (cwid + gap), g_cardsTop, cx0 + i * (cwid + gap) + cwid, g_cardsTop + S(104));
            g_dashTitleY = g_cardsTop + S(104) + S(22);
            g_listTop = g_dashTitleY + S(34);
        }
    } else {
        R = cw - used - S(16);
        if (g_page == PG_PROD) {
            fw = S(200);
            if (R - fw - S(10) < S(130)) fw = R - S(140);
            if (fw < S(100)) fw = S(100);
            sw = R - fw - S(10);
        } else { sw = R < S(300) ? R : S(300); }
        if (sw < S(100)) sw = S(100);
        MoveWindow(hSearch, cx0 + cw - sw, ty + S(2), sw, S(34), TRUE);
        ShowWindow(hSearch, SW_SHOW);
        if (g_page == PG_PROD) {
            MoveWindow(hFilter, cx0 + cw - sw - S(10) - fw, ty + S(2), fw, S(300), TRUE);
            ShowWindow(hFilter, SW_SHOW);
        } else ShowWindow(hFilter, SW_HIDE);
        g_listTop = ty + th + S(16);
    }
    listW = cw; listH = H - statH - S(14) - g_listTop;
    if (listH < S(80)) listH = S(80);
    MoveWindow(hList, cx0, g_listTop, listW, listH, TRUE);
    for (i = 0; i < pg->ncols; i++) ListView_SetColumnWidth(hList, i, (listW - S(24)) * pg->pct[i] / 100);
}

static void SetupPage(int p)
{
    const PageSpec *pg = &g_pg[p];
    LVCOLUMNW col;
    RECT rc;
    int i;
    g_page = p;
    while (ListView_DeleteColumn(hList, 0)) {}
    memset(&col, 0, sizeof col);
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;
    for (i = 0; i < pg->ncols; i++) {
        col.pszText = (LPWSTR)pg->cols[i]; col.iSubItem = i; col.cx = S(100);
        col.fmt = pg->align[i] == 'R' ? LVCFMT_RIGHT : LVCFMT_LEFT;
        ListView_InsertColumn(hList, i, &col);
    }
    SetWindowTextW(hB[0], pg->newLbl);
    SetWindowTextW(hB[1], L"Modifier");
    SetWindowTextW(hB[2], pg->delLbl);
    SetWindowTextW(hB[3], L"Voir le détail");
    SetWindowTextW(hB[4], L"Ajuster le stock");
    SetWindowTextW(hSearch, L"");
    if (p == PG_PROD) SendMessageW(hFilter, CB_SETCURSEL, 0, 0);
    GetClientRect(hMain, &rc);
    Layout(rc.right, rc.bottom);
    RefreshAll();
    InvalidateRect(hMain, NULL, FALSE);
}

/* ================= actions ================= */
static int SelId(void)
{
    int sel = ListView_GetNextItem(hList, -1, LVNI_SELECTED);
    LVITEMW it;
    if (sel < 0) {
        MessageBoxW(hMain, L"Sélectionnez d'abord une ligne dans la liste.", L"Quincaillerie", MB_ICONINFORMATION);
        return 0;
    }
    memset(&it, 0, sizeof it);
    it.mask = LVIF_PARAM; it.iItem = sel;
    ListView_GetItem(hList, &it);
    return (int)it.lParam;
}

static int Confirm(const wchar_t *t)
{
    return MessageBoxW(hMain, t, L"Confirmation", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
}

static void GetStr(const char *sql, int id, wchar_t *out, int n)
{
    sqlite3_stmt *s = Prep(sql);
    out[0] = 0;
    if (!s) return;
    sqlite3_bind_int(s, 1, id);
    if (sqlite3_step(s) == SQLITE_ROW) { wcsncpy(out, Col(s, 0), n - 1); out[n - 1] = 0; }
    sqlite3_finalize(s);
}

static void ExecId(const char *sql, int id)
{
    sqlite3_stmt *s = Prep(sql);
    if (!s) return;
    sqlite3_bind_int(s, 1, id);
    sqlite3_step(s);
    sqlite3_finalize(s);
}

static void CatAppend(wchar_t *dst, size_t cap, const wchar_t *src)
{
    size_t n = wcslen(dst);
    if (n + wcslen(src) + 1 < cap) wcscat(dst, src);
}

static void ShowDetails(int id)
{
    wchar_t big[5000], t[300], a[48], b[48], c[48], head[300];
    sqlite3_stmt *s;
    int n = 0, total = 0;
    big[0] = 0;
    if (g_page == PG_VENTE) {
        s = Prep("SELECT strftime('%d/%m/%Y %H:%M',date_vente),client,remise,total,benefice FROM ventes WHERE id=?1");
        if (!s) return;
        sqlite3_bind_int(s, 1, id);
        if (sqlite3_step(s) != SQLITE_ROW) { sqlite3_finalize(s); return; }
        FmtMoney(a, 48, sqlite3_column_double(s, 2), 1); FmtMoney(b, 48, sqlite3_column_double(s, 3), 1); FmtMoney(c, 48, sqlite3_column_double(s, 4), 1);
        _snwprintf(head, 299, L"Vente n° %d  -  %s\nClient : %s\n\n", id, Col(s, 0), Col(s, 1)[0] ? Col(s, 1) : L"(non renseigné)");
        head[299] = 0;
        CatAppend(big, 5000, head);
        sqlite3_finalize(s);
        s = Prep("SELECT designation,qte,prix_vente FROM lignes_vente WHERE vente_id=?1 ORDER BY id");
        if (s) {
            sqlite3_bind_int(s, 1, id);
            while (sqlite3_step(s) == SQLITE_ROW) {
                wchar_t q[48], p[48], tt[48];
                total++;
                if (n >= 25) continue;
                FmtQty(q, 48, sqlite3_column_double(s, 1)); FmtMoney(p, 48, sqlite3_column_double(s, 2), 1);
                FmtMoney(tt, 48, sqlite3_column_double(s, 1) * sqlite3_column_double(s, 2), 1);
                _snwprintf(t, 299, L" • %s x %s  à  %s DA  =  %s DA\n", Col(s, 0), q, p, tt); t[299] = 0;
                CatAppend(big, 5000, t); n++;
            }
            sqlite3_finalize(s);
        }
        if (total > n) { _snwprintf(t, 299, L" … et %d autre(s) ligne(s)\n", total - n); t[299] = 0; CatAppend(big, 5000, t); }
        _snwprintf(t, 299, L"\nRemise : %s DA\nTOTAL : %s DA\nBénéfice : %s DA", a, b, c); t[299] = 0;
        CatAppend(big, 5000, t);
        MessageBoxW(hMain, big, L"Détail de la vente", MB_ICONINFORMATION);
    } else if (g_page == PG_ACHAT) {
        s = Prep("SELECT strftime('%d/%m/%Y %H:%M',date_achat),fournisseur_nom,total FROM achats WHERE id=?1");
        if (!s) return;
        sqlite3_bind_int(s, 1, id);
        if (sqlite3_step(s) != SQLITE_ROW) { sqlite3_finalize(s); return; }
        FmtMoney(b, 48, sqlite3_column_double(s, 2), 1);
        _snwprintf(head, 299, L"Achat n° %d  -  %s\nFournisseur : %s\n\n", id, Col(s, 0), Col(s, 1)[0] ? Col(s, 1) : L"(non renseigné)");
        head[299] = 0;
        CatAppend(big, 5000, head);
        sqlite3_finalize(s);
        s = Prep("SELECT designation,qte,prix_achat FROM lignes_achat WHERE achat_id=?1 ORDER BY id");
        if (s) {
            sqlite3_bind_int(s, 1, id);
            while (sqlite3_step(s) == SQLITE_ROW) {
                wchar_t q[48], p[48], tt[48];
                total++;
                if (n >= 25) continue;
                FmtQty(q, 48, sqlite3_column_double(s, 1)); FmtMoney(p, 48, sqlite3_column_double(s, 2), 1);
                FmtMoney(tt, 48, sqlite3_column_double(s, 1) * sqlite3_column_double(s, 2), 1);
                _snwprintf(t, 299, L" • %s x %s  à  %s DA  =  %s DA\n", Col(s, 0), q, p, tt); t[299] = 0;
                CatAppend(big, 5000, t); n++;
            }
            sqlite3_finalize(s);
        }
        if (total > n) { _snwprintf(t, 299, L" … et %d autre(s) ligne(s)\n", total - n); t[299] = 0; CatAppend(big, 5000, t); }
        _snwprintf(t, 299, L"\nTOTAL : %s DA", b); t[299] = 0;
        CatAppend(big, 5000, t);
        MessageBoxW(hMain, big, L"Détail de l'achat", MB_ICONINFORMATION);
    }
}

static void CancelSale(int id)
{
    sqlite3_stmt *s;
    wchar_t m[200];
    _snwprintf(m, 199, L"Annuler la vente n° %d ?\n\nLes quantités seront remises en stock.", id); m[199] = 0;
    if (!Confirm(m)) return;
    if (!DbExec("BEGIN")) return;
    s = Prep("SELECT produit_id,qte FROM lignes_vente WHERE vente_id=?1");
    if (s) {
        sqlite3_bind_int(s, 1, id);
        while (sqlite3_step(s) == SQLITE_ROW) {
            sqlite3_stmt *u = Prep("UPDATE produits SET stock=stock+?1 WHERE id=?2");
            if (u) { sqlite3_bind_double(u, 1, sqlite3_column_double(s, 1)); sqlite3_bind_int(u, 2, sqlite3_column_int(s, 0)); sqlite3_step(u); sqlite3_finalize(u); }
        }
        sqlite3_finalize(s);
    }
    ExecId("DELETE FROM lignes_vente WHERE vente_id=?1", id);
    ExecId("DELETE FROM ventes WHERE id=?1", id);
    if (!DbExec("COMMIT")) DbExec("ROLLBACK");
    RefreshAll(); SetMsg(L"Vente annulée, stock rétabli.");
}

static void CancelPurchase(int id)
{
    sqlite3_stmt *s;
    wchar_t m[300];
    _snwprintf(m, 299, L"Annuler l'achat n° %d ?\n\nLes quantités seront retirées du stock.", id); m[299] = 0;
    if (!Confirm(m)) return;
    s = Prep("SELECT l.designation,l.qte,p.stock FROM lignes_achat l LEFT JOIN produits p ON p.id=l.produit_id WHERE l.achat_id=?1");
    if (s) {
        sqlite3_bind_int(s, 1, id);
        while (sqlite3_step(s) == SQLITE_ROW) {
            if (sqlite3_column_type(s, 2) != SQLITE_NULL && sqlite3_column_double(s, 2) + 1e-9 < sqlite3_column_double(s, 1)) {
                _snwprintf(m, 299, L"Impossible d'annuler : le stock actuel de « %s » est inférieur à la quantité achetée.", Col(s, 0)); m[299] = 0;
                sqlite3_finalize(s);
                MessageBoxW(hMain, m, L"Quincaillerie", MB_ICONWARNING);
                return;
            }
        }
        sqlite3_finalize(s);
    }
    if (!DbExec("BEGIN")) return;
    s = Prep("SELECT produit_id,qte FROM lignes_achat WHERE achat_id=?1");
    if (s) {
        sqlite3_bind_int(s, 1, id);
        while (sqlite3_step(s) == SQLITE_ROW) {
            sqlite3_stmt *u = Prep("UPDATE produits SET stock=stock-?1 WHERE id=?2");
            if (u) { sqlite3_bind_double(u, 1, sqlite3_column_double(s, 1)); sqlite3_bind_int(u, 2, sqlite3_column_int(s, 0)); sqlite3_step(u); sqlite3_finalize(u); }
        }
        sqlite3_finalize(s);
    }
    ExecId("DELETE FROM lignes_achat WHERE achat_id=?1", id);
    ExecId("DELETE FROM achats WHERE id=?1", id);
    if (!DbExec("COMMIT")) DbExec("ROLLBACK");
    RefreshAll(); SetMsg(L"Achat annulé, stock rétabli.");
}

static void OnNew(void)
{
    switch (g_page) {
    case PG_PROD: ProductForm(0); break;
    case PG_CAT: CategoryForm(0); break;
    case PG_FOUR: SupplierForm(0); break;
    case PG_VENTE: DocDialog(1); break;
    case PG_ACHAT: DocDialog(0); break;
    }
}

static void OnEdit(void)
{
    int id;
    if (g_page == PG_DASH) return;
    id = SelId(); if (!id) return;
    switch (g_page) {
    case PG_PROD: ProductForm(id); break;
    case PG_CAT: CategoryForm(id); break;
    case PG_FOUR: SupplierForm(id); break;
    case PG_VENTE: case PG_ACHAT: ShowDetails(id); break;
    }
}

static void OnDelete(void)
{
    int id;
    wchar_t nm[200], m[420];
    if (g_page == PG_DASH) return;
    id = SelId(); if (!id) return;
    switch (g_page) {
    case PG_PROD:
        GetStr("SELECT designation FROM produits WHERE id=?1", id, nm, 200);
        _snwprintf(m, 419, L"Supprimer le produit :\n\n%s\n\nL'historique des ventes et achats est conservé.", nm); m[419] = 0;
        if (!Confirm(m)) return;
        ExecId("DELETE FROM produits WHERE id=?1", id);
        RefreshAll(); SetMsg(L"Produit supprimé.");
        break;
    case PG_CAT:
        GetStr("SELECT nom FROM categories WHERE id=?1", id, nm, 200);
        _snwprintf(m, 419, L"Supprimer la catégorie « %s » ?\n\nLes produits de cette catégorie ne seront pas supprimés (ils n'auront plus de catégorie).", nm); m[419] = 0;
        if (!Confirm(m)) return;
        ExecId("UPDATE produits SET categorie_id=0 WHERE categorie_id=?1", id);
        ExecId("DELETE FROM categories WHERE id=?1", id);
        RefreshAll(); SetMsg(L"Catégorie supprimée.");
        break;
    case PG_FOUR:
        GetStr("SELECT nom FROM fournisseurs WHERE id=?1", id, nm, 200);
        _snwprintf(m, 419, L"Supprimer le fournisseur :\n\n%s\n\nL'historique des achats est conservé.", nm); m[419] = 0;
        if (!Confirm(m)) return;
        ExecId("DELETE FROM fournisseurs WHERE id=?1", id);
        RefreshAll(); SetMsg(L"Fournisseur supprimé.");
        break;
    case PG_VENTE: CancelSale(id); break;
    case PG_ACHAT: CancelPurchase(id); break;
    }
}

/* ================= peinture ================= */
static void TextAt(HDC dc, HFONT f, COLORREF col, int x, int y, const wchar_t *t)
{
    HFONT old = (HFONT)SelectObject(dc, f);
    SetTextColor(dc, col); SetBkMode(dc, TRANSPARENT);
    TextOutW(dc, x, y, t, (int)wcslen(t));
    SelectObject(dc, old);
}

static void FillR(HDC dc, const RECT *r, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, r, b); DeleteObject(b);
}

static void RoundBox(HDC dc, const RECT *r, COLORREF fill, COLORREF border, int rad)
{
    HBRUSH b = CreateSolidBrush(fill), ob;
    HPEN p = CreatePen(PS_SOLID, 1, border), op;
    ob = (HBRUSH)SelectObject(dc, b); op = (HPEN)SelectObject(dc, p);
    RoundRect(dc, r->left, r->top, r->right, r->bottom, rad, rad);
    SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(b); DeleteObject(p);
}

static void PaintAll(HDC dc, int W, int H)
{
    static const int navImg[6] = { IMG_DASH, IMG_PROD, IMG_CAT, IMG_FOUR, IMG_VENTE, IMG_ACHAT };
    const PageSpec *pg = &g_pg[g_page];
    RECT r = { 0, 0, W, H };
    wchar_t buf[128], a[64];
    SYSTEMTIME st;
    int i, tw, ix = S(24), isz = S(26);
    int cx0 = sideW + S(24);

    FillR(dc, &r, COL_BG);
    FillR(dc, &rcSide, COL_SIDE);
    FillR(dc, &rcHead, RGB(255, 255, 255));
    { RECT l = { sideW, headH - 1, W, headH }; FillR(dc, &l, COL_LINE); }

    /* logo */
    DrawImg(dc, IMG_LOGO, S(18), S(20), S(52), S(52));
    TextAt(dc, fLogo, RGB(255, 255, 255), S(78), S(22), L"QUINCAILLERIE");
    TextAt(dc, fSmall, RGB(160, 176, 205), S(78), S(48), L"Gestion de stock");
    { RECT l = { S(18), S(90), sideW - S(18), S(91) }; FillR(dc, &l, RGB(52, 68, 98)); }

    /* navigation */
    for (i = 0; i < 7; i++) {
        const wchar_t *lab = (i < 6) ? g_pg[i].title : L"Quitter";
        int img = (i < 6) ? navImg[i] : IMG_QUIT;
        COLORREF tc = RGB(178, 190, 212);
        if (i < 6 && i == g_page) { FillR(dc, &rcNav[i], COL_SIDE_SEL); { RECT b = { 0, rcNav[i].top, S(5), rcNav[i].bottom }; FillR(dc, &b, COL_ACC); } tc = RGB(255, 255, 255); }
        else if (i == g_hot) { FillR(dc, &rcNav[i], COL_SIDE_HOT); tc = RGB(255, 255, 255); }
        DrawImg(dc, img, ix, rcNav[i].top + (rcNav[i].bottom - rcNav[i].top - isz) / 2, isz, isz);
        TextAt(dc, fNav, tc, ix + isz + S(14), rcNav[i].top + (rcNav[i].bottom - rcNav[i].top - S(22)) / 2, lab);
    }

    /* en-tete */
    TextAt(dc, fTitle, COL_TXT, cx0, S(14), pg->title);
    TextAt(dc, fSub, COL_MUTED, cx0, S(52), pg->sub);
    GetLocalTime(&st);
    _snwprintf(buf, 127, L"%02d/%02d/%04d  %02d:%02d:%02d", st.wDay, st.wMonth, st.wYear, st.wHour, st.wMinute, st.wSecond); buf[127] = 0;
    tw = TextW(fSub, buf);
    TextAt(dc, fSub, COL_MUTED, W - S(24) - tw, S(30), buf);

    /* tableau de bord */
    if (g_page == PG_DASH) {
        static const COLORREF acc[4] = { RGB(52, 120, 246), RGB(39, 174, 96), RGB(230, 126, 34), RGB(142, 68, 173) };
        const wchar_t *lab[4] = { L"Articles référencés", L"Valeur du stock (DA)", L"Ventes du jour (DA)", L"Bénéfice du mois (DA)" };
        wchar_t val[4][64], sub[4][96];
        _snwprintf(val[0], 63, L"%d", dv.nProd);
        FmtMoney(val[1], 64, dv.stockVal, 1); FmtMoney(val[2], 64, dv.caJour, 1); FmtMoney(val[3], 64, dv.benMois, 1);
        _snwprintf(sub[0], 95, L"dont %d en stock bas ou rupture", dv.nLow); sub[0][95] = 0;
        wcscpy(sub[1], L"valorisé au prix d'achat");
        _snwprintf(sub[2], 95, L"%d vente(s) aujourd'hui", dv.nVentesJour); sub[2][95] = 0;
        FmtMoney(a, 64, dv.achMois, 1); _snwprintf(sub[3], 95, L"Achats du mois : %s DA", a); sub[3][95] = 0;
        for (i = 0; i < 4; i++) {
            RECT s2 = rcCard[i];
            RoundBox(dc, &s2, RGB(255, 255, 255), COL_LINE, S(12));
            { RECT b = { s2.left + S(1), s2.top + S(14), s2.left + S(6), s2.bottom - S(14) }; FillR(dc, &b, acc[i]); }
            TextAt(dc, fSmall, COL_MUTED, s2.left + S(22), s2.top + S(14), lab[i]);
            TextAt(dc, fKpi, acc[i], s2.left + S(22), s2.top + S(36), val[i]);
            TextAt(dc, fSmall, COL_MUTED, s2.left + S(22), s2.top + S(76), sub[i]);
        }
        TextAt(dc, fBold, COL_TXT, cx0, g_dashTitleY, L"Produits à réapprovisionner");
        _snwprintf(buf, 127, L"%d produit(s) : stock inférieur ou égal au seuil d'alerte", dv.nLow); buf[127] = 0;
        TextAt(dc, fSmall, COL_MUTED, cx0, g_dashTitleY + S(24), buf);
    }

    /* barre d'etat */
    FillR(dc, &rcStatus, RGB(233, 238, 246));
    { RECT l = { sideW, rcStatus.top, W, rcStatus.top + 1 }; FillR(dc, &l, COL_LINE); }
    TextAt(dc, fSmall, COL_MUTED, cx0, rcStatus.top + (statH - S(18)) / 2, g_msg);
    TextAt(dc, fSmall, COL_MUTED, W - S(24) - TextW(fSmall, L"Quincaillerie v1.0"), rcStatus.top + (statH - S(18)) / 2, L"Quincaillerie v1.0");
}

static void PaintWindow(HWND h)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps), mem;
    RECT rc; HBITMAP bm, ob;
    GetClientRect(h, &rc);
    mem = CreateCompatibleDC(dc);
    bm = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
    ob = (HBITMAP)SelectObject(mem, bm);
    PaintAll(mem, rc.right, rc.bottom);
    BitBlt(dc, ps.rcPaint.left, ps.rcPaint.top, ps.rcPaint.right - ps.rcPaint.left,
           ps.rcPaint.bottom - ps.rcPaint.top, mem, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
    SelectObject(mem, ob); DeleteObject(bm); DeleteDC(mem);
    EndPaint(h, &ps);
}

static void DrawBtn(const DRAWITEMSTRUCT *di)
{
    HDC dc = di->hDC;
    RECT rc = di->rcItem, tr;
    int id = (int)di->CtlID, pressed = (di->itemState & ODS_SELECTED) != 0;
    COLORREF fill, border, txt;
    wchar_t t[80];
    HFONT old;
    FillR(dc, &rc, COL_BG);
    if (id == B_NEW) { fill = pressed ? RGB(205, 108, 22) : COL_ACC; border = fill; txt = RGB(255, 255, 255); }
    else if (id == B_DEL) { fill = pressed ? RGB(250, 225, 222) : RGB(255, 255, 255); border = RGB(214, 80, 66); txt = RGB(192, 57, 43); }
    else { fill = pressed ? RGB(225, 231, 240) : RGB(255, 255, 255); border = RGB(190, 200, 214); txt = COL_TXT; }
    RoundBox(dc, &rc, fill, border, S(8));
    GetWindowTextW(di->hwndItem, t, 79);
    old = (HFONT)SelectObject(dc, fBtn);
    SetTextColor(dc, txt); SetBkMode(dc, TRANSPARENT);
    tr = rc;
    if (pressed) OffsetRect(&tr, 1, 1);
    DrawTextW(dc, t, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, old);
    if (di->itemState & ODS_FOCUS) { RECT fr = rc; InflateRect(&fr, -S(4), -S(4)); SetTextColor(dc, RGB(0, 0, 0)); DrawFocusRect(dc, &fr); }
}

/* ================= fenetre principale ================= */
static HFONT MkFont(int px, int weight, int quality)
{
    return CreateFontW(-S(px), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, quality, DEFAULT_PITCH, L"Segoe UI");
}

static HWND Mk(const wchar_t *cls, DWORD style, DWORD ex, int id)
{
    return CreateWindowExW(ex, cls, L"", WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10,
                           hMain, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
}

static void CreateControls(void)
{
    static const int ids[5] = { B_NEW, B_EDIT, B_DEL, B_VIEW, B_ADJ };
    int i;
    fText = MkFont(17, FW_NORMAL, CLEARTYPE_QUALITY);
    fBold = MkFont(19, FW_SEMIBOLD, CLEARTYPE_QUALITY);
    fTitle = MkFont(28, FW_BOLD, CLEARTYPE_QUALITY);
    fSub = MkFont(15, FW_NORMAL, CLEARTYPE_QUALITY);
    fNav = MkFont(17, FW_SEMIBOLD, CLEARTYPE_QUALITY);
    fSmall = MkFont(14, FW_NORMAL, CLEARTYPE_QUALITY);
    fKpi = MkFont(28, FW_BOLD, CLEARTYPE_QUALITY);
    fBtn = MkFont(16, FW_SEMIBOLD, CLEARTYPE_QUALITY);
    fLogo = MkFont(20, FW_BOLD, CLEARTYPE_QUALITY);
    fTotal = MkFont(26, FW_BOLD, CLEARTYPE_QUALITY);

    for (i = 0; i < 5; i++) hB[i] = Mk(L"BUTTON", WS_TABSTOP | BS_OWNERDRAW, 0, ids[i]);
    hSearch = Mk(L"EDIT", WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, ID_SEARCH);
    hFilter = Mk(L"COMBOBOX", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, 0, ID_FILTER);
    hList = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                            WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                            0, 0, 10, 10, hMain, (HMENU)(INT_PTR)ID_LIST, GetModuleHandleW(NULL), NULL);
    ListView_SetExtendedListViewStyle(hList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    SendMessageW(hSearch, WM_SETFONT, (WPARAM)fText, TRUE);
    SendMessageW(hFilter, WM_SETFONT, (WPARAM)fText, TRUE);
    SendMessageW(hList, WM_SETFONT, (WPARAM)fText, TRUE);
    SendMessageW(hSearch, 0x1501 /*EM_SETCUEBANNER*/, TRUE, (LPARAM)L"Rechercher...");
    SendMessageW(hSearch, EM_SETLIMITTEXT, 100, 0);
}

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_CREATE:
        hMain = h;
        CreateControls();
        SetTimer(h, ID_TIMER, 1000, NULL);
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: PaintWindow(h); return 0;
    case WM_TIMER: {
        RECT r = rcHead; r.left = r.right - S(260); r.bottom = S(60);
        InvalidateRect(h, &r, FALSE);
        return 0;
    }
    case WM_SIZE:
        Layout(LOWORD(l), HIWORD(l));
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mi = (MINMAXINFO *)l;
        mi->ptMinTrackSize.x = S(1060);
        mi->ptMinTrackSize.y = S(640);
        return 0;
    }
    case WM_DRAWITEM: DrawBtn((const DRAWITEMSTRUCT *)l); return TRUE;
    case WM_LBUTTONDOWN: {
        POINT pt; int i;
        pt.x = (short)LOWORD(l); pt.y = (short)HIWORD(l);
        for (i = 0; i < 7; i++) if (PtInRect(&rcNav[i], pt)) {
            if (i == 6) DestroyWindow(h);
            else if (i != g_page) SetupPage(i);
            return 0;
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        POINT pt; int i, hot = -1;
        TRACKMOUSEEVENT te;
        pt.x = (short)LOWORD(l); pt.y = (short)HIWORD(l);
        for (i = 0; i < 7; i++) if (PtInRect(&rcNav[i], pt)) hot = i;
        if (hot != g_hot) { g_hot = hot; InvalidateRect(h, &rcSide, FALSE); }
        te.cbSize = sizeof te; te.dwFlags = TME_LEAVE; te.hwndTrack = h; te.dwHoverTime = 0;
        TrackMouseEvent(&te);
        return 0;
    }
    case WM_MOUSELEAVE:
        if (g_hot != -1) { g_hot = -1; InvalidateRect(h, &rcSide, FALSE); }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT && g_hot >= 0) { SetCursor(LoadCursorW(NULL, IDC_HAND)); return TRUE; }
        break;
    case WM_COMMAND:
        switch (LOWORD(w)) {
        case B_NEW: OnNew(); break;
        case B_EDIT: OnEdit(); break;
        case B_VIEW: OnEdit(); break;
        case B_DEL: OnDelete(); break;
        case B_ADJ: { int id = SelId(); if (id) AdjustStock(id); break; }
        case ID_SEARCH: if (HIWORD(w) == EN_CHANGE) RefreshList(); break;
        case ID_FILTER: if (HIWORD(w) == CBN_SELCHANGE) RefreshList(); break;
        }
        return 0;
    case WM_NOTIFY: {
        NMHDR *nh = (NMHDR *)l;
        if (nh->hwndFrom != hList) return 0;
        if (nh->code == NM_DBLCLK) { OnEdit(); return 0; }
        if (nh->code == LVN_KEYDOWN) {
            WORD k = ((NMLVKEYDOWN *)l)->wVKey;
            if (k == VK_DELETE) OnDelete();
            else if (k == VK_RETURN) OnEdit();
            return 0;
        }
        if (nh->code == NM_CUSTOMDRAW) {
            NMLVCUSTOMDRAW *cd = (NMLVCUSTOMDRAW *)l;
            if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && (g_page == PG_PROD || g_page == PG_DASH)) {
                int sc = g_page == PG_PROD ? 6 : 3, tc = g_page == PG_PROD ? 7 : 4;
                wchar_t a[48], b[48];
                double st, se;
                a[0] = b[0] = 0;
                ListView_GetItemText(hList, (int)cd->nmcd.dwItemSpec, sc, a, 47);
                ListView_GetItemText(hList, (int)cd->nmcd.dwItemSpec, tc, b, 47);
                if (ParseNum(a, &st) && ParseNum(b, &se) && st <= se) { cd->clrText = RGB(192, 57, 43); return CDRF_NEWFONT; }
            }
            return CDRF_DODEFAULT;
        }
        return 0;
    }
    case WM_DESTROY:
        KillTimer(h, ID_TIMER);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR cmd, int show)
{
    WNDCLASSEXW wc;
    INITCOMMONCONTROLSEX icc;
    GpStartupInput gsi;
    MSG msg;
    HDC sdc;
    RECT rc, wa;
    DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    HICON ico;
    int w, hgt;
    (void)hPrev; (void)cmd;

    sdc = GetDC(NULL); g_dpi = GetDeviceCaps(sdc, LOGPIXELSX); ReleaseDC(NULL, sdc);
    if (g_dpi < 96) g_dpi = 96;
    icc.dwSize = sizeof icc; icc.dwICC = ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&icc);
    gsi.Version = 1; gsi.Callback = NULL; gsi.NoThread = FALSE; gsi.NoCodecs = FALSE;
    GdiplusStartup(&g_gdip, &gsi, NULL);
    LoadImages();

    InitPath();
    if (!DbOpen()) {
        MessageBoxW(NULL, L"Impossible d'ouvrir la base de données quincaillerie.db.\nVérifiez que le dossier du programme est accessible en écriture.",
                    L"Quincaillerie", MB_ICONERROR);
        return 1;
    }

    ico = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hIcon = ico ? ico : LoadIconW(NULL, IDI_APPLICATION);
    wc.hIconSm = wc.hIcon;
    wc.hbrBackground = NULL;
    wc.lpszClassName = L"QuincaillerieWnd";
    RegisterClassExW(&wc);

    rc.left = 0; rc.top = 0; rc.right = S(1200); rc.bottom = S(720);
    AdjustWindowRect(&rc, style, FALSE);
    w = rc.right - rc.left; hgt = rc.bottom - rc.top;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    if (w > wa.right - wa.left) w = wa.right - wa.left;
    if (hgt > wa.bottom - wa.top) hgt = wa.bottom - wa.top;
    hMain = CreateWindowExW(0, L"QuincaillerieWnd", L"Quincaillerie - Gestion de stock, ventes et achats", style,
                            wa.left + ((wa.right - wa.left) - w) / 2, wa.top + ((wa.bottom - wa.top) - hgt) / 2, w, hgt,
                            NULL, NULL, hInst, NULL);
    if (!hMain) return 1;
    SetupPage(PG_DASH);
    ShowWindow(hMain, show);
    UpdateWindow(hMain);

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(hMain, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    sqlite3_close(g_db);
    GdiplusShutdown(g_gdip);
    return (int)msg.wParam;
}
