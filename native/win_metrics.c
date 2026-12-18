#define WIN32_LEAN_AND_MEAN
#include "win_metrics.h"
#include "pawnio_modules.h"

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

/* ============================================================================
 * Win32 Native Structs & Dynamic API Types (Zero Extra Import Libraries)
 * ============================================================================ */

#define WM_SYS_TIMEOFDAY 3u
#define WM_SYS_PROCESS 5u
#define WM_SYS_PROC_PERF 8u
#define WM_STATUS_INFO_LENGTH_MISMATCH 0xC0000004u
#define WM_FILETIME_UNIX_EPOCH 116444736000000000ULL
#define WM_MIB (1024.0 * 1024.0)

#define WM_IF_OPER_UP 1u
#define WM_IF_TYPE_ETHERNET 6u
#define WM_IF_TYPE_LOOPBACK 24u
#define WM_IF_TYPE_PROP_VIRTUAL 53u
#define WM_IF_TYPE_IEEE80211 71u

#define WM_PHYS_MED_WIRELESS_LAN 1u
#define WM_PHYS_MED_NATIVE_80211 9u
#define WM_PHYS_MED_802_3 14u

#define WM_AF_INET 2u
#define WM_GAA_SKIP_ANYCAST 0x0002u
#define WM_GAA_SKIP_MULTICAST 0x0004u
#define WM_GAA_SKIP_DNS_SERVER 0x0008u
#define WM_GAA_INCLUDE_GATEWAYS 0x0080u

#define WM_PDH_FMT_DOUBLE 0x00000200u
#define WM_PDH_MORE_DATA 0x800007D2u
#define WM_PDH_CSTATUS_VALID 0x00000000u
#define WM_PDH_CSTATUS_NEW_DATA 0x00000001u

typedef struct {
  int64_t IdleTime;
  int64_t KernelTime; /* Includes IdleTime on Windows */
  int64_t UserTime;
  int64_t DpcTime;
  int64_t InterruptTime;
  uint32_t InterruptCount;
  uint32_t Reserved;
} WM_SYS_PROC_PERF_INFO;

typedef struct {
  int64_t BootTime;
  int64_t CurrentTime;
  int64_t TimeZoneBias;
  uint32_t TimeZoneId;
  uint32_t Reserved;
  uint64_t BootTimeBias;
  uint64_t SleepTimeBias;
} WM_SYS_TIMEOFDAY_INFO;

typedef struct {
  uint16_t Length;
  uint16_t MaximumLength;
  uint32_t _pad;
  wchar_t *Buffer;
} WM_UNICODE_STRING;

typedef struct {
  uint32_t NextEntryOffset;
  uint32_t NumberOfThreads;
  int64_t WorkingSetPrivateSize;
  uint32_t HardFaultCount;
  uint32_t NumberOfThreadsHighWatermark;
  uint64_t CycleTime;
  int64_t CreateTime;
  int64_t UserTime;
  int64_t KernelTime;
  WM_UNICODE_STRING ImageName;
  int32_t BasePriority;
  uint32_t _pad1;
  uintptr_t UniqueProcessId;
  uintptr_t InheritedFromUniqueProcessId;
  uint32_t HandleCount;
  uint32_t SessionId;
  uintptr_t UniqueProcessKey;
  size_t PeakVirtualSize;
  size_t VirtualSize;
  uint32_t PageFaultCount;
  uint32_t _pad2;
  size_t PeakWorkingSetSize;
  size_t WorkingSetSize;
  size_t QuotaPeakPagedPoolUsage;
  size_t QuotaPagedPoolUsage;
  size_t QuotaPeakNonPagedPoolUsage;
  size_t QuotaNonPagedPoolUsage;
  size_t PagefileUsage;
  size_t PeakPagefileUsage;
  size_t PrivatePageCount;
  int64_t ReadOperationCount;
  int64_t WriteOperationCount;
  int64_t OtherOperationCount;
  int64_t ReadTransferCount;
  int64_t WriteTransferCount;
  int64_t OtherTransferCount;
} WM_SYS_PROCESS_INFO;

typedef struct {
  int64_t KernelTime;
  int64_t UserTime;
  int64_t CreateTime;
  uint32_t WaitTime;
  uint32_t _pad1;
  void *StartAddress;
  uintptr_t UniqueProcess;
  uintptr_t UniqueThread;
  int32_t Priority;
  int32_t BasePriority;
  uint32_t ContextSwitches;
  uint32_t ThreadState;
  uint32_t WaitReason;
  uint32_t _pad2;
} WM_SYS_THREAD_INFO;

typedef struct {
  DWORD cb;
  size_t CommitTotal;
  size_t CommitLimit;
  size_t CommitPeak;
  size_t PhysicalTotal;
  size_t PhysicalAvailable;
  size_t SystemCache;
  size_t KernelTotal;
  size_t KernelPaged;
  size_t KernelNonpaged;
  size_t PageSize;
  DWORD HandleCount;
  DWORD ProcessCount;
  DWORD ThreadCount;
} WM_PERFORMANCE_INFO;

typedef struct {
  uint64_t InterfaceLuid;
  uint32_t InterfaceIndex;
  uint8_t InterfaceGuid[16];
  wchar_t Alias[257];
  wchar_t Description[257];
  uint32_t PhysicalAddressLength;
  uint8_t PhysicalAddress[32];
  uint8_t PermanentPhysicalAddress[32];
  uint32_t Mtu;
  uint32_t Type;
  uint32_t TunnelType;
  uint32_t MediaType;
  uint32_t PhysicalMediumType;
  uint32_t AccessType;
  uint32_t DirectionType;
  uint8_t InterfaceAndOperStatusFlags; /* bit0=Hardware, bit1=Filter, bit2=Connector */
  uint32_t OperStatus;
  uint32_t AdminStatus;
  uint32_t MediaConnectState;
  uint8_t NetworkGuid[16];
  uint32_t ConnectionType;
  uint64_t TransmitLinkSpeed;
  uint64_t ReceiveLinkSpeed;
  uint64_t InOctets;
  uint64_t InUcastPkts;
  uint64_t InNUcastPkts;
  uint64_t InDiscards;
  uint64_t InErrors;
  uint64_t InUnknownProtos;
  uint64_t InUcastOctets;
  uint64_t InMulticastOctets;
  uint64_t InBroadcastOctets;
  uint64_t OutOctets;
  uint64_t OutUcastPkts;
  uint64_t OutNUcastPkts;
  uint64_t OutDiscards;
  uint64_t OutErrors;
  uint64_t OutUcastOctets;
  uint64_t OutMulticastOctets;
  uint64_t OutBroadcastOctets;
  uint64_t OutQLen;
} WM_MIB_IF_ROW2;

typedef struct {
  void *lpSockaddr;
  int32_t iSockaddrLength;
  int32_t _pad;
} WM_SOCKET_ADDRESS;

typedef struct WM_IP_UNICAST_S {
  uint32_t Length;
  uint32_t Flags;
  struct WM_IP_UNICAST_S *Next;
  WM_SOCKET_ADDRESS Address;
} WM_IP_UNICAST;

typedef struct WM_IP_GATEWAY_S {
  uint32_t Length;
  uint32_t Reserved;
  struct WM_IP_GATEWAY_S *Next;
  WM_SOCKET_ADDRESS Address;
} WM_IP_GATEWAY;

typedef struct WM_IP_ADAPTER_S {
  uint32_t Length;
  uint32_t IfIndex;
  struct WM_IP_ADAPTER_S *Next;
  char *AdapterName;
  WM_IP_UNICAST *FirstUnicastAddress;
  void *FirstAnycastAddress;
  void *FirstMulticastAddress;
  void *FirstDnsServerAddress;
  wchar_t *DnsSuffix;
  wchar_t *Description;
  wchar_t *FriendlyName;
  uint8_t PhysicalAddress[8];
  uint32_t PhysicalAddressLength;
  uint32_t Flags;
  uint32_t Mtu;
  uint32_t IfType;
  uint32_t OperStatus;
  uint32_t Ipv6IfIndex;
  uint32_t ZoneIndices[16];
  void *FirstPrefix;
  uint64_t TransmitLinkSpeed;
  uint64_t ReceiveLinkSpeed;
  void *FirstWinsServerAddress;
  WM_IP_GATEWAY *FirstGatewayAddress;
  uint32_t Ipv4Metric;
  uint32_t Ipv6Metric;
} WM_IP_ADAPTER;

typedef struct {
  uint32_t CStatus;
  uint32_t _pad;
  double DoubleValue;
} WM_PDH_FMT_VALUE;

typedef struct {
  wchar_t *szName;
  WM_PDH_FMT_VALUE FmtValue;
} WM_PDH_FMT_ITEM_W;

typedef struct {
  uint32_t gpu;
  uint32_t memory;
} WM_NVML_UTIL;

typedef struct {
  uint64_t total;
  uint64_t free;
  uint64_t used;
} WM_NVML_MEM;

typedef struct {
  wchar_t Description[128];
  uint32_t VendorId;
  uint32_t DeviceId;
  uint32_t SubSysId;
  uint32_t Revision;
  size_t DedicatedVideoMemory;
  size_t DedicatedSystemMemory;
  size_t SharedSystemMemory;
  LUID AdapterLuid;
  uint32_t Flags;
} WM_DXGI_ADAPTER_DESC1;

typedef struct {
  uint32_t Data1;
  uint16_t Data2;
  uint16_t Data3;
  uint8_t Data4[8];
} WM_GUID;

static const WM_GUID WM_IID_IDXGIFactory1 = {
  0x770aae78u, 0xf26fu, 0x4dbau,
  {0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87}
};

_Static_assert(sizeof(WM_SYS_TIMEOFDAY_INFO) == 48, "WM_SYS_TIMEOFDAY_INFO must be 48 bytes");
_Static_assert(sizeof(WM_SYS_PROCESS_INFO) == 256, "WM_SYS_PROCESS_INFO must be 256 bytes on x64");
_Static_assert(sizeof(WM_SYS_THREAD_INFO) == 80, "WM_SYS_THREAD_INFO must be 80 bytes on x64");
_Static_assert(sizeof(WM_MIB_IF_ROW2) == 1352, "WM_MIB_IF_ROW2 must be 1352 bytes on x64");
_Static_assert(sizeof(WM_PDH_FMT_ITEM_W) == 24, "WM_PDH_FMT_ITEM_W must be 24 bytes on x64");

