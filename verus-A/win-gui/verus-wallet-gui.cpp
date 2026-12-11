#define NOMINMAX
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <cwchar>
#include <fstream>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "verus_rpc_common.hpp"

namespace {

using namespace verusgui;

// Control IDs
enum ControlId {
    IDC_BTN_START_NODE = 1001,
    IDC_BTN_STOP_NODE,
    IDC_BTN_REFRESH,
    IDC_CHK_PORTABLE,
    IDC_BTN_OPEN_DATADIR,
    IDC_BTN_FETCH_PARAMS,
    IDC_LBL_DATADIR,
    IDC_TAB_MAIN,

    // Tab 0: Panoramica & Transazioni
    IDC_LBL_FILTER,
    IDC_EDIT_FILTER,
    IDC_BTN_FILTER_APPLY,
    IDC_BTN_RESCAN_FULL,
    IDC_LIST_TX,
    IDC_LBL_TX_HINT,

    // Tab 1: Importa Chiave
    IDC_LBL_IMPORT_INFO,
    IDC_LBL_WIF,
    IDC_EDIT_WIF,
    IDC_CHK_SHOW_WIF,
    IDC_LBL_LABEL,
    IDC_EDIT_LABEL,
    IDC_CHK_IMPORT_RESCAN,
    IDC_BTN_IMPORT_KEY,
    IDC_LBL_IMPORT_STATUS,
    IDC_LBL_ADDR_LIST,
    IDC_LIST_ADDR,
    IDC_BTN_COPY_ADDR,
    IDC_BTN_NEW_ADDR,

    // Tab 2: Invia VRSC
    IDC_LBL_SEND_TO,
    IDC_EDIT_SEND_TO,
    IDC_LBL_SEND_AMOUNT,
    IDC_EDIT_SEND_AMOUNT,
    IDC_LBL_SEND_COMMENT,
    IDC_EDIT_SEND_COMMENT,
    IDC_CHK_SUBTRACT_FEE,
    IDC_BTN_SEND_TX,
    IDC_LBL_SEND_STATUS,

    // Tab 3: Console RPC
    IDC_EDIT_CONSOLE_OUT,
    IDC_EDIT_CONSOLE_IN,
    IDC_BTN_CONSOLE_RUN,
    IDC_LBL_CONSOLE_HINT,

    // Progress Bar
    IDC_LBL_PROGRESS,
    IDC_PROGRESS_BAR
};

constexpr UINT WM_APP_POLL_DONE = WM_APP + 1;
constexpr UINT WM_APP_IMPORT_DONE = WM_APP + 2;
constexpr UINT WM_APP_SEND_DONE = WM_APP + 3;
constexpr UINT WM_APP_CONSOLE_DONE = WM_APP + 4;
constexpr UINT WM_APP_PARAMS_PROGRESS = WM_APP + 5;
constexpr UINT WM_APP_PARAMS_DONE = WM_APP + 6;
constexpr UINT WM_APP_RESCAN_DONE = WM_APP + 7;
constexpr UINT WM_APP_NEWADDR_DONE = WM_APP + 8;
constexpr UINT WM_APP_STOP_DONE = WM_APP + 9;

constexpr UINT_PTR TIMER_POLL = 1;

struct TxEntry {
    int64_t time = 0;
    std::string category;
    double amount = 0.0;
    int64_t confirmations = 0;
    std::string address;
    std::string txid;
};

struct AddrEntry {
    std::string address;
    std::string label;
    double amount = 0.0;
    int64_t confirmations = 0;
};

struct PollResult {
    bool connected = false;
    bool daemon_running = false;
    bool busy_warming = false;
    bool lists_fetched = false;
    std::string error_msg;
    std::string chain = "VRSC";
    int64_t blocks = 0;
    int64_t headers = 0;
    double verification_progress = 0.0;
    int64_t connections = 0;
    double balance = 0.0;
    double unconfirmed_balance = 0.0;
    double immature_balance = 0.0;
    int64_t txcount = 0;
    std::vector<TxEntry> transactions;
    std::vector<AddrEntry> addresses;
};

struct RpcActionResult {
    bool ok = false;
    std::string message;
    std::string command;
};

struct ParamsProgress {
    int percent = -1;
    std::wstring text;
};

struct ParamsDone {
    bool ok = false;
    std::wstring message;
};

// Global UI state
HWND g_hwnd = nullptr;
HFONT g_font_ui = nullptr;
HFONT g_font_bold = nullptr;
HFONT g_font_title = nullptr;
HFONT g_font_mono = nullptr;
HBRUSH g_brush_bg = nullptr;
HBRUSH g_brush_header = nullptr;

// Header & Action Bar controls
HWND g_btn_start = nullptr;
HWND g_btn_stop = nullptr;
HWND g_btn_refresh = nullptr;
HWND g_chk_portable = nullptr;
HWND g_btn_open_datadir = nullptr;
HWND g_btn_fetch_params = nullptr;
HWND g_lbl_datadir = nullptr;
HWND g_lbl_progress = nullptr;
HWND g_progress_bar = nullptr;
HWND g_tab = nullptr;

// Tab 0
HWND g_lbl_filter = nullptr;
HWND g_edit_filter = nullptr;
HWND g_btn_filter = nullptr;
HWND g_btn_rescan_full = nullptr;
HWND g_list_tx = nullptr;
HWND g_lbl_tx_hint = nullptr;

// Tab 1
HWND g_lbl_import_info = nullptr;
HWND g_lbl_wif = nullptr;
HWND g_edit_wif = nullptr;
HWND g_chk_show_wif = nullptr;
HWND g_lbl_label = nullptr;
HWND g_edit_label = nullptr;
HWND g_chk_import_rescan = nullptr;
HWND g_btn_import_key = nullptr;
HWND g_lbl_import_status = nullptr;
HWND g_lbl_addr_list = nullptr;
HWND g_list_addr = nullptr;
HWND g_btn_copy_addr = nullptr;
HWND g_btn_new_addr = nullptr;

// Tab 2
HWND g_lbl_send_to = nullptr;
HWND g_edit_send_to = nullptr;
HWND g_lbl_send_amount = nullptr;
HWND g_edit_send_amount = nullptr;
HWND g_lbl_send_comment = nullptr;
HWND g_edit_send_comment = nullptr;
HWND g_chk_subtract_fee = nullptr;
HWND g_btn_send_tx = nullptr;
HWND g_lbl_send_status = nullptr;

// Tab 3
HWND g_edit_console_out = nullptr;
HWND g_edit_console_in = nullptr;
HWND g_btn_console_run = nullptr;
HWND g_lbl_console_hint = nullptr;
WNDPROC g_orig_console_in_proc = nullptr;

// State
std::atomic<bool> g_poll_in_flight{false};
std::atomic<bool> g_busy_operation{false};
std::atomic<bool> g_console_busy{false};
std::atomic<bool> g_params_downloading{false};
std::atomic<bool> g_manual_refresh{false};
std::atomic<bool> g_force_full_poll{true};
std::atomic<int> g_poll_backoff_ticks{0};
std::atomic<bool> g_auto_start_pending{true};
std::atomic<bool> g_stopping_node{false};
std::atomic<bool> g_closing{false};

std::mutex g_state_mutex;
PollResult g_latest_poll;
std::vector<TxEntry> g_all_transactions;
std::vector<AddrEntry> g_all_addresses;
int64_t g_last_tx_blocks = -1;
int64_t g_last_tx_count = -1;
HANDLE g_daemon_process = nullptr;
DWORD g_daemon_pid = 0;

// String conversions
std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return L"";
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], len);
    return out;
}

std::string wide_to_utf8(const std::wstring& w) {
    if (w.empty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return "";
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), &out[0], len, nullptr, nullptr);
    return out;
}

std::wstring get_window_text_w(HWND h) {
    int len = GetWindowTextLengthW(h);
    if (len <= 0) return L"";
    std::wstring s(static_cast<size_t>(len + 1), L'\0');
    int copied = GetWindowTextW(h, &s[0], len + 1);
    s.resize(static_cast<size_t>(copied));
    return s;
}

void copy_to_clipboard(HWND owner, const std::wstring& text) {
    if (text.empty()) return;
    if (!OpenClipboard(owner)) return;
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hMem) {
        void* ptr = GlobalLock(hMem);
        if (ptr) {
            memcpy(ptr, text.c_str(), bytes);
            GlobalUnlock(hMem);
            SetClipboardData(CF_UNICODETEXT, hMem);
        } else {
            GlobalFree(hMem);
        }
    }
    CloseClipboard();
}

std::wstring get_exe_dir() {
    wchar_t buf[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    PathRemoveFileSpecW(buf);
    return std::wstring(buf);
}

std::wstring get_appdata_dir() {
    wchar_t buf[MAX_PATH] = {0};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) {
        return std::wstring(buf);
    }
    return get_exe_dir();
}

bool file_exists_w(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES) && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

bool dir_exists_w(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES) && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

bool ensure_directory_tree_w(const std::wstring& path) {
    if (path.empty()) return false;
    if (dir_exists_w(path)) return true;
    int res = SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
    return (res == ERROR_SUCCESS || res == ERROR_ALREADY_EXISTS || res == ERROR_FILE_EXISTS);
}

