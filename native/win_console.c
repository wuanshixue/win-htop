#define WIN32_LEAN_AND_MEAN
#include <stddef.h>
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
#ifndef DISABLE_NEWLINE_AUTO_RETURN
#define DISABLE_NEWLINE_AUTO_RETURN 0x0008
#endif
#ifndef ENABLE_VIRTUAL_TERMINAL_INPUT
#define ENABLE_VIRTUAL_TERMINAL_INPUT 0x0200
#endif
#ifndef ENABLE_EXTENDED_FLAGS
#define ENABLE_EXTENDED_FLAGS 0x0080
#endif
#ifndef ENABLE_QUICK_EDIT_MODE
#define ENABLE_QUICK_EDIT_MODE 0x0040
#endif

#define RING_CAP 16384u
#define RING_MASK (RING_CAP - 1u)

static DWORD g_orig_in_mode = 0;
static DWORD g_orig_out_mode = 0;
static UINT g_orig_in_cp = 0;
static UINT g_orig_out_cp = 0;
static int g_saved_in = 0;
static int g_saved_out = 0;
static int g_saved_cp = 0;

static CRITICAL_SECTION g_ring_cs;
static int g_ring_init = 0;
static unsigned char g_ring[RING_CAP];
static unsigned int g_head = 0;
static unsigned int g_tail = 0;
static int g_eof = 0;
static volatile LONG g_stop = 0;
static HANDLE g_reader_thread = NULL;

static DWORD WINAPI win_console_reader_proc(LPVOID param) {
  (void)param;
  HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
  if (hin == NULL || hin == INVALID_HANDLE_VALUE) {
    EnterCriticalSection(&g_ring_cs);
    g_eof = 1;
    LeaveCriticalSection(&g_ring_cs);
    return 0;
  }

  unsigned char buf[1024];
  while (InterlockedCompareExchange(&g_stop, 0, 0) == 0) {
    DWORD got = 0;
    BOOL ok = ReadFile(hin, buf, sizeof(buf), &got, NULL);
    if (!ok || got == 0) {
      DWORD err = ok ? 0 : GetLastError();
      if (err == ERROR_OPERATION_ABORTED || InterlockedCompareExchange(&g_stop, 0, 0) != 0) {
        break;
      }
      EnterCriticalSection(&g_ring_cs);
      g_eof = 1;
      LeaveCriticalSection(&g_ring_cs);
      break;
    }
    EnterCriticalSection(&g_ring_cs);
    for (DWORD i = 0; i < got; i++) {
      unsigned int next = (g_head + 1u) & RING_MASK;
      if (next == g_tail) {
        g_tail = (g_tail + 1u) & RING_MASK;
      }
      g_ring[g_head] = buf[i];
      g_head = next;
    }
    LeaveCriticalSection(&g_ring_cs);
  }
  return 0;
}

int win_console_save(void) {
  HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
  HANDLE hout = GetStdHandle(STD_OUTPUT_HANDLE);
  DWORD mode = 0;
  int saved = 0;

  if (hin != NULL && hin != INVALID_HANDLE_VALUE && GetConsoleMode(hin, &mode)) {
    if (!g_saved_in) {
      g_orig_in_mode = mode;
      g_saved_in = 1;
    }
    saved |= 1;
  }
  if (hout != NULL && hout != INVALID_HANDLE_VALUE && GetConsoleMode(hout, &mode)) {
    if (!g_saved_out) {
      g_orig_out_mode = mode;
      g_saved_out = 1;
    }
    saved |= 2;
  }
  if ((g_saved_in || g_saved_out) && !g_saved_cp) {
    g_orig_in_cp = GetConsoleCP();
    g_orig_out_cp = GetConsoleOutputCP();
    g_saved_cp = 1;
  }
  return saved;
}

int win_console_is_tty(void) {
  if (g_saved_in) return 1;
  HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
  DWORD mode = 0;
  return (hin != NULL && hin != INVALID_HANDLE_VALUE && GetConsoleMode(hin, &mode)) ? 1 : 0;
}