/* Dynamic Win32 function pointer typedefs */
typedef LONG(WINAPI *PFN_NtQuerySystemInformation)(uint32_t, void *, uint32_t, uint32_t *);
typedef BOOL(WINAPI *PFN_GetPerformanceInfo)(WM_PERFORMANCE_INFO *, DWORD);
typedef LONG(WINAPI *PFN_RegOpenKeyExW)(HKEY, LPCWSTR, DWORD, REGSAM, PHKEY);
typedef LONG(WINAPI *PFN_RegQueryValueExW)(HKEY, LPCWSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
typedef LONG(WINAPI *PFN_RegCloseKey)(HKEY);
typedef DWORD(WINAPI *PFN_GetIfTable2)(void **);
typedef void(WINAPI *PFN_FreeMibTable)(void *);
typedef ULONG(WINAPI *PFN_GetAdaptersAddresses)(ULONG, ULONG, void *, void *, ULONG *);

typedef LONG(WINAPI *PFN_PdhOpenQueryW)(LPCWSTR, DWORD_PTR, HANDLE *);
typedef LONG(WINAPI *PFN_PdhAddEnglishCounterW)(HANDLE, LPCWSTR, DWORD_PTR, HANDLE *);
typedef LONG(WINAPI *PFN_PdhCollectQueryData)(HANDLE);
typedef LONG(WINAPI *PFN_PdhGetFormattedCounterValue)(HANDLE, DWORD, LPDWORD, WM_PDH_FMT_VALUE *);
typedef LONG(WINAPI *PFN_PdhGetFormattedCounterArrayW)(HANDLE, DWORD, LPDWORD, LPDWORD, WM_PDH_FMT_ITEM_W *);
typedef LONG(WINAPI *PFN_PdhCloseQuery)(HANDLE);

typedef HRESULT(WINAPI *PFN_CreateDXGIFactory1)(const WM_GUID *, void **);
typedef ULONG(WINAPI *PFN_IUnknown_Release)(void *);
typedef HRESULT(WINAPI *PFN_IDXGIFactory1_EnumAdapters1)(void *, UINT, void **);
typedef HRESULT(WINAPI *PFN_IDXGIAdapter1_GetDesc1)(void *, WM_DXGI_ADAPTER_DESC1 *);

typedef int (*PFN_nvmlInit_v2)(void);
typedef int (*PFN_nvmlShutdown)(void);
typedef int (*PFN_nvmlDeviceGetCount_v2)(uint32_t *);
typedef int (*PFN_nvmlDeviceGetHandleByIndex_v2)(uint32_t, void **);
typedef int (*PFN_nvmlDeviceGetName)(void *, char *, uint32_t);
typedef int (*PFN_nvmlDeviceGetUtilizationRates)(void *, WM_NVML_UTIL *);
typedef int (*PFN_nvmlDeviceGetMemoryInfo)(void *, WM_NVML_MEM *);
typedef int (*PFN_nvmlDeviceGetTemperature)(void *, uint32_t, uint32_t *);
typedef int (*PFN_nvmlDeviceGetPowerUsage)(void *, uint32_t *);
typedef int (*PFN_nvmlDeviceGetFanSpeed)(void *, uint32_t *);

typedef void *(WINAPI *PFN_ADL_MALLOC)(int);
typedef int (*PFN_ADL2_Main_Control_Create)(PFN_ADL_MALLOC, int, void **);
typedef int (*PFN_ADL2_Main_Control_Destroy)(void *);
typedef int (*PFN_ADL2_Adapter_NumberOfAdapters_Get)(void *, int *);
typedef int (*PFN_ADL2_Adapter_Active_Get)(void *, int, int *);
typedef int (*PFN_ADL2_OverdriveN_Temperature_Get)(void *, int, int, int *);

/* PawnIOLib.dll dynamic API types */
typedef HRESULT(WINAPI *PFN_pawnio_version)(ULONG *);
typedef HRESULT(WINAPI *PFN_pawnio_open)(HANDLE *);
typedef HRESULT(WINAPI *PFN_pawnio_load)(HANDLE, const UCHAR *, SIZE_T);
typedef HRESULT(WINAPI *PFN_pawnio_execute)(HANDLE, PCSTR, const ULONG64 *, SIZE_T, ULONG64 *, SIZE_T, SIZE_T *);
typedef HRESULT(WINAPI *PFN_pawnio_close)(HANDLE);

/* Winsock2 minimal dynamic types for optional localhost LHM HTTP GET */
typedef uintptr_t WM_SOCKET;
#define WM_INVALID_SOCKET ((WM_SOCKET)(~((uintptr_t)0)))
typedef struct {
  uint16_t sin_family;
  uint16_t sin_port;
  uint32_t sin_addr;
  uint8_t sin_zero[8];
} WM_SOCKADDR_IN;
typedef struct {
  uint32_t fd_count;
  WM_SOCKET fd_array[64];
} WM_FD_SET;
typedef struct {
  int32_t tv_sec;
  int32_t tv_usec;
} WM_TIMEVAL;
typedef struct {
  uint16_t wVersion;
  uint16_t wHighVersion;
  uint16_t iMaxSockets;
  uint16_t iMaxUdpDg;
  char *lpVendorInfo;
  char szDescription[257];
  char szSystemStatus[129];
} WM_WSADATA;

typedef int(WINAPI *PFN_WSAStartup)(WORD, WM_WSADATA *);
typedef int(WINAPI *PFN_WSACleanup)(void);
typedef WM_SOCKET(WINAPI *PFN_socket)(int, int, int);
typedef int(WINAPI *PFN_ioctlsocket)(WM_SOCKET, long, unsigned long *);
typedef int(WINAPI *PFN_connect)(WM_SOCKET, const void *, int);
typedef int(WINAPI *PFN_select)(int, WM_FD_SET *, WM_FD_SET *, WM_FD_SET *, const WM_TIMEVAL *);
typedef int(WINAPI *PFN_send)(WM_SOCKET, const char *, int, int);
typedef int(WINAPI *PFN_recv)(WM_SOCKET, char *, int, int);
typedef int(WINAPI *PFN_closesocket)(WM_SOCKET);

/* ============================================================================
 * Helpers: Math, Strings, UTF-8, Locale-Independent JSON Builder
 * ============================================================================ */

static double wm_finite(double v) {
  return isfinite(v) ? v : 0.0;
}

static double wm_clamp(double v, double lo, double hi) {
  v = wm_finite(v);
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

static int wm_plausible_temp(double c) {
  return isfinite(c) && c >= 5.0 && c <= 125.0;
}

static int wm_ascii_tolower(int c) {
  if (c >= 'A' && c <= 'Z') return c + ('a' - 'A');
  return c;
}

static int wm_strcasestr_ascii(const char *hay, const char *needle) {
  if (!hay || !needle || !*needle) return 0;
  size_t nlen = strlen(needle);
  for (const char *p = hay; *p; p++) {
    size_t i = 0;
    while (i < nlen && p[i] && wm_ascii_tolower((unsigned char)p[i]) == wm_ascii_tolower((unsigned char)needle[i])) {
      i++;
    }
    if (i == nlen) return 1;
  }
  return 0;
}

static int wm_strcasecmp_ascii(const char *a, const char *b) {
  if (!a || !b) return -1;
  while (*a && *b) {
    int ca = wm_ascii_tolower((unsigned char)*a++);
    int cb = wm_ascii_tolower((unsigned char)*b++);
    if (ca != cb) return ca - cb;
  }
  return wm_ascii_tolower((unsigned char)*a) - wm_ascii_tolower((unsigned char)*b);
}

static void wm_trim_inplace(char *s) {
  if (!s) return;
  size_t len = strlen(s);
  while (len > 0 && ((unsigned char)s[len - 1] <= ' ')) {
    s[--len] = '\0';
  }
  size_t start = 0;
  while (s[start] && ((unsigned char)s[start] <= ' ')) {
    start++;
  }
  if (start > 0) {
    memmove(s, s + start, len - start + 1);
  }
}

static void wm_wide_to_utf8(const wchar_t *w, int wlen, char *out, int out_cap) {
  if (!out || out_cap <= 0) return;
  out[0] = '\0';
  if (!w || wlen == 0) return;
  int n = WideCharToMultiByte(CP_UTF8, 0, w, wlen, out, out_cap - 1, NULL, NULL);
  if (n < 0) n = 0;
  if (n >= out_cap) n = out_cap - 1;
  out[n] = '\0';
  /* Strip trailing NULs if wlen was -1 */
  if (wlen < 0 && n > 0 && out[n - 1] == '\0') {
    out[n - 1] = '\0';
  }
}

static void wm_cstr_copy_bounded(const uint8_t *src, size_t src_cap, char *dst, size_t dst_cap) {
  if (!dst || dst_cap == 0) return;
  size_t n = 0;
  while (n < src_cap && n + 1 < dst_cap && src[n] != 0) {
    dst[n] = (char)src[n];
    n++;
  }
  dst[n] = '\0';
  wm_trim_inplace(dst);
}

typedef struct {
  char *data;
  size_t len;
  size_t cap;
  int oom;
} wm_jbuf;

static int jb_reserve(wm_jbuf *jb, size_t extra) {
  if (jb->oom) return 0;
  if (jb->len + extra + 1 <= jb->cap) return 1;
  size_t ncap = jb->cap ? jb->cap * 2 : 32768;
  while (ncap < jb->len + extra + 1) {
    if (ncap > (size_t)(16 * 1024 * 1024)) {
      jb->oom = 1;
      return 0;
    }
    ncap *= 2;
  }
  char *p = (char *)realloc(jb->data, ncap);
  if (!p) {
    jb->oom = 1;
    return 0;
  }
  jb->data = p;
  jb->cap = ncap;
  return 1;
}

static void jb_raw(wm_jbuf *jb, const char *s, size_t n) {
  if (!jb_reserve(jb, n)) return;
  memcpy(jb->data + jb->len, s, n);
  jb->len += n;
  jb->data[jb->len] = '\0';
}

static void jb_lit(wm_jbuf *jb, const char *s) {
  jb_raw(jb, s, strlen(s));
}

static void jb_char(wm_jbuf *jb, char c) {
  if (!jb_reserve(jb, 1)) return;
  jb->data[jb->len++] = c;
  jb->data[jb->len] = '\0';
}

/* Append valid UTF-8 JSON-escaped string, sanitizing any invalid UTF-8 bytes to '?'. */
static void jb_str(wm_jbuf *jb, const char *s) {
  jb_char(jb, '"');
  if (s) {
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
      unsigned char c = *p;
      if (c == '"') {
        jb_raw(jb, "\\\"", 2);
        p++;
      } else if (c == '\\') {
        jb_raw(jb, "\\\\", 2);
        p++;
      } else if (c == '\b') {
        jb_raw(jb, "\\b", 2);
        p++;
      } else if (c == '\f') {
        jb_raw(jb, "\\f", 2);
        p++;
      } else if (c == '\n') {
        jb_raw(jb, "\\n", 2);
        p++;
      } else if (c == '\r') {
        jb_raw(jb, "\\r", 2);
        p++;
      } else if (c == '\t') {
        jb_raw(jb, "\\t", 2);
        p++;
      } else if (c < 0x20) {
        char esc[8];
        snprintf(esc, sizeof(esc), "\\u%04x", (unsigned int)c);
        jb_raw(jb, esc, 6);
        p++;
      } else if (c < 0x80) {
        jb_char(jb, (char)c);
        p++;
      } else if ((c & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80 && c >= 0xC2) {
        jb_raw(jb, (const char *)p, 2);
        p += 2;
      } else if ((c & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        jb_raw(jb, (const char *)p, 3);
        p += 3;
      } else if ((c & 0xF8) == 0xF0 && c <= 0xF4 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80 && (p[3] & 0xC0) == 0x80) {
        jb_raw(jb, (const char *)p, 4);
        p += 4;
      } else {
        jb_char(jb, '?');
        p++;
      }
    }
  }
  jb_char(jb, '"');
}

static void jb_i64(wm_jbuf *jb, int64_t v) {
  char tmp[32];
  int n = snprintf(tmp, sizeof(tmp), "%lld", (long long)v);
  if (n > 0) jb_raw(jb, tmp, (size_t)n);
}

static void jb_u64(wm_jbuf *jb, uint64_t v) {
  char tmp[32];
  int n = snprintf(tmp, sizeof(tmp), "%llu", (unsigned long long)v);
  if (n > 0) jb_raw(jb, tmp, (size_t)n);
}

/* Locale-independent 1-decimal number formatter (exact round1, never -0.0 or NaN/Inf). */
static void jb_f1(wm_jbuf *jb, double v) {
  if (!isfinite(v)) v = 0.0;
  if (v > 1e14) v = 1e14;
  if (v < -1e14) v = -1e14;
  int64_t tenths = llround(v * 10.0);
  if (tenths == 0) {
    jb_raw(jb, "0", 1);
    return;
  }
  int neg = 0;
  uint64_t mag;
  if (tenths < 0) {
    neg = 1;
    mag = (uint64_t)(-tenths);
  } else {
    mag = (uint64_t)tenths;
  }
  uint64_t whole = mag / 10u;
  uint64_t frac = mag % 10u;
  char tmp[40];
  int n;
  if (frac == 0) {
    n = snprintf(tmp, sizeof(tmp), "%s%llu", neg ? "-" : "", (unsigned long long)whole);
  } else {
    n = snprintf(tmp, sizeof(tmp), "%s%llu.%llu", neg ? "-" : "", (unsigned long long)whole, (unsigned long long)frac);
  }
  if (n > 0) jb_raw(jb, tmp, (size_t)n);
}

static void jb_opt_f1(wm_jbuf *jb, int has_val, double v, double lo, double hi) {
  if (!has_val || !isfinite(v)) {
    jb_raw(jb, "null", 4);
    return;
  }
  jb_f1(jb, wm_clamp(v, lo, hi));
}

/* ============================================================================
 * Pure Logic Modules (Directly Unit-Testable)
 * ============================================================================ */

/* --- CPU delta math (KernelTime ALREADY includes IdleTime on Windows) --- */
static double wm_calc_cpu_usage(
    const WM_SYS_PROC_PERF_INFO *prev, int prev_n,
    const WM_SYS_PROC_PERF_INFO *cur, int cur_n,
    double *cores_out, int *cores_n_out) {
  int n = cur_n < prev_n ? cur_n : prev_n;
  if (n < 0) n = 0;
  *cores_n_out = n;
  int64_t tot_idle = 0;
  int64_t tot_total = 0;
  for (int i = 0; i < n; i++) {
    int64_t di = cur[i].IdleTime - prev[i].IdleTime;
    int64_t dk = cur[i].KernelTime - prev[i].KernelTime;
    int64_t du = cur[i].UserTime - prev[i].UserTime;
    int64_t dt = dk + du;
    if (di < 0) di = 0;
    if (dt > 0) {
      int64_t busy = dt - di;
      if (busy < 0) busy = 0;
      cores_out[i] = wm_clamp((double)busy / (double)dt * 100.0, 0.0, 100.0);
      tot_idle += di;
      tot_total += dt;
    } else {
      cores_out[i] = 0.0;
    }
  }
  if (tot_total <= 0) return 0.0;
  int64_t busy = tot_total - tot_idle;
  if (busy < 0) busy = 0;
  return wm_clamp((double)busy / (double)tot_total * 100.0, 0.0, 100.0);
}

/* --- Network & Intranet IP Selection (Full Wi-Fi/WLAN IfType=71 Support) --- */

typedef struct {
  uint32_t if_index;
  char alias[160];
  char desc[160];
  uint32_t if_type;
  uint32_t phys_med;
  int hardware;
  int filter;
  int connector;
  int oper_up;
  uint64_t link_mbps;
  uint64_t in_octets;
  uint64_t out_octets;
} wm_net_if;

typedef struct {
  uint32_t if_index;
  char iface[160];
  char desc[160];
  char ipv4[32];
  char gateway[32];
  uint32_t if_type;
  uint32_t phys_med;
  uint32_t metric;
  int hardware;
  int connector;
} wm_ip_cand;

typedef struct {
  char ipv4[32];
  char iface[160];
  char gateway[32];
  uint32_t if_index;
} wm_ip_info;

static int wm_is_rfc1918(const char *ip) {
  if (!ip) return 0;
  unsigned int a = 0, b = 0, c = 0, d = 0;
  if (sscanf(ip, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return 0;
  if (a == 10u) return 1;
  if (a == 192u && b == 168u) return 1;
  if (a == 172u && b >= 16u && b <= 31u) return 1;
  return 0;
}

static int wm_is_proxy_tun_or_cgnat(const char *ip) {
  if (!ip) return 0;
  unsigned int a = 0, b = 0, c = 0, d = 0;
  if (sscanf(ip, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return 0;
  if (a == 198u && (b == 18u || b == 19u)) return 1;
  if (a == 100u && b >= 64u && b <= 127u) return 1;
  return 0;
}

static int wm_is_virtual_adapter_hint(const char *alias, const char *desc) {
  static const char *const kw[] = {
    "vethernet", "hyper-v", "wsl", "clash", "mihomo", "meta tunnel",
    "wintun", "wireguard", "tailscale", "zerotier", "vmware", "virtualbox",
    "docker", "loopback", "tap-windows", "openvpn", "wi-fi direct",
    "wifi direct", "bluetooth", "wan miniport", "teredo", "isatap",
    "6to4", "ip-https", "virtual adapter", "virtual ethernet",
    "km-test", "npcap", "microsoft hosted network"
  };
  for (size_t i = 0; i < sizeof(kw) / sizeof(kw[0]); i++) {
    if (wm_strcasestr_ascii(alias, kw[i]) || wm_strcasestr_ascii(desc, kw[i])) {
      return 1;
    }
  }
  return 0;
}

static int wm_is_wifi_adapter(uint32_t if_type, uint32_t phys_med) {
  return if_type == WM_IF_TYPE_IEEE80211 ||
         phys_med == WM_PHYS_MED_NATIVE_80211 ||
         phys_med == WM_PHYS_MED_WIRELESS_LAN;
}

static int wm_is_physical_net_if(const wm_net_if *r) {
  if (!r || !r->oper_up || r->filter || r->if_type == WM_IF_TYPE_LOOPBACK || r->if_type == WM_IF_TYPE_PROP_VIRTUAL) {
    return 0;
  }
  if (wm_is_virtual_adapter_hint(r->alias, r->desc)) {
    return 0;
  }
  if (r->hardware) return 1;
  /* Wi-Fi (IfType=71) & Ethernet physical media may omit Hardware/Connector on some WDI/USB drivers */
  if (wm_is_wifi_adapter(r->if_type, r->phys_med) || r->phys_med == WM_PHYS_MED_802_3) {
    return 1;
  }
  return 0;
}

static int wm_score_ip_candidate(const wm_ip_cand *c) {
  int score = 0;
  int wifi = wm_is_wifi_adapter(c->if_type, c->phys_med);
  if (c->hardware) score += 1000;
  /* Give Wi-Fi equal footing even when NDIS ConnectorPresent (cable jack) is false! */
  if (c->connector || wifi) score += 500;
  if (c->gateway[0] != '\0') score += 300;
  if (wm_is_rfc1918(c->ipv4)) score += 100;
  if (wm_is_proxy_tun_or_cgnat(c->ipv4)) score -= 700;
  if (c->if_type == WM_IF_TYPE_PROP_VIRTUAL) score -= 600;
  if (wm_is_virtual_adapter_hint(c->iface, c->desc)) score -= 500;
  int metric_pen = (c->metric > 5000u) ? 5000 : (int)c->metric;
  score -= metric_pen;
  return score;
}

static wm_ip_info wm_select_primary_ip(const wm_ip_cand *cands, int n) {
  wm_ip_info res;
  memset(&res, 0, sizeof(res));
  strcpy(res.ipv4, "N/A");
  if (!cands || n <= 0) return res;
  int best = 0;
  int best_sc = wm_score_ip_candidate(&cands[0]);
  for (int i = 1; i < n; i++) {
    int sc = wm_score_ip_candidate(&cands[i]);
    if (sc > best_sc || (sc == best_sc && cands[i].if_index < cands[best].if_index)) {
      best_sc = sc;
      best = i;
    }
  }
  strncpy(res.ipv4, cands[best].ipv4, sizeof(res.ipv4) - 1);
  strncpy(res.iface, cands[best].iface, sizeof(res.iface) - 1);
  strncpy(res.gateway, cands[best].gateway, sizeof(res.gateway) - 1);
  res.if_index = cands[best].if_index;
  return res;
}

typedef struct {
  uint32_t if_index;
  uint64_t in_octets;
  uint64_t out_octets;
} wm_net_prev;

static int wm_find_prev_net(const wm_net_prev *prevs, int nprev, uint32_t idx, uint64_t *in_o, uint64_t *out_o) {
  for (int i = 0; i < nprev; i++) {
    if (prevs[i].if_index == idx) {
      *in_o = prevs[i].in_octets;
      *out_o = prevs[i].out_octets;
      return 1;
    }
  }
  return 0;
}

static void wm_calc_rate_pair(uint64_t prev_in, uint64_t prev_out, int has_prev,
                              uint64_t cur_in, uint64_t cur_out, double dt_sec,
                              double *rx_bps, double *tx_bps) {
  *rx_bps = 0.0;
  *tx_bps = 0.0;
  if (!has_prev || dt_sec <= 0.0) return;
  if (cur_in >= prev_in) *rx_bps = (double)(cur_in - prev_in) / dt_sec;
  if (cur_out >= prev_out) *tx_bps = (double)(cur_out - prev_out) / dt_sec;
}

/* Select the active physical NIC (Ethernet or Wi-Fi/WLAN) using per-IfIndex live delta rates.
 * Prefers preferred_if_index when it carries traffic or all NICs are idle; switches seamlessly
 * to whichever physical NIC carries active live traffic (e.g. WLAN when docked Ethernet is idle). */
static int wm_select_active_net(
    const wm_net_if *rows, int nrows,
    const wm_net_prev *prevs, int nprev,
    uint32_t preferred_idx, double dt_sec,
    wm_net_if *chosen_out, double *rx_out, double *tx_out) {
  int phys_indices[128];
  int nphys = 0;
  int fb_indices[128];
  int nfb = 0;

  for (int i = 0; i < nrows; i++) {
    const wm_net_if *r = &rows[i];
    if (!r->oper_up || r->filter || r->if_type == WM_IF_TYPE_LOOPBACK) continue;
    if (wm_is_physical_net_if(r)) {
      if (nphys < 128) phys_indices[nphys++] = i;
    } else if (r->if_type != WM_IF_TYPE_PROP_VIRTUAL && !wm_is_virtual_adapter_hint(r->alias, r->desc)) {
      if (nfb < 128) fb_indices[nfb++] = i;
    }
  }

  const int *pool = nphys > 0 ? phys_indices : fb_indices;
  int npool = nphys > 0 ? nphys : nfb;
  if (npool == 0) {
    /* Last resort: any non-loopback non-filter up interface */
    for (int i = 0; i < nrows && nfb < 128; i++) {
      if (rows[i].oper_up && !rows[i].filter && rows[i].if_type != WM_IF_TYPE_LOOPBACK) {
        fb_indices[nfb++] = i;
      }
    }
    pool = fb_indices;
    npool = nfb;
    if (npool == 0) return 0;
  }

  int best_i = -1;
  double best_rx = 0.0, best_tx = 0.0, best_rate = -1.0;
  int pref_i = -1;
  double pref_rx = 0.0, pref_tx = 0.0;

  for (int k = 0; k < npool; k++) {
    int idx = pool[k];
    const wm_net_if *r = &rows[idx];
    uint64_t pin = 0, pout = 0;
    int hp = wm_find_prev_net(prevs, nprev, r->if_index, &pin, &pout);
    double rx = 0.0, tx = 0.0;
    wm_calc_rate_pair(pin, pout, hp, r->in_octets, r->out_octets, dt_sec, &rx, &tx);
    double rate = rx + tx;

    if (preferred_idx != 0 && r->if_index == preferred_idx) {
      pref_i = idx;
      pref_rx = rx;
      pref_tx = tx;
    }

    if (best_i < 0 || rate > best_rate) {
      best_i = idx;
      best_rx = rx;
      best_tx = tx;
      best_rate = rate;
    } else if (rate == best_rate) {
      const wm_net_if *b = &rows[best_i];
      uint64_t rt = r->in_octets + r->out_octets;
      uint64_t bt = b->in_octets + b->out_octets;
      if (rt > bt || (rt == bt && r->link_mbps > b->link_mbps)) {
        best_i = idx;
        best_rx = rx;
        best_tx = tx;
      }
    }
  }

  /* Prefer the primary IP interface whenever it is carrying traffic OR everything is idle. */
  if (pref_i >= 0 && ((pref_rx + pref_tx) > 0.0 || best_rate <= 0.0)) {
    *chosen_out = rows[pref_i];
    *rx_out = pref_rx;
    *tx_out = pref_tx;
    return 1;
  }
  if (best_i >= 0) {
    *chosen_out = rows[best_i];
    *rx_out = best_rx;
    *tx_out = best_tx;
    return 1;
  }
  return 0;
}

/* --- CPU Temperature Parsers & ACPI Static-Stub Filter --- */

typedef struct {
  int has_temp;
  double temp_c;
  const char *source;
  const char *note;
} wm_temp_res;

static int wm_cpu_temp_label_prio(const char *label) {
  if (!label || !*label) return 0;
  if (wm_strcasestr_ascii(label, "gpu") || wm_strcasestr_ascii(label, "drive") ||
      wm_strcasestr_ascii(label, "nvme") || wm_strcasestr_ascii(label, "dimm") ||
      wm_strcasestr_ascii(label, "pch") || wm_strcasestr_ascii(label, "vrm") ||
      wm_strcasestr_ascii(label, "ambient") || wm_strcasestr_ascii(label, "distance to tjmax") ||
      wm_strcasestr_ascii(label, "throttl")) {
    return 0;
  }
  if (wm_strcasestr_ascii(label, "cpu package")) return 100;
  if (wm_strcasestr_ascii(label, "tctl/tdie") || wm_strcasestr_ascii(label, "tdie") || wm_strcasestr_ascii(label, "tctl")) return 95;
  if (wm_strcasestr_ascii(label, "core max") || wm_strcasestr_ascii(label, "cpu (enhanced)") || wm_strcasestr_ascii(label, "cpu die")) return 90;
  if (wm_strcasestr_ascii(label, "core average") || wm_strcasestr_ascii(label, "cpu temperature") || wm_strcasecmp_ascii(label, "cpu") == 0) return 85;
  if (wm_strcasestr_ascii(label, "core #0") || wm_strcasestr_ascii(label, "core 0")) return 70;
  if (wm_strcasestr_ascii(label, "cpu")) return 60;
  return 0;
}

static uint32_t wm_rd_u32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t wm_rd_u64(const uint8_t *p) {
  return (uint64_t)wm_rd_u32(p) | ((uint64_t)wm_rd_u32(p + 4) << 32);
}

static float wm_rd_f32(const uint8_t *p) {
  uint32_t u = wm_rd_u32(p);
  float f = 0.0f;
  memcpy(&f, &u, sizeof(f));
  return f;
}

static double wm_rd_f64(const uint8_t *p) {
  uint64_t u = wm_rd_u64(p);
  double d = 0.0;
  memcpy(&d, &u, sizeof(d));
  return d;
}

static int wm_parse_hwinfo(const uint8_t *data, size_t len, double *out_temp) {
  if (!data || len < 44) return 0;
  if (wm_rd_u32(data) != 0x53695748u) return 0; /* "HWiS" */
  uint32_t read_off = wm_rd_u32(data + 32);
  uint32_t read_sz = wm_rd_u32(data + 36);
  uint32_t read_num = wm_rd_u32(data + 40);
  if (read_sz < 292u || read_num == 0u || read_num > 10000u) return 0;

  int best_prio = 0;
  double best_t = 0.0;
  for (uint32_t i = 0; i < read_num; i++) {
    uint64_t off = (uint64_t)read_off + (uint64_t)i * (uint64_t)read_sz;
    if (off + 292u > (uint64_t)len) break;
    const uint8_t *rec = data + off;
    if (wm_rd_u32(rec) != 1u) continue; /* SENSOR_TYPE_TEMP */
    double val = wm_rd_f64(rec + 284);
    if (!wm_plausible_temp(val)) continue;
    char l1[132], l2[132];
    wm_cstr_copy_bounded(rec + 12, 128, l1, sizeof(l1));
    wm_cstr_copy_bounded(rec + 140, 128, l2, sizeof(l2));
    int p1 = wm_cpu_temp_label_prio(l1);
    int p2 = wm_cpu_temp_label_prio(l2);
    int prio = p2 > p1 ? p2 : p1;
    if (prio > best_prio) {
      best_prio = prio;
      best_t = val;
    }
  }
  if (best_prio > 0) {
    *out_temp = best_t;
    return 1;
  }
  return 0;
}

static int wm_parse_coretemp(const uint8_t *data, size_t len, double *out_temp) {
  if (!data || len < 2686) return 0;
  uint32_t core_cnt = wm_rd_u32(data + 1536);
  if (core_cnt == 0u || core_cnt > 256u) return 0;
  int is_f = data[2684] != 0;
  int is_delta = data[2685] != 0;
  int found = 0;
  double max_t = -999.0;
  for (uint32_t i = 0; i < core_cnt; i++) {
    double t = (double)wm_rd_f32(data + 1544u + i * 4u);
    if (is_delta) {
      uint32_t ti = i < 128u ? i : 0u;
      double tj = (double)wm_rd_u32(data + 1024u + ti * 4u);
      if (tj > 0.0) t = tj - t;
    }
    if (is_f) t = (t - 32.0) * 5.0 / 9.0;
    if (wm_plausible_temp(t) && (!found || t > max_t)) {
      max_t = t;
      found = 1;
    }
  }
  if (found) {
    *out_temp = max_t;
    return 1;
  }
  return 0;
}

static int wm_parse_mahm_unit(const uint8_t *raw, size_t cap, int *is_f_out) {
  size_t s = 0, e = 0;
  while (e < cap && raw[e] != 0) e++;
  while (s < e && raw[s] <= ' ') s++;
  while (e > s && raw[e - 1] <= ' ') e--;
  size_t n = e - s;
  if (n == 0) return 0;
  const uint8_t *b = raw + s;
  /* Raw ANSI Windows-1252 0xB0 degree byte and GBK 0xA1 0xE6 '℃' */
  if (n == 2 && b[0] == 0xB0 && (b[1] == 'C' || b[1] == 'c')) { *is_f_out = 0; return 1; }
  if (n == 2 && b[0] == 0xB0 && (b[1] == 'F' || b[1] == 'f')) { *is_f_out = 1; return 1; }
  if (n == 2 && b[0] == 0xA1 && b[1] == 0xE6) { *is_f_out = 0; return 1; }
  /* UTF-8 °C (0xC2 0xB0 'C'), ℃ (0xE2 0x84 0x83), °F, ℉ (0xE2 0x84 0x89), or plain C/F */
  if (n == 1 && (b[0] == 'C' || b[0] == 'c')) { *is_f_out = 0; return 1; }
  if (n == 1 && (b[0] == 'F' || b[0] == 'f')) { *is_f_out = 1; return 1; }
  if (n == 3 && b[0] == 0xC2 && b[1] == 0xB0 && (b[2] == 'C' || b[2] == 'c')) { *is_f_out = 0; return 1; }
  if (n == 3 && b[0] == 0xC2 && b[1] == 0xB0 && (b[2] == 'F' || b[2] == 'f')) { *is_f_out = 1; return 1; }
  if (n == 3 && b[0] == 0xE2 && b[1] == 0x84 && b[2] == 0x83) { *is_f_out = 0; return 1; }
  if (n == 3 && b[0] == 0xE2 && b[1] == 0x84 && b[2] == 0x89) { *is_f_out = 1; return 1; }
  char txt[32];
  size_t cn = n < sizeof(txt) - 1 ? n : sizeof(txt) - 1;
  memcpy(txt, b, cn);
  txt[cn] = '\0';
  if (wm_strcasecmp_ascii(txt, "deg c") == 0 || wm_strcasecmp_ascii(txt, "celsius") == 0) { *is_f_out = 0; return 1; }
  if (wm_strcasecmp_ascii(txt, "deg f") == 0 || wm_strcasecmp_ascii(txt, "fahrenheit") == 0) { *is_f_out = 1; return 1; }
  return 0;
}

static int wm_parse_afterburner(const uint8_t *data, size_t len, double *out_temp) {
  if (!data || len < 32) return 0;
  if (wm_rd_u32(data) != 0x4D41484Du) return 0; /* "MAHM" */
  uint32_t hdr_sz = wm_rd_u32(data + 8);
  uint32_t num = wm_rd_u32(data + 12);
  uint32_t ent_sz = wm_rd_u32(data + 16);
  if (ent_sz < 1304u || num == 0u || num > 2048u) return 0;

  int best_prio = 0;
  double best_t = 0.0;
  for (uint32_t i = 0; i < num; i++) {
    uint64_t off = (uint64_t)hdr_sz + (uint64_t)i * (uint64_t)ent_sz;
    if (off + 1304u > (uint64_t)len) break;
    const uint8_t *rec = data + off;
    int is_f = 0;
    if (!wm_parse_mahm_unit(rec + 260, 260, &is_f) && !wm_parse_mahm_unit(rec + 780, 260, &is_f)) {
      continue;
    }
    double val = (double)wm_rd_f32(rec + 1300);
    if (is_f) val = (val - 32.0) * 5.0 / 9.0;
    if (!wm_plausible_temp(val)) continue;
    char name[264];
    wm_cstr_copy_bounded(rec, 260, name, sizeof(name));
    int prio = wm_cpu_temp_label_prio(name);
    if (prio > best_prio) {
      best_prio = prio;
      best_t = val;
    }
  }
  if (best_prio > 0) {
    *out_temp = best_t;
    return 1;
  }
  return 0;
}

static int wm_parse_float_relaxed(const char *s, double *out_v) {
  if (!s) return 0;
  while (*s && !((*s >= '0' && *s <= '9') || *s == '-')) s++;
  if (!*s) return 0;
  char num[40];
  size_t n = 0;
  while (*s && n + 1 < sizeof(num)) {
    char c = *s++;
    if ((c >= '0' && c <= '9') || c == '-' || c == '.') {
      num[n++] = c;
    } else if (c == ',') {
      num[n++] = '.';
    } else {
      break;
    }
  }
  num[n] = '\0';
  if (n == 0) return 0;
  char *endp = NULL;
  double v = strtod(num, &endp);
  if (endp == num || !isfinite(v)) return 0;
  *out_v = v;
  return 1;
}

static int wm_parse_aida64(const uint8_t *data, size_t len, double *out_temp) {
  if (!data || len < 20) return 0;
  char *txt = (char *)malloc(len + 1);
  if (!txt) return 0;
  size_t n = 0;
  while (n < len && data[n] != 0) {
    txt[n] = (char)data[n];
    n++;
  }
  txt[n] = '\0';

  int best_prio = 0;
  double best_t = 0.0;
  const char *p = txt;
  while ((p = strstr(p, "<temp>")) != NULL) {
    const char *end = strstr(p, "</temp>");
    if (!end) break;
    const char *id_s = strstr(p, "<id>");
    const char *val_s = strstr(p, "<value>");
    if (id_s && id_s < end && val_s && val_s < end) {
      id_s += 4;
      const char *id_e = strstr(id_s, "</id>");
      val_s += 7;
      const char *val_e = strstr(val_s, "</value>");
      if (id_e && id_e < end && val_e && val_e < end) {
        char id[64], vs[48];
        size_t idn = (size_t)(id_e - id_s);
        if (idn >= sizeof(id)) idn = sizeof(id) - 1;
        memcpy(id, id_s, idn);
        id[idn] = '\0';
        wm_trim_inplace(id);

        size_t vn = (size_t)(val_e - val_s);
        if (vn >= sizeof(vs)) vn = sizeof(vs) - 1;
        memcpy(vs, val_s, vn);
        vs[vn] = '\0';

        double v = 0.0;
        if (wm_parse_float_relaxed(vs, &v) && wm_plausible_temp(v)) {
          int prio = 0;
          if (wm_strcasecmp_ascii(id, "TCPUPKG") == 0) prio = 100;
          else if (wm_strcasecmp_ascii(id, "TCPUDIE") == 0) prio = 95;
          else if (wm_strcasecmp_ascii(id, "TCPU") == 0) prio = 90;
          else if (wm_strcasestr_ascii(id, "TCC-") || wm_strcasestr_ascii(id, "TCPU")) prio = 70;
          if (prio > best_prio) {
            best_prio = prio;
            best_t = v;
          }
        }
      }
    }
    p = end + 7;
  }
  free(txt);
  if (best_prio > 0) {
    *out_temp = best_t;
    return 1;
  }
  return 0;
}

/* Lightweight scanner for LibreHardwareMonitor / OpenHardwareMonitor data.json */
static void wm_parse_lhm_json(const char *json, size_t len, int *has_cpu, double *cpu_c, int *has_gpu, double *gpu_c) {
  *has_cpu = 0;
  *has_gpu = 0;
  if (!json || len < 16) return;
  int best_cpu_p = 0, best_gpu_p = 0;
  double best_cpu_t = 0.0, best_gpu_t = 0.0;

  const char *p = json;
  const char *end = json + len;
  while (p < end) {
    const char *tk = strstr(p, "\"Text\"");
    if (!tk || tk >= end) break;
    const char *q1 = strchr(tk + 6, '"');
    if (!q1 || q1 >= end) break;
    const char *q2 = strchr(q1 + 1, '"');
    if (!q2 || q2 >= end) break;
    char label[128];
    size_t ln = (size_t)(q2 - (q1 + 1));
    if (ln >= sizeof(label)) ln = sizeof(label) - 1;
    memcpy(label, q1 + 1, ln);
    label[ln] = '\0';

    /* Look ahead in same JSON object (up to next "Children" or '}') for "Value" containing °C */
    const char *obj_end = q2 + 1;
    while (obj_end < end && *obj_end != '}' && (size_t)(obj_end - q2) < 512) obj_end++;
    const char *vk = strstr(q2 + 1, "\"Value\"");
    if (vk && vk < obj_end) {
      const char *vq1 = strchr(vk + 7, '"');
      const char *vq2 = (vq1 && vq1 < obj_end) ? strchr(vq1 + 1, '"') : NULL;
      if (vq2 && vq2 < obj_end) {
        char val[64];
        size_t vn = (size_t)(vq2 - (vq1 + 1));
        if (vn >= sizeof(val)) vn = sizeof(val) - 1;
        memcpy(val, vq1 + 1, vn);
        val[vn] = '\0';
        if (strstr(val, "\xC2\xB0" "C") || strstr(val, "\xE2\x84\x83") || wm_strcasestr_ascii(val, " C")) {
          double tv = 0.0;
          if (wm_parse_float_relaxed(val, &tv) && wm_plausible_temp(tv)) {
            if (wm_strcasestr_ascii(label, "gpu core") || wm_strcasestr_ascii(label, "gpu hot spot") || wm_strcasestr_ascii(label, "gpu temperature")) {
              int gp = wm_strcasestr_ascii(label, "gpu core") ? 100 : 75;
              if (gp > best_gpu_p) {
                best_gpu_p = gp;
                best_gpu_t = tv;
              }
            } else {
              int cp = wm_cpu_temp_label_prio(label);
              if (cp > best_cpu_p) {
                best_cpu_p = cp;
                best_cpu_t = tv;
              }
            }
          }
        }
      }
    }
    p = q2 + 1;
  }
  if (best_cpu_p > 0) {
    *has_cpu = 1;
    *cpu_c = best_cpu_t;
  }
  if (best_gpu_p > 0) {
    *has_gpu = 1;
    *gpu_c = best_gpu_t;
  }
}

/* --- Pure Intel DTS & AMD Tctl/Tdie Register Decoders (PawnIO Tier 0) --- */

static int wm_decode_intel_dts(uint64_t msr_val, int tjmax, double *out_c) {
  if (((msr_val >> 31) & 1ULL) == 0ULL) return 0; /* Bit 31: Reading Valid */
  int delta = (int)((msr_val >> 16) & 0x7FULL);   /* Bits 22:16: Digital Readout below TjMax */
  double temp = (double)(tjmax - delta);
  if (!wm_plausible_temp(temp)) return 0;
  *out_c = temp;
  return 1;
}

static int wm_decode_amd_tcon(uint32_t reg, double *out_c) {
  /* AMD Family 17h-1Ah SMN 0x00059800 (THM_TCON_CUR_TMP): bits 31:21 in 0.125 C steps; bit 19 = -49 C range */
  double temp = (double)((reg >> 21) & 0x7FFu) * 0.125;
  if ((reg & (1u << 19)) != 0u) {
    temp -= 49.0;
  }
  if (!wm_plausible_temp(temp)) return 0;
  *out_c = temp;
  return 1;
}

/* Stateful ACPI static-stub filter */
typedef struct {
  char name[128];
  double min_c;
  double max_c;
  int moved;
  int known_stub;
} wm_acpi_zone;

typedef struct {
  wm_acpi_zone zones[32];
  int count;
} wm_acpi_filter;

typedef struct {
  char name[128];
  double temp_c;
} wm_acpi_reading;

static int wm_is_known_acpi_stub(double c) {
  static const double stubs[] = {27.85, 27.90, 26.85, 29.85, 27.65, 0.0};
  for (size_t i = 0; i < sizeof(stubs) / sizeof(stubs[0]); i++) {
    if (fabs(c - stubs[i]) <= 0.08) return 1;
  }
  return 0;
}

static int wm_acpi_filter_eval(wm_acpi_filter *f, const wm_acpi_reading *rd, int nrd, wm_temp_res *out) {
  if (!f || !rd || nrd <= 0) return 0;
  int has_moved = 0, has_non_stub = 0, saw_stub = 0;
  double best_moved = 0.0, best_non_stub = 0.0;

  for (int i = 0; i < nrd; i++) {
    double c = rd[i].temp_c;
    if (!wm_plausible_temp(c)) continue;
    wm_acpi_zone *z = NULL;
    for (int j = 0; j < f->count; j++) {
      if (strcmp(f->zones[j].name, rd[i].name) == 0) {
        z = &f->zones[j];
        break;
      }
    }
    if (!z && f->count < 32) {
      z = &f->zones[f->count++];
      memset(z, 0, sizeof(*z));
      strncpy(z->name, rd[i].name, sizeof(z->name) - 1);
      z->min_c = c;
      z->max_c = c;
      z->known_stub = wm_is_known_acpi_stub(c);
    }
    if (z) {
      if (c < z->min_c) z->min_c = c;
      if (c > z->max_c) z->max_c = c;
      if (z->max_c - z->min_c >= 0.2) z->moved = 1;
      if (z->moved) {
        if (!has_moved || c > best_moved) { best_moved = c; has_moved = 1; }
      } else if (z->known_stub) {
        saw_stub = 1;
      } else {
        if (!has_non_stub || c > best_non_stub) { best_non_stub = c; has_non_stub = 1; }
      }
    }
  }

  if (has_moved) {
    out->has_temp = 1;
    out->temp_c = best_moved;
    out->source = "acpi-pdh";
    out->note = "ACPI thermal zone (live)";
    return 1;
  }
  if (has_non_stub) {
    out->has_temp = 1;
    out->temp_c = best_non_stub;
    out->source = "acpi-pdh";
    out->note = "ACPI thermal zone";
    return 1;
  }
  if (saw_stub) {
    out->has_temp = 0;
    out->temp_c = 0.0;
    out->source = "acpi-stub";
    out->note = "ACPI static (install PawnIO or run HWiNFO/LHM for live CPU temp)";
    return 1;
  }
  return 0;
}

/* ============================================================================
 * Collector Runtime Context (Owned Exclusively by Background Thread)
 * ============================================================================ */

typedef struct {
  int available;
  char name[160];
  char vendor[16];
  char kind[16];
  char luid_lower[48];
  double dedicated_mb;
  double shared_mb;
  int nvml_idx;
} wm_dxgi_adapter;

typedef struct {
  void *handle;
  char name[128];
  int bound;
} wm_nvml_dev;

typedef struct {
  uint32_t pid;
  int64_t cpu_100ns;
} wm_proc_prev;

typedef struct {
  uint32_t pid;
  char name[128];
  double cpu_pct;
  double mem_mb;
  double priv_mb;
  double mem_pct;
  uint32_t threads;
  char state;
} wm_proc_out;

typedef struct {
  /* Dynamic DLL handles */
  HMODULE hNtdll;
  HMODULE hPsapi;
  HMODULE hAdvapi32;
  HMODULE hIphlpapi;
  HMODULE hPdh;
  HMODULE hDxgi;
  HMODULE hNvml;
  HMODULE hAdl;
  HMODULE hWs2;
  HMODULE hPawnIO;

  /* PawnIO Tier 0 CPU die temperature */
  HANDLE hPawnDev;
  HANDLE hPciMutex;
  int pawnio_mode;  /* 0=none, 1=intel-msr, 2=amd-fam17 */
  int pawnio_tjmax;
  PFN_pawnio_version pPawnVersion;
  PFN_pawnio_open pPawnOpen;
  PFN_pawnio_load pPawnLoad;
  PFN_pawnio_execute pPawnExec;
  PFN_pawnio_close pPawnClose;

  /* Resolved APIs */
  PFN_NtQuerySystemInformation pNtQuerySystemInformation;
  PFN_GetPerformanceInfo pGetPerformanceInfo;
  PFN_RegOpenKeyExW pRegOpenKeyExW;
  PFN_RegQueryValueExW pRegQueryValueExW;
  PFN_RegCloseKey pRegCloseKey;
  PFN_GetIfTable2 pGetIfTable2;
  PFN_FreeMibTable pFreeMibTable;
  PFN_GetAdaptersAddresses pGetAdaptersAddresses;

  PFN_PdhOpenQueryW pPdhOpenQueryW;
  PFN_PdhAddEnglishCounterW pPdhAddEnglishCounterW;
  PFN_PdhCollectQueryData pPdhCollectQueryData;
  PFN_PdhGetFormattedCounterValue pPdhGetFormattedCounterValue;
  PFN_PdhGetFormattedCounterArrayW pPdhGetFormattedCounterArrayW;
  PFN_PdhCloseQuery pPdhCloseQuery;

  /* NVML (multi-device) */
  int nvml_ready;
  wm_nvml_dev nvml_devs[8];
  int nvml_count;
  PFN_nvmlShutdown pNvmlShutdown;
  PFN_nvmlDeviceGetUtilizationRates pNvmlGetUtil;
  PFN_nvmlDeviceGetMemoryInfo pNvmlGetMem;
  PFN_nvmlDeviceGetTemperature pNvmlGetTemp;
  PFN_nvmlDeviceGetPowerUsage pNvmlGetPower;
  PFN_nvmlDeviceGetFanSpeed pNvmlGetFan;

  /* DXGI (all hardware adapters in Task Manager order) */
  wm_dxgi_adapter dxgi_list[8];
  int dxgi_count;

  /* AMD ADL2 */
  int adl_ready;
  void *adl_ctx;
  int adl_adapter;
  PFN_ADL2_Main_Control_Destroy pAdlDestroy;
  PFN_ADL2_OverdriveN_Temperature_Get pAdlTemp;

  /* PDH queries */
  HANDLE hPdhMain;
  HANDLE hPdhCPUPerf;
  HANDLE hPdhPagefile;
  HANDLE hPdhGPUEng;
  HANDLE hPdhGPUDed;
  HANDLE hPdhGPUSha;
  int pdh_gpu_added;
  int pdh_main_count;

  HANDLE hPdhTherm;
  HANDLE hPdhThermHi;
  HANDLE hPdhThermLo;
  int pdh_therm_count;

  /* Static host info */
  char hostname[128];
  char cpu_model[160];
  int cpu_base_mhz;
  int phys_cores;
  int p_cores;
  int e_cores;
  int logical_cores;
  char boot_time[32];

  /* Rolling delta state */
  WM_SYS_PROC_PERF_INFO *prev_cpu;
  int prev_cpu_n;
  int cpu_cap;

  uint8_t *proc_buf;
  size_t proc_buf_cap;
  wm_proc_prev *prev_procs;
  int prev_procs_n;
  int prev_procs_cap;
  wm_proc_out *out_procs;
  int out_procs_cap;

  wm_net_prev prev_nets[128];
  int prev_nets_n;
  wm_ip_info cached_ip;
  ULONGLONG last_ip_ms;

  /* CPU temp state */
  wm_acpi_filter acpi_filter;
  ULONGLONG last_shm_ms;
  int shm_active;
  ULONGLONG last_lhm_ms;
  int lhm_has_cpu;
  double lhm_cpu_c;
  int lhm_has_gpu;
  double lhm_gpu_c;
  ULONGLONG last_acpi_ms;
  int has_cached_acpi;
  wm_temp_res cached_acpi;

  ULONGLONG prev_tick_qpc;
  LARGE_INTEGER qpc_freq;

  int max_procs;
} wm_ctx;

/* Fixed-signature 32-bit int allocator callback for AMD ADL2 (zero x64 upper-bits garbage!) */
static void *WINAPI wm_adl_malloc_cb(int size) {
  if (size <= 0 || size > 64 * 1024 * 1024) return NULL;
  return calloc(1, (size_t)size);
}

static void wm_ctx_load_dlls(wm_ctx *c) {
  c->hNtdll = LoadLibraryA("ntdll.dll");
  if (c->hNtdll) {
    c->pNtQuerySystemInformation = (PFN_NtQuerySystemInformation)(void *)GetProcAddress(c->hNtdll, "NtQuerySystemInformation");
  }
  HMODULE hK32 = GetModuleHandleA("kernel32.dll");
  if (hK32) {
    c->pGetPerformanceInfo = (PFN_GetPerformanceInfo)(void *)GetProcAddress(hK32, "K32GetPerformanceInfo");
  }
  if (!c->pGetPerformanceInfo) {
    c->hPsapi = LoadLibraryA("psapi.dll");
    if (c->hPsapi) {
      c->pGetPerformanceInfo = (PFN_GetPerformanceInfo)(void *)GetProcAddress(c->hPsapi, "GetPerformanceInfo");
    }
  }
  c->hAdvapi32 = LoadLibraryA("advapi32.dll");
  if (c->hAdvapi32) {
    c->pRegOpenKeyExW = (PFN_RegOpenKeyExW)(void *)GetProcAddress(c->hAdvapi32, "RegOpenKeyExW");
    c->pRegQueryValueExW = (PFN_RegQueryValueExW)(void *)GetProcAddress(c->hAdvapi32, "RegQueryValueExW");
    c->pRegCloseKey = (PFN_RegCloseKey)(void *)GetProcAddress(c->hAdvapi32, "RegCloseKey");
  }
  c->hIphlpapi = LoadLibraryA("iphlpapi.dll");
  if (c->hIphlpapi) {
    c->pGetIfTable2 = (PFN_GetIfTable2)(void *)GetProcAddress(c->hIphlpapi, "GetIfTable2");
    c->pFreeMibTable = (PFN_FreeMibTable)(void *)GetProcAddress(c->hIphlpapi, "FreeMibTable");
    c->pGetAdaptersAddresses = (PFN_GetAdaptersAddresses)(void *)GetProcAddress(c->hIphlpapi, "GetAdaptersAddresses");
  }
  c->hPdh = LoadLibraryA("pdh.dll");
  if (c->hPdh) {
    c->pPdhOpenQueryW = (PFN_PdhOpenQueryW)(void *)GetProcAddress(c->hPdh, "PdhOpenQueryW");
    c->pPdhAddEnglishCounterW = (PFN_PdhAddEnglishCounterW)(void *)GetProcAddress(c->hPdh, "PdhAddEnglishCounterW");
    c->pPdhCollectQueryData = (PFN_PdhCollectQueryData)(void *)GetProcAddress(c->hPdh, "PdhCollectQueryData");
    c->pPdhGetFormattedCounterValue = (PFN_PdhGetFormattedCounterValue)(void *)GetProcAddress(c->hPdh, "PdhGetFormattedCounterValue");
    c->pPdhGetFormattedCounterArrayW = (PFN_PdhGetFormattedCounterArrayW)(void *)GetProcAddress(c->hPdh, "PdhGetFormattedCounterArrayW");
    c->pPdhCloseQuery = (PFN_PdhCloseQuery)(void *)GetProcAddress(c->hPdh, "PdhCloseQuery");
  }
}

static void wm_ctx_init_static(wm_ctx *c) {
  /* Hostname */
  wchar_t wbuf[256];
  DWORD wsz = 256;
  if (GetComputerNameExW(ComputerNameDnsHostname, wbuf, &wsz) && wsz > 0) {
    wm_wide_to_utf8(wbuf, (int)wsz, c->hostname, sizeof(c->hostname));
  } else {
    strcpy(c->hostname, "WINDOWS");
  }

  /* Logical cores */
  SYSTEM_INFO si;
  GetNativeSystemInfo(&si);
  c->logical_cores = si.dwNumberOfProcessors > 0 ? (int)si.dwNumberOfProcessors : 1;
  strcpy(c->cpu_model, "Unknown CPU");

  /* Registry CPU Model & Base MHz */
  if (c->pRegOpenKeyExW && c->pRegQueryValueExW && c->pRegCloseKey) {
    HKEY hk = NULL;
    if (c->pRegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &hk) == 0) {
      DWORD typ = 0, cb = sizeof(wbuf);
      if (c->pRegQueryValueExW(hk, L"ProcessorNameString", NULL, &typ, (LPBYTE)wbuf, &cb) == 0 && cb >= 2) {
        wbuf[(cb / 2) < 256 ? (cb / 2) : 255] = L'\0';
        wm_wide_to_utf8(wbuf, -1, c->cpu_model, sizeof(c->cpu_model));
        wm_trim_inplace(c->cpu_model);
      }
      DWORD mhz = 0;
      cb = sizeof(mhz);
      if (c->pRegQueryValueExW(hk, L"~MHz", NULL, &typ, (LPBYTE)&mhz, &cb) == 0 && mhz > 0) {
        c->cpu_base_mhz = (int)mhz;
      }
      c->pRegCloseKey(hk);
    }
  }

  /* Core topology (physical / P / E) */
  DWORD req = 0;
  GetLogicalProcessorInformationEx(RelationProcessorCore, NULL, &req);
  if (req > 0 && req < 1024u * 1024u) {
    uint8_t *buf = (uint8_t *)malloc(req);
    if (buf) {
      if (GetLogicalProcessorInformationEx(RelationProcessorCore, (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)(void *)buf, &req)) {
        DWORD off = 0;
        while (off + 10u <= req) {
          uint32_t rel = wm_rd_u32(buf + off);
          uint32_t sz = wm_rd_u32(buf + off + 4);
          if (sz == 0u || off + sz > req) break;
          if (rel == 0u) {
            c->phys_cores++;
            if (buf[off + 9] > 0) c->p_cores++;
            else c->e_cores++;
          }
          off += sz;
        }
      }
      free(buf);
    }
  }
  if (c->phys_cores <= 0) c->phys_cores = c->logical_cores;
  if (c->p_cores == 0) {
    c->p_cores = c->phys_cores;
    c->e_cores = 0;
  }
}

static const char *wm_vendor_from_pci(uint32_t vid) {
  switch (vid) {
    case 0x10DEu: return "nvidia";
    case 0x1002u:
    case 0x1022u: return "amd";
    case 0x8086u: return "intel";
    default: return "unknown";
  }
}

static const char *wm_classify_gpu_kind(const char *vendor, double dedicated_mb) {
  if (vendor && strcmp(vendor, "intel") == 0 && dedicated_mb < 512.0) return "integrated";
  if (vendor && strcmp(vendor, "amd") == 0 && dedicated_mb <= 1024.0) return "integrated";
  if (dedicated_mb < 256.0) return "integrated";
  return "discrete";
}

static void wm_bind_dxgi_nvml(wm_dxgi_adapter *dxgi, int ndxgi, wm_nvml_dev *nvml, int nnvml) {
  for (int i = 0; i < ndxgi; i++) dxgi[i].nvml_idx = -1;
  for (int j = 0; j < nnvml; j++) nvml[j].bound = 0;

  /* Pass 1: exact or substring name match for NVIDIA adapters */
  for (int i = 0; i < ndxgi; i++) {
    if (strcmp(dxgi[i].vendor, "nvidia") != 0) continue;
    for (int j = 0; j < nnvml; j++) {
      if (nvml[j].bound) continue;
      if (wm_strcasecmp_ascii(dxgi[i].name, nvml[j].name) == 0 ||
          wm_strcasestr_ascii(dxgi[i].name, nvml[j].name) ||
          wm_strcasestr_ascii(nvml[j].name, dxgi[i].name)) {
        dxgi[i].nvml_idx = j;
        nvml[j].bound = 1;
        break;
      }
    }
  }
  /* Pass 2: assign remaining unbound NVML devices to remaining NVIDIA DXGI adapters in order */
  for (int i = 0; i < ndxgi; i++) {
    if (strcmp(dxgi[i].vendor, "nvidia") != 0 || dxgi[i].nvml_idx >= 0) continue;
    for (int j = 0; j < nnvml; j++) {
      if (!nvml[j].bound) {
        dxgi[i].nvml_idx = j;
        nvml[j].bound = 1;
        break;
      }
    }
  }
}

static void wm_ctx_init_dxgi(wm_ctx *c) {
  c->dxgi_count = 0;
  c->hDxgi = LoadLibraryA("dxgi.dll");
  if (!c->hDxgi) return;
  PFN_CreateDXGIFactory1 pCreate = (PFN_CreateDXGIFactory1)(void *)GetProcAddress(c->hDxgi, "CreateDXGIFactory1");
  if (!pCreate) return;
  void *factory = NULL;
  if (FAILED(pCreate(&WM_IID_IDXGIFactory1, &factory)) || !factory) return;

  void **fvt = *(void ***)factory;
  PFN_IUnknown_Release fRel = (PFN_IUnknown_Release)fvt[2];
  PFN_IDXGIFactory1_EnumAdapters1 fEnum = (PFN_IDXGIFactory1_EnumAdapters1)fvt[12];

  for (UINT i = 0; i < 16 && c->dxgi_count < 8; i++) {
    void *adapter = NULL;
    if (FAILED(fEnum(factory, i, &adapter)) || !adapter) break;
    void **avt = *(void ***)adapter;
    PFN_IUnknown_Release aRel = (PFN_IUnknown_Release)avt[2];
    PFN_IDXGIAdapter1_GetDesc1 aDesc = (PFN_IDXGIAdapter1_GetDesc1)avt[10];
    WM_DXGI_ADAPTER_DESC1 desc;
    memset(&desc, 0, sizeof(desc));
    HRESULT hr = aDesc(adapter, &desc);
    aRel(adapter);
    if (FAILED(hr)) continue;
    /* Skip DXGI_ADAPTER_FLAG_SOFTWARE (2), e.g. Microsoft Basic Render Driver */
    if ((desc.Flags & 2u) != 0u) continue;

    char luid[48];
    snprintf(luid, sizeof(luid), "luid_0x%08x_0x%08x",
             (unsigned int)(uint32_t)desc.AdapterLuid.HighPart, (unsigned int)desc.AdapterLuid.LowPart);
    int dup = 0;
    for (int k = 0; k < c->dxgi_count; k++) {
      if (strcmp(c->dxgi_list[k].luid_lower, luid) == 0) {
        dup = 1;
        break;
      }
    }
    if (dup) continue;

    wm_dxgi_adapter *ad = &c->dxgi_list[c->dxgi_count];
    memset(ad, 0, sizeof(*ad));
    ad->available = 1;
    ad->nvml_idx = -1;
    wm_wide_to_utf8(desc.Description, -1, ad->name, sizeof(ad->name));
    wm_trim_inplace(ad->name);
    if (ad->name[0] == '\0') strcpy(ad->name, "GPU");
    strncpy(ad->vendor, wm_vendor_from_pci(desc.VendorId), sizeof(ad->vendor) - 1);
    strcpy(ad->luid_lower, luid);
    ad->dedicated_mb = (double)desc.DedicatedVideoMemory / WM_MIB;
    ad->shared_mb = (double)desc.SharedSystemMemory / WM_MIB;
    strncpy(ad->kind, wm_classify_gpu_kind(ad->vendor, ad->dedicated_mb), sizeof(ad->kind) - 1);
    c->dxgi_count++;
  }
  fRel(factory);
}

static void wm_ctx_init_nvml(wm_ctx *c) {
  c->nvml_count = 0;
  char dis[16];
  DWORD dn = GetEnvironmentVariableA("WIN_HTOP_DISABLE_NVML", dis, sizeof(dis));
  if (dn > 0 && dis[0] == '1') {
    return;
  }
  char pf[MAX_PATH];
  char nvsmi_path[MAX_PATH + 64];
  nvsmi_path[0] = '\0';
  if (GetEnvironmentVariableA("ProgramFiles", pf, sizeof(pf)) > 0) {
    snprintf(nvsmi_path, sizeof(nvsmi_path), "%s\\NVIDIA Corporation\\NVSMI\\nvml.dll", pf);
  }
  const char *paths[3] = {
    "C:\\Windows\\System32\\nvml.dll",
    nvsmi_path[0] ? nvsmi_path : NULL,
    "nvml.dll"
  };
  for (int i = 0; i < 3; i++) {
    if (!paths[i]) continue;
    HMODULE h = LoadLibraryA(paths[i]);
    if (!h) continue;
    PFN_nvmlInit_v2 pInit = (PFN_nvmlInit_v2)(void *)GetProcAddress(h, "nvmlInit_v2");
    PFN_nvmlShutdown pShut = (PFN_nvmlShutdown)(void *)GetProcAddress(h, "nvmlShutdown");
    PFN_nvmlDeviceGetCount_v2 pCnt = (PFN_nvmlDeviceGetCount_v2)(void *)GetProcAddress(h, "nvmlDeviceGetCount_v2");
    PFN_nvmlDeviceGetHandleByIndex_v2 pHnd = (PFN_nvmlDeviceGetHandleByIndex_v2)(void *)GetProcAddress(h, "nvmlDeviceGetHandleByIndex_v2");
    PFN_nvmlDeviceGetName pName = (PFN_nvmlDeviceGetName)(void *)GetProcAddress(h, "nvmlDeviceGetName");
    if (!pInit || !pHnd) {
      FreeLibrary(h);
      continue;
    }
    if (pInit() != 0) {
      FreeLibrary(h);
      continue;
    }
    uint32_t cnt = 0;
    if (pCnt) pCnt(&cnt);
    if (cnt > 8u) cnt = 8u;
    for (uint32_t d = 0; d < cnt; d++) {
      void *dev = NULL;
      if (pHnd(d, &dev) != 0 || !dev) continue;
      wm_nvml_dev *nd = &c->nvml_devs[c->nvml_count++];
      memset(nd, 0, sizeof(*nd));
      nd->handle = dev;
      strcpy(nd->name, "NVIDIA GPU");
      if (pName) {
        char nb[96];
        memset(nb, 0, sizeof(nb));
        if (pName(dev, nb, sizeof(nb)) == 0 && nb[0]) {
          strncpy(nd->name, nb, sizeof(nd->name) - 1);
          wm_trim_inplace(nd->name);
        }
      }
    }
    if (c->nvml_count == 0) {
      if (pShut) pShut();
      FreeLibrary(h);
      return;
    }
    c->hNvml = h;
    c->nvml_ready = 1;
    c->pNvmlShutdown = pShut;
    c->pNvmlGetUtil = (PFN_nvmlDeviceGetUtilizationRates)(void *)GetProcAddress(h, "nvmlDeviceGetUtilizationRates");
    c->pNvmlGetMem = (PFN_nvmlDeviceGetMemoryInfo)(void *)GetProcAddress(h, "nvmlDeviceGetMemoryInfo");
    c->pNvmlGetTemp = (PFN_nvmlDeviceGetTemperature)(void *)GetProcAddress(h, "nvmlDeviceGetTemperature");
    c->pNvmlGetPower = (PFN_nvmlDeviceGetPowerUsage)(void *)GetProcAddress(h, "nvmlDeviceGetPowerUsage");
    c->pNvmlGetFan = (PFN_nvmlDeviceGetFanSpeed)(void *)GetProcAddress(h, "nvmlDeviceGetFanSpeed");
    wm_bind_dxgi_nvml(c->dxgi_list, c->dxgi_count, c->nvml_devs, c->nvml_count);
    return;
  }
}

static void wm_ctx_init_adl(wm_ctx *c) {
  int has_amd = 0;
  for (int i = 0; i < c->dxgi_count; i++) {
    if (strcmp(c->dxgi_list[i].vendor, "amd") == 0) has_amd = 1;
  }
  if (!has_amd) return;
  HMODULE h = LoadLibraryA("atiadlxx.dll");
  if (!h) return;
  PFN_ADL2_Main_Control_Create pCr = (PFN_ADL2_Main_Control_Create)(void *)GetProcAddress(h, "ADL2_Main_Control_Create");
  PFN_ADL2_Main_Control_Destroy pDs = (PFN_ADL2_Main_Control_Destroy)(void *)GetProcAddress(h, "ADL2_Main_Control_Destroy");
  PFN_ADL2_Adapter_NumberOfAdapters_Get pNum = (PFN_ADL2_Adapter_NumberOfAdapters_Get)(void *)GetProcAddress(h, "ADL2_Adapter_NumberOfAdapters_Get");
  PFN_ADL2_Adapter_Active_Get pAct = (PFN_ADL2_Adapter_Active_Get)(void *)GetProcAddress(h, "ADL2_Adapter_Active_Get");
  PFN_ADL2_OverdriveN_Temperature_Get pTmp = (PFN_ADL2_OverdriveN_Temperature_Get)(void *)GetProcAddress(h, "ADL2_OverdriveN_Temperature_Get");
  if (!pCr || !pDs || !pTmp) {
    FreeLibrary(h);
    return;
  }
  void *ctx = NULL;
  if (pCr(wm_adl_malloc_cb, 1, &ctx) != 0 || !ctx) {
    FreeLibrary(h);
    return;
  }
  int chosen = 0;
  if (pNum && pAct) {
    int n = 0;
    if (pNum(ctx, &n) == 0 && n > 0) {
      if (n > 64) n = 64;
      for (int i = 0; i < n; i++) {
        int active = 0;
        if (pAct(ctx, i, &active) == 0 && active) {
          chosen = i;
          break;
        }
      }
    }
  }
  c->hAdl = h;
  c->adl_ready = 1;
  c->adl_ctx = ctx;
  c->adl_adapter = chosen;
  c->pAdlDestroy = pDs;
  c->pAdlTemp = pTmp;
}

static int wm_pawnio_exec_u64(wm_ctx *c, HANDLE hdev, const char *fn, uint64_t in0, uint64_t *out0) {
  if (!c->pPawnExec || !hdev) return 0;
  ULONG64 inp[1] = {(ULONG64)in0};
  ULONG64 outp[1] = {0};
  SIZE_T retsz = 0;
  HRESULT hr = c->pPawnExec(hdev, fn, inp, 1, outp, 1, &retsz);
  if (FAILED(hr) || retsz < 1) return 0;
  *out0 = (uint64_t)outp[0];
  return 1;
}

static int wm_pawnio_try_intel(wm_ctx *c) {
  HANDLE h = NULL;
  if (FAILED(c->pPawnOpen(&h)) || !h) return 0;
  if (FAILED(c->pPawnLoad(h, WM_PAWNIO_INTEL_MSR_BIN, sizeof(WM_PAWNIO_INTEL_MSR_BIN)))) {
    c->pPawnClose(h);
    return 0;
  }
  int tjmax = 100;
  uint64_t v_target = 0;
  if (wm_pawnio_exec_u64(c, h, "ioctl_read_msr", 0x1A2ULL, &v_target)) {
    int tj = (int)((v_target >> 16) & 0xFFULL);
    if (tj >= 60 && tj <= 125) tjmax = tj;
  }
  uint64_t v_test = 0;
  double t_test = 0.0;
  int ok = (wm_pawnio_exec_u64(c, h, "ioctl_read_msr", 0x1B1ULL, &v_test) && wm_decode_intel_dts(v_test, tjmax, &t_test)) ||
           (wm_pawnio_exec_u64(c, h, "ioctl_read_msr", 0x19CULL, &v_test) && wm_decode_intel_dts(v_test, tjmax, &t_test));
  if (!ok) {
    c->pPawnClose(h);
    return 0;
  }
  c->hPawnDev = h;
  c->pawnio_mode = 1;
  c->pawnio_tjmax = tjmax;
  return 1;
}

static int wm_pawnio_try_amd(wm_ctx *c) {
  HANDLE h = NULL;
  if (FAILED(c->pPawnOpen(&h)) || !h) return 0;
  if (FAILED(c->pPawnLoad(h, WM_PAWNIO_AMD_FAM17_BIN, sizeof(WM_PAWNIO_AMD_FAM17_BIN)))) {
    c->pPawnClose(h);
    return 0;
  }
  HANDLE mtx = CreateMutexW(NULL, FALSE, L"Global\\Access_PCI");
  if (!mtx) mtx = OpenMutexW(SYNCHRONIZE, FALSE, L"Global\\Access_PCI");
  int locked = (mtx && WaitForSingleObject(mtx, 50u) == WAIT_OBJECT_0);
  uint64_t v_smn = 0;
  int exec_ok = wm_pawnio_exec_u64(c, h, "ioctl_read_smn", 0x00059800ULL, &v_smn);
  if (locked) ReleaseMutex(mtx);

  double t_test = 0.0;
  if (!exec_ok || !wm_decode_amd_tcon((uint32_t)v_smn, &t_test)) {
    if (mtx) CloseHandle(mtx);
    c->pPawnClose(h);
    return 0;
  }
  c->hPawnDev = h;
  c->hPciMutex = mtx;
  c->pawnio_mode = 2;
  return 1;
}

static void wm_ctx_init_pawnio(wm_ctx *c) {
  char dis[16];
  if (GetEnvironmentVariableA("WIN_HTOP_DISABLE_PAWNIO", dis, sizeof(dis)) > 0 && dis[0] == '1') {
    return;
  }
  char pf[MAX_PATH];
  char pf_path[MAX_PATH + 64];
  pf_path[0] = '\0';
  if (GetEnvironmentVariableA("ProgramFiles", pf, sizeof(pf)) > 0) {
    snprintf(pf_path, sizeof(pf_path), "%s\\PawnIO\\PawnIOLib.dll", pf);
  }
  const char *paths[3] = {
    pf_path[0] ? pf_path : NULL,
    "C:\\Program Files\\PawnIO\\PawnIOLib.dll",
    "PawnIOLib.dll"
  };
  HMODULE h = NULL;
  for (int i = 0; i < 3; i++) {
    if (!paths[i]) continue;
    h = LoadLibraryA(paths[i]);
    if (h) break;
  }
  if (!h) return;

  c->pPawnVersion = (PFN_pawnio_version)(void *)GetProcAddress(h, "pawnio_version");
  c->pPawnOpen = (PFN_pawnio_open)(void *)GetProcAddress(h, "pawnio_open");
  c->pPawnLoad = (PFN_pawnio_load)(void *)GetProcAddress(h, "pawnio_load");
  c->pPawnExec = (PFN_pawnio_execute)(void *)GetProcAddress(h, "pawnio_execute");
  c->pPawnClose = (PFN_pawnio_close)(void *)GetProcAddress(h, "pawnio_close");
  if (!c->pPawnOpen || !c->pPawnLoad || !c->pPawnExec || !c->pPawnClose) {
    FreeLibrary(h);
    return;
  }

  int is_amd = wm_strcasestr_ascii(c->cpu_model, "AMD");
  int ok = is_amd ? (wm_pawnio_try_amd(c) || wm_pawnio_try_intel(c))
                  : (wm_pawnio_try_intel(c) || wm_pawnio_try_amd(c));
  if (!ok) {
    c->pPawnVersion = NULL;
    c->pPawnOpen = NULL;
    c->pPawnLoad = NULL;
    c->pPawnExec = NULL;
    c->pPawnClose = NULL;
    FreeLibrary(h);
    return;
  }
  c->hPawnIO = h;
}

static int wm_poll_pawnio_temp(wm_ctx *c, wm_temp_res *out) {
  if (c->pawnio_mode == 1 && c->hPawnDev) {
    uint64_t val = 0;
    double temp = 0.0;
    if ((wm_pawnio_exec_u64(c, c->hPawnDev, "ioctl_read_msr", 0x1B1ULL, &val) && wm_decode_intel_dts(val, c->pawnio_tjmax, &temp)) ||
        (wm_pawnio_exec_u64(c, c->hPawnDev, "ioctl_read_msr", 0x19CULL, &val) && wm_decode_intel_dts(val, c->pawnio_tjmax, &temp))) {
      out->has_temp = 1;
      out->temp_c = temp;
      out->source = "pawnio-msr";
      out->note = "Intel DTS (PawnIO)";
      return 1;
    }
  } else if (c->pawnio_mode == 2 && c->hPawnDev) {
    int locked = (c->hPciMutex && WaitForSingleObject(c->hPciMutex, 50u) == WAIT_OBJECT_0);
    uint64_t val = 0;
    int ok = wm_pawnio_exec_u64(c, c->hPawnDev, "ioctl_read_smn", 0x00059800ULL, &val);
    if (locked) ReleaseMutex(c->hPciMutex);
    double temp = 0.0;
    if (ok && wm_decode_amd_tcon((uint32_t)val, &temp)) {
      out->has_temp = 1;
      out->temp_c = temp;
      out->source = "pawnio-smu";
      out->note = "AMD Tctl (PawnIO)";
      return 1;
    }
  }
  return 0;
}

static HANDLE wm_pdh_add(wm_ctx *c, HANDLE hq, const wchar_t *path) {
  if (!c->pPdhAddEnglishCounterW || !hq) return NULL;
  HANDLE hc = NULL;
  if (c->pPdhAddEnglishCounterW(hq, path, 0, &hc) != 0) return NULL;
  return hc;
}

static void wm_ctx_ensure_pdh_gpu(wm_ctx *c) {
  if (c->pdh_gpu_added || !c->hPdhMain) return;
  c->hPdhGPUEng = wm_pdh_add(c, c->hPdhMain, L"\\GPU Engine(*)\\Utilization Percentage");
  c->hPdhGPUDed = wm_pdh_add(c, c->hPdhMain, L"\\GPU Adapter Memory(*)\\Dedicated Usage");
  c->hPdhGPUSha = wm_pdh_add(c, c->hPdhMain, L"\\GPU Adapter Memory(*)\\Shared Usage");
  c->pdh_gpu_added = 1;
}

static int wm_ctx_needs_pdh_gpu(const wm_ctx *c) {
  if (c->dxgi_count > 1) return 1;
  for (int i = 0; i < c->dxgi_count; i++) {
    if (c->dxgi_list[i].nvml_idx < 0) return 1;
  }
  return (!c->nvml_ready && c->dxgi_count > 0);
}

static void wm_ctx_init_pdh(wm_ctx *c) {
  if (!c->pPdhOpenQueryW || !c->pPdhCollectQueryData) return;
  if (c->pPdhOpenQueryW(NULL, 0, &c->hPdhMain) == 0 && c->hPdhMain) {
    c->hPdhCPUPerf = wm_pdh_add(c, c->hPdhMain, L"\\Processor Information(_Total)\\% Processor Performance");
    c->hPdhPagefile = wm_pdh_add(c, c->hPdhMain, L"\\Paging File(_Total)\\% Usage");
    if (wm_ctx_needs_pdh_gpu(c)) {
      wm_ctx_ensure_pdh_gpu(c);
    }
  }
  /* Separate PDH query for ACPI thermal zones (2s cadence avoids AML latency spikes) */
  if (c->pPdhOpenQueryW(NULL, 0, &c->hPdhTherm) == 0 && c->hPdhTherm) {
    c->hPdhThermHi = wm_pdh_add(c, c->hPdhTherm, L"\\Thermal Zone Information(*)\\High Precision Temperature");
    if (!c->hPdhThermHi) {
      c->hPdhThermLo = wm_pdh_add(c, c->hPdhTherm, L"\\Thermal Zone Information(*)\\Temperature");
    }
  }
}

static int wm_pdh_read_scalar(wm_ctx *c, HANDLE hc, double *out_v) {
  if (!c->pPdhGetFormattedCounterValue || !hc) return 0;
  WM_PDH_FMT_VALUE val;
  memset(&val, 0, sizeof(val));
  if (c->pPdhGetFormattedCounterValue(hc, WM_PDH_FMT_DOUBLE, NULL, &val) != 0) return 0;
  if (val.CStatus != WM_PDH_CSTATUS_VALID && val.CStatus != WM_PDH_CSTATUS_NEW_DATA) return 0;
  *out_v = val.DoubleValue;
  return 1;
}

typedef struct {
  char name[160];
  double val;
} wm_pdh_item;

static int wm_pdh_read_array(wm_ctx *c, HANDLE hc, wm_pdh_item **items_out) {
  *items_out = NULL;
  if (!c->pPdhGetFormattedCounterArrayW || !hc) return 0;
  DWORD bsz = 0, cnt = 0;
  LONG r = c->pPdhGetFormattedCounterArrayW(hc, WM_PDH_FMT_DOUBLE, &bsz, &cnt, NULL);
  if ((uint32_t)r != WM_PDH_MORE_DATA || bsz == 0 || bsz > 16u * 1024u * 1024u) return 0;
  uint8_t *raw = (uint8_t *)malloc(bsz);
  if (!raw) return 0;
  r = c->pPdhGetFormattedCounterArrayW(hc, WM_PDH_FMT_DOUBLE, &bsz, &cnt, (WM_PDH_FMT_ITEM_W *)(void *)raw);
  if (r != 0 || cnt == 0) {
    free(raw);
    return 0;
  }
  WM_PDH_FMT_ITEM_W *arr = (WM_PDH_FMT_ITEM_W *)(void *)raw;
  wm_pdh_item *out = (wm_pdh_item *)malloc((size_t)cnt * sizeof(wm_pdh_item));
  if (!out) {
    free(raw);
    return 0;
  }
  int n = 0;
  for (DWORD i = 0; i < cnt; i++) {
    if (arr[i].FmtValue.CStatus != WM_PDH_CSTATUS_VALID && arr[i].FmtValue.CStatus != WM_PDH_CSTATUS_NEW_DATA) continue;
    wm_wide_to_utf8(arr[i].szName, -1, out[n].name, sizeof(out[n].name));
    out[n].val = arr[i].FmtValue.DoubleValue;
    n++;
  }
  free(raw);
  *items_out = out;
  return n;
}

/* --- Read Live Hardware Metrics --- */

static int wm_read_cpu_perf(wm_ctx *c, WM_SYS_PROC_PERF_INFO **buf_io, int *cap_io) {
  if (!c->pNtQuerySystemInformation) return 0;
  int cap = *cap_io;
  if (cap < c->logical_cores) cap = c->logical_cores;
  if (cap < 16) cap = 16;
  for (int attempt = 0; attempt < 4; attempt++) {
    if (*cap_io < cap || !*buf_io) {
      WM_SYS_PROC_PERF_INFO *nb = (WM_SYS_PROC_PERF_INFO *)realloc(*buf_io, (size_t)cap * sizeof(WM_SYS_PROC_PERF_INFO));
      if (!nb) return 0;
      *buf_io = nb;
      *cap_io = cap;
    }
    uint32_t ret_len = 0;
    uint32_t bsz = (uint32_t)((size_t)cap * sizeof(WM_SYS_PROC_PERF_INFO));
    LONG st = c->pNtQuerySystemInformation(WM_SYS_PROC_PERF, *buf_io, bsz, &ret_len);
    if (st == 0) {
      int cnt = (int)(ret_len / (uint32_t)sizeof(WM_SYS_PROC_PERF_INFO));
      return cnt > cap ? cap : cnt;
    }
    if ((uint32_t)st == WM_STATUS_INFO_LENGTH_MISMATCH) {
      cap *= 2;
      if (cap > 512) return 0;
      continue;
    }
    return 0;
  }
  return 0;
}

static void wm_read_boot_and_time(wm_ctx *c, char *local_time_out, char *tz_label_out,
                                  int64_t *ts_ms_out, double *uptime_sec_out) {
  FILETIME ft_utc, ft_loc;
  GetSystemTimeAsFileTime(&ft_utc);
  FileTimeToLocalFileTime(&ft_utc, &ft_loc);
  ULARGE_INTEGER u_utc, u_loc;
  u_utc.LowPart = ft_utc.dwLowDateTime;
  u_utc.HighPart = ft_utc.dwHighDateTime;
  u_loc.LowPart = ft_loc.dwLowDateTime;
  u_loc.HighPart = ft_loc.dwHighDateTime;

  *ts_ms_out = (u_utc.QuadPart > WM_FILETIME_UNIX_EPOCH)
                   ? (int64_t)((u_utc.QuadPart - WM_FILETIME_UNIX_EPOCH) / 10000ULL)
                   : 0;

  SYSTEMTIME st_loc;
  FileTimeToSystemTime(&ft_loc, &st_loc);
  snprintf(local_time_out, 32, "%04u-%02u-%02u %02u:%02u:%02u",
           st_loc.wYear, st_loc.wMonth, st_loc.wDay,
           st_loc.wHour, st_loc.wMinute, st_loc.wSecond);

  int64_t tz_diff_sec = (int64_t)(u_loc.QuadPart - u_utc.QuadPart) / 10000000LL;
  char sign = '+';
  if (tz_diff_sec < 0) {
    sign = '-';
    tz_diff_sec = -tz_diff_sec;
  }
  int tz_h = (int)(tz_diff_sec / 3600LL);
  int tz_m = (int)((tz_diff_sec % 3600LL) / 60LL);
  snprintf(tz_label_out, 16, "UTC%c%02d:%02d", sign, tz_h, tz_m);

  ULONGLONG tick_ms = GetTickCount64();
  *uptime_sec_out = (double)tick_ms / 1000.0;

  if (c->pNtQuerySystemInformation) {
    WM_SYS_TIMEOFDAY_INFO tod;
    memset(&tod, 0, sizeof(tod));
    uint32_t rl = 0;
    if (c->pNtQuerySystemInformation(WM_SYS_TIMEOFDAY, &tod, sizeof(tod), &rl) == 0 &&
        (uint64_t)tod.BootTime > WM_FILETIME_UNIX_EPOCH) {
      ULARGE_INTEGER ub;
      ub.QuadPart = (uint64_t)tod.BootTime;
      FILETIME fbu, fbl;
      fbu.dwLowDateTime = ub.LowPart;
      fbu.dwHighDateTime = ub.HighPart;
      FileTimeToLocalFileTime(&fbu, &fbl);
      SYSTEMTIME stb;
      FileTimeToSystemTime(&fbl, &stb);
      snprintf(c->boot_time, sizeof(c->boot_time), "%04u-%02u-%02u %02u:%02u:%02u",
               stb.wYear, stb.wMonth, stb.wDay, stb.wHour, stb.wMinute, stb.wSecond);
      return;
    }
  }
  if (c->boot_time[0] == '\0') {
    ULARGE_INTEGER ub;
    ub.QuadPart = u_loc.QuadPart > tick_ms * 10000ULL ? u_loc.QuadPart - tick_ms * 10000ULL : u_loc.QuadPart;
    FILETIME fbl;
    fbl.dwLowDateTime = ub.LowPart;
    fbl.dwHighDateTime = ub.HighPart;
    SYSTEMTIME stb;
    FileTimeToSystemTime(&fbl, &stb);
    snprintf(c->boot_time, sizeof(c->boot_time), "%04u-%02u-%02u %02u:%02u:%02u",
             stb.wYear, stb.wMonth, stb.wDay, stb.wHour, stb.wMinute, stb.wSecond);
  }
}

typedef struct {
  double used_mb, avail_mb, total_mb, pct;
  double commit_used_mb, commit_limit_mb, swap_used_mb, swap_total_mb, cache_mb;
  uint32_t proc_count, thread_count, handle_count;
} wm_mem_info;

static wm_mem_info wm_read_memory(wm_ctx *c, double pdh_pf_pct, int has_pdh_pf) {
  wm_mem_info out;
  memset(&out, 0, sizeof(out));

  MEMORYSTATUSEX ms;
  memset(&ms, 0, sizeof(ms));
  ms.dwLength = sizeof(ms);
  GlobalMemoryStatusEx(&ms);

  out.total_mb = (double)ms.ullTotalPhys / WM_MIB;
  out.avail_mb = (double)ms.ullAvailPhys / WM_MIB;
  out.used_mb = (ms.ullTotalPhys >= ms.ullAvailPhys) ? (double)(ms.ullTotalPhys - ms.ullAvailPhys) / WM_MIB : 0.0;
  out.pct = (out.total_mb > 0.0) ? wm_clamp(out.used_mb / out.total_mb * 100.0, 0.0, 100.0) : 0.0;

  WM_PERFORMANCE_INFO pi;
  memset(&pi, 0, sizeof(pi));
  pi.cb = sizeof(pi);
  if (c->pGetPerformanceInfo && c->pGetPerformanceInfo(&pi, pi.cb) && pi.PageSize > 0) {
    double page_mb = (double)pi.PageSize / WM_MIB;
    out.commit_used_mb = (double)pi.CommitTotal * page_mb;
    out.commit_limit_mb = (double)pi.CommitLimit * page_mb;
    out.cache_mb = (double)pi.SystemCache * page_mb;
    out.proc_count = pi.ProcessCount;
    out.thread_count = pi.ThreadCount;
    out.handle_count = pi.HandleCount;
    if (pi.CommitLimit > pi.PhysicalTotal) {
      out.swap_total_mb = (double)(pi.CommitLimit - pi.PhysicalTotal) * page_mb;
    }
    if (has_pdh_pf && out.swap_total_mb > 0.0) {
      out.swap_used_mb = wm_clamp(pdh_pf_pct, 0.0, 100.0) / 100.0 * out.swap_total_mb;
    } else if (out.swap_total_mb > 0.0) {
      out.swap_used_mb = wm_clamp(out.commit_used_mb - out.total_mb, 0.0, out.swap_total_mb);
    }
  } else {
    if (ms.ullTotalPageFile > ms.ullTotalPhys) {
      out.swap_total_mb = (double)(ms.ullTotalPageFile - ms.ullTotalPhys) / WM_MIB;
    }
    out.commit_limit_mb = (double)ms.ullTotalPageFile / WM_MIB;
    if (ms.ullTotalPageFile >= ms.ullAvailPageFile) {
      out.commit_used_mb = (double)(ms.ullTotalPageFile - ms.ullAvailPageFile) / WM_MIB;
    }
    if (out.swap_total_mb > 0.0) {
      out.swap_used_mb = wm_clamp(out.commit_used_mb - out.total_mb, 0.0, out.swap_total_mb);
    }
  }
  return out;
}

static int wm_read_net_interfaces(wm_ctx *c, wm_net_if *out, int cap) {
  if (!c->pGetIfTable2 || !c->pFreeMibTable) return 0;
  void *tbl = NULL;
  if (c->pGetIfTable2(&tbl) != 0 || !tbl) return 0;

  uint32_t num = *(uint32_t *)tbl;
  const uint8_t *base = (const uint8_t *)tbl + 8;
  int n = 0;
  for (uint32_t i = 0; i < num && n < cap; i++) {
    const WM_MIB_IF_ROW2 *row = (const WM_MIB_IF_ROW2 *)(const void *)(base + (size_t)i * sizeof(WM_MIB_IF_ROW2));
    uint8_t fl = row->InterfaceAndOperStatusFlags;
    int oper_up = (row->OperStatus == WM_IF_OPER_UP);
    int is_filter = (fl & 0x02u) != 0;
    if (!oper_up || is_filter || row->Type == WM_IF_TYPE_LOOPBACK) continue;

    wm_net_if *dst = &out[n++];
    memset(dst, 0, sizeof(*dst));
    dst->if_index = row->InterfaceIndex;
    wm_wide_to_utf8(row->Alias, -1, dst->alias, sizeof(dst->alias));
    wm_wide_to_utf8(row->Description, -1, dst->desc, sizeof(dst->desc));
    dst->if_type = row->Type;
    dst->phys_med = row->PhysicalMediumType;
    dst->hardware = (fl & 0x01u) != 0;
    dst->filter = 0;
    dst->connector = (fl & 0x04u) != 0;
    dst->oper_up = 1;
    uint64_t lmbps = row->TransmitLinkSpeed / 1000000ULL;
    if (lmbps == 0 && row->ReceiveLinkSpeed > 0) lmbps = row->ReceiveLinkSpeed / 1000000ULL;
    dst->link_mbps = lmbps;
    dst->in_octets = row->InOctets;
    dst->out_octets = row->OutOctets;
  }
  c->pFreeMibTable(tbl);
  return n;
}

static int wm_sockaddr_ipv4(const void *sa, char *out, size_t cap) {
  if (!sa || !out || cap < 16) return 0;
  const uint8_t *b = (const uint8_t *)sa;
  uint16_t fam = (uint16_t)b[0] | ((uint16_t)b[1] << 8);
  if (fam != WM_AF_INET) return 0;
  snprintf(out, cap, "%u.%u.%u.%u", b[4], b[5], b[6], b[7]);
  return 1;
}

static wm_ip_info wm_read_primary_ip(wm_ctx *c, const wm_net_if *rows, int nrows) {
  wm_ip_info fb;
  memset(&fb, 0, sizeof(fb));
  strcpy(fb.ipv4, "N/A");
  if (!c->pGetAdaptersAddresses) return fb;

  ULONG flags = WM_GAA_INCLUDE_GATEWAYS | WM_GAA_SKIP_ANYCAST | WM_GAA_SKIP_MULTICAST | WM_GAA_SKIP_DNS_SERVER;
  ULONG bsz = 32768u;
  uint8_t *buf = NULL;
  int ok = 0;
  for (int attempt = 0; attempt < 3; attempt++) {
    free(buf);
    buf = (uint8_t *)malloc(bsz);
    if (!buf) return fb;
    ULONG r = c->pGetAdaptersAddresses(WM_AF_INET, flags, NULL, buf, &bsz);
    if (r == 0) {
      ok = 1;
      break;
    }
    if (r == ERROR_BUFFER_OVERFLOW && bsz > 0 && bsz <= 4u * 1024u * 1024u) {
      continue;
    }
    break;
  }
  if (!ok || !buf) {
    free(buf);
    return fb;
  }

  wm_ip_cand cands[64];
  int nc = 0;
  for (const WM_IP_ADAPTER *a = (const WM_IP_ADAPTER *)(const void *)buf; a != NULL; a = a->Next) {
    if (a->OperStatus != WM_IF_OPER_UP || a->IfType == WM_IF_TYPE_LOOPBACK) continue;
    char gw[32];
    gw[0] = '\0';
    for (const WM_IP_GATEWAY *g = a->FirstGatewayAddress; g != NULL; g = g->Next) {
      char ip[32];
      if (wm_sockaddr_ipv4(g->Address.lpSockaddr, ip, sizeof(ip)) && strcmp(ip, "0.0.0.0") != 0) {
        strcpy(gw, ip);
        break;
      }
    }
    int hw = 0, conn = 0;
    uint32_t pmed = 0;
    for (int i = 0; i < nrows; i++) {
      if (rows[i].if_index == a->IfIndex) {
        hw = rows[i].hardware;
        conn = rows[i].connector;
        pmed = rows[i].phys_med;
        break;
      }
    }
    char friendly[160], desc[160];
    wm_wide_to_utf8(a->FriendlyName, -1, friendly, sizeof(friendly));
    wm_wide_to_utf8(a->Description, -1, desc, sizeof(desc));

    for (const WM_IP_UNICAST *u = a->FirstUnicastAddress; u != NULL && nc < 64; u = u->Next) {
      char ip[32];
      if (!wm_sockaddr_ipv4(u->Address.lpSockaddr, ip, sizeof(ip))) continue;
      if (strcmp(ip, "127.0.0.1") == 0 || strncmp(ip, "169.254.", 8) == 0) continue;
      wm_ip_cand *dst = &cands[nc++];
      memset(dst, 0, sizeof(*dst));
      dst->if_index = a->IfIndex;
      strncpy(dst->iface, friendly, sizeof(dst->iface) - 1);
      strncpy(dst->desc, desc, sizeof(dst->desc) - 1);
      strcpy(dst->ipv4, ip);
      strcpy(dst->gateway, gw);
      dst->if_type = a->IfType;
      dst->phys_med = pmed;
      dst->metric = a->Ipv4Metric;
      dst->hardware = hw;
      dst->connector = conn;
    }
  }
  free(buf);
  return wm_select_primary_ip(cands, nc);
}

/* --- Process Table --- */

static int wm_cmp_proc_prev(const void *a, const void *b) {
  uint32_t pa = ((const wm_proc_prev *)a)->pid;
  uint32_t pb = ((const wm_proc_prev *)b)->pid;
  return (pa > pb) - (pa < pb);
}

static int wm_cmp_proc_out(const void *a, const void *b) {
  const wm_proc_out *pa = (const wm_proc_out *)a;
  const wm_proc_out *pb = (const wm_proc_out *)b;
  if (pa->cpu_pct != pb->cpu_pct) return (pa->cpu_pct < pb->cpu_pct) ? 1 : -1;
  if (pa->mem_mb != pb->mem_mb) return (pa->mem_mb < pb->mem_mb) ? 1 : -1;
  return (pa->pid > pb->pid) - (pa->pid < pb->pid);
}

static int wm_find_prev_proc_cpu(const wm_proc_prev *arr, int n, uint32_t pid, int64_t *cpu_out) {
  int lo = 0, hi = n - 1;
  while (lo <= hi) {
    int mid = lo + (hi - lo) / 2;
    if (arr[mid].pid == pid) {
      *cpu_out = arr[mid].cpu_100ns;
      return 1;
    }
    if (arr[mid].pid < pid) lo = mid + 1;
    else hi = mid - 1;
  }
  return 0;
}

static int wm_read_processes(wm_ctx *c, double dt_sec, double total_phys_mb,
                             int emit_out, int *out_n, uint32_t *total_procs_seen, int *has_hwmon_out) {
  *out_n = 0;
  *total_procs_seen = 0;
  *has_hwmon_out = 0;
  if (!c->pNtQuerySystemInformation) return 0;

  if (!c->proc_buf) {
    c->proc_buf_cap = 512u * 1024u;
    c->proc_buf = (uint8_t *)malloc(c->proc_buf_cap);
    if (!c->proc_buf) { c->proc_buf_cap = 0; return 0; }
  }
  for (;;) {
    uint32_t rl = 0;
    LONG st = c->pNtQuerySystemInformation(WM_SYS_PROCESS, c->proc_buf, (uint32_t)c->proc_buf_cap, &rl);
    if (st == 0) break;
    if ((uint32_t)st == WM_STATUS_INFO_LENGTH_MISMATCH) {
      size_t nsz = c->proc_buf_cap * 2u;
      if ((size_t)rl + 65536u > nsz) nsz = (size_t)rl + 65536u;
      if (nsz > 64u * 1024u * 1024u) return 0;
      uint8_t *nb = (uint8_t *)realloc(c->proc_buf, nsz);
      if (!nb) return 0;
      c->proc_buf = nb;
      c->proc_buf_cap = nsz;
      continue;
    }
    return 0;
  }

  wm_proc_prev *next_prev = NULL;
  int next_prev_cap = c->prev_procs_cap > 256 ? c->prev_procs_cap : 512;
  next_prev = (wm_proc_prev *)malloc((size_t)next_prev_cap * sizeof(wm_proc_prev));
  if (!next_prev) return 0;
  int next_prev_n = 0;

  int on = 0;
  double elapsed_100ns = dt_sec * 1e7;
  int lcores = c->logical_cores > 0 ? c->logical_cores : 1;

  size_t off = 0;
  while (off + sizeof(WM_SYS_PROCESS_INFO) <= c->proc_buf_cap) {
    const WM_SYS_PROCESS_INFO *p = (const WM_SYS_PROCESS_INFO *)(const void *)(c->proc_buf + off);
    uint32_t pid = (uint32_t)p->UniqueProcessId;
    (*total_procs_seen)++;

    char name[128];
    if (pid == 0) {
      strcpy(name, "System Idle Process");
    } else if (p->ImageName.Buffer && p->ImageName.Length > 0) {
      int wlen = (int)(p->ImageName.Length / 2u);
      if (wlen > 255) wlen = 255;
      wm_wide_to_utf8(p->ImageName.Buffer, wlen, name, sizeof(name));
      if (name[0] == '\0') strcpy(name, "System");
    } else {
      strcpy(name, "System");
    }

    if (!*has_hwmon_out &&
        (wm_strcasecmp_ascii(name, "LibreHardwareMonitor.exe") == 0 ||
         wm_strcasecmp_ascii(name, "OpenHardwareMonitor.exe") == 0)) {
      *has_hwmon_out = 1;
    }

    int64_t cpu100 = p->KernelTime + p->UserTime;
    if (next_prev_n >= next_prev_cap) {
      int nc = next_prev_cap * 2;
      wm_proc_prev *np = (wm_proc_prev *)realloc(next_prev, (size_t)nc * sizeof(wm_proc_prev));
      if (!np) break;
      next_prev = np;
      next_prev_cap = nc;
    }
    next_prev[next_prev_n].pid = pid;
    next_prev[next_prev_n].cpu_100ns = cpu100;
    next_prev_n++;

    if (emit_out && pid != 0) {
      char state = 'S';
      uint32_t nthr = p->NumberOfThreads;
      if (nthr > 0) {
        int any_run = 0, all_susp = 1;
        size_t max_end = c->proc_buf_cap;
        if (p->NextEntryOffset > 0 && off + (size_t)p->NextEntryOffset < max_end) {
          max_end = off + (size_t)p->NextEntryOffset;
        }
        for (uint32_t t = 0; t < nthr; t++) {
          size_t toff = off + sizeof(WM_SYS_PROCESS_INFO) + (size_t)t * sizeof(WM_SYS_THREAD_INFO);
          if (toff + sizeof(WM_SYS_THREAD_INFO) > max_end) {
            all_susp = 0;
            break;
          }
          const WM_SYS_THREAD_INFO *th = (const WM_SYS_THREAD_INFO *)(const void *)(c->proc_buf + toff);
          if (th->ThreadState == 1u || th->ThreadState == 2u || th->ThreadState == 3u) {
            any_run = 1;
            all_susp = 0;
            break;
          }
          if (!(th->ThreadState == 5u && th->WaitReason == 5u)) {
            all_susp = 0;
          }
        }
        if (any_run) state = 'R';
        else if (all_susp) state = 'T';
      }

      if (on >= c->out_procs_cap) {
        int nc = c->out_procs_cap ? c->out_procs_cap * 2 : 512;
        wm_proc_out *no = (wm_proc_out *)realloc(c->out_procs, (size_t)nc * sizeof(wm_proc_out));
        if (!no) break;
        c->out_procs = no;
        c->out_procs_cap = nc;
      }

      double cpu_pct = 0.0;
      int64_t old_cpu = 0;
      if (elapsed_100ns > 0.0 && wm_find_prev_proc_cpu(c->prev_procs, c->prev_procs_n, pid, &old_cpu) && cpu100 >= old_cpu) {
        cpu_pct = wm_clamp((double)(cpu100 - old_cpu) / elapsed_100ns * 100.0 / (double)lcores, 0.0, 100.0);
      }
      double mem_mb = (double)p->WorkingSetSize / WM_MIB;
      double priv_mb = p->WorkingSetPrivateSize > 0 ? (double)p->WorkingSetPrivateSize / WM_MIB : 0.0;
      double mem_pct = total_phys_mb > 0.0 ? wm_clamp(mem_mb / total_phys_mb * 100.0, 0.0, 100.0) : 0.0;

      wm_proc_out *dst = &c->out_procs[on++];
      dst->pid = pid;
      strncpy(dst->name, name, sizeof(dst->name) - 1);
      dst->name[sizeof(dst->name) - 1] = '\0';
      dst->cpu_pct = round(cpu_pct * 10.0) / 10.0;
      dst->mem_mb = round(mem_mb * 10.0) / 10.0;
      dst->priv_mb = round(priv_mb * 10.0) / 10.0;
      dst->mem_pct = round(mem_pct * 10.0) / 10.0;
      dst->threads = nthr;
      dst->state = state;
    }

    if (p->NextEntryOffset == 0) break;
    off += (size_t)p->NextEntryOffset;
  }

  qsort(next_prev, (size_t)next_prev_n, sizeof(wm_proc_prev), wm_cmp_proc_prev);
  free(c->prev_procs);
  c->prev_procs = next_prev;
  c->prev_procs_n = next_prev_n;
  c->prev_procs_cap = next_prev_cap;

  if (emit_out && on > 0) {
    qsort(c->out_procs, (size_t)on, sizeof(wm_proc_out), wm_cmp_proc_out);
    if (on > c->max_procs) on = c->max_procs;
    *out_n = on;
  }
  return 1;
}

/* --- CPU Temperature Orchestration (Tier 1 Shm -> Tier 2 LHM -> Tier 3 PDH ACPI -> Tier 4 None) --- */

static uint8_t *wm_read_shm(const wchar_t *name, size_t max_bytes, size_t *out_len) {
  *out_len = 0;
  HANDLE h = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
  if (!h) return NULL;
  void *view = MapViewOfFile(h, FILE_MAP_READ, 0, 0, 0);
  if (!view) {
    CloseHandle(h);
    return NULL;
  }
  MEMORY_BASIC_INFORMATION mbi;
  memset(&mbi, 0, sizeof(mbi));
  size_t rsz = VirtualQuery(view, &mbi, sizeof(mbi)) ? mbi.RegionSize : 0;
  if (rsz == 0) {
    UnmapViewOfFile(view);
    CloseHandle(h);
    return NULL;
  }
  if (max_bytes > 0 && rsz > max_bytes) rsz = max_bytes;
  uint8_t *dst = (uint8_t *)malloc(rsz);
  if (dst) {
    memcpy(dst, view, rsz);
    *out_len = rsz;
  }
  UnmapViewOfFile(view);
  CloseHandle(h);
  return dst;
}

static int wm_probe_shm_temp(wm_temp_res *out) {
  size_t len = 0;
  uint8_t *b = wm_read_shm(L"Global\\HWiNFO_SENS_SM2", 4u * 1024u * 1024u, &len);
  if (b) {
    double t = 0.0;
    int ok = wm_parse_hwinfo(b, len, &t);
    free(b);
    if (ok) { out->has_temp = 1; out->temp_c = t; out->source = "hwinfo"; out->note = "HWiNFO shared memory"; return 1; }
  }
  static const wchar_t *const ct_names[2] = {L"CoreTempMappingObject", L"Global\\CoreTempMappingObject"};
  for (int i = 0; i < 2; i++) {
    b = wm_read_shm(ct_names[i], 8192u, &len);
    if (b) {
      double t = 0.0;
      int ok = wm_parse_coretemp(b, len, &t);
      free(b);
      if (ok) { out->has_temp = 1; out->temp_c = t; out->source = "coretemp"; out->note = "Core Temp shared memory"; return 1; }
    }
  }
  static const wchar_t *const ab_names[2] = {L"MAHMSharedMemory", L"Global\\MAHMSharedMemory"};
  for (int i = 0; i < 2; i++) {
    b = wm_read_shm(ab_names[i], 1024u * 1024u, &len);
    if (b) {
      double t = 0.0;
      int ok = wm_parse_afterburner(b, len, &t);
      free(b);
      if (ok) { out->has_temp = 1; out->temp_c = t; out->source = "afterburner"; out->note = "MSI Afterburner shared memory"; return 1; }
    }
  }
  static const wchar_t *const ai_names[2] = {L"AIDA64_SensorValues", L"Global\\AIDA64_SensorValues"};
  for (int i = 0; i < 2; i++) {
    b = wm_read_shm(ai_names[i], 512u * 1024u, &len);
    if (b) {
      double t = 0.0;
      int ok = wm_parse_aida64(b, len, &t);
      free(b);
      if (ok) { out->has_temp = 1; out->temp_c = t; out->source = "aida64"; out->note = "AIDA64 shared memory"; return 1; }
    }
  }
  return 0;
}

static void wm_fetch_lhm_http(wm_ctx *c) {
  c->lhm_has_cpu = 0;
  c->lhm_has_gpu = 0;
  if (!c->hWs2) c->hWs2 = LoadLibraryA("ws2_32.dll");
  if (!c->hWs2) return;
  PFN_WSAStartup pWsaStart = (PFN_WSAStartup)(void *)GetProcAddress(c->hWs2, "WSAStartup");
  PFN_WSACleanup pWsaClean = (PFN_WSACleanup)(void *)GetProcAddress(c->hWs2, "WSACleanup");
  PFN_socket pSocket = (PFN_socket)(void *)GetProcAddress(c->hWs2, "socket");
  PFN_ioctlsocket pIoctl = (PFN_ioctlsocket)(void *)GetProcAddress(c->hWs2, "ioctlsocket");
  PFN_connect pConnect = (PFN_connect)(void *)GetProcAddress(c->hWs2, "connect");
  PFN_select pSelect = (PFN_select)(void *)GetProcAddress(c->hWs2, "select");
  PFN_send pSend = (PFN_send)(void *)GetProcAddress(c->hWs2, "send");
  PFN_recv pRecv = (PFN_recv)(void *)GetProcAddress(c->hWs2, "recv");
  PFN_closesocket pClose = (PFN_closesocket)(void *)GetProcAddress(c->hWs2, "closesocket");
  if (!pWsaStart || !pWsaClean || !pSocket || !pIoctl || !pConnect || !pSelect || !pSend || !pRecv || !pClose) return;

  WM_WSADATA wsa;
  if (pWsaStart(0x0202, &wsa) != 0) return;
  WM_SOCKET s = pSocket(2, 1, 6); /* AF_INET, SOCK_STREAM, IPPROTO_TCP */
  if (s != WM_INVALID_SOCKET) {
    unsigned long nb = 1;
    pIoctl(s, (long)0x8004667Eu /* FIONBIO */, &nb);
    WM_SOCKADDR_IN addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = 2;
    addr.sin_port = (uint16_t)(((8085u & 0xFFu) << 8) | ((8085u >> 8) & 0xFFu));
    addr.sin_addr = 0x0100007Fu; /* 127.0.0.1 network byte order */
    pConnect(s, &addr, sizeof(addr));

    WM_FD_SET wfds;
    wfds.fd_count = 1;
    wfds.fd_array[0] = s;
    WM_TIMEVAL tv = {0, 250000};
    if (pSelect(0, NULL, &wfds, NULL, &tv) > 0) {
      const char *req = "GET /data.json HTTP/1.0\r\nHost: 127.0.0.1:8085\r\nConnection: close\r\n\r\n";
      pSend(s, req, (int)strlen(req), 0);
      size_t cap = 512u * 1024u, total = 0;
      char *buf = (char *)malloc(cap);
      if (buf) {
        ULONGLONG deadline = GetTickCount64() + 250ULL;
        while (total + 1 < cap && GetTickCount64() < deadline) {
          WM_FD_SET rfds;
          rfds.fd_count = 1;
          rfds.fd_array[0] = s;
          WM_TIMEVAL rtv = {0, 50000};
          if (pSelect(0, &rfds, NULL, NULL, &rtv) <= 0) break;
          int got = pRecv(s, buf + total, (int)(cap - 1 - total), 0);
          if (got <= 0) break;
          total += (size_t)got;
        }
        buf[total] = '\0';
        const char *body = strstr(buf, "\r\n\r\n");
        if (body && (strncmp(buf, "HTTP/1.0 200", 12) == 0 || strncmp(buf, "HTTP/1.1 200", 12) == 0)) {
          body += 4;
          wm_parse_lhm_json(body, total - (size_t)(body - buf), &c->lhm_has_cpu, &c->lhm_cpu_c, &c->lhm_has_gpu, &c->lhm_gpu_c);
        }
        free(buf);
      }
    }
    pClose(s);
  }
  pWsaClean();
}

static wm_temp_res wm_poll_cpu_temp(wm_ctx *c, int has_hwmon_proc, ULONGLONG now_ms) {
  wm_temp_res res;
  memset(&res, 0, sizeof(res));

  /* Tier 0: Direct PawnIO signed driver (<0.1 ms, real Intel DTS / AMD Tctl die temp) */
  if (wm_poll_pawnio_temp(c, &res)) {
    return res;
  }

  /* Tier 1: Shared memory (<0.05 ms; re-probe every 2s when inactive) */
  if (c->shm_active || c->last_shm_ms == 0 || (now_ms - c->last_shm_ms) >= 2000ULL) {
    c->last_shm_ms = now_ms;
    if (wm_probe_shm_temp(&res)) {
      c->shm_active = 1;
      return res;
    }
    c->shm_active = 0;
  }

  /* Tier 2: LHM/OHM HTTP JSON (only when process is present, cached 2s) */
  if (has_hwmon_proc) {
    if (c->last_lhm_ms == 0 || (now_ms - c->last_lhm_ms) >= 2000ULL) {
      c->last_lhm_ms = now_ms;
      wm_fetch_lhm_http(c);
    }
    if (c->lhm_has_cpu) {
      res.has_temp = 1;
      res.temp_c = c->lhm_cpu_c;
      res.source = "lhm-http";
      res.note = "LibreHardwareMonitor HTTP";
      return res;
    }
  } else {
    c->lhm_has_cpu = 0;
    c->lhm_has_gpu = 0;
  }

  /* Tier 3: Separate PDH ACPI thermal query (2s cadence) + static-stub filter */
  if (c->hPdhTherm && (c->hPdhThermHi || c->hPdhThermLo) && c->pPdhCollectQueryData) {
    if (!c->has_cached_acpi || (now_ms - c->last_acpi_ms) >= 2000ULL) {
      c->last_acpi_ms = now_ms;
      if (c->pPdhCollectQueryData(c->hPdhTherm) == 0) {
        c->pdh_therm_count++;
        wm_acpi_reading rd[32];
        int nrd = 0;
        wm_pdh_item *items = NULL;
        int ni = c->hPdhThermHi ? wm_pdh_read_array(c, c->hPdhThermHi, &items) : 0;
        if (ni > 0 && items) {
          for (int i = 0; i < ni && nrd < 32; i++) {
            if (items[i].val <= 0.0) continue;
            strncpy(rd[nrd].name, items[i].name, sizeof(rd[nrd].name) - 1);
            rd[nrd].name[sizeof(rd[nrd].name) - 1] = '\0';
            rd[nrd].temp_c = items[i].val / 10.0 - 273.15;
            nrd++;
          }
          free(items);
        } else {
          free(items);
          items = NULL;
          ni = c->hPdhThermLo ? wm_pdh_read_array(c, c->hPdhThermLo, &items) : 0;
          for (int i = 0; i < ni && nrd < 32; i++) {
            if (items[i].val <= 0.0) continue;
            strncpy(rd[nrd].name, items[i].name, sizeof(rd[nrd].name) - 1);
            rd[nrd].name[sizeof(rd[nrd].name) - 1] = '\0';
            rd[nrd].temp_c = items[i].val - 273.15;
            nrd++;
          }
          free(items);
        }
        if (wm_acpi_filter_eval(&c->acpi_filter, rd, nrd, &c->cached_acpi)) {
          c->has_cached_acpi = 1;
        } else {
          c->has_cached_acpi = 0;
        }
      }
    }
    if (c->has_cached_acpi) {
      return c->cached_acpi;
    }
  }

  /* Tier 4: Honest none */
  res.has_temp = 0;
  res.temp_c = 0.0;
  res.source = "none";
  res.note = "No CPU temp sensor exposed (install PawnIO or run HWiNFO/LHM)";
  return res;
}

/* --- Multi-GPU Poll (All DXGI Hardware Adapters: NVML + Per-LUID PDH + Shared VRAM + ADL2/LHM) --- */

typedef struct {
  int available;
  char name[160];
  char vendor[16];
  char source[16];
  int has_util; double util_pct;
  int has_temp; double temp_c;
  int has_vram_used; double vram_used_mb;
  int has_vram_tot; double vram_tot_mb;
  int has_power; double power_w;
  int has_fan; double fan_pct;
} wm_gpu_info;

typedef struct {
  int index;
  char name[160];
  char vendor[16];
  char kind[16];
  char source[16];
  int has_util; double util_pct;
  int has_temp; double temp_c;
  int has_vram_used; double vram_used_mb;
  int has_vram_tot; double vram_tot_mb;
  int shared_vram;
  int has_power; double power_w;
  int has_fan; double fan_pct;
} wm_gpu_device;

static void wm_select_primary_gpu(const wm_gpu_device *gpus, int n, wm_gpu_info *out) {
  memset(out, 0, sizeof(*out));
  if (!gpus || n <= 0) {
    out->available = 0;
    strcpy(out->name, "N/A");
    strcpy(out->vendor, "unknown");
    strcpy(out->source, "none");
    return;
  }
  /* Prefer discrete GPU if active > 5%, else highest usage_pct, else gpus[0]. */
  int pick = -1;
  double best_disc = 5.0;
  for (int i = 0; i < n; i++) {
    if (strcmp(gpus[i].kind, "discrete") == 0 && gpus[i].has_util && gpus[i].util_pct > best_disc) {
      best_disc = gpus[i].util_pct;
      pick = i;
    }
  }
  if (pick < 0) {
    double best_any = 0.0;
    for (int i = 0; i < n; i++) {
      if (gpus[i].has_util && gpus[i].util_pct > best_any) {
        best_any = gpus[i].util_pct;
        pick = i;
      }
    }
  }
  if (pick < 0) pick = 0;

  const wm_gpu_device *g = &gpus[pick];
  out->available = 1;
  strncpy(out->name, g->name, sizeof(out->name) - 1);
  strncpy(out->vendor, g->vendor, sizeof(out->vendor) - 1);
  strncpy(out->source, g->source, sizeof(out->source) - 1);
  out->has_util = g->has_util; out->util_pct = g->util_pct;
  out->has_temp = g->has_temp; out->temp_c = g->temp_c;
  out->has_vram_used = g->has_vram_used; out->vram_used_mb = g->vram_used_mb;
  out->has_vram_tot = g->has_vram_tot; out->vram_tot_mb = g->vram_tot_mb;
  out->has_power = g->has_power; out->power_w = g->power_w;
  out->has_fan = g->has_fan; out->fan_pct = g->fan_pct;
}

static void wm_compute_pdh_vram(const wm_dxgi_adapter *ad, int has_ded, double ded_used,
                                int has_sha, double sha_used, wm_gpu_device *g) {
  int is_igpu = (strcmp(ad->kind, "integrated") == 0) || (ad->dedicated_mb < 512.0);
  if (is_igpu && (ad->shared_mb > 0.0 || has_sha)) {
    g->shared_vram = 1;
    double tot = ad->dedicated_mb + ad->shared_mb;
    if (tot > 0.0) {
      g->has_vram_tot = 1;
      g->vram_tot_mb = tot;
    }
    if (has_ded || has_sha) {
      g->has_vram_used = 1;
      g->vram_used_mb = (has_ded ? ded_used : 0.0) + (has_sha ? sha_used : 0.0);
    }
  } else {
    g->shared_vram = 0;
    if (ad->dedicated_mb > 0.0) {
      g->has_vram_tot = 1;
      g->vram_tot_mb = ad->dedicated_mb;
    }
    if (has_ded) {
      g->has_vram_used = 1;
      g->vram_used_mb = ded_used;
    }
  }
}

static int wm_pdh_gpu_util_for_luid(const wm_pdh_item *engs, int neng, const char *luid_filter, double *util_out) {
  typedef struct { char key[48]; double sum; } eng_acc;
  eng_acc acc[32];
  int nacc = 0;
  int matched = 0;
  for (int i = 0; i < neng; i++) {
    if (luid_filter && luid_filter[0] && !wm_strcasestr_ascii(engs[i].name, luid_filter)) {
      continue;
    }
    matched = 1;
    const char *et = "other";
    const char *pos = strstr(engs[i].name, "engtype_");
    if (!pos) pos = strstr(engs[i].name, "ENGTYPE_");
    if (pos) et = pos + 8;

    int found = -1;
    for (int j = 0; j < nacc; j++) {
      if (wm_strcasecmp_ascii(acc[j].key, et) == 0) { found = j; break; }
    }
    if (found < 0 && nacc < 32) {
      found = nacc++;
      strncpy(acc[found].key, et, sizeof(acc[found].key) - 1);
      acc[found].key[sizeof(acc[found].key) - 1] = '\0';
      acc[found].sum = 0.0;
    }
    if (found >= 0) acc[found].sum += engs[i].val;
  }
  if (!matched) return 0;
  double mx = 0.0;
  for (int j = 0; j < nacc; j++) {
    if (acc[j].sum > mx) mx = acc[j].sum;
  }
  *util_out = wm_clamp(mx, 0.0, 100.0);
  return 1;
}

static int wm_pdh_gpu_mem_for_luid(const wm_pdh_item *items, int n, const char *luid_filter, double *mb_out) {
  for (int i = 0; i < n; i++) {
    if (luid_filter && luid_filter[0] && !wm_strcasestr_ascii(items[i].name, luid_filter)) continue;
    *mb_out = items[i].val / WM_MIB;
    return 1;
  }
  return 0;
}

static int wm_poll_nvml_device(wm_ctx *c, void *dev, wm_gpu_device *g) {
  int got_any = 0;
  if (c->pNvmlGetUtil) {
    WM_NVML_UTIL u;
    memset(&u, 0, sizeof(u));
    if (c->pNvmlGetUtil(dev, &u) == 0) {
      g->has_util = 1;
      g->util_pct = (double)u.gpu;
      got_any = 1;
    }
  }
  if (c->pNvmlGetMem) {
    WM_NVML_MEM m;
    memset(&m, 0, sizeof(m));
    if (c->pNvmlGetMem(dev, &m) == 0 && m.total > 0) {
      g->has_vram_used = 1;
      g->vram_used_mb = (double)m.used / WM_MIB;
      g->has_vram_tot = 1;
      g->vram_tot_mb = (double)m.total / WM_MIB;
      got_any = 1;
    }
  }
  if (c->pNvmlGetTemp) {
    uint32_t t = 0;
    if (c->pNvmlGetTemp(dev, 0, &t) == 0) {
      g->has_temp = 1;
      g->temp_c = (double)t;
    }
  }
  if (c->pNvmlGetPower) {
    uint32_t mw = 0;
    if (c->pNvmlGetPower(dev, &mw) == 0 && mw > 0) {
      g->has_power = 1;
      g->power_w = (double)mw / 1000.0;
    }
  }
  if (c->pNvmlGetFan) {
    uint32_t fan = 0;
    if (c->pNvmlGetFan(dev, &fan) == 0 && fan <= 100u) {
      g->has_fan = 1;
      g->fan_pct = (double)fan;
    }
  }
  return got_any;
}

static int wm_poll_gpus(wm_ctx *c, wm_gpu_device *gpus_out, int max_gpus, wm_gpu_info *primary_out) {
  int ngpus = 0;

  if (c->dxgi_count > 0) {
    wm_pdh_item *engs = NULL, *deds = NULL, *shas = NULL;
    int neng = 0, nded = 0, nsha = 0;
    if (c->pdh_gpu_added && c->pdh_main_count >= 2) {
      neng = wm_pdh_read_array(c, c->hPdhGPUEng, &engs);
      nded = wm_pdh_read_array(c, c->hPdhGPUDed, &deds);
      nsha = wm_pdh_read_array(c, c->hPdhGPUSha, &shas);
    }

    int used_lhm_gpu = 0;
    int used_adl_gpu = 0;
    for (int i = 0; i < c->dxgi_count && ngpus < max_gpus; i++) {
      const wm_dxgi_adapter *ad = &c->dxgi_list[i];
      wm_gpu_device *g = &gpus_out[ngpus++];
      memset(g, 0, sizeof(*g));
      g->index = i;
      strncpy(g->name, ad->name, sizeof(g->name) - 1);
      strncpy(g->vendor, ad->vendor, sizeof(g->vendor) - 1);
      strncpy(g->kind, ad->kind, sizeof(g->kind) - 1);

      int nvml_ok = 0;
      if (ad->nvml_idx >= 0 && ad->nvml_idx < c->nvml_count && c->nvml_ready) {
        strcpy(g->source, "nvml");
        g->shared_vram = 0;
        nvml_ok = wm_poll_nvml_device(c, c->nvml_devs[ad->nvml_idx].handle, g);
        if (nvml_ok) {
          if (!g->has_vram_tot && ad->dedicated_mb > 0.0) {
            g->has_vram_tot = 1;
            g->vram_tot_mb = ad->dedicated_mb;
          }
          continue;
        }
        /* Optimus sleeping dGPU in D3cold: lazily open PDH GPU and keep adapter in gpus[] */
        wm_ctx_ensure_pdh_gpu(c);
      }

      /* Non-NVIDIA adapter (Intel/AMD iGPU or dGPU) OR sleeping/disabled NVML fallback */
      double util = 0.0;
      int has_util = (neng > 0) && wm_pdh_gpu_util_for_luid(engs, neng, ad->luid_lower, &util);
      if (!has_util && neng > 0) {
        if (c->dxgi_count == 1) {
          has_util = wm_pdh_gpu_util_for_luid(engs, neng, "", &util);
        } else {
          /* Idle adapter with zero active PDH engine instances on multi-GPU laptop -> 0.0% */
          has_util = 1;
          util = 0.0;
        }
      }

      double ded_used = 0.0, sha_used = 0.0;
      int has_ded = (nded > 0) && wm_pdh_gpu_mem_for_luid(deds, nded, ad->luid_lower, &ded_used);
      int has_sha = (nsha > 0) && wm_pdh_gpu_mem_for_luid(shas, nsha, ad->luid_lower, &sha_used);

      if (ad->nvml_idx >= 0 && !has_util && !has_ded) {
        /* Sleeping NVML dGPU before PDH has 2 samples: keep in gpus[] cleanly at 0% */
        strcpy(g->source, "nvml");
        g->has_util = 1;
        g->util_pct = 0.0;
        g->shared_vram = 0;
        if (ad->dedicated_mb > 0.0) {
          g->has_vram_tot = 1;
          g->vram_tot_mb = ad->dedicated_mb;
        }
      } else {
        strcpy(g->source, "dxgi+pdh");
        if (has_util) {
          g->has_util = 1;
          g->util_pct = util;
        }
        wm_compute_pdh_vram(ad, has_ded, ded_used, has_sha, sha_used, g);
      }

      if (!g->has_temp && c->adl_ready && c->pAdlTemp && !used_adl_gpu && strcmp(ad->vendor, "amd") == 0) {
        int milli_c = 0;
        if (c->pAdlTemp(c->adl_ctx, c->adl_adapter, 1, &milli_c) == 0 && milli_c > 0 && milli_c < 150000) {
          g->has_temp = 1;
          g->temp_c = (double)milli_c / 1000.0;
          used_adl_gpu = 1;
        }
      }
      if (!g->has_temp && c->lhm_has_gpu && !used_lhm_gpu) {
        g->has_temp = 1;
        g->temp_c = c->lhm_gpu_c;
        used_lhm_gpu = 1;
      }
    }
    free(engs);
    free(deds);
    free(shas);
  } else if (c->nvml_ready && c->nvml_count > 0) {
    /* Headless fallback when DXGI returned 0 adapters but NVML succeeded */
    for (int i = 0; i < c->nvml_count && ngpus < max_gpus; i++) {
      wm_gpu_device *g = &gpus_out[ngpus++];
      memset(g, 0, sizeof(*g));
      g->index = i;
      strncpy(g->name, c->nvml_devs[i].name, sizeof(g->name) - 1);
      strcpy(g->vendor, "nvidia");
      strcpy(g->kind, "discrete");
      strcpy(g->source, "nvml");
      g->shared_vram = 0;
      wm_poll_nvml_device(c, c->nvml_devs[i].handle, g);
    }
  }

  wm_select_primary_gpu(gpus_out, ngpus, primary_out);
  return ngpus;
}

static void wm_ctx_baseline(wm_ctx *c) {
  ULONGLONG now_ms = GetTickCount64();
  QueryPerformanceFrequency(&c->qpc_freq);
  LARGE_INTEGER q;
  QueryPerformanceCounter(&q);
  c->prev_tick_qpc = (ULONGLONG)q.QuadPart;

  c->prev_cpu_n = wm_read_cpu_perf(c, &c->prev_cpu, &c->cpu_cap);
  if (c->prev_cpu_n > 0) c->logical_cores = c->prev_cpu_n;

  int dummy_n = 0, has_hwmon = 0;
  uint32_t dummy_tot = 0;
  wm_read_processes(c, 0.0, 0.0, 0, &dummy_n, &dummy_tot, &has_hwmon);

  wm_net_if rows[128];
  int nrows = wm_read_net_interfaces(c, rows, 128);
  c->cached_ip = wm_read_primary_ip(c, rows, nrows);
  c->last_ip_ms = now_ms;
  c->prev_nets_n = 0;
  for (int i = 0; i < nrows && c->prev_nets_n < 128; i++) {
    c->prev_nets[c->prev_nets_n].if_index = rows[i].if_index;
    c->prev_nets[c->prev_nets_n].in_octets = rows[i].in_octets;
    c->prev_nets[c->prev_nets_n].out_octets = rows[i].out_octets;
    c->prev_nets_n++;
  }

  if (c->hPdhMain && c->pPdhCollectQueryData) {
    if (c->pPdhCollectQueryData(c->hPdhMain) == 0) c->pdh_main_count++;
  }
  /* Prime CPU temp cache during baseline so tick 1 stays fast */
  wm_poll_cpu_temp(c, has_hwmon, now_ms);
}

static void wm_ctx_collect_json(wm_ctx *c, wm_jbuf *jb) {
  LARGE_INTEGER t0, t1;
  QueryPerformanceCounter(&t0);
  ULONGLONG now_ms = GetTickCount64();

  double dt_sec = 0.5;
  if (c->qpc_freq.QuadPart > 0 && (ULONGLONG)t0.QuadPart > c->prev_tick_qpc) {
    dt_sec = (double)((ULONGLONG)t0.QuadPart - c->prev_tick_qpc) / (double)c->qpc_freq.QuadPart;
  }
  if (dt_sec < 0.001) dt_sec = 0.001;
  c->prev_tick_qpc = (ULONGLONG)t0.QuadPart;

  /* 1. PDH fast counters */
  if (c->hPdhMain && c->pPdhCollectQueryData) {
    if (c->pPdhCollectQueryData(c->hPdhMain) == 0) c->pdh_main_count++;
  }

  /* 2. CPU overall + per-core + Turbo MHz */
  WM_SYS_PROC_PERF_INFO *cur_cpu = NULL;
  int cur_cpu_cap = c->cpu_cap > 0 ? c->cpu_cap : 32;
  int cur_cpu_n = wm_read_cpu_perf(c, &cur_cpu, &cur_cpu_cap);
  double cores_pct[512];
  int cores_n = 0;
  double overall_cpu = 0.0;
  if (cur_cpu_n > 0) {
    int clamp_n = cur_cpu_n > 512 ? 512 : cur_cpu_n;
    overall_cpu = wm_calc_cpu_usage(c->prev_cpu, c->prev_cpu_n, cur_cpu, clamp_n, cores_pct, &cores_n);
    free(c->prev_cpu);
    c->prev_cpu = cur_cpu;
    c->prev_cpu_n = cur_cpu_n;
    c->cpu_cap = cur_cpu_cap;
  } else {
    free(cur_cpu);
  }
  int freq_mhz = c->cpu_base_mhz;
  if (c->pdh_main_count >= 2 && c->hPdhCPUPerf && c->cpu_base_mhz > 0) {
    double perf_pct = 0.0;
    if (wm_pdh_read_scalar(c, c->hPdhCPUPerf, &perf_pct) && perf_pct > 5.0 && perf_pct <= 400.0) {
      int m = (int)((double)c->cpu_base_mhz * perf_pct / 100.0 + 0.5);
      if (m >= 400 && m <= 9500) freq_mhz = m;
    }
  }

  /* 3. Local time, TZ, Boot time, Uptime */
  char local_time[32], tz_label[16];
  int64_t ts_ms = 0;
  double uptime_sec = 0.0;
  wm_read_boot_and_time(c, local_time, tz_label, &ts_ms, &uptime_sec);

  /* 4. Memory & Swap */
  double pf_pct = 0.0;
  int has_pf = (c->pdh_main_count >= 1) && wm_pdh_read_scalar(c, c->hPdhPagefile, &pf_pct);
  wm_mem_info mem = wm_read_memory(c, pf_pct, has_pf);

  /* 5. Network RX/TX + 5s periodic Intranet IP re-probe */
  wm_net_if rows[128];
  int nrows = wm_read_net_interfaces(c, rows, 128);
  if (c->last_ip_ms == 0 || (now_ms - c->last_ip_ms) >= 5000ULL) {
    c->cached_ip = wm_read_primary_ip(c, rows, nrows);
    c->last_ip_ms = now_ms;
  }
  wm_net_if active_net;
  memset(&active_net, 0, sizeof(active_net));
  strcpy(active_net.alias, "N/A");
  double rx_bps = 0.0, tx_bps = 0.0;
  wm_select_active_net(rows, nrows, c->prev_nets, c->prev_nets_n, c->cached_ip.if_index, dt_sec, &active_net, &rx_bps, &tx_bps);
  c->prev_nets_n = 0;
  for (int i = 0; i < nrows && c->prev_nets_n < 128; i++) {
    c->prev_nets[c->prev_nets_n].if_index = rows[i].if_index;
    c->prev_nets[c->prev_nets_n].in_octets = rows[i].in_octets;
    c->prev_nets[c->prev_nets_n].out_octets = rows[i].out_octets;
    c->prev_nets_n++;
  }

  /* 6. Process Table */
  int out_procs_n = 0, has_hwmon = 0;
  uint32_t seen_procs = 0;
  wm_read_processes(c, dt_sec, mem.total_mb, 1, &out_procs_n, &seen_procs, &has_hwmon);
  if (mem.proc_count == 0 && seen_procs > 0) mem.proc_count = seen_procs;

  /* 7. CPU Temp */
  wm_temp_res cpu_temp = wm_poll_cpu_temp(c, has_hwmon, now_ms);

  /* 8. Multi-GPU (all DXGI/NVML adapters -> gpus[] + backward-compatible primary gpu) */
  wm_gpu_device gpus[8];
  wm_gpu_info gpu;
  int ngpus = wm_poll_gpus(c, gpus, 8, &gpu);

  QueryPerformanceCounter(&t1);
  double collect_ms = (c->qpc_freq.QuadPart > 0)
                          ? (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)c->qpc_freq.QuadPart
                          : 0.0;

  /* 9. Emit Exact Locked #6 JSON Schema (v: 1) */
  jb->len = 0;
  jb->oom = 0;
  jb_lit(jb, "{\"v\":1,\"ts_ms\":"); jb_i64(jb, ts_ms);
  jb_lit(jb, ",\"local_time\":"); jb_str(jb, local_time);
  jb_lit(jb, ",\"tz_label\":"); jb_str(jb, tz_label);
  jb_lit(jb, ",\"hostname\":"); jb_str(jb, c->hostname);
  jb_lit(jb, ",\"boot_time\":"); jb_str(jb, c->boot_time);
  jb_lit(jb, ",\"uptime_sec\":"); jb_f1(jb, uptime_sec);

  jb_lit(jb, ",\"ip\":{\"ipv4\":"); jb_str(jb, c->cached_ip.ipv4[0] ? c->cached_ip.ipv4 : "N/A");
  jb_lit(jb, ",\"iface\":"); jb_str(jb, c->cached_ip.iface);
  jb_lit(jb, ",\"gateway\":"); jb_str(jb, c->cached_ip.gateway);
  jb_lit(jb, "},\"cpu\":{\"model\":"); jb_str(jb, c->cpu_model);
  jb_lit(jb, ",\"physical_cores\":"); jb_i64(jb, c->phys_cores);
  jb_lit(jb, ",\"p_cores\":"); jb_i64(jb, c->p_cores);
  jb_lit(jb, ",\"e_cores\":"); jb_i64(jb, c->e_cores);
  jb_lit(jb, ",\"logical_cores\":"); jb_i64(jb, c->logical_cores);
  jb_lit(jb, ",\"usage_pct\":"); jb_f1(jb, wm_clamp(overall_cpu, 0.0, 100.0));
  jb_lit(jb, ",\"freq_mhz\":"); jb_i64(jb, freq_mhz > 0 ? freq_mhz : 0);
  jb_lit(jb, ",\"cores_pct\":[");
  for (int i = 0; i < cores_n; i++) {
    if (i > 0) jb_char(jb, ',');
    jb_f1(jb, wm_clamp(cores_pct[i], 0.0, 100.0));
  }
  jb_lit(jb, "],\"temp_c\":"); jb_opt_f1(jb, cpu_temp.has_temp, cpu_temp.temp_c, -20.0, 150.0);
  jb_lit(jb, ",\"temp_source\":"); jb_str(jb, cpu_temp.source ? cpu_temp.source : "none");
  jb_lit(jb, ",\"temp_note\":"); jb_str(jb, cpu_temp.note ? cpu_temp.note : "");

  jb_lit(jb, "},\"gpu\":{\"available\":"); jb_lit(jb, gpu.available ? "true" : "false");
  jb_lit(jb, ",\"name\":"); jb_str(jb, gpu.name[0] ? gpu.name : "N/A");
  jb_lit(jb, ",\"vendor\":"); jb_str(jb, gpu.vendor[0] ? gpu.vendor : "unknown");
  jb_lit(jb, ",\"source\":"); jb_str(jb, gpu.source[0] ? gpu.source : "none");
  jb_lit(jb, ",\"usage_pct\":"); jb_opt_f1(jb, gpu.has_util, gpu.util_pct, 0.0, 100.0);
  jb_lit(jb, ",\"temp_c\":"); jb_opt_f1(jb, gpu.has_temp, gpu.temp_c, -20.0, 150.0);
  jb_lit(jb, ",\"vram_used_mb\":"); jb_opt_f1(jb, gpu.has_vram_used, gpu.vram_used_mb, 0.0, 1e9);
  jb_lit(jb, ",\"vram_total_mb\":"); jb_opt_f1(jb, gpu.has_vram_tot, gpu.vram_tot_mb, 0.0, 1e9);
  jb_lit(jb, ",\"power_w\":"); jb_opt_f1(jb, gpu.has_power, gpu.power_w, 0.0, 1e5);
  jb_lit(jb, ",\"fan_pct\":"); jb_opt_f1(jb, gpu.has_fan, gpu.fan_pct, 0.0, 100.0);

  jb_lit(jb, "},\"gpus\":[");
  for (int i = 0; i < ngpus; i++) {
    const wm_gpu_device *g = &gpus[i];
    if (i > 0) jb_char(jb, ',');
    jb_lit(jb, "{\"index\":"); jb_i64(jb, g->index);
    jb_lit(jb, ",\"name\":"); jb_str(jb, g->name[0] ? g->name : "GPU");
    jb_lit(jb, ",\"vendor\":"); jb_str(jb, g->vendor[0] ? g->vendor : "unknown");
    jb_lit(jb, ",\"kind\":"); jb_str(jb, g->kind[0] ? g->kind : "discrete");
    jb_lit(jb, ",\"source\":"); jb_str(jb, g->source[0] ? g->source : "none");
    jb_lit(jb, ",\"usage_pct\":"); jb_opt_f1(jb, g->has_util, g->util_pct, 0.0, 100.0);
    jb_lit(jb, ",\"temp_c\":"); jb_opt_f1(jb, g->has_temp, g->temp_c, -20.0, 150.0);
    jb_lit(jb, ",\"vram_used_mb\":"); jb_opt_f1(jb, g->has_vram_used, g->vram_used_mb, 0.0, 1e9);
    jb_lit(jb, ",\"vram_total_mb\":"); jb_opt_f1(jb, g->has_vram_tot, g->vram_tot_mb, 0.0, 1e9);
    jb_lit(jb, ",\"shared_vram\":"); jb_lit(jb, g->shared_vram ? "true" : "false");
    jb_lit(jb, ",\"power_w\":"); jb_opt_f1(jb, g->has_power, g->power_w, 0.0, 1e5);
    jb_lit(jb, ",\"fan_pct\":"); jb_opt_f1(jb, g->has_fan, g->fan_pct, 0.0, 100.0);
    jb_char(jb, '}');
  }
  jb_lit(jb, "],\"mem\":{\"used_mb\":"); jb_f1(jb, mem.used_mb);
  jb_lit(jb, ",\"avail_mb\":"); jb_f1(jb, mem.avail_mb);
  jb_lit(jb, ",\"total_mb\":"); jb_f1(jb, mem.total_mb);
  jb_lit(jb, ",\"pct\":"); jb_f1(jb, mem.pct);
  jb_lit(jb, ",\"commit_used_mb\":"); jb_f1(jb, mem.commit_used_mb);
  jb_lit(jb, ",\"commit_limit_mb\":"); jb_f1(jb, mem.commit_limit_mb);
  jb_lit(jb, ",\"swap_used_mb\":"); jb_f1(jb, mem.swap_used_mb);
  jb_lit(jb, ",\"swap_total_mb\":"); jb_f1(jb, mem.swap_total_mb);
  jb_lit(jb, ",\"cache_mb\":"); jb_f1(jb, mem.cache_mb);
  jb_lit(jb, ",\"proc_count\":"); jb_u64(jb, mem.proc_count);
  jb_lit(jb, ",\"thread_count\":"); jb_u64(jb, mem.thread_count);
  jb_lit(jb, ",\"handle_count\":"); jb_u64(jb, mem.handle_count);

  jb_lit(jb, "},\"net\":{\"iface\":"); jb_str(jb, active_net.alias);
  jb_lit(jb, ",\"link_mbps\":"); jb_u64(jb, active_net.link_mbps);
  jb_lit(jb, ",\"rx_bps\":"); jb_f1(jb, rx_bps > 0.0 ? rx_bps : 0.0);
  jb_lit(jb, ",\"tx_bps\":"); jb_f1(jb, tx_bps > 0.0 ? tx_bps : 0.0);
  jb_lit(jb, ",\"rx_total_bytes\":"); jb_u64(jb, active_net.in_octets);
  jb_lit(jb, ",\"tx_total_bytes\":"); jb_u64(jb, active_net.out_octets);

  jb_lit(jb, "},\"procs\":[");
  for (int i = 0; i < out_procs_n; i++) {
    const wm_proc_out *pr = &c->out_procs[i];
    if (i > 0) jb_char(jb, ',');
    jb_lit(jb, "{\"pid\":"); jb_u64(jb, pr->pid);
    jb_lit(jb, ",\"name\":"); jb_str(jb, pr->name);
    jb_lit(jb, ",\"cpu_pct\":"); jb_f1(jb, pr->cpu_pct);
    jb_lit(jb, ",\"mem_mb\":"); jb_f1(jb, pr->mem_mb);
    jb_lit(jb, ",\"priv_mb\":"); jb_f1(jb, pr->priv_mb);
    jb_lit(jb, ",\"mem_pct\":"); jb_f1(jb, pr->mem_pct);
    jb_lit(jb, ",\"threads\":"); jb_u64(jb, pr->threads);
    char st_str[2] = {pr->state ? pr->state : 'S', '\0'};
    jb_lit(jb, ",\"state\":"); jb_str(jb, st_str);
    jb_char(jb, '}');
  }
  jb_lit(jb, "],\"collect_ms\":"); jb_f1(jb, collect_ms);
  jb_char(jb, '}');
}

static void wm_ctx_destroy(wm_ctx *c) {
  if (c->pPdhCloseQuery) {
    if (c->hPdhMain) c->pPdhCloseQuery(c->hPdhMain);
    if (c->hPdhTherm) c->pPdhCloseQuery(c->hPdhTherm);
  }
  if (c->nvml_ready && c->pNvmlShutdown) c->pNvmlShutdown();
  if (c->adl_ready && c->pAdlDestroy && c->adl_ctx) c->pAdlDestroy(c->adl_ctx);
  if (c->hPawnDev && c->pPawnClose) c->pPawnClose(c->hPawnDev);
  if (c->hPciMutex) CloseHandle(c->hPciMutex);
  free(c->prev_cpu);
  free(c->proc_buf);
  free(c->prev_procs);
  free(c->out_procs);
  if (c->hPawnIO) FreeLibrary(c->hPawnIO);
  if (c->hWs2) FreeLibrary(c->hWs2);
  if (c->hAdl) FreeLibrary(c->hAdl);
  if (c->hNvml) FreeLibrary(c->hNvml);
  if (c->hDxgi) FreeLibrary(c->hDxgi);
  if (c->hPdh) FreeLibrary(c->hPdh);
  if (c->hIphlpapi) FreeLibrary(c->hIphlpapi);
  if (c->hAdvapi32) FreeLibrary(c->hAdvapi32);
  if (c->hPsapi) FreeLibrary(c->hPsapi);
  if (c->hNtdll) FreeLibrary(c->hNtdll);
  memset(c, 0, sizeof(*c));
}

/* ============================================================================
 * Public C FFI Threading & Double-Buffered Reader
 * ============================================================================ */

static INIT_ONCE g_wm_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_wm_cs;
static HANDLE g_wm_thread = NULL;
static HANDLE g_wm_stop_ev = NULL;
static int g_wm_interval_ms = 1000;
static int g_wm_max_procs = 120;

static char *g_pending_buf = NULL;
static size_t g_pending_len = 0;
static size_t g_pending_cap = 0;
static int g_pending_ready = 0;

static char *g_reader_buf = NULL;
static size_t g_reader_len = 0;
static size_t g_reader_cap = 0;
static size_t g_reader_off = 0;

static BOOL CALLBACK wm_init_cs_once(PINIT_ONCE once, PVOID param, PVOID *ctx) {
  (void)once; (void)param; (void)ctx;
  InitializeCriticalSection(&g_wm_cs);
  return TRUE;
}

static void wm_ensure_cs(void) {
  InitOnceExecuteOnce(&g_wm_once, wm_init_cs_once, NULL, NULL);
}

static void wm_publish_snapshot(wm_jbuf *jb) {
  if (jb->oom || jb->len == 0 || !jb->data) return;
  EnterCriticalSection(&g_wm_cs);
  char *tmp_d = g_pending_buf;
  size_t tmp_c = g_pending_cap;
  g_pending_buf = jb->data;
  g_pending_len = jb->len;
  g_pending_cap = jb->cap;
  g_pending_ready = 1;
  jb->data = tmp_d;
  jb->cap = tmp_c;
  jb->len = 0;
  LeaveCriticalSection(&g_wm_cs);
}

static DWORD WINAPI wm_thread_proc(LPVOID param) {
  (void)param;
  wm_ctx *c = (wm_ctx *)calloc(1, sizeof(wm_ctx));
  if (!c) return 0;
  c->max_procs = g_wm_max_procs;

  wm_ctx_load_dlls(c);
  wm_ctx_init_static(c);
  wm_ctx_init_pawnio(c);
  wm_ctx_init_dxgi(c);
  wm_ctx_init_nvml(c);
  wm_ctx_init_adl(c); /* Always init ADL if any AMD GPU exists (incl. AMD iGPU + NVIDIA dGPU laptops) */
  wm_ctx_init_pdh(c);
  wm_ctx_baseline(c);

  wm_jbuf jb;
  memset(&jb, 0, sizeof(jb));

  /* 150ms baseline sleep (interruptible instantly on stop) */
  if (WaitForSingleObject(g_wm_stop_ev, 150u) == WAIT_TIMEOUT) {
    wm_ctx_collect_json(c, &jb);
    wm_publish_snapshot(&jb);

    for (;;) {
      DWORD w = WaitForSingleObject(g_wm_stop_ev, (DWORD)g_wm_interval_ms);
      if (w != WAIT_TIMEOUT) break;
      wm_ctx_collect_json(c, &jb);
      wm_publish_snapshot(&jb);
    }
  }

  free(jb.data);
  wm_ctx_destroy(c);
  free(c);
  return 0;
}

int win_metrics_start(int interval_ms, int max_procs) {
  wm_ensure_cs();
  if (g_wm_thread != NULL) {
    win_metrics_stop();
  }
  if (interval_ms <= 0) interval_ms = 1000;
  if (interval_ms < 250) interval_ms = 250;
  if (interval_ms > 10000) interval_ms = 10000;
  if (max_procs <= 0) max_procs = 120;
  if (max_procs < 1) max_procs = 1;
  if (max_procs > 500) max_procs = 500;

  g_wm_interval_ms = interval_ms;
  g_wm_max_procs = max_procs;

  EnterCriticalSection(&g_wm_cs);
  g_pending_ready = 0;
  g_pending_len = 0;
  g_reader_len = 0;
  g_reader_off = 0;
  LeaveCriticalSection(&g_wm_cs);

  g_wm_stop_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
  if (!g_wm_stop_ev) return 0;

  g_wm_thread = CreateThread(NULL, 0, wm_thread_proc, NULL, 0, NULL);
  if (!g_wm_thread) {
    CloseHandle(g_wm_stop_ev);
    g_wm_stop_ev = NULL;
    return 0;
  }
  return 1;
}

void win_metrics_stop(void) {
  wm_ensure_cs();
  if (g_wm_stop_ev) {
    SetEvent(g_wm_stop_ev);
  }
  if (g_wm_thread) {
    WaitForSingleObject(g_wm_thread, 5000u);
    CloseHandle(g_wm_thread);
    g_wm_thread = NULL;
  }
  if (g_wm_stop_ev) {
    CloseHandle(g_wm_stop_ev);
    g_wm_stop_ev = NULL;
  }
  EnterCriticalSection(&g_wm_cs);
  free(g_pending_buf); g_pending_buf = NULL; g_pending_len = 0; g_pending_cap = 0; g_pending_ready = 0;
  free(g_reader_buf); g_reader_buf = NULL; g_reader_len = 0; g_reader_cap = 0; g_reader_off = 0;
  LeaveCriticalSection(&g_wm_cs);
}

int win_metrics_take_snapshot(void) {
  wm_ensure_cs();
  int out_len = 0;
  EnterCriticalSection(&g_wm_cs);
  if (g_pending_ready && g_pending_buf && g_pending_len > 0) {
    char *tmp_d = g_reader_buf;
    size_t tmp_c = g_reader_cap;
    g_reader_buf = g_pending_buf;
    g_reader_len = g_pending_len;
    g_reader_cap = g_pending_cap;
    g_reader_off = 0;
    g_pending_buf = tmp_d;
    g_pending_cap = tmp_c;
    g_pending_len = 0;
    g_pending_ready = 0;
    out_len = (int)g_reader_len;
  }
  LeaveCriticalSection(&g_wm_cs);
  return out_len;
}

int win_metrics_read_u32(void) {
  if (!g_reader_buf || g_reader_off >= g_reader_len) return 0;
  size_t rem = g_reader_len - g_reader_off;
  const uint8_t *p = (const uint8_t *)(g_reader_buf + g_reader_off);
  uint32_t v = (uint32_t)p[0];
  if (rem > 1) v |= ((uint32_t)p[1] << 8);
  if (rem > 2) v |= ((uint32_t)p[2] << 16);
  if (rem > 3) v |= ((uint32_t)p[3] << 24);
  g_reader_off += (rem >= 4) ? 4 : rem;
  return (int)v;
}