bool is_portable_mode_selected() {
    if (!g_chk_portable) return true;
    return SendMessageW(g_chk_portable, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

std::wstring get_active_datadir_w() {
    if (is_portable_mode_selected()) {
        return get_exe_dir() + L"\\data\\VRSC";
    }
    return get_appdata_dir() + L"\\Komodo\\VRSC";
}

std::wstring get_active_conf_path_w() {
    return get_active_datadir_w() + L"\\VRSC.conf";
}

std::wstring get_zcash_params_dir_w() {
    return get_appdata_dir() + L"\\ZcashParams";
}

bool are_zcash_params_present() {
    std::wstring dir = get_zcash_params_dir_w();
    return file_exists_w(dir + L"\\sapling-spend.params") &&
           file_exists_w(dir + L"\\sapling-output.params") &&
           file_exists_w(dir + L"\\sprout-groth16.params");
}

std::string generate_random_token(size_t len) {
    static const char kChars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    std::random_device rd;
    std::mt19937_64 gen(rd());
    std::uniform_int_distribution<size_t> dist(0, sizeof(kChars) - 2);
    std::string out;
    out.reserve(len);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(kChars[dist(gen)]);
    }
    return out;
}

std::string read_file_utf8(const std::wstring& path) {
    std::string narrow = wide_to_utf8(path);
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return "";
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    std::string content;
    if (sz > 0 && sz < 4 * 1024 * 1024) {
        content.resize(static_cast<size_t>(sz));
        size_t n = fread(&content[0], 1, static_cast<size_t>(sz), f);
        content.resize(n);
    }
    fclose(f);
    (void)narrow;
    return content;
}

bool ensure_vrsc_conf_exists(const std::wstring& datadir, const std::wstring& conf_path, std::string& err) {
    if (!ensure_directory_tree_w(datadir)) {
        err = "Impossibile creare la cartella dati.";
        return false;
    }
    std::string existing = read_file_utf8(conf_path);
    RpcConfig cfg = parse_vrsc_conf(existing);
    if (!existing.empty() && !cfg.user.empty() && !cfg.password.empty() &&
        cfg.has_workqueue && cfg.has_threads) {
        return true;
    }

    std::string to_append;
    if (existing.empty()) {
        to_append += "server=1\r\n";
        to_append += "rpcport=27486\r\n";
        to_append += "rpcallowip=127.0.0.1\r\n";
    }
    if (!cfg.has_workqueue) {
        to_append += "rpcworkqueue=256\r\n";
    }
    if (!cfg.has_threads) {
        to_append += "rpcthreads=16\r\n";
    }
    if (cfg.user.empty()) {
        to_append += "rpcuser=verusgui_" + generate_random_token(8) + "\r\n";
    }
    if (cfg.password.empty()) {
        to_append += "rpcpassword=" + generate_random_token(32) + "\r\n";
    }

    FILE* f = _wfopen(conf_path.c_str(), existing.empty() ? L"wb" : L"ab");
    if (!f) {
        err = "Impossibile scrivere VRSC.conf.";
        return false;
    }
    if (!existing.empty() && existing.back() != '\n') {
        fwrite("\r\n", 1, 2, f);
    }
    fwrite(to_append.data(), 1, to_append.size(), f);
    fclose(f);
    return true;
}

RpcConfig load_active_rpc_config() {
    std::wstring conf_path = get_active_conf_path_w();
    std::string content = read_file_utf8(conf_path);
    if (content.empty()) {
        // Fallback to standard AppData conf if portable conf isn't created yet
        std::wstring fallback = get_appdata_dir() + L"\\Komodo\\VRSC\\VRSC.conf";
        content = read_file_utf8(fallback);
    }
    return parse_vrsc_conf(content);
}

bool is_managed_daemon_running() {
    if (!g_daemon_process) return false;
    DWORD code = 0;
    if (GetExitCodeProcess(g_daemon_process, &code) && code == STILL_ACTIVE) {
        return true;
    }
    CloseHandle(g_daemon_process);
    g_daemon_process = nullptr;
    g_daemon_pid = 0;
    return false;
}

bool call_verus_rpc(const RpcConfig& cfg,
                    const std::string& method,
                    const std::vector<JsonValue>& params,
                    JsonValue& result_out,
                    std::string& error_out,
                    int receive_timeout_ms = 20000,
                    int* rpc_code_out = nullptr,
                    DWORD* http_status_out = nullptr,
                    bool* timed_out_out = nullptr) {
    if (rpc_code_out) *rpc_code_out = 0;
    if (http_status_out) *http_status_out = 0;
    if (timed_out_out) *timed_out_out = false;

    if (cfg.user.empty() || cfg.password.empty()) {
        error_out = "Credenziali RPC mancanti in VRSC.conf.";
        return false;
    }

    std::string payload = build_rpc_payload(method, params);
    std::wstring host_w = utf8_to_wide(cfg.host.empty() ? "127.0.0.1" : cfg.host);

    HINTERNET hSession = WinHttpOpen(L"VerusWalletGUI/1.3.0",
                                     WINHTTP_ACCESS_TYPE_NO_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        error_out = "Errore WinHTTP (WinHttpOpen).";
        return false;
    }

    WinHttpSetTimeouts(hSession, 4000, 4000, 10000, receive_timeout_ms);

    HINTERNET hConnect = WinHttpConnect(hSession, host_w.c_str(), cfg.port, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        error_out = "Impossibile connettersi a verusd.";
        return false;
    }

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", L"/", nullptr,
                                            WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        error_out = "Errore apertura richiesta RPC.";
        return false;
    }

    std::string auth = base64_encode(cfg.user + ":" + cfg.password);
    std::wstring headers = L"Content-Type: text/plain\r\nAuthorization: Basic " + utf8_to_wide(auth) + L"\r\n";

    BOOL ok = WinHttpSendRequest(hRequest,
                                 headers.c_str(),
                                 static_cast<DWORD>(headers.size()),
                                 const_cast<char*>(payload.data()),
                                 static_cast<DWORD>(payload.size()),
                                 static_cast<DWORD>(payload.size()),
                                 0);
    if (!ok) {
        DWORD err_code = GetLastError();
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        if (err_code == ERROR_WINHTTP_CANNOT_CONNECT) {
            error_out = "Nodo verusd non raggiungibile (avvia il nodo).";
        } else if (err_code == ERROR_WINHTTP_TIMEOUT) {
            if (timed_out_out) *timed_out_out = true;
            error_out = "Timeout richiesta RPC (il nodo sta elaborando un rescan o molti blocchi).";
        } else {
            error_out = "Errore connessione RPC (" + std::to_string(err_code) + ").";
        }
        return false;
    }

    if (!WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD err_code = GetLastError();
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        if (err_code == ERROR_WINHTTP_TIMEOUT) {
            if (timed_out_out) *timed_out_out = true;
            error_out = "Timeout risposta da verusd (operazione pesante o rescan in corso).";
        } else {
            error_out = "Nessuna risposta da verusd (" + std::to_string(err_code) + ").";
        }
        return false;
    }

    DWORD status_code = 0;
    DWORD status_sz = sizeof(status_code);
    WinHttpQueryHeaders(hRequest,
                        WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX,
                        &status_code,
                        &status_sz,
                        WINHTTP_NO_HEADER_INDEX);
    if (http_status_out) *http_status_out = status_code;

    std::string resp_body;
    DWORD avail = 0;
    while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
        std::string chunk(avail, '\0');
        DWORD read_bytes = 0;
        if (WinHttpReadData(hRequest, &chunk[0], avail, &read_bytes) && read_bytes > 0) {
            chunk.resize(read_bytes);
            resp_body += chunk;
        } else {
            break;
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    if (status_code == 401) {
        error_out = "Autenticazione RPC fallita (controlla rpcuser/rpcpassword in VRSC.conf).";
        return false;
    }

    if (resp_body.empty()) {
        error_out = "Risposta vuota dal nodo (HTTP " + std::to_string(status_code) + ").";
        return false;
    }

    JsonValue root;
    std::string jerr;
    if (!parse_json(resp_body, root, jerr)) {
        if (status_code == 500 && resp_body.find("Work queue depth exceeded") != std::string::npos) {
            error_out = "Nodo occupato: coda RPC piena (HTTP 500). Attendi il completamento del rescan/sincronizzazione.";
        } else {
            error_out = "Risposta non JSON (HTTP " + std::to_string(status_code) + "): " + resp_body.substr(0, 180);
        }
        return false;
    }

    const JsonValue* err_obj = root.find("error");
    if (err_obj && !err_obj->is_null()) {
        std::string msg = err_obj->get_string("message");
        int64_t code = err_obj->get_int64("code", 0);
        if (rpc_code_out) *rpc_code_out = static_cast<int>(code);
        if (msg.empty()) msg = json_dump(*err_obj);
        if (code == -28) {
            error_out = "Avvio nodo / caricamento blocchi in corso (" + msg + ")";
        } else {
            error_out = "RPC (" + std::to_string(code) + "): " + msg;
        }
        return false;
    }

    const JsonValue* res_val = root.find("result");
    result_out = res_val ? *res_val : JsonValue::make_null();
    return true;
}

std::wstring format_timestamp_w(int64_t ts) {
    if (ts <= 0) return L"-";
    std::time_t t = static_cast<std::time_t>(ts);
    std::tm tm_local{};
    {
        static std::mutex tm_mutex;
        std::lock_guard<std::mutex> lk(tm_mutex);
        std::tm* p = std::localtime(&t);
        if (!p) return L"-";
        tm_local = *p;
    }
    wchar_t buf[32] = {0};
    wcsftime(buf, 32, L"%d/%m/%Y %H:%M", &tm_local);
    return std::wstring(buf);
}

std::wstring translate_category_w(const std::string& cat) {
    if (cat == "receive") return L"Ricevuta";
    if (cat == "send") return L"Inviata";
    if (cat == "generate") return L"Minata / Stake";
    if (cat == "immature") return L"Immatura";
    if (cat == "orphan") return L"Orfana";
    if (cat == "move") return L"Spostamento";
    return utf8_to_wide(cat);
}

void populate_tx_listview() {
    if (!g_list_tx) return;
    std::wstring filter_w = get_window_text_w(g_edit_filter);
    std::string filter = wide_to_utf8(filter_w);
    std::transform(filter.begin(), filter.end(), filter.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    std::vector<TxEntry> copy;
    {
        std::lock_guard<std::mutex> lk(g_state_mutex);
        copy = g_all_transactions;
    }

    SendMessageW(g_list_tx, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(g_list_tx);

    int row = 0;
    for (const auto& tx : copy) {
        if (!filter.empty()) {
            std::string addr_l = tx.address;
            std::string txid_l = tx.txid;
            std::transform(addr_l.begin(), addr_l.end(), addr_l.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            std::transform(txid_l.begin(), txid_l.end(), txid_l.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (addr_l.find(filter) == std::string::npos && txid_l.find(filter) == std::string::npos) {
                continue;
            }
        }

        std::wstring col0 = format_timestamp_w(tx.time);
        std::wstring col1 = translate_category_w(tx.category);
        std::wstring col2 = utf8_to_wide((tx.amount > 0 ? "+" : "") + format_vrsc(tx.amount));
        std::wstring col3 = std::to_wstring(tx.confirmations);
        std::wstring col4 = utf8_to_wide(tx.address);
        std::wstring col5 = utf8_to_wide(tx.txid);

        LVITEMW lvi{};
        lvi.mask = LVIF_TEXT;
        lvi.iItem = row;
        lvi.iSubItem = 0;
        lvi.pszText = const_cast<wchar_t*>(col0.c_str());
        int idx = ListView_InsertItem(g_list_tx, &lvi);
        ListView_SetItemText(g_list_tx, idx, 1, const_cast<wchar_t*>(col1.c_str()));
        ListView_SetItemText(g_list_tx, idx, 2, const_cast<wchar_t*>(col2.c_str()));
        ListView_SetItemText(g_list_tx, idx, 3, const_cast<wchar_t*>(col3.c_str()));
        ListView_SetItemText(g_list_tx, idx, 4, const_cast<wchar_t*>(col4.c_str()));
        ListView_SetItemText(g_list_tx, idx, 5, const_cast<wchar_t*>(col5.c_str()));
        ++row;
    }

    SendMessageW(g_list_tx, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_list_tx, nullptr, TRUE);
}

void populate_addr_listview() {
    if (!g_list_addr) return;
    std::vector<AddrEntry> copy;
    {
        std::lock_guard<std::mutex> lk(g_state_mutex);
        copy = g_all_addresses;
    }

    SendMessageW(g_list_addr, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(g_list_addr);

    int row = 0;
    for (const auto& a : copy) {
        std::wstring col0 = utf8_to_wide(a.address);
        std::wstring col1 = utf8_to_wide(a.label.empty() ? "(predefinito)" : a.label);
        std::wstring col2 = utf8_to_wide(format_vrsc(a.amount));

        LVITEMW lvi{};
        lvi.mask = LVIF_TEXT;
        lvi.iItem = row;
        lvi.iSubItem = 0;
        lvi.pszText = const_cast<wchar_t*>(col0.c_str());
        int idx = ListView_InsertItem(g_list_addr, &lvi);
        ListView_SetItemText(g_list_addr, idx, 1, const_cast<wchar_t*>(col1.c_str()));
        ListView_SetItemText(g_list_addr, idx, 2, const_cast<wchar_t*>(col2.c_str()));
        ++row;
    }

    SendMessageW(g_list_addr, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_list_addr, nullptr, TRUE);
}

void trigger_poll(bool force_full = false) {
    if (force_full) {
        g_force_full_poll = true;
        g_poll_backoff_ticks = 0;
    }
    if (g_poll_in_flight.exchange(true)) return;
    RpcConfig cfg = load_active_rpc_config();
    bool daemon_running = is_managed_daemon_running();

    std::thread([cfg, daemon_running]() {
        auto* pr = new PollResult();
        pr->daemon_running = daemon_running;
        bool do_full = g_force_full_poll.exchange(false);

        JsonValue info_res;
        std::string err;
        int rpc_code = 0;
        DWORD http_status = 0;
        bool timed_out = false;

        if (!call_verus_rpc(cfg, "getblockchaininfo", {}, info_res, err, 20000, &rpc_code, &http_status, &timed_out)) {
            pr->connected = false;
            pr->busy_warming = (http_status == 500 || rpc_code == -28 || timed_out);
            pr->error_msg = err;
            if (g_hwnd && !g_closing.load()) PostMessageW(g_hwnd, WM_APP_POLL_DONE, 0, reinterpret_cast<LPARAM>(pr));
            else delete pr;
            return;
        }

        pr->connected = true;
        pr->chain = info_res.get_string("chain", "VRSC");
        pr->blocks = info_res.get_int64("blocks", 0);
        pr->headers = info_res.get_int64("headers", 0);
        pr->verification_progress = info_res.get_double("verificationprogress", 0.0);

        JsonValue net_res;
        if (call_verus_rpc(cfg, "getnetworkinfo", {}, net_res, err, 10000, &rpc_code, &http_status, &timed_out)) {
            pr->connections = net_res.get_int64("connections", 0);
        } else if (http_status == 500 || rpc_code == -28 || timed_out) {
            pr->busy_warming = true;
        }

        JsonValue wal_res;
        bool got_wallet = call_verus_rpc(cfg, "getwalletinfo", {}, wal_res, err, 20000, &rpc_code, &http_status, &timed_out);
        if (got_wallet) {
            pr->balance = wal_res.get_double("balance", 0.0);
            pr->unconfirmed_balance = wal_res.get_double("unconfirmed_balance", 0.0);
            pr->immature_balance = wal_res.get_double("immature_balance", 0.0);
            pr->txcount = wal_res.get_int64("txcount", 0);
        } else if (http_status == 500 || rpc_code == -28 || timed_out) {
            pr->busy_warming = true;
        }

        bool need_lists = false;
        if (got_wallet && !pr->busy_warming) {
            std::lock_guard<std::mutex> lk(g_state_mutex);
            need_lists = do_full ||
                         g_last_tx_count < 0 ||
                         pr->txcount != g_last_tx_count ||
                         pr->blocks != g_last_tx_blocks ||
                         pr->unconfirmed_balance != 0.0;
        }

        if (need_lists) {
            JsonValue tx_res;
            if (call_verus_rpc(cfg, "listtransactions", {
                    JsonValue::make_string("*"),
                    JsonValue::make_number(150),
                    JsonValue::make_number(0),
                    JsonValue::make_bool(true)
                }, tx_res, err, 30000, &rpc_code, &http_status, &timed_out) && tx_res.is_array()) {
                for (const auto& item : tx_res.arr_val) {
                    TxEntry t;
                    t.time = item.get_int64("time", 0);
                    t.category = item.get_string("category", "");
                    t.amount = item.get_double("amount", 0.0);
                    t.confirmations = item.get_int64("confirmations", 0);
                    t.address = item.get_string("address", "");
                    t.txid = item.get_string("txid", "");
                    pr->transactions.push_back(std::move(t));
                }
                std::reverse(pr->transactions.begin(), pr->transactions.end());
                pr->lists_fetched = true;
            } else if (http_status == 500 || rpc_code == -28 || timed_out) {
                pr->busy_warming = true;
            }

            if (!pr->busy_warming) {
                JsonValue recv_res;
                if (call_verus_rpc(cfg, "listreceivedbyaddress", {
                        JsonValue::make_number(0),
                        JsonValue::make_bool(true),
                        JsonValue::make_bool(true)
                    }, recv_res, err, 25000, &rpc_code, &http_status, &timed_out) && recv_res.is_array()) {
                    for (const auto& item : recv_res.arr_val) {
                        AddrEntry a;
                        a.address = item.get_string("address", "");
                        a.label = item.get_string("account", "");
                        a.amount = item.get_double("amount", 0.0);
                        a.confirmations = item.get_int64("confirmations", 0);
                        if (!a.address.empty()) pr->addresses.push_back(std::move(a));
                    }
                } else if (http_status == 500 || rpc_code == -28 || timed_out) {
                    pr->busy_warming = true;
                }
            }
        }

        if (g_hwnd && !g_closing.load()) {
            PostMessageW(g_hwnd, WM_APP_POLL_DONE, 0, reinterpret_cast<LPARAM>(pr));
        } else {
            delete pr;
        }
    }).detach();
}

void update_tab_visibility() {
    int sel = TabCtrl_GetCurSel(g_tab);
    auto show = [sel](int tab_idx, HWND h) {
        if (h) ShowWindow(h, sel == tab_idx ? SW_SHOW : SW_HIDE);
    };

    show(0, g_lbl_filter);
    show(0, g_edit_filter);
    show(0, g_btn_filter);
    show(0, g_btn_rescan_full);
    show(0, g_list_tx);
    show(0, g_lbl_tx_hint);

    show(1, g_lbl_import_info);
    show(1, g_lbl_wif);
    show(1, g_edit_wif);
    show(1, g_chk_show_wif);
    show(1, g_lbl_label);
    show(1, g_edit_label);
    show(1, g_chk_import_rescan);
    show(1, g_btn_import_key);
    show(1, g_lbl_import_status);
    show(1, g_lbl_addr_list);
    show(1, g_list_addr);
    show(1, g_btn_copy_addr);
    show(1, g_btn_new_addr);

    show(2, g_lbl_send_to);
    show(2, g_edit_send_to);
    show(2, g_lbl_send_amount);
    show(2, g_edit_send_amount);
    show(2, g_lbl_send_comment);
    show(2, g_edit_send_comment);
    show(2, g_chk_subtract_fee);
    show(2, g_btn_send_tx);
    show(2, g_lbl_send_status);

    show(3, g_edit_console_out);
    show(3, g_edit_console_in);
    show(3, g_btn_console_run);
    show(3, g_lbl_console_hint);
}

void layout_controls(int w, int h) {
    const int margin = 16;
    const int header_h = 84;
    const int bar_y = header_h + 12;
    const int bar_h = 30;

    MoveWindow(g_btn_start, margin, bar_y, 110, bar_h, TRUE);
    MoveWindow(g_btn_stop, margin + 118, bar_y, 110, bar_h, TRUE);
    MoveWindow(g_btn_refresh, margin + 236, bar_y, 92, bar_h, TRUE);
    MoveWindow(g_chk_portable, margin + 340, bar_y + 4, 175, 22, TRUE);
    MoveWindow(g_btn_open_datadir, margin + 522, bar_y, 110, bar_h, TRUE);
    MoveWindow(g_btn_fetch_params, std::max(margin + 640, w - margin - 180), bar_y, 180, bar_h, TRUE);

    MoveWindow(g_lbl_datadir, margin, bar_y + 36, std::max(200, w - 2 * margin), 18, TRUE);

    const int prog_bar_w = std::min(300, std::max(160, w / 3));
    MoveWindow(g_lbl_progress, margin, bar_y + 58, std::max(160, w - 2 * margin - prog_bar_w - 12), 18, TRUE);
    MoveWindow(g_progress_bar, w - margin - prog_bar_w, bar_y + 57, prog_bar_w, 18, TRUE);

    const int tab_y = bar_y + 84;
    const int tab_h = std::max(200, h - tab_y - margin);
    const int tab_w = std::max(300, w - 2 * margin);
    MoveWindow(g_tab, margin, tab_y, tab_w, tab_h, TRUE);

    RECT rc_inner{margin, tab_y, margin + tab_w, tab_y + tab_h};
    TabCtrl_AdjustRect(g_tab, FALSE, &rc_inner);
    const int px = rc_inner.left + 12;
    const int py = rc_inner.top + 10;
    const int pw = std::max(200, static_cast<int>(rc_inner.right - rc_inner.left) - 24);
    const int ph = std::max(140, static_cast<int>(rc_inner.bottom - rc_inner.top) - 20);

    // Tab 0
    MoveWindow(g_lbl_filter, px, py + 4, 185, 20, TRUE);
    int filter_edit_w = std::max(140, pw - 190 - 90 - 165 - 16);
    MoveWindow(g_edit_filter, px + 190, py, filter_edit_w, 26, TRUE);
    MoveWindow(g_btn_filter, px + 190 + filter_edit_w + 8, py, 86, 26, TRUE);
    MoveWindow(g_btn_rescan_full, px + pw - 162, py, 162, 26, TRUE);
    MoveWindow(g_list_tx, px, py + 36, pw, std::max(80, ph - 62), TRUE);
    MoveWindow(g_lbl_tx_hint, px, py + ph - 20, pw, 18, TRUE);

    // Tab 1
    MoveWindow(g_lbl_import_info, px, py, pw, 36, TRUE);
    MoveWindow(g_lbl_wif, px, py + 46, 150, 20, TRUE);
    MoveWindow(g_edit_wif, px + 155, py + 42, std::max(160, pw - 290), 26, TRUE);
    MoveWindow(g_chk_show_wif, px + pw - 125, py + 45, 125, 20, TRUE);

    MoveWindow(g_lbl_label, px, py + 82, 150, 20, TRUE);
    MoveWindow(g_edit_label, px + 155, py + 78, std::max(160, pw - 155), 26, TRUE);

    MoveWindow(g_chk_import_rescan, px + 155, py + 114, 290, 22, TRUE);
    MoveWindow(g_btn_import_key, px + 155, py + 144, 250, 32, TRUE);
    MoveWindow(g_lbl_import_status, px + 420, py + 148, std::max(120, pw - 420), 28, TRUE);

    MoveWindow(g_lbl_addr_list, px, py + 190, 250, 20, TRUE);
    MoveWindow(g_btn_copy_addr, px + pw - 335, py + 186, 165, 26, TRUE);
    MoveWindow(g_btn_new_addr, px + pw - 162, py + 186, 162, 26, TRUE);
    MoveWindow(g_list_addr, px, py + 218, pw, std::max(70, ph - 220), TRUE);

    // Tab 2
    MoveWindow(g_lbl_send_to, px, py + 14, 175, 20, TRUE);
    MoveWindow(g_edit_send_to, px + 180, py + 10, std::max(180, pw - 180), 26, TRUE);

    MoveWindow(g_lbl_send_amount, px, py + 52, 175, 20, TRUE);
    MoveWindow(g_edit_send_amount, px + 180, py + 48, 220, 26, TRUE);

    MoveWindow(g_lbl_send_comment, px, py + 90, 175, 20, TRUE);
    MoveWindow(g_edit_send_comment, px + 180, py + 86, std::max(180, pw - 180), 26, TRUE);

    MoveWindow(g_chk_subtract_fee, px + 180, py + 124, 280, 22, TRUE);
    MoveWindow(g_btn_send_tx, px + 180, py + 158, 190, 34, TRUE);
    MoveWindow(g_lbl_send_status, px + 180, py + 204, std::max(200, pw - 180), 48, TRUE);

    // Tab 3
    MoveWindow(g_edit_console_out, px, py, pw, std::max(80, ph - 66), TRUE);
    MoveWindow(g_edit_console_in, px, py + ph - 58, std::max(160, pw - 110), 28, TRUE);
    MoveWindow(g_btn_console_run, px + pw - 102, py + ph - 58, 102, 28, TRUE);
    MoveWindow(g_lbl_console_hint, px, py + ph - 22, pw, 18, TRUE);
}

void append_console_log(const std::wstring& text) {
    if (!g_edit_console_out) return;
    int len = GetWindowTextLengthW(g_edit_console_out);
    SendMessageW(g_edit_console_out, EM_SETSEL, static_cast<WPARAM>(len), static_cast<LPARAM>(len));
    SendMessageW(g_edit_console_out, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(text.c_str()));
}

void set_progress_bar(bool active, bool indeterminate, int percent, const std::wstring& status_text) {
    if (g_lbl_progress) {
        SetWindowTextW(g_lbl_progress, status_text.c_str());
    }
    if (!g_progress_bar) return;
    LONG_PTR style = GetWindowLongPtrW(g_progress_bar, GWL_STYLE);
    if (active && indeterminate) {
        if (!(style & PBS_MARQUEE)) {
            SetWindowLongPtrW(g_progress_bar, GWL_STYLE, style | PBS_MARQUEE);
        }
        SendMessageW(g_progress_bar, PBM_SETMARQUEE, TRUE, 30);
    } else {
        if (style & PBS_MARQUEE) {
            SendMessageW(g_progress_bar, PBM_SETMARQUEE, FALSE, 0);
            SetWindowLongPtrW(g_progress_bar, GWL_STYLE, style & ~PBS_MARQUEE);
        }
        SendMessageW(g_progress_bar, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
        int clamped = std::max(0, std::min(100, active ? percent : 0));
        SendMessageW(g_progress_bar, PBM_SETPOS, static_cast<WPARAM>(clamped), 0);
    }
}

void start_verusd_node(bool auto_mode = false) {
    if (is_managed_daemon_running()) {
        if (!auto_mode) {
            MessageBoxW(g_hwnd, L"Il nodo verusd.exe è già in esecuzione.", L"VerusCoin Wallet", MB_ICONINFORMATION);
        }
        return;
    }

    if (!are_zcash_params_present()) {
        if (auto_mode) {
            set_progress_bar(false, false, 0, L"Parametri Zcash mancanti: clicca 'Scarica Parametri Zcash' per avviare la sincronizzazione.");
            return;
        }
        int ans = MessageBoxW(
            g_hwnd,
            L"I parametri crittografici Zcash (~1.7 GB) non sono ancora presenti in %APPDATA%\\ZcashParams.\n"
            L"Senza questi file verusd.exe non può avviarsi.\n\nVuoi scaricarli adesso?",
            L"Parametri Zcash mancanti",
            MB_ICONWARNING | MB_YESNO);
        if (ans == IDYES) {
            SendMessageW(g_hwnd, WM_COMMAND, MAKEWPARAM(IDC_BTN_FETCH_PARAMS, BN_CLICKED), 0);
        }
        return;
    }

    std::wstring verusd_path = get_exe_dir() + L"\\verusd.exe";
    if (!file_exists_w(verusd_path)) {
        if (!auto_mode) {
            MessageBoxW(
                g_hwnd,
                (L"File non trovato:\n" + verusd_path + L"\n\nMetti verus-wallet-gui.exe nella stessa cartella di verusd.exe.").c_str(),
                L"verusd.exe non trovato",
                MB_ICONERROR);
        }
        return;
    }

    std::wstring datadir = get_active_datadir_w();
    std::wstring conf_path = get_active_conf_path_w();
    std::string conf_err;
    if (!ensure_vrsc_conf_exists(datadir, conf_path, conf_err)) {
        if (!auto_mode) {
            MessageBoxW(g_hwnd, utf8_to_wide(conf_err).c_str(), L"Errore configurazione", MB_ICONERROR);
        }
        return;
    }

    std::wstring cmdline = L"\"" + verusd_path + L"\" -chain=VRSC -datadir=\"" + datadir +
                           L"\" -server=1 -rpcworkqueue=256 -rpcthreads=16";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};

    std::vector<wchar_t> cmd_buf(cmdline.begin(), cmdline.end());
    cmd_buf.push_back(L'\0');

    if (!CreateProcessW(verusd_path.c_str(),
                        cmd_buf.data(),
                        nullptr,
                        nullptr,
                        FALSE,
                        CREATE_NO_WINDOW,
                        nullptr,
                        get_exe_dir().c_str(),
                        &si,
                        &pi)) {
        DWORD e = GetLastError();
        MessageBoxW(g_hwnd,
                    (L"Impossibile avviare verusd.exe (errore Windows " + std::to_wstring(e) + L").").c_str(),
                    L"Errore avvio nodo",
                    MB_ICONERROR);
        return;
    }

    CloseHandle(pi.hThread);
    g_daemon_process = pi.hProcess;
    g_daemon_pid = pi.dwProcessId;
    set_progress_bar(true, true, 0, L"Avvio di verusd.exe e caricamento blocchi in corso...");
    append_console_log(L"[Sistema] Avviato verusd.exe (-datadir=\"" + datadir + L"\" -rpcworkqueue=256 -rpcthreads=16)\r\n");
    trigger_poll(true);
}

void stop_verusd_node() {
    RpcConfig cfg = load_active_rpc_config();
    g_stopping_node = true;
    EnableWindow(g_btn_stop, FALSE);
    set_progress_bar(true, true, 0, L"Arresto sicuro di verusd.exe in corso...");
    std::thread([cfg]() {
        JsonValue res;
        std::string err;
        call_verus_rpc(cfg, "stop", {}, res, err, 5000);
        if (g_daemon_process) {
            WaitForSingleObject(g_daemon_process, 8000);
        }
        if (g_hwnd && !g_closing.load()) {
            PostMessageW(g_hwnd, WM_APP_STOP_DONE, 0, 0);
        }
    }).detach();
}

bool download_https_file(const std::wstring& host,
                         const std::wstring& url_path,
                         const std::wstring& dest_path,
                         const std::wstring& label,
                         std::string& err_out) {
    std::wstring tmp_path = dest_path + L".dl";
    HINTERNET hSession = WinHttpOpen(L"VerusWalletGUI/1.3.0",
                                     WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        err_out = "WinHttpOpen fallito.";
        return false;
    }
    WinHttpSetTimeouts(hSession, 10000, 15000, 15000, 60000);

    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        err_out = "Connessione HTTPS a verus.io fallita.";
        return false;
    }

    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", url_path.c_str(), nullptr,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        err_out = "Richiesta HTTPS fallita.";
        return false;
    }

    if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(hRequest, nullptr)) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        err_out = "Download fallito durante la ricezione.";
        return false;
    }

    DWORD status = 0;
    DWORD s_sz = sizeof(status);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &s_sz, WINHTTP_NO_HEADER_INDEX);
    if (status < 200 || status >= 300) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        err_out = "Server HTTP " + std::to_string(status);
        return false;
    }

    uint64_t total_len = 0;
    wchar_t len_buf[32] = {0};
    DWORD len_sz = sizeof(len_buf);
    if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                            len_buf, &len_sz, WINHTTP_NO_HEADER_INDEX)) {
        total_len = std::wcstoull(len_buf, nullptr, 10);
    }

    FILE* f = _wfopen(tmp_path.c_str(), L"wb");
    if (!f) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        err_out = "Impossibile creare il file temporaneo su disco.";
        return false;
    }

    uint64_t downloaded = 0;
    uint64_t last_report = 0;
    std::vector<char> buf(65536);
    DWORD avail = 0;
    bool ok = true;

    while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
        if (g_closing.load()) { ok = false; break; }
        DWORD to_read = std::min<DWORD>(avail, static_cast<DWORD>(buf.size()));
        DWORD read_bytes = 0;
        if (!WinHttpReadData(hRequest, buf.data(), to_read, &read_bytes)) {
            ok = false;
            err_out = "Errore lettura stream HTTPS.";
            break;
        }
        if (read_bytes == 0) break;
        if (fwrite(buf.data(), 1, read_bytes, f) != read_bytes) {
            ok = false;
            err_out = "Errore scrittura su disco.";
            break;
        }
        downloaded += read_bytes;
        if (downloaded - last_report >= 512 * 1024) {
            last_report = downloaded;
            auto* prog = new ParamsProgress();
            double mb = static_cast<double>(downloaded) / (1024.0 * 1024.0);
            if (total_len > 0) {
                double tot_mb = static_cast<double>(total_len) / (1024.0 * 1024.0);
                int pct = static_cast<int>(std::min<uint64_t>(100, (downloaded * 100ULL) / total_len));
                prog->percent = pct;
                wchar_t msg[160];
                swprintf(msg, 160, L"Download %s: %d%% (%.1f / %.1f MB)", label.c_str(), pct, mb, tot_mb);
                prog->text = msg;
            } else {
                prog->percent = -1;
                wchar_t msg[160];
                swprintf(msg, 160, L"Download %s: %.1f MB", label.c_str(), mb);
                prog->text = msg;
            }
            if (g_hwnd && !g_closing.load()) {
                PostMessageW(g_hwnd, WM_APP_PARAMS_PROGRESS, 0, reinterpret_cast<LPARAM>(prog));
            } else {
                delete prog;
            }
        }
    }

    fclose(f);
    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    if (!ok) {
        DeleteFileW(tmp_path.c_str());
        return false;
    }

    if (!MoveFileExW(tmp_path.c_str(), dest_path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp_path.c_str());
        err_out = "Impossibile spostare il file scaricato nella cartella ZcashParams.";
        return false;
    }
    return true;
}