int win_console_enable_vt(void) {
  HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
  HANDLE hout = GetStdHandle(STD_OUTPUT_HANDLE);
  DWORD mode = 0;
  int flags = 0;

  win_console_save();

  if (g_saved_in || g_saved_out) {
    SetConsoleOutputCP(65001);
    SetConsoleCP(65001);
  }

  if (g_saved_out && hout != NULL && hout != INVALID_HANDLE_VALUE && GetConsoleMode(hout, &mode)) {
    DWORD next_out = mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING | DISABLE_NEWLINE_AUTO_RETURN;
    if (SetConsoleMode(hout, next_out)) {
      flags |= 1;
    }
  }

  if (g_saved_in && hin != NULL && hin != INVALID_HANDLE_VALUE && GetConsoleMode(hin, &mode)) {
    DWORD next_in =
        (mode & ~(DWORD)(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT |
                         ENABLE_QUICK_EDIT_MODE | ENABLE_WINDOW_INPUT | ENABLE_MOUSE_INPUT)) |
        ENABLE_VIRTUAL_TERMINAL_INPUT | ENABLE_EXTENDED_FLAGS;
    if (SetConsoleMode(hin, next_in)) {
      flags |= 2;
    }
  }

  return flags;
}

int win_console_set_raw(int enable) {
  if (!g_saved_in) return 0;
  HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
  if (hin == NULL || hin == INVALID_HANDLE_VALUE) return 0;
  if (enable) {
    DWORD mode = 0;
    if (!GetConsoleMode(hin, &mode)) return 0;
    DWORD next_in =
        (mode & ~(DWORD)(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT |
                         ENABLE_QUICK_EDIT_MODE | ENABLE_WINDOW_INPUT | ENABLE_MOUSE_INPUT)) |
        ENABLE_VIRTUAL_TERMINAL_INPUT | ENABLE_EXTENDED_FLAGS;
    return SetConsoleMode(hin, next_in) ? 1 : 0;
  }
  return SetConsoleMode(hin, g_orig_in_mode) ? 1 : 0;
}

int win_console_start_input(void) {
  if (!g_ring_init) {
    InitializeCriticalSection(&g_ring_cs);
    g_ring_init = 1;
  }
  if (g_reader_thread != NULL) return 1;
  InterlockedExchange(&g_stop, 0);
  EnterCriticalSection(&g_ring_cs);
  g_head = 0;
  g_tail = 0;
  g_eof = 0;
  LeaveCriticalSection(&g_ring_cs);
  g_reader_thread = CreateThread(NULL, 0, win_console_reader_proc, NULL, 0, NULL);
  return g_reader_thread != NULL ? 1 : 0;
}

int win_console_poll_byte(void) {
  if (!g_ring_init) return -1;
  int out = -1;
  EnterCriticalSection(&g_ring_cs);
  if (g_tail != g_head) {
    out = (int)g_ring[g_tail];
    g_tail = (g_tail + 1u) & RING_MASK;
  } else if (g_eof) {
    out = -2;
  }
  LeaveCriticalSection(&g_ring_cs);
  return out;
}

void win_console_restore(void) {
  InterlockedExchange(&g_stop, 1);
  if (g_reader_thread != NULL) {
    HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
    if (hin != NULL && hin != INVALID_HANDLE_VALUE) {
      CancelIoEx(hin, NULL);
    }
    WaitForSingleObject(g_reader_thread, 50);
    CloseHandle(g_reader_thread);
    g_reader_thread = NULL;
  }
  if (g_saved_in) {
    HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
    if (hin != NULL && hin != INVALID_HANDLE_VALUE) {
      SetConsoleMode(hin, g_orig_in_mode);
    }
    g_saved_in = 0;
  }
  if (g_saved_out) {
    HANDLE hout = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hout != NULL && hout != INVALID_HANDLE_VALUE) {
      SetConsoleMode(hout, g_orig_out_mode);
    }
    g_saved_out = 0;
  }
  if (g_saved_cp) {
    if (g_orig_out_cp != 0) SetConsoleOutputCP(g_orig_out_cp);
    if (g_orig_in_cp != 0) SetConsoleCP(g_orig_in_cp);
    g_saved_cp = 0;
  }
}