void start_fetch_zcash_params() {
    if (g_params_downloading.exchange(true)) return;
    EnableWindow(g_btn_fetch_params, FALSE);
    SetWindowTextW(g_btn_fetch_params, L"Download in corso...");
    set_progress_bar(true, true, 0, L"Connessione a verus.io per parametri Zcash...");

    std::thread([]() {
        std::wstring dir = get_zcash_params_dir_w();
        auto* done = new ParamsDone();
        if (!ensure_directory_tree_w(dir)) {
            done->ok = false;
            done->message = L"Impossibile creare la cartella ZcashParams.";
            if (g_hwnd && !g_closing.load()) PostMessageW(g_hwnd, WM_APP_PARAMS_DONE, 0, reinterpret_cast<LPARAM>(done));
            else delete done;
            return;
        }

        struct ParamFile {
            const wchar_t* name;
        };
        const ParamFile files[] = {
            {L"sapling-output.params"},
            {L"sprout-groth16.params"},
            {L"sapling-spend.params"}
        };

        for (const auto& pf : files) {
            std::wstring full = dir + L"\\" + pf.name;
            if (file_exists_w(full)) continue;
            std::string err;
            if (!download_https_file(L"verus.io", std::wstring(L"/zcparams/") + pf.name, full, pf.name, err)) {
                done->ok = false;
                done->message = L"Errore durante il download di " + std::wstring(pf.name) + L": " + utf8_to_wide(err);
                if (g_hwnd && !g_closing.load()) PostMessageW(g_hwnd, WM_APP_PARAMS_DONE, 0, reinterpret_cast<LPARAM>(done));
                else delete done;
                return;
            }
        }

        done->ok = true;
        done->message = L"Parametri Zcash scaricati correttamente in:\n" + dir;
        if (g_hwnd && !g_closing.load()) PostMessageW(g_hwnd, WM_APP_PARAMS_DONE, 0, reinterpret_cast<LPARAM>(done));
        else delete done;
    }).detach();
}