/* =========================================================================
 * Standalone console detection & pwsh 7 / Windows Terminal auto-relaunch
 * ========================================================================= */

typedef BOOL (WINAPI *pfn_is_window_visible)(HWND);
typedef LPWSTR *(WINAPI *pfn_command_line_to_argv_w)(LPCWSTR, int *);
typedef BOOL (WINAPI *pfn_shell_execute_ex_w)(SHELLEXECUTEINFOW *);

typedef struct {
  WCHAR *data;
  size_t len;
  size_t cap;
  int overflow;
} WBuf;

static void wbuf_init(WBuf *b, WCHAR *storage, size_t cap) {
  b->data = storage;
  b->len = 0;
  b->cap = cap;
  b->overflow = 0;
  if (cap > 0) b->data[0] = L'\0';
}

static void wbuf_putc(WBuf *b, WCHAR ch) {
  if (b->overflow || b->len + 1 >= b->cap) {
    b->overflow = 1;
    return;
  }
  b->data[b->len++] = ch;
  b->data[b->len] = L'\0';
}

static void wbuf_puts(WBuf *b, const WCHAR *s) {
  if (s == NULL) return;
  while (*s != L'\0') {
    wbuf_putc(b, *s++);
  }
}

static void wbuf_append_ps_arg(WBuf *b, const WCHAR *s) {
  int has_dquote = 0;
  for (const WCHAR *p = s; *p != L'\0'; p++) {
    if (*p == L'"') {
      has_dquote = 1;
      break;
    }
  }
  if (has_dquote) wbuf_putc(b, L'(');
  wbuf_putc(b, L'\'');
  for (const WCHAR *p = s; *p != L'\0'; p++) {
    if (*p == L'\'') {
      wbuf_puts(b, L"''");
    } else if (*p == L'"') {
      wbuf_puts(b, L"' + [char]34 + '");
    } else {
      wbuf_putc(b, *p);
    }
  }
  wbuf_putc(b, L'\'');
  if (has_dquote) wbuf_putc(b, L')');
}

static void wbuf_append_win32_arg(WBuf *b, const WCHAR *arg, int escape_wt_semicolon) {
  if (b->len > 0) wbuf_putc(b, L' ');
  int need_quotes = (arg[0] == L'\0');
  for (const WCHAR *p = arg; *p != L'\0'; p++) {
    if (*p == L' ' || *p == L'\t' || *p == L'"' || (escape_wt_semicolon && *p == L';')) {
      need_quotes = 1;
      break;
    }
  }
  if (!need_quotes) {
    wbuf_puts(b, arg);
    return;
  }
  wbuf_putc(b, L'"');
  size_t bs = 0;
  for (const WCHAR *p = arg; *p != L'\0'; p++) {
    if (*p == L'\\') {
      bs++;
    } else if (*p == L'"') {
      for (size_t i = 0; i < bs * 2 + 1; i++) wbuf_putc(b, L'\\');
      wbuf_putc(b, L'"');
      bs = 0;
    } else if (escape_wt_semicolon && *p == L';') {
      for (size_t i = 0; i < bs; i++) wbuf_putc(b, L'\\');
      wbuf_putc(b, L'\\');
      wbuf_putc(b, L';');
      bs = 0;
    } else {
      for (size_t i = 0; i < bs; i++) wbuf_putc(b, L'\\');
      wbuf_putc(b, *p);
      bs = 0;
    }
  }
  for (size_t i = 0; i < bs * 2; i++) wbuf_putc(b, L'\\');
  wbuf_putc(b, L'"');
}

static int file_exists_w(const WCHAR *path) {
  if (path == NULL || path[0] == L'\0') return 0;
  DWORD attr = GetFileAttributesW(path);
  return (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0) ? 1 : 0;
}

static int join_env_path_w(const WCHAR *env_name, const WCHAR *suffix, WCHAR *out, DWORD out_cap) {
  DWORD n = GetEnvironmentVariableW(env_name, out, out_cap);
  if (n == 0 || n >= out_cap) return 0;
  while (n > 0 && out[n - 1] == L'\\') n--;
  size_t sfx_len = 0;
  while (suffix[sfx_len] != L'\0') sfx_len++;
  if ((size_t)n + sfx_len + 1 >= (size_t)out_cap) return 0;
  for (size_t i = 0; i <= sfx_len; i++) {
    out[n + i] = suffix[i];
  }
  return file_exists_w(out);
}

static int find_wt_exe(WCHAR *out, DWORD out_cap) {
  DWORD n = SearchPathW(NULL, L"wt.exe", NULL, out_cap, out, NULL);
  if (n > 0 && n < out_cap && file_exists_w(out)) return 1;
  if (join_env_path_w(L"LOCALAPPDATA", L"\\Microsoft\\WindowsApps\\wt.exe", out, out_cap)) return 1;
  return 0;
}

static int find_pwsh_exe(WCHAR *out, DWORD out_cap) {
  DWORD n = SearchPathW(NULL, L"pwsh.exe", NULL, out_cap, out, NULL);
  if (n > 0 && n < out_cap && file_exists_w(out)) return 1;
  if (join_env_path_w(L"ProgramFiles", L"\\PowerShell\\7\\pwsh.exe", out, out_cap)) return 1;
  if (join_env_path_w(L"ProgramFiles", L"\\PowerShell\\7-preview\\pwsh.exe", out, out_cap)) return 1;
  if (join_env_path_w(L"LOCALAPPDATA", L"\\Microsoft\\WindowsApps\\pwsh.exe", out, out_cap)) return 1;
  if (join_env_path_w(L"ProgramFiles(x86)", L"\\PowerShell\\7\\pwsh.exe", out, out_cap)) return 1;
  return 0;
}

static void build_ps_command(WBuf *ps, const WCHAR *exe_path, LPWSTR *argv, int argc) {
  wbuf_puts(ps, L"& ");
  wbuf_append_ps_arg(ps, exe_path);
  wbuf_puts(ps, L" --no-relaunch");
  for (int i = 1; i < argc; i++) {
    if (argv[i] == NULL || lstrcmpW(argv[i], L"--no-relaunch") == 0) continue;
    wbuf_putc(ps, L' ');
    wbuf_append_ps_arg(ps, argv[i]);
  }
}

static int build_wt_pwsh_cmdline(
    WBuf *cmd,
    const WCHAR *wt_path,
    const WCHAR *cwd_path,
    const WCHAR *pwsh_path,
    const WCHAR *ps_cmd) {
  if (wt_path != NULL) wbuf_append_win32_arg(cmd, wt_path, 0);
  wbuf_append_win32_arg(cmd, L"--title", 0);
  wbuf_append_win32_arg(cmd, L"win-htop", 0);
  if (cwd_path != NULL && cwd_path[0] != L'\0') {
    wbuf_append_win32_arg(cmd, L"-d", 0);
    wbuf_append_win32_arg(cmd, cwd_path, 1);
  }
  wbuf_append_win32_arg(cmd, pwsh_path, 1);
  wbuf_append_win32_arg(cmd, L"-NoLogo", 0);
  wbuf_append_win32_arg(cmd, L"-NoProfile", 0);
  wbuf_append_win32_arg(cmd, L"-Command", 0);
  wbuf_append_win32_arg(cmd, ps_cmd, 1);
  return !cmd->overflow;
}

static int build_pwsh_cmdline(WBuf *cmd, const WCHAR *pwsh_path, const WCHAR *ps_cmd) {
  wbuf_append_win32_arg(cmd, pwsh_path, 0);
  wbuf_append_win32_arg(cmd, L"-NoLogo", 0);
  wbuf_append_win32_arg(cmd, L"-NoProfile", 0);
  wbuf_append_win32_arg(cmd, L"-Command", 0);
  wbuf_append_win32_arg(cmd, ps_cmd, 0);
  return !cmd->overflow;
}