void run_import_privkey() {
    if (g_busy_operation.exchange(true)) {
        MessageBoxW(g_hwnd, L"Un'altra operazione sul wallet è già in corso. Attendi il completamento.", L"Attendere", MB_ICONINFORMATION);
        return;
    }
    std::string wif = trim_copy(wide_to_utf8(get_window_text_w(g_edit_wif)));
    std::string label = trim_copy(wide_to_utf8(get_window_text_w(g_edit_label)));
    bool rescan = (SendMessageW(g_chk_import_rescan, BM_GETCHECK, 0, 0) == BST_CHECKED);

    if (wif.empty()) {
        g_busy_operation = false;
        MessageBoxW(g_hwnd, L"Inserisci una chiave privata WIF valida.", L"Dato mancante", MB_ICONWARNING);
        return;
    }

    EnableWindow(g_btn_import_key, FALSE);
    std::wstring import_msg = rescan
        ? L"Importazione chiave e rescan dal blocco 0 in corso... (può richiedere alcuni minuti)"
        : L"Importazione chiave in corso...";
    SetWindowTextW(g_lbl_import_status, import_msg.c_str());
    set_progress_bar(true, true, 0, import_msg);

    RpcConfig cfg = load_active_rpc_config();
    std::thread([cfg, wif, label, rescan]() {
        auto* out = new RpcActionResult();
        JsonValue res;
        std::string err;
        bool ok = call_verus_rpc(cfg, "importprivkey", {
            JsonValue::make_string(wif),
            JsonValue::make_string(label),
            JsonValue::make_bool(rescan)
        }, res, err, 3600000);
        out->ok = ok;
        out->message = ok
            ? (rescan ? "Chiave importata e rescan completato!" : "Chiave importata!")
            : err;
        if (g_hwnd && !g_closing.load()) PostMessageW(g_hwnd, WM_APP_IMPORT_DONE, 0, reinterpret_cast<LPARAM>(out));
        else delete out;
    }).detach();
}