static int build_wt_only_cmdline(
    WBuf *cmd,
    const WCHAR *wt_path,
    const WCHAR *cwd_path,
    const WCHAR *exe_path,
    LPWSTR *argv,
    int argc) {
  if (wt_path != NULL) wbuf_append_win32_arg(cmd, wt_path, 0);
  wbuf_append_win32_arg(cmd, L"--title", 0);
  wbuf_append_win32_arg(cmd, L"win-htop", 0);
  if (cwd_path != NULL && cwd_path[0] != L'\0') {
    wbuf_append_win32_arg(cmd, L"-d", 0);
    wbuf_append_win32_arg(cmd, cwd_path, 1);
  }
  wbuf_append_win32_arg(cmd, exe_path, 1);
  wbuf_append_win32_arg(cmd, L"--no-relaunch", 0);
  for (int i = 1; i < argc; i++) {
    if (argv[i] == NULL || lstrcmpW(argv[i], L"--no-relaunch") == 0) continue;
    wbuf_append_win32_arg(cmd, argv[i], 1);
  }
  return !cmd->overflow;
}

static int spawn_relaunch_process(
    const WCHAR *app_path,
    WCHAR *cmdline,
    const WCHAR *cwd_path,
    DWORD creation_flags,
    const WCHAR *window_title) {
  STARTUPINFOW si;
  PROCESS_INFORMATION pi;
  ZeroMemory(&si, sizeof(si));
  ZeroMemory(&pi, sizeof(pi));
  si.cb = (DWORD)sizeof(si);
  if (window_title != NULL) {
    si.lpTitle = (LPWSTR)window_title;
  }
  BOOL ok = CreateProcessW(
      app_path,
      cmdline,
      NULL,
      NULL,
      FALSE,
      creation_flags,
      NULL,
      (cwd_path != NULL && cwd_path[0] != L'\0') ? cwd_path : NULL,
      &si,
      &pi);
  if (!ok) return 0;
  if (pi.hThread != NULL) CloseHandle(pi.hThread);
  if (pi.hProcess != NULL) CloseHandle(pi.hProcess);
  return 1;
}

/**
 * Launches wt.exe with `params` (arguments only, no program name).
 * Primary: ShellExecuteExW (verb "open"), which activates the MSIX
 * App Execution Alias through the shell exactly like Explorer/Run does.
 * SEE_MASK_NOASYNC makes the call finish before we exit the process.
 * Fallback: CreateProcessW with "<wt_path> <params>" built into `cmd_storage`.
 */
static int launch_wt(
    const WCHAR *wt_path,
    const WCHAR *params,
    const WCHAR *cwd_path,
    WCHAR *cmd_storage,
    size_t cmd_cap) {
  HMODULE hShell32 = GetModuleHandleA("shell32.dll");
  if (hShell32 == NULL) hShell32 = LoadLibraryA("shell32.dll");
  if (hShell32 != NULL) {
    pfn_shell_execute_ex_w fnExec =
        (pfn_shell_execute_ex_w)(void *)GetProcAddress(hShell32, "ShellExecuteExW");
    if (fnExec != NULL) {
      SHELLEXECUTEINFOW sei;
      ZeroMemory(&sei, sizeof(sei));
      sei.cbSize = (DWORD)sizeof(sei);
      sei.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
      sei.lpVerb = L"open";
      sei.lpFile = wt_path;
      sei.lpParameters = params;
      sei.lpDirectory = (cwd_path != NULL && cwd_path[0] != L'\0') ? cwd_path : NULL;
      sei.nShow = SW_SHOWNORMAL;
      if (fnExec(&sei)) return 1;
    }
  }

  WBuf cmd;
  wbuf_init(&cmd, cmd_storage, cmd_cap);
  wbuf_append_win32_arg(&cmd, wt_path, 0);
  wbuf_putc(&cmd, L' ');
  wbuf_puts(&cmd, params);
  if (cmd.overflow) return 0;
  return spawn_relaunch_process(
      wt_path, cmd_storage, cwd_path, DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP, NULL);
}

static int is_parent_explorer(void) {
  DWORD self_pid = GetCurrentProcessId();
  DWORD parent_pid = 0;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return 0;

  PROCESSENTRY32W pe;
  pe.dwSize = (DWORD)sizeof(pe);
  if (Process32FirstW(snap, &pe)) {
    do {
      if (pe.th32ProcessID == self_pid) {
        parent_pid = pe.th32ParentProcessID;
        break;
      }
    } while (Process32NextW(snap, &pe));
  }

  int match = 0;
  if (parent_pid != 0) {
    pe.dwSize = (DWORD)sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
      do {
        if (pe.th32ProcessID == parent_pid) {
          if (lstrcmpiW(pe.szExeFile, L"explorer.exe") == 0) {
            match = 1;
          }
          break;
        }
      } while (Process32NextW(snap, &pe));
    }
  }
  CloseHandle(snap);
  return match;
}

/**
 * Returns 1 when this process is the sole process attached to a standalone
 * console launched via Explorer double-click:
 *   - Legacy conhost.exe: visible ConsoleWindowClass (IsWindowVisible == TRUE)
 *   - Windows 11 DefTerm: PseudoConsoleWindow (vis == FALSE, WT_SESSION unset)
 *     whose parent process is explorer.exe
 * Returns 0 inside existing shells (procList >= 2), headless ConPTY test
 * harnesses (vis == FALSE and parent != explorer.exe), and piped contexts.
 */
int win_console_is_standalone(void) {
  DWORD pids[2] = {0, 0};
  DWORD count = GetConsoleProcessList(pids, 2);
  if (count != 1) return 0;

  HWND hwnd = GetConsoleWindow();
  if (hwnd == NULL) return 0;

  HMODULE hUser32 = GetModuleHandleA("user32.dll");
  if (hUser32 == NULL) {
    hUser32 = LoadLibraryA("user32.dll");
  }
  if (hUser32 != NULL) {
    pfn_is_window_visible fnIsVisible =
        (pfn_is_window_visible)(void *)GetProcAddress(hUser32, "IsWindowVisible");
    if (fnIsVisible != NULL && fnIsVisible(hwnd)) {
      return 1;
    }
  }

  if (is_parent_explorer()) {
    return 1;
  }

  return 0;
}

typedef struct {
  WCHAR wt_path[4096];
  WCHAR pwsh_path[4096];
  WCHAR exe_path[4096];
  WCHAR cwd_path[4096];
  WCHAR ps_cmd[16384];
  WCHAR params[32768];
  WCHAR cmdline[32768];
  WCHAR prev_no_relaunch[64];
} RelaunchBufs;

/**
 * Relaunches win-htop into pwsh 7 hosted in Windows Terminal (wt.exe),
 * falling back to pwsh.exe directly (new console) or wt.exe directly.
 * Returns 1 if a replacement process was spawned cleanly; 0 if unavailable or failed.
 */