void run_full_rescan() {
    if (g_busy_operation.exchange(true)) {
        MessageBoxW(g_hwnd, L"Un'altra operazione sul wallet è già in corso.", L"Attendere", MB_ICONINFORMATION);
        return;
    }
    int ans = MessageBoxW(
        g_hwnd,
        L"Avviare un rescan completo dal blocco 0? L'operazione analizza tutta la blockchain locale per aggiornare storico e saldo.",
        L"Conferma Rescan Completo",
        MB_ICONQUESTION | MB_YESNO);
    if (ans != IDYES) {
        g_busy_operation = false;
        return;
    }

    EnableWindow(g_btn_rescan_full, FALSE);
    SetWindowTextW(g_lbl_tx_hint, L"Rescan dal blocco 0 in corso... attendi il completamento.");
    set_progress_bar(true, true, 0, L"Rescan completo dal blocco 0 in corso...");
    RpcConfig cfg = load_active_rpc_config();
    std::thread([cfg]() {
        auto* out = new RpcActionResult();
        JsonValue res;
        std::string err;
        bool ok = call_verus_rpc(cfg, "rescanfromheight", {JsonValue::make_number(0)}, res, err, 3600000);
        out->ok = ok;
        out->message = ok ? "Rescan completato." : err;
        if (g_hwnd && !g_closing.load()) PostMessageW(g_hwnd, WM_APP_RESCAN_DONE, 0, reinterpret_cast<LPARAM>(out));
        else delete out;
    }).detach();
}

void run_new_address() {
    if (g_busy_operation.exchange(true)) return;
    EnableWindow(g_btn_new_addr, FALSE);
    set_progress_bar(true, true, 0, L"Generazione nuovo indirizzo VRSC in corso...");
    RpcConfig cfg = load_active_rpc_config();
    std::thread([cfg]() {
        auto* out = new RpcActionResult();
        JsonValue res;
        std::string err;
        bool ok = call_verus_rpc(cfg, "getnewaddress", {}, res, err, 15000);
        out->ok = ok;
        out->message = ok ? (res.is_string() ? res.str_val : json_dump(res)) : err;
        if (g_hwnd && !g_closing.load()) PostMessageW(g_hwnd, WM_APP_NEWADDR_DONE, 0, reinterpret_cast<LPARAM>(out));
        else delete out;
    }).detach();
}

void run_send_transaction() {
    if (g_busy_operation.exchange(true)) {
        MessageBoxW(g_hwnd, L"Un'altra operazione è già in corso.", L"Attendere", MB_ICONINFORMATION);
        return;
    }
    std::string to = trim_copy(wide_to_utf8(get_window_text_w(g_edit_send_to)));
    std::string amt_str = trim_copy(wide_to_utf8(get_window_text_w(g_edit_send_amount)));
    std::string comment = trim_copy(wide_to_utf8(get_window_text_w(g_edit_send_comment)));
    bool sub_fee = (SendMessageW(g_chk_subtract_fee, BM_GETCHECK, 0, 0) == BST_CHECKED);

    std::replace(amt_str.begin(), amt_str.end(), ',', '.');
    char* endptr = nullptr;
    double amount = std::strtod(amt_str.c_str(), &endptr);

    if (to.empty() || amt_str.empty() || endptr == amt_str.c_str() || *endptr != '\0' || amount <= 0.0) {
        g_busy_operation = false;
        MessageBoxW(g_hwnd, L"Inserisci un indirizzo destinatario e un importo VRSC valido maggiore di 0.", L"Dati non validi", MB_ICONWARNING);
        return;
    }

    std::wstring confirm_msg = L"Confermi l'invio di " + utf8_to_wide(format_vrsc(amount)) +
                               L" VRSC all'indirizzo:\n\n" + utf8_to_wide(to) + L"?";
    if (MessageBoxW(g_hwnd, confirm_msg.c_str(), L"Conferma Invio VRSC", MB_ICONQUESTION | MB_YESNO) != IDYES) {
        g_busy_operation = false;
        return;
    }

    EnableWindow(g_btn_send_tx, FALSE);
    SetWindowTextW(g_lbl_send_status, L"Invio transazione in corso...");
    set_progress_bar(true, true, 0, L"Firma e trasmissione transazione VRSC in corso...");
    RpcConfig cfg = load_active_rpc_config();
    std::thread([cfg, to, amount, comment, sub_fee]() {
        auto* out = new RpcActionResult();
        JsonValue res;
        std::string err;
        bool ok = call_verus_rpc(cfg, "sendtoaddress", {
            JsonValue::make_string(to),
            JsonValue::make_number(amount),
            JsonValue::make_string(comment),
            JsonValue::make_string(""),
            JsonValue::make_bool(sub_fee)
        }, res, err, 30000);
        out->ok = ok;
        out->message = ok ? (res.is_string() ? res.str_val : json_dump(res)) : err;
        if (g_hwnd && !g_closing.load()) PostMessageW(g_hwnd, WM_APP_SEND_DONE, 0, reinterpret_cast<LPARAM>(out));
        else delete out;
    }).detach();
}

void run_console_command() {
    std::string raw = trim_copy(wide_to_utf8(get_window_text_w(g_edit_console_in)));
    if (raw.empty()) return;
    if (g_console_busy.exchange(true)) {
        append_console_log(L"[Sistema] Attendi il completamento del comando precedente...\r\n\r\n");
        return;
    }

    std::string method;
    std::vector<JsonValue> params;
    std::string perr;
    if (!parse_cli_command(raw, method, params, perr)) {
        g_console_busy = false;
        append_console_log(L"> " + utf8_to_wide(raw) + L"\r\n[Errore] " + utf8_to_wide(perr) + L"\r\n\r\n");
        return;
    }

    SetWindowTextW(g_edit_console_in, L"");
    EnableWindow(g_btn_console_run, FALSE);
    append_console_log(L"> " + utf8_to_wide(raw) + L"\r\n");
    set_progress_bar(true, true, 0, L"Esecuzione comando RPC (" + utf8_to_wide(method) + L")...");

    RpcConfig cfg = load_active_rpc_config();
    std::thread([cfg, method, params]() {
        auto* out = new RpcActionResult();
        out->command = method;
        JsonValue res;
        std::string err;
        bool ok = call_verus_rpc(cfg, method, params, res, err, 3600000);
        out->ok = ok;
        out->message = ok ? json_dump(res, 2) : err;
        if (g_hwnd && !g_closing.load()) PostMessageW(g_hwnd, WM_APP_CONSOLE_DONE, 0, reinterpret_cast<LPARAM>(out));
        else delete out;
    }).detach();
}

LRESULT CALLBACK ConsoleInputSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KEYDOWN && wParam == VK_RETURN) {
        run_console_command();
        return 0;
    }
    return CallWindowProcW(g_orig_console_in_proc, hwnd, msg, wParam, lParam);
}