int win_console_relaunch_pwsh(void) {
  HANDLE heap = GetProcessHeap();
  RelaunchBufs *bufs = (RelaunchBufs *)HeapAlloc(heap, HEAP_ZERO_MEMORY, sizeof(RelaunchBufs));
  if (bufs == NULL) return 0;

  int launched = 0;
  LPWSTR *argv = NULL;
  int argc = 0;

  int has_wt = find_wt_exe(bufs->wt_path, 4096);
  int has_pwsh = find_pwsh_exe(bufs->pwsh_path, 4096);
  if (!has_wt && !has_pwsh) {
    goto cleanup;
  }

  DWORD exe_len = GetModuleFileNameW(NULL, bufs->exe_path, 4096);
  if (exe_len == 0 || exe_len >= 4096) {
    goto cleanup;
  }

  DWORD cwd_len = GetCurrentDirectoryW(4096, bufs->cwd_path);
  if (cwd_len == 0 || cwd_len >= 4096) {
    bufs->cwd_path[0] = L'\0';
  }

  HMODULE hShell32 = GetModuleHandleA("shell32.dll");
  if (hShell32 == NULL) {
    hShell32 = LoadLibraryA("shell32.dll");
  }
  if (hShell32 != NULL) {
    pfn_command_line_to_argv_w fnParse =
        (pfn_command_line_to_argv_w)(void *)GetProcAddress(hShell32, "CommandLineToArgvW");
    if (fnParse != NULL) {
      argv = fnParse(GetCommandLineW(), &argc);
    }
  }

  WBuf ps;
  WBuf cmd;
  wbuf_init(&ps, bufs->ps_cmd, 16384);
  if (has_pwsh) {
    build_ps_command(&ps, bufs->exe_path, argv, argc);
  }

  /* 1. Preferred: Windows Terminal hosting pwsh 7 */
  if (has_wt && has_pwsh && !ps.overflow) {
    wbuf_init(&cmd, bufs->params, 32768);
    if (build_wt_pwsh_cmdline(&cmd, NULL, bufs->cwd_path, bufs->pwsh_path, bufs->ps_cmd)) {
      if (launch_wt(bufs->wt_path, bufs->params, bufs->cwd_path, bufs->cmdline, 32768)) {
        launched = 1;
        goto cleanup;
      }
    }
  }

  /* 2. Fallback: standalone pwsh 7 in a fresh console window */
  if (has_pwsh && !ps.overflow) {
    DWORD prev_len = GetEnvironmentVariableW(L"WIN_HTOP_NO_RELAUNCH", bufs->prev_no_relaunch, 64);
    int had_prev = (prev_len > 0 && prev_len < 64);
    SetEnvironmentVariableW(L"WIN_HTOP_NO_RELAUNCH", L"1");

    wbuf_init(&cmd, bufs->cmdline, 32768);
    if (build_pwsh_cmdline(&cmd, bufs->pwsh_path, bufs->ps_cmd)) {
      if (spawn_relaunch_process(
              bufs->pwsh_path,
              bufs->cmdline,
              bufs->cwd_path,
              CREATE_NEW_CONSOLE | CREATE_NEW_PROCESS_GROUP,
              L"win-htop")) {
        launched = 1;
        goto cleanup;
      }
    }
    SetEnvironmentVariableW(L"WIN_HTOP_NO_RELAUNCH", had_prev ? bufs->prev_no_relaunch : NULL);
  }

  /* 3. Fallback: Windows Terminal hosting win-htop directly (if pwsh 7 absent) */
  if (has_wt) {
    wbuf_init(&cmd, bufs->params, 32768);
    if (build_wt_only_cmdline(&cmd, NULL, bufs->cwd_path, bufs->exe_path, argv, argc)) {
      if (launch_wt(bufs->wt_path, bufs->params, bufs->cwd_path, bufs->cmdline, 32768)) {
        launched = 1;
        goto cleanup;
      }
    }
  }

cleanup:
  if (argv != NULL) LocalFree(argv);
  HeapFree(heap, 0, bufs);
  return launched;
}

int win_console_open_repo(void) {
  HMODULE hShell32 = GetModuleHandleA("shell32.dll");
  if (hShell32 == NULL) {
    hShell32 = LoadLibraryA("shell32.dll");
  }
  if (hShell32 == NULL) return 0;

  pfn_shell_execute_ex_w fnExec =
      (pfn_shell_execute_ex_w)(void *)GetProcAddress(hShell32, "ShellExecuteExW");
  if (fnExec == NULL) return 0;

  SHELLEXECUTEINFOW sei;
  ZeroMemory(&sei, sizeof(sei));
  sei.cbSize = (DWORD)sizeof(sei);
  sei.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
  sei.lpVerb = L"open";
  sei.lpFile = L"https://github.com/wuanshixue/win-htop";
  sei.nShow = SW_SHOWNORMAL;
  return fnExec(&sei) ? 1 : 0;
}