void paint_header(HWND hwnd, HDC hdc) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    RECT header_rc{0, 0, rc.right, 84};
    FillRect(hdc, &header_rc, g_brush_header);

    SetBkMode(hdc, TRANSPARENT);

    PollResult snap;
    {
        std::lock_guard<std::mutex> lk(g_state_mutex);
        snap = g_latest_poll;
    }

    // Left: App Title + Sync status
    HGDIOBJ old_font = SelectObject(hdc, g_font_title);
    SetTextColor(hdc, RGB(248, 250, 252));
    RECT title_rc{18, 12, rc.right - 340, 40};
    DrawTextW(hdc, L"VerusCoin Wallet Portatile", -1, &title_rc, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);

    SelectObject(hdc, g_font_ui);
    std::wstring status_line;
    if (snap.connected) {
        double pct = snap.verification_progress * 100.0;
        if (pct > 99.95 && snap.blocks >= snap.headers && snap.headers > 0) {
            wchar_t buf[192];
            swprintf(buf, 192, L"Connesso (%s)  |  Sincronizzato al blocco %lld  |  Peer: %lld",
                     utf8_to_wide(snap.chain).c_str(),
                     static_cast<long long>(snap.blocks),
                     static_cast<long long>(snap.connections));
            status_line = buf;
            SetTextColor(hdc, RGB(134, 239, 172));
        } else {
            wchar_t buf[192];
            swprintf(buf, 192, L"Sincronizzazione %.2f%%  |  Blocco %lld / %lld  |  Peer: %lld",
                     pct,
                     static_cast<long long>(snap.blocks),
                     static_cast<long long>(snap.headers),
                     static_cast<long long>(snap.connections));
            status_line = buf;
            SetTextColor(hdc, RGB(253, 224, 71));
        }
    } else if (snap.busy_warming) {
        status_line = utf8_to_wide(snap.error_msg.empty()
            ? "Nodo occupato (caricamento blocchi o rescan in corso)..."
            : snap.error_msg);
        SetTextColor(hdc, RGB(253, 224, 71));
    } else if (snap.daemon_running) {
        status_line = L"Avvio di verusd.exe in corso... verifica blocchi e wallet.";
        SetTextColor(hdc, RGB(253, 224, 71));
    } else {
        status_line = utf8_to_wide(snap.error_msg.empty() ? "Nodo fermo. Premi 'Avvia Nodo' per iniziare." : snap.error_msg);
        SetTextColor(hdc, RGB(203, 213, 225));
    }

    RECT status_rc{18, 48, rc.right - 340, 72};
    DrawTextW(hdc, status_line.c_str(), -1, &status_rc, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Right: Balance summary
    SelectObject(hdc, g_font_bold);
    SetTextColor(hdc, RGB(255, 255, 255));
    std::wstring bal_main = L"Saldo: " + utf8_to_wide(format_vrsc(snap.balance)) + L" VRSC";
    RECT bal_rc{std::max<LONG>(340, rc.right - 340), 16, rc.right - 18, 42};
    DrawTextW(hdc, bal_main.c_str(), -1, &bal_rc, DT_RIGHT | DT_SINGLELINE);

    SelectObject(hdc, g_font_ui);
    SetTextColor(hdc, RGB(148, 163, 184));
    std::wstring bal_sub = L"In attesa: " + utf8_to_wide(format_vrsc(snap.unconfirmed_balance)) +
                           L"  |  Immaturo: " + utf8_to_wide(format_vrsc(snap.immature_balance));
    RECT sub_rc{std::max<LONG>(340, rc.right - 340), 48, rc.right - 18, 70};
    DrawTextW(hdc, bal_sub.c_str(), -1, &sub_rc, DT_RIGHT | DT_SINGLELINE);

    SelectObject(hdc, old_font);
}

void create_all_controls(HWND hwnd, HINSTANCE hInst) {
    auto mk = [hwnd, hInst](const wchar_t* cls, const wchar_t* txt, DWORD style, DWORD ex, int id) -> HWND {
        HWND h = CreateWindowExW(ex, cls, txt, WS_CHILD | WS_VISIBLE | style,
                                 0, 0, 100, 24, hwnd,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst, nullptr);
        if (h && g_font_ui) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(g_font_ui), TRUE);
        return h;
    };

    g_btn_start = mk(L"BUTTON", L"Avvia Nodo", BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_BTN_START_NODE);
    g_btn_stop = mk(L"BUTTON", L"Arresta Nodo", BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_BTN_STOP_NODE);
    g_btn_refresh = mk(L"BUTTON", L"Aggiorna", BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_BTN_REFRESH);
    g_chk_portable = mk(L"BUTTON", L"Dati Portatili (.\\data)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_CHK_PORTABLE);
    g_btn_open_datadir = mk(L"BUTTON", L"Apri Cartella", BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_BTN_OPEN_DATADIR);
    g_btn_fetch_params = mk(L"BUTTON", L"Scarica Parametri Zcash", BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_BTN_FETCH_PARAMS);
    g_lbl_datadir = mk(L"STATIC", L"", SS_LEFT | SS_PATHELLIPSIS, 0, IDC_LBL_DATADIR);
    g_lbl_progress = mk(L"STATIC", L"Stato: Pronto", SS_LEFT | SS_ENDELLIPSIS, 0, IDC_LBL_PROGRESS);
    g_progress_bar = mk(PROGRESS_CLASSW, L"", PBS_SMOOTH, 0, IDC_PROGRESS_BAR);
    SendMessageW(g_progress_bar, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
    SendMessageW(g_progress_bar, PBM_SETPOS, 0, 0);

    // Default to portable mode unless standard AppData VRSC.conf already exists and local .\data does not
    bool has_local_data = dir_exists_w(get_exe_dir() + L"\\data\\VRSC");
    bool has_appdata_conf = file_exists_w(get_appdata_dir() + L"\\Komodo\\VRSC\\VRSC.conf");
    SendMessageW(g_chk_portable, BM_SETCHECK, (!has_appdata_conf || has_local_data) ? BST_CHECKED : BST_UNCHECKED, 0);
    SetWindowTextW(g_lbl_datadir, (L"Cartella dati attiva: " + get_active_datadir_w()).c_str());

    if (are_zcash_params_present()) {
        SetWindowTextW(g_btn_fetch_params, L"Parametri Zcash OK");
        EnableWindow(g_btn_fetch_params, FALSE);
    }

    g_tab = mk(WC_TABCONTROLW, L"", WS_CLIPSIBLINGS | WS_TABSTOP, 0, IDC_TAB_MAIN);
    const wchar_t* tab_names[] = {
        L"Panoramica & Transazioni",
        L"Importa Chiave (importprivkey)",
        L"Invia VRSC",
        L"Console RPC"
    };
    for (int i = 0; i < 4; ++i) {
        TCITEMW tie{};
        tie.mask = TCIF_TEXT;
        tie.pszText = const_cast<wchar_t*>(tab_names[i]);
        TabCtrl_InsertItem(g_tab, i, &tie);
    }

    // Tab 0
    g_lbl_filter = mk(L"STATIC", L"Filtra (indirizzo R... o TXID):", SS_LEFT, 0, IDC_LBL_FILTER);
    g_edit_filter = mk(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, IDC_EDIT_FILTER);
    g_btn_filter = mk(L"BUTTON", L"Filtra", BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_BTN_FILTER_APPLY);
    g_btn_rescan_full = mk(L"BUTTON", L"Rescan dal Blocco 0", BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_BTN_RESCAN_FULL);
    g_list_tx = mk(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP,
                   WS_EX_CLIENTEDGE, IDC_LIST_TX);
    ListView_SetExtendedListViewStyle(g_list_tx, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    struct ColDef { const wchar_t* title; int width; int fmt; };
    ColDef tx_cols[] = {
        {L"Data / Ora", 135, LVCFMT_LEFT},
        {L"Tipo", 105, LVCFMT_LEFT},
        {L"Importo (VRSC)", 135, LVCFMT_RIGHT},
        {L"Conferme", 80, LVCFMT_RIGHT},
        {L"Indirizzo", 240, LVCFMT_LEFT},
        {L"TXID", 190, LVCFMT_LEFT}
    };
    for (int i = 0; i < 6; ++i) {
        LVCOLUMNW lvc{};
        lvc.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        lvc.fmt = tx_cols[i].fmt;
        lvc.cx = tx_cols[i].width;
        lvc.pszText = const_cast<wchar_t*>(tx_cols[i].title);
        ListView_InsertColumn(g_list_tx, i, &lvc);
    }
    g_lbl_tx_hint = mk(L"STATIC", L"Doppio click su una transazione per copiare il TXID negli appunti.", SS_LEFT, 0, IDC_LBL_TX_HINT);

    // Tab 1
    g_lbl_import_info = mk(
        L"STATIC",
        L"Importa una chiave privata WIF di un indirizzo pubblico trasparente (R...). "
        L"Con il rescan completo attivo, verusd analizza la blockchain dal blocco 0 e mostra tutto lo storico.",
        SS_LEFT, 0, IDC_LBL_IMPORT_INFO);
    g_lbl_wif = mk(L"STATIC", L"Chiave Privata (WIF):", SS_LEFT, 0, IDC_LBL_WIF);
    g_edit_wif = mk(L"EDIT", L"", ES_AUTOHSCROLL | ES_PASSWORD | WS_TABSTOP, WS_EX_CLIENTEDGE, IDC_EDIT_WIF);
    g_chk_show_wif = mk(L"BUTTON", L"Mostra chiave", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_CHK_SHOW_WIF);
    g_lbl_label = mk(L"STATIC", L"Etichetta (opzionale):", SS_LEFT, 0, IDC_LBL_LABEL);
    g_edit_label = mk(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, IDC_EDIT_LABEL);
    g_chk_import_rescan = mk(L"BUTTON", L"Esegui rescan completo dal blocco 0 (consigliato)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_CHK_IMPORT_RESCAN);
    SendMessageW(g_chk_import_rescan, BM_SETCHECK, BST_CHECKED, 0);
    g_btn_import_key = mk(L"BUTTON", L"Importa Chiave & Aggiorna Storico", BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_BTN_IMPORT_KEY);
    g_lbl_import_status = mk(L"STATIC", L"", SS_LEFT, 0, IDC_LBL_IMPORT_STATUS);
    g_lbl_addr_list = mk(L"STATIC", L"Indirizzi presenti nel Wallet:", SS_LEFT, 0, IDC_LBL_ADDR_LIST);
    g_btn_copy_addr = mk(L"BUTTON", L"Copia Indirizzo", BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_BTN_COPY_ADDR);
    g_btn_new_addr = mk(L"BUTTON", L"Nuovo Indirizzo", BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_BTN_NEW_ADDR);
    g_list_addr = mk(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP,
                     WS_EX_CLIENTEDGE, IDC_LIST_ADDR);
    ListView_SetExtendedListViewStyle(g_list_addr, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    ColDef addr_cols[] = {
        {L"Indirizzo VRSC", 380, LVCFMT_LEFT},
        {L"Etichetta", 190, LVCFMT_LEFT},
        {L"Totale Ricevuto (VRSC)", 180, LVCFMT_RIGHT}
    };
    for (int i = 0; i < 3; ++i) {
        LVCOLUMNW lvc{};
        lvc.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        lvc.fmt = addr_cols[i].fmt;
        lvc.cx = addr_cols[i].width;
        lvc.pszText = const_cast<wchar_t*>(addr_cols[i].title);
        ListView_InsertColumn(g_list_addr, i, &lvc);
    }

    // Tab 2
    g_lbl_send_to = mk(L"STATIC", L"Indirizzo Destinatario:", SS_LEFT, 0, IDC_LBL_SEND_TO);
    g_edit_send_to = mk(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, IDC_EDIT_SEND_TO);
    g_lbl_send_amount = mk(L"STATIC", L"Importo (VRSC):", SS_LEFT, 0, IDC_LBL_SEND_AMOUNT);
    g_edit_send_amount = mk(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, IDC_EDIT_SEND_AMOUNT);
    g_lbl_send_comment = mk(L"STATIC", L"Commento (opzionale):", SS_LEFT, 0, IDC_LBL_SEND_COMMENT);
    g_edit_send_comment = mk(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, IDC_EDIT_SEND_COMMENT);
    g_chk_subtract_fee = mk(L"BUTTON", L"Sottrai commissione dall'importo", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_CHK_SUBTRACT_FEE);
    g_btn_send_tx = mk(L"BUTTON", L"Invia Transazione", BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_BTN_SEND_TX);
    g_lbl_send_status = mk(L"STATIC", L"", SS_LEFT, 0, IDC_LBL_SEND_STATUS);

    // Tab 3
    g_edit_console_out = mk(L"EDIT", L"", ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL,
                            WS_EX_CLIENTEDGE, IDC_EDIT_CONSOLE_OUT);
    g_edit_console_in = mk(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE, IDC_EDIT_CONSOLE_IN);
    g_btn_console_run = mk(L"BUTTON", L"Esegui", BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_BTN_CONSOLE_RUN);
    g_lbl_console_hint = mk(
        L"STATIC",
        L"Esempi: getblockchaininfo  |  getwalletinfo  |  listtransactions \"*\" 20 0 true  |  importprivkey \"WIF\" \"\" true",
        SS_LEFT, 0, IDC_LBL_CONSOLE_HINT);

    if (g_font_mono) {
        SendMessageW(g_edit_console_out, WM_SETFONT, reinterpret_cast<WPARAM>(g_font_mono), TRUE);
        SendMessageW(g_edit_console_in, WM_SETFONT, reinterpret_cast<WPARAM>(g_font_mono), TRUE);
    }

    g_orig_console_in_proc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(g_edit_console_in, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ConsoleInputSubclassProc)));

    append_console_log(L"Console RPC VerusCoin pronta. Avvia il nodo o esegui un comando RPC.\r\n\r\n");
    update_tab_visibility();
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            HINSTANCE hInst = reinterpret_cast<CREATESTRUCTW*>(lParam)->hInstance;
            g_hwnd = hwnd;

            g_brush_bg = CreateSolidBrush(RGB(248, 250, 252));
            g_brush_header = CreateSolidBrush(RGB(15, 23, 42));
            g_font_ui = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                    DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
            g_font_bold = CreateFontW(-15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                      DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
            g_font_title = CreateFontW(-20, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                       DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
            g_font_mono = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                      FIXED_PITCH | FF_MODERN, L"Consolas");

            create_all_controls(hwnd, hInst);
            SetTimer(hwnd, TIMER_POLL, 5000, nullptr);
            trigger_poll(true);
            return 0;
        }

        case WM_SIZE: {
            int w = LOWORD(lParam);
            int h = HIWORD(lParam);
            layout_controls(w, h);
            RECT header_rc{0, 0, w, 84};
            InvalidateRect(hwnd, &header_rc, FALSE);
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            RECT body_rc{0, 84, rc.right, rc.bottom};
            FillRect(hdc, &body_rc, g_brush_bg);
            paint_header(hwnd, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(30, 41, 59));
            return reinterpret_cast<LRESULT>(g_brush_bg);
        }

        case WM_CTLCOLORBTN: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetBkMode(hdc, TRANSPARENT);
            return reinterpret_cast<LRESULT>(g_brush_bg);
        }

        case WM_TIMER: {
            if (wParam == TIMER_POLL) {
                if (g_busy_operation.load() || g_console_busy.load() ||
                    g_stopping_node.load() || g_params_downloading.load()) {
                    return 0;
                }
                int backoff = g_poll_backoff_ticks.load();
                if (backoff > 0) {
                    g_poll_backoff_ticks.fetch_sub(1);
                    return 0;
                }
                trigger_poll(false);
            }
            return 0;
        }

        case WM_NOTIFY: {
            auto* nm = reinterpret_cast<NMHDR*>(lParam);
            if (nm->hwndFrom == g_tab && nm->code == TCN_SELCHANGE) {
                update_tab_visibility();
            } else if (nm->hwndFrom == g_list_tx && nm->code == NM_DBLCLK) {
                auto* item = reinterpret_cast<NMITEMACTIVATE*>(lParam);
                if (item->iItem >= 0) {
                    wchar_t txid_buf[128] = {0};
                    ListView_GetItemText(g_list_tx, item->iItem, 5, txid_buf, 128);
                    if (txid_buf[0]) {
                        copy_to_clipboard(hwnd, txid_buf);
                        SetWindowTextW(g_lbl_tx_hint, (std::wstring(L"TXID copiato negli appunti: ") + txid_buf).c_str());
                    }
                }
            } else if (nm->hwndFrom == g_list_addr && nm->code == NM_DBLCLK) {
                auto* item = reinterpret_cast<NMITEMACTIVATE*>(lParam);
                if (item->iItem >= 0) {
                    wchar_t addr_buf[128] = {0};
                    ListView_GetItemText(g_list_addr, item->iItem, 0, addr_buf, 128);
                    if (addr_buf[0]) {
                        copy_to_clipboard(hwnd, addr_buf);
                        SetWindowTextW(g_lbl_import_status, (std::wstring(L"Indirizzo copiato: ") + addr_buf).c_str());
                    }
                }
            }
            return 0;
        }

        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (code == BN_CLICKED) {
                switch (id) {
                    case IDC_BTN_START_NODE:
                        start_verusd_node();
                        break;
                    case IDC_BTN_STOP_NODE:
                        stop_verusd_node();
                        break;
                    case IDC_BTN_REFRESH:
                        g_manual_refresh = true;
                        set_progress_bar(true, true, 0, L"Aggiornamento stato nodo, saldi e transazioni...");
                        trigger_poll(true);
                        break;
                    case IDC_CHK_PORTABLE:
                        SetWindowTextW(g_lbl_datadir, (L"Cartella dati attiva: " + get_active_datadir_w()).c_str());
                        g_manual_refresh = true;
                        set_progress_bar(true, true, 0, L"Verifica stato nodo nella cartella selezionata...");
                        trigger_poll(true);
                        break;
                    case IDC_BTN_OPEN_DATADIR: {
                        std::wstring dir = get_active_datadir_w();
                        ensure_directory_tree_w(dir);
                        ShellExecuteW(hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                        break;
                    }
                    case IDC_BTN_FETCH_PARAMS:
                        start_fetch_zcash_params();
                        break;
                    case IDC_BTN_FILTER_APPLY:
                        populate_tx_listview();
                        break;
                    case IDC_BTN_RESCAN_FULL:
                        run_full_rescan();
                        break;
                    case IDC_CHK_SHOW_WIF: {
                        bool show = (SendMessageW(g_chk_show_wif, BM_GETCHECK, 0, 0) == BST_CHECKED);
                        SendMessageW(g_edit_wif, EM_SETPASSWORDCHAR, show ? 0 : L'*', 0);
                        InvalidateRect(g_edit_wif, nullptr, TRUE);
                        break;
                    }
                    case IDC_BTN_IMPORT_KEY:
                        run_import_privkey();
                        break;
                    case IDC_BTN_COPY_ADDR: {
                        int sel = ListView_GetNextItem(g_list_addr, -1, LVNI_SELECTED);
                        if (sel >= 0) {
                            wchar_t addr_buf[128] = {0};
                            ListView_GetItemText(g_list_addr, sel, 0, addr_buf, 128);
                            copy_to_clipboard(hwnd, addr_buf);
                            SetWindowTextW(g_lbl_import_status, (std::wstring(L"Indirizzo copiato: ") + addr_buf).c_str());
                        } else {
                            MessageBoxW(hwnd, L"Seleziona prima un indirizzo dalla lista.", L"Nessuna selezione", MB_ICONINFORMATION);
                        }
                        break;
                    }
                    case IDC_BTN_NEW_ADDR:
                        run_new_address();
                        break;
                    case IDC_BTN_SEND_TX:
                        run_send_transaction();
                        break;
                    case IDC_BTN_CONSOLE_RUN:
                        run_console_command();
                        break;
                    default:
                        break;
                }
            } else if (id == IDC_EDIT_FILTER && code == EN_CHANGE) {
                populate_tx_listview();
            }
            return 0;
        }

        case WM_APP_POLL_DONE: {
            auto* pr = reinterpret_cast<PollResult*>(lParam);
            g_poll_in_flight = false;
            if (pr) {
                bool tx_changed = false;
                bool addr_changed = false;
                {
                    std::lock_guard<std::mutex> lk(g_state_mutex);
                    if (pr->lists_fetched) {
                        g_last_tx_blocks = pr->blocks;
                        g_last_tx_count = pr->txcount;
                        if (pr->transactions.size() != g_all_transactions.size() ||
                            (!pr->transactions.empty() && !g_all_transactions.empty() &&
                             (pr->transactions.front().txid != g_all_transactions.front().txid ||
                              pr->transactions.front().confirmations != g_all_transactions.front().confirmations))) {
                            g_all_transactions = pr->transactions;
                            tx_changed = true;
                        }
                        if (pr->addresses.size() != g_all_addresses.size()) {
                            g_all_addresses = pr->addresses;
                            addr_changed = true;
                        } else {
                            for (size_t i = 0; i < pr->addresses.size(); ++i) {
                                if (pr->addresses[i].address != g_all_addresses[i].address ||
                                    pr->addresses[i].amount != g_all_addresses[i].amount) {
                                    g_all_addresses = pr->addresses;
                                    addr_changed = true;
                                    break;
                                }
                            }
                        }
                    }

                    if (pr->busy_warming && !pr->connected) {
                        // Preserve last known chain/balance numbers while node is busy/rescanning
                        g_latest_poll.connected = false;
                        g_latest_poll.busy_warming = true;
                        g_latest_poll.daemon_running = pr->daemon_running;
                        g_latest_poll.error_msg = pr->error_msg;
                    } else {
                        if (!pr->connected && !pr->daemon_running) {
                            g_last_tx_blocks = -1;
                            g_last_tx_count = -1;
                        }
                        g_latest_poll = *pr;
                    }
                }

                if (pr->busy_warming) {
                    g_poll_backoff_ticks = 2; // wait ~15s before next automatic poll
                } else {
                    g_poll_backoff_ticks = 0;
                }

                EnableWindow(g_btn_start, !pr->connected && !pr->daemon_running && !pr->busy_warming);
                EnableWindow(g_btn_stop, pr->connected || pr->daemon_running || pr->busy_warming);

                if (tx_changed) populate_tx_listview();
                if (addr_changed) populate_addr_listview();

                bool manual = g_manual_refresh.exchange(false);
                if (!g_busy_operation.load() && !g_console_busy.load() &&
                    !g_params_downloading.load() && !g_stopping_node.load()) {
                    if (pr->busy_warming) {
                        set_progress_bar(true, true, 0, L"Nodo occupato (caricamento blocchi / rescan in corso), attendo...");
                    } else if (pr->connected) {
                        double pct = pr->verification_progress * 100.0;
                        if (pct > 99.95 && pr->blocks >= pr->headers && pr->headers > 0) {
                            set_progress_bar(true, false, 100, manual ? L"Aggiornamento completato · Nodo sincronizzato" : L"Nodo sincronizzato · Pronto");
                        } else {
                            wchar_t pbuf[160];
                            swprintf(pbuf, 160, L"Sincronizzazione blockchain: %.2f%% (blocco %lld / %lld)",
                                     pct, static_cast<long long>(pr->blocks), static_cast<long long>(pr->headers));
                            set_progress_bar(true, false, static_cast<int>(pct), pbuf);
                        }
                    } else if (pr->daemon_running) {
                        set_progress_bar(true, true, 0, L"Avvio di verusd.exe e caricamento blocchi in corso...");
                    } else {
                        set_progress_bar(false, false, 0, L"Stato: Nodo fermo (Pronto)");
                    }
                }

                bool start_auto = false;
                if (g_auto_start_pending.exchange(false)) {
                    if (!pr->connected && !pr->daemon_running && !pr->busy_warming &&
                        !g_stopping_node.load() && !g_params_downloading.load() && !g_closing.load()) {
                        start_auto = true;
                    }
                }

                RECT header_rc{0, 0, 4096, 84};
                InvalidateRect(hwnd, &header_rc, FALSE);
                delete pr;

                if (start_auto) {
                    start_verusd_node(true);
                }
            }
            return 0;
        }

        case WM_APP_STOP_DONE: {
            g_stopping_node = false;
            {
                std::lock_guard<std::mutex> lk(g_state_mutex);
                g_last_tx_blocks = -1;
                g_last_tx_count = -1;
            }
            set_progress_bar(false, false, 0, L"Nodo arrestato.");
            trigger_poll(true);
            return 0;
        }

        case WM_APP_IMPORT_DONE: {
            auto* res = reinterpret_cast<RpcActionResult*>(lParam);
            g_busy_operation = false;
            EnableWindow(g_btn_import_key, TRUE);
            if (res) {
                SetWindowTextW(g_lbl_import_status, utf8_to_wide(res->message).c_str());
                set_progress_bar(res->ok, false, res->ok ? 100 : 0, utf8_to_wide(res->message));
                if (res->ok) {
                    SetWindowTextW(g_edit_wif, L"");
                    MessageBoxW(hwnd, utf8_to_wide(res->message).c_str(), L"Importazione completata", MB_ICONINFORMATION);
                    trigger_poll(true);
                } else {
                    MessageBoxW(hwnd, utf8_to_wide(res->message).c_str(), L"Errore importprivkey", MB_ICONERROR);
                }
                delete res;
            }
            return 0;
        }

        case WM_APP_RESCAN_DONE: {
            auto* res = reinterpret_cast<RpcActionResult*>(lParam);
            g_busy_operation = false;
            EnableWindow(g_btn_rescan_full, TRUE);
            SetWindowTextW(g_lbl_tx_hint, L"Doppio click su una transazione per copiare il TXID negli appunti.");
            if (res) {
                set_progress_bar(res->ok, false, res->ok ? 100 : 0, utf8_to_wide(res->message));
                if (res->ok) {
                    MessageBoxW(hwnd, L"Rescan dal blocco 0 completato. Lo storico è aggiornato.", L"Rescan completato", MB_ICONINFORMATION);
                    trigger_poll(true);
                } else {
                    MessageBoxW(hwnd, utf8_to_wide(res->message).c_str(), L"Errore Rescan", MB_ICONERROR);
                }
                delete res;
            }
            return 0;
        }

        case WM_APP_NEWADDR_DONE: {
            auto* res = reinterpret_cast<RpcActionResult*>(lParam);
            g_busy_operation = false;
            EnableWindow(g_btn_new_addr, TRUE);
            if (res) {
                if (res->ok) {
                    std::wstring addr_w = utf8_to_wide(res->message);
                    copy_to_clipboard(hwnd, addr_w);
                    SetWindowTextW(g_lbl_import_status, (L"Nuovo indirizzo creato e copiato: " + addr_w).c_str());
                    set_progress_bar(true, false, 100, L"Nuovo indirizzo generato e copiato.");
                    trigger_poll(true);
                } else {
                    set_progress_bar(false, false, 0, utf8_to_wide(res->message));
                    MessageBoxW(hwnd, utf8_to_wide(res->message).c_str(), L"Errore", MB_ICONERROR);
                }
                delete res;
            }
            return 0;
        }

        case WM_APP_SEND_DONE: {
            auto* res = reinterpret_cast<RpcActionResult*>(lParam);
            g_busy_operation = false;
            EnableWindow(g_btn_send_tx, TRUE);
            if (res) {
                if (res->ok) {
                    std::wstring msg = L"Transazione inviata! TXID: " + utf8_to_wide(res->message);
                    SetWindowTextW(g_lbl_send_status, msg.c_str());
                    SetWindowTextW(g_edit_send_amount, L"");
                    SetWindowTextW(g_edit_send_comment, L"");
                    set_progress_bar(true, false, 100, L"Transazione inviata con successo.");
                    MessageBoxW(hwnd, msg.c_str(), L"Invio completato", MB_ICONINFORMATION);
                    trigger_poll(true);
                } else {
                    SetWindowTextW(g_lbl_send_status, utf8_to_wide(res->message).c_str());
                    set_progress_bar(false, false, 0, utf8_to_wide(res->message));
                    MessageBoxW(hwnd, utf8_to_wide(res->message).c_str(), L"Errore invio", MB_ICONERROR);
                }
                delete res;
            }
            return 0;
        }

        case WM_APP_CONSOLE_DONE: {
            auto* res = reinterpret_cast<RpcActionResult*>(lParam);
            g_console_busy = false;
            EnableWindow(g_btn_console_run, TRUE);
            if (res) {
                if (res->ok) {
                    set_progress_bar(true, false, 100, L"Comando RPC (" + utf8_to_wide(res->command) + L") completato.");
                    append_console_log(utf8_to_wide(res->message) + L"\r\n\r\n");
                    if (res->command == "importprivkey" || res->command == "sendtoaddress" ||
                        res->command == "rescanfromheight" || res->command == "getnewaddress") {
                        trigger_poll(true);
                    }
                } else {
                    set_progress_bar(false, false, 0, L"Errore comando RPC (" + utf8_to_wide(res->command) + L").");
                    append_console_log(L"[Errore] " + utf8_to_wide(res->message) + L"\r\n\r\n");
                }
                delete res;
            }
            return 0;
        }

        case WM_APP_PARAMS_PROGRESS: {
            auto* p = reinterpret_cast<ParamsProgress*>(lParam);
            if (p) {
                SetWindowTextW(g_btn_fetch_params, p->text.c_str());
                set_progress_bar(true, p->percent < 0, p->percent >= 0 ? p->percent : 0, p->text);
                delete p;
            }
            return 0;
        }

        case WM_APP_PARAMS_DONE: {
            auto* d = reinterpret_cast<ParamsDone*>(lParam);
            g_params_downloading = false;
            if (d) {
                if (d->ok) {
                    SetWindowTextW(g_btn_fetch_params, L"Parametri Zcash OK");
                    EnableWindow(g_btn_fetch_params, FALSE);
                    set_progress_bar(true, false, 100, L"Parametri Zcash scaricati.");
                    MessageBoxW(hwnd, d->message.c_str(), L"Download completato", MB_ICONINFORMATION);
                    start_verusd_node(true);
                } else {
                    SetWindowTextW(g_btn_fetch_params, L"Scarica Parametri Zcash");
                    EnableWindow(g_btn_fetch_params, TRUE);
                    set_progress_bar(false, false, 0, L"Download parametri Zcash fallito.");
                    MessageBoxW(hwnd, d->message.c_str(), L"Errore Download", MB_ICONERROR);
                }
                delete d;
            }
            return 0;
        }

        case WM_CLOSE: {
            if (is_managed_daemon_running()) {
                int ans = MessageBoxW(
                    hwnd,
                    L"Il nodo verusd.exe avviato da questa finestra è ancora attivo.\n"
                    L"Vuoi arrestarlo in modo sicuro prima di chiudere?",
                    L"Chiusura VerusCoin Wallet",
                    MB_ICONQUESTION | MB_YESNOCANCEL);
                if (ans == IDCANCEL) return 0;
                if (ans == IDYES) {
                    RpcConfig cfg = load_active_rpc_config();
                    JsonValue res;
                    std::string err;
                    call_verus_rpc(cfg, "stop", {}, res, err, 4000);
                    if (g_daemon_process) {
                        WaitForSingleObject(g_daemon_process, 6000);
                    }
                }
            }
            g_closing = true;
            KillTimer(hwnd, TIMER_POLL);
            DestroyWindow(hwnd);
            return 0;
        }

        case WM_DESTROY: {
            if (g_daemon_process) {
                CloseHandle(g_daemon_process);
                g_daemon_process = nullptr;
            }
            if (g_font_ui) DeleteObject(g_font_ui);
            if (g_font_bold) DeleteObject(g_font_bold);
            if (g_font_title) DeleteObject(g_font_title);
            if (g_font_mono) DeleteObject(g_font_mono);
            if (g_brush_bg) DeleteObject(g_brush_bg);
            if (g_brush_header) DeleteObject(g_brush_header);
            PostQuitMessage(0);
            return 0;
        }

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    INITCOMMONCONTROLSEX icex{};
    icex.dwSize = sizeof(icex);
    icex.dwICC = ICC_LISTVIEW_CLASSES | ICC_TAB_CLASSES | ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS;
    InitCommonControlsEx(&icex);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"VerusPortableWalletClass";

    if (!RegisterClassExW(&wc)) return 1;

    HWND hwnd = CreateWindowExW(
        0,
        L"VerusPortableWalletClass",
        L"VerusCoin 1.3.0 - Wallet Portatile Windows",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 1000, 700,
        nullptr, nullptr, hInstance, nullptr);

    if (!hwnd) return 1;

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return static_cast<int>(msg.wParam);
}
