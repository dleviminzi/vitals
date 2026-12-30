#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct VitalsSample {
    // Local wall-clock time
    uint32_t year;
    uint32_t month;
    uint32_t day;
    uint32_t hour;
    uint32_t minute;
    uint32_t second;

    // CPU (PDH + RAPL + optional RyzenMasterSDK)
    double cpu_temp_c;
    double cpu_power_w;
    double cpu_core_max_w;
    double cpu_clock_mhz;
    double cpu_util_pct;
    uint32_t cpu_ok;
    uint32_t cpu_temp_ok;

    // RAM (GlobalMemoryStatusEx)
    double ram_used_gb;
    double ram_total_gb;
    double ram_util_pct;

    // NVIDIA GPU (NVML)
    uint32_t gpu_ok;
    double gpu_temp_c;
    double gpu_power_w;
    double gpu_power_limit_w;
    uint32_t gpu_clock_mhz;
    uint32_t gpu_mem_clock_mhz;
    uint32_t gpu_util_pct;
    uint32_t gpu_mem_util_pct;
    uint32_t gpu_fan_pct;
    uint32_t gpu_vram_used_mb;
    uint32_t gpu_vram_total_mb;
    uint64_t gpu_throttle_reasons;
} VitalsSample;

// --- Dynamic NVML types ---
typedef int nvmlReturn_t;
typedef void* nvmlDevice_t;
typedef struct {
    unsigned int gpu;
    unsigned int memory;
} nvmlUtilization_t;
typedef struct {
    unsigned long long total;
    unsigned long long free;
    unsigned long long used;
} nvmlMemory_t;

typedef nvmlReturn_t (*fn_nvmlInit_v2)(void);
typedef nvmlReturn_t (*fn_nvmlShutdown)(void);
typedef nvmlReturn_t (*fn_nvmlDeviceGetCount_v2)(unsigned int*);
typedef nvmlReturn_t (*fn_nvmlDeviceGetHandleByIndex_v2)(unsigned int, nvmlDevice_t*);
typedef nvmlReturn_t (*fn_nvmlDeviceGetTemperature)(nvmlDevice_t, int, unsigned int*);
typedef nvmlReturn_t (*fn_nvmlDeviceGetPowerUsage)(nvmlDevice_t, unsigned int*);
typedef nvmlReturn_t (*fn_nvmlDeviceGetPowerManagementLimit)(nvmlDevice_t, unsigned int*);
typedef nvmlReturn_t (*fn_nvmlDeviceGetClockInfo)(nvmlDevice_t, int, unsigned int*);
typedef nvmlReturn_t (*fn_nvmlDeviceGetFanSpeed)(nvmlDevice_t, unsigned int*);
typedef nvmlReturn_t (*fn_nvmlDeviceGetUtilizationRates)(nvmlDevice_t, nvmlUtilization_t*);
typedef nvmlReturn_t (*fn_nvmlDeviceGetMemoryInfo)(nvmlDevice_t, nvmlMemory_t*);
typedef nvmlReturn_t (*fn_nvmlDeviceGetCurrentClocksThrottleReasons)(nvmlDevice_t, unsigned long long*);

static HMODULE g_nvml_lib = NULL;
static nvmlDevice_t g_nvml_dev = NULL;
static int g_nvml_ready = 0;

static fn_nvmlInit_v2 p_nvmlInit_v2 = NULL;
static fn_nvmlShutdown p_nvmlShutdown = NULL;
static fn_nvmlDeviceGetCount_v2 p_nvmlDeviceGetCount_v2 = NULL;
static fn_nvmlDeviceGetHandleByIndex_v2 p_nvmlDeviceGetHandleByIndex_v2 = NULL;
static fn_nvmlDeviceGetTemperature p_nvmlDeviceGetTemperature = NULL;
static fn_nvmlDeviceGetPowerUsage p_nvmlDeviceGetPowerUsage = NULL;
static fn_nvmlDeviceGetPowerManagementLimit p_nvmlDeviceGetPowerManagementLimit = NULL;
static fn_nvmlDeviceGetClockInfo p_nvmlDeviceGetClockInfo = NULL;
static fn_nvmlDeviceGetFanSpeed p_nvmlDeviceGetFanSpeed = NULL;
static fn_nvmlDeviceGetUtilizationRates p_nvmlDeviceGetUtilizationRates = NULL;
static fn_nvmlDeviceGetMemoryInfo p_nvmlDeviceGetMemoryInfo = NULL;
static fn_nvmlDeviceGetCurrentClocksThrottleReasons p_nvmlDeviceGetThrottle = NULL;

// --- PDH state ---
#define MAX_RAPL_CORES 16
static PDH_HQUERY g_pdh_query = NULL;
static PDH_HCOUNTER g_c_cpu_freq = NULL;
static PDH_HCOUNTER g_c_cpu_util = NULL;
static PDH_HCOUNTER g_c_cpu_pkg_power = NULL;
static PDH_HCOUNTER g_c_core_power[MAX_RAPL_CORES] = {0};
static int g_pdh_ready = 0;
static int g_inited = 0;

static void init_nvml(void) {
    g_nvml_lib = LoadLibraryA("nvml.dll");
    if (!g_nvml_lib) {
        g_nvml_lib = LoadLibraryA("C:\\Program Files\\NVIDIA Corporation\\NVSMI\\nvml.dll");
    }
    if (!g_nvml_lib) return;

    p_nvmlInit_v2 = (fn_nvmlInit_v2)GetProcAddress(g_nvml_lib, "nvmlInit_v2");
    p_nvmlShutdown = (fn_nvmlShutdown)GetProcAddress(g_nvml_lib, "nvmlShutdown");
    p_nvmlDeviceGetCount_v2 = (fn_nvmlDeviceGetCount_v2)GetProcAddress(g_nvml_lib, "nvmlDeviceGetCount_v2");
    p_nvmlDeviceGetHandleByIndex_v2 = (fn_nvmlDeviceGetHandleByIndex_v2)GetProcAddress(g_nvml_lib, "nvmlDeviceGetHandleByIndex_v2");
    p_nvmlDeviceGetTemperature = (fn_nvmlDeviceGetTemperature)GetProcAddress(g_nvml_lib, "nvmlDeviceGetTemperature");
    p_nvmlDeviceGetPowerUsage = (fn_nvmlDeviceGetPowerUsage)GetProcAddress(g_nvml_lib, "nvmlDeviceGetPowerUsage");
    p_nvmlDeviceGetPowerManagementLimit = (fn_nvmlDeviceGetPowerManagementLimit)GetProcAddress(g_nvml_lib, "nvmlDeviceGetPowerManagementLimit");
    p_nvmlDeviceGetClockInfo = (fn_nvmlDeviceGetClockInfo)GetProcAddress(g_nvml_lib, "nvmlDeviceGetClockInfo");
    p_nvmlDeviceGetFanSpeed = (fn_nvmlDeviceGetFanSpeed)GetProcAddress(g_nvml_lib, "nvmlDeviceGetFanSpeed");
    p_nvmlDeviceGetUtilizationRates = (fn_nvmlDeviceGetUtilizationRates)GetProcAddress(g_nvml_lib, "nvmlDeviceGetUtilizationRates");
    p_nvmlDeviceGetMemoryInfo = (fn_nvmlDeviceGetMemoryInfo)GetProcAddress(g_nvml_lib, "nvmlDeviceGetMemoryInfo");
    p_nvmlDeviceGetThrottle = (fn_nvmlDeviceGetCurrentClocksThrottleReasons)GetProcAddress(g_nvml_lib, "nvmlDeviceGetCurrentClocksThrottleReasons");

    if (!p_nvmlInit_v2 || !p_nvmlDeviceGetCount_v2 || !p_nvmlDeviceGetHandleByIndex_v2) return;
    if (p_nvmlInit_v2() != 0) return;

    unsigned int count = 0;
    if (p_nvmlDeviceGetCount_v2(&count) != 0 || count == 0) return;
    if (p_nvmlDeviceGetHandleByIndex_v2(0, &g_nvml_dev) != 0) return;

    g_nvml_ready = 1;
}

static void init_pdh(void) {
    if (PdhOpenQueryA(NULL, 0, &g_pdh_query) != ERROR_SUCCESS) return;

    PdhAddEnglishCounterA(g_pdh_query, "\\Processor Information(_Total)\\Actual Frequency", 0, &g_c_cpu_freq);
    PdhAddEnglishCounterA(g_pdh_query, "\\Processor Information(_Total)\\% Processor Utility", 0, &g_c_cpu_util);
    PdhAddEnglishCounterA(g_pdh_query, "\\Energy Meter(RAPL_Package0_PKG)\\Power", 0, &g_c_cpu_pkg_power);

    for (int i = 0; i < MAX_RAPL_CORES; i++) {
        char path[128];
        snprintf(path, sizeof(path), "\\Energy Meter(RAPL_Package0_Core%d_CORE)\\Power", i);
        PdhAddEnglishCounterA(g_pdh_query, path, 0, &g_c_core_power[i]);
    }

    // Prime the query so the first real sample has a valid delta.
    PdhCollectQueryData(g_pdh_query);
    g_pdh_ready = 1;
}

// --- Dynamic Ryzen Master SDK helper (ryzen_temp.dll) ---
typedef int (*fn_ryzen_init)(void);
typedef int (*fn_ryzen_read)(double*, double*);
typedef void (*fn_ryzen_shutdown)(void);

static HMODULE g_ryzen_lib = NULL;
static fn_ryzen_init p_ryzen_init = NULL;
static fn_ryzen_read p_ryzen_read = NULL;
static fn_ryzen_shutdown p_ryzen_shutdown = NULL;
static int g_ryzen_ready = 0;

static void init_ryzen_temp(void) {
    char exe_path[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, exe_path, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        char* slash = strrchr(exe_path, '\\');
        if (slash) {
            *slash = '\0';
            SetDllDirectoryA(exe_path);
            char dll_path[MAX_PATH];
            snprintf(dll_path, sizeof(dll_path), "%s\\ryzen_temp.dll", exe_path);
            g_ryzen_lib = LoadLibraryA(dll_path);
        }
    }
    if (!g_ryzen_lib) {
        g_ryzen_lib = LoadLibraryA("ryzen_temp.dll");
    }
    if (!g_ryzen_lib) return;

    p_ryzen_init = (fn_ryzen_init)GetProcAddress(g_ryzen_lib, "ryzen_temp_init");
    p_ryzen_read = (fn_ryzen_read)GetProcAddress(g_ryzen_lib, "ryzen_temp_read");
    p_ryzen_shutdown = (fn_ryzen_shutdown)GetProcAddress(g_ryzen_lib, "ryzen_temp_shutdown");
    if (p_ryzen_init && p_ryzen_read && p_ryzen_init()) {
        g_ryzen_ready = 1;
    }
}

typedef HRESULT (WINAPI *fn_SetAppUserModelID)(PCWSTR);

static void init_app_id(void) {
    HMODULE sh = LoadLibraryA("shell32.dll");
    if (!sh) return;
    fn_SetAppUserModelID p_set = (fn_SetAppUserModelID)GetProcAddress(sh, "SetCurrentProcessExplicitAppUserModelID");
    if (p_set) {
        p_set(L"Vitals.HardwareMonitor");
    }
}

void vitals_apply_window_icon(uint64_t hwnd_raw) {
    HWND hwnd = (HWND)(uintptr_t)hwnd_raw;
    if (!hwnd || !IsWindow(hwnd)) return;

    HINSTANCE hInst = GetModuleHandleW(NULL);
    HICON hBig = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                   GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON),
                                   LR_DEFAULTCOLOR);
    HICON hSmall = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                     GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                                     LR_DEFAULTCOLOR);

    if (!hBig || !hSmall) {
        char exe_path[MAX_PATH];
        DWORD n = GetModuleFileNameA(NULL, exe_path, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            char* slash = strrchr(exe_path, '\\');
            if (slash) {
                *slash = '\0';
                char ico_path[MAX_PATH];
                snprintf(ico_path, sizeof(ico_path), "%s\\vitals.ico", exe_path);
                if (!hBig) {
                    hBig = (HICON)LoadImageA(NULL, ico_path, IMAGE_ICON,
                                             GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON),
                                             LR_LOADFROMFILE);
                }
                if (!hSmall) {
                    hSmall = (HICON)LoadImageA(NULL, ico_path, IMAGE_ICON,
                                               GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                                               LR_LOADFROMFILE);
                }
            }
        }
    }

    if (hBig) {
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hBig);
        SetClassLongPtrW(hwnd, GCLP_HICON, (LONG_PTR)hBig);
    }
    if (hSmall) {
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hSmall);
        SetClassLongPtrW(hwnd, GCLP_HICONSM, (LONG_PTR)hSmall);
    }
}

int32_t vitals_init(void) {
    if (g_inited) return 1;
    init_app_id();
    init_nvml();
    init_pdh();
    init_ryzen_temp();
    g_inited = 1;
    return (g_nvml_ready || g_pdh_ready) ? 1 : 0;
}

void vitals_shutdown(void) {
    if (!g_inited) return;
    if (g_ryzen_ready && p_ryzen_shutdown) {
        p_ryzen_shutdown();
    }
    if (g_ryzen_lib) {
        FreeLibrary(g_ryzen_lib);
        g_ryzen_lib = NULL;
    }
    g_ryzen_ready = 0;
    if (g_pdh_query) {
        PdhCloseQuery(g_pdh_query);
        g_pdh_query = NULL;
    }
    if (g_nvml_ready && p_nvmlShutdown) {
        p_nvmlShutdown();
    }
    if (g_nvml_lib) {
        FreeLibrary(g_nvml_lib);
        g_nvml_lib = NULL;
    }
    g_pdh_ready = 0;
    g_nvml_ready = 0;
    g_inited = 0;
}

static double pdh_double(PDH_HCOUNTER c, int* ok_out) {
    if (!c) return 0.0;
    PDH_FMT_COUNTERVALUE val;
    if (PdhGetFormattedCounterValue(c, PDH_FMT_DOUBLE, NULL, &val) == ERROR_SUCCESS) {
        if (ok_out) *ok_out = 1;
        return val.doubleValue;
    }
    return 0.0;
}

int32_t vitals_sample(VitalsSample* out) {
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!g_inited) vitals_init();

    SYSTEMTIME st;
    GetLocalTime(&st);
    out->year = st.wYear;
    out->month = st.wMonth;
    out->day = st.wDay;
    out->hour = st.wHour;
    out->minute = st.wMinute;
    out->second = st.wSecond;

    // Memory
    MEMORYSTATUSEX ms;
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        double total_gb = (double)ms.ullTotalPhys / (1024.0 * 1024.0 * 1024.0);
        double avail_gb = (double)ms.ullAvailPhys / (1024.0 * 1024.0 * 1024.0);
        out->ram_total_gb = total_gb;
        out->ram_used_gb = total_gb - avail_gb;
        out->ram_util_pct = (double)ms.dwMemoryLoad;
    }

    // CPU via PDH
    if (g_pdh_ready && PdhCollectQueryData(g_pdh_query) == ERROR_SUCCESS) {
        int any_ok = 0;
        out->cpu_clock_mhz = pdh_double(g_c_cpu_freq, &any_ok);
        out->cpu_util_pct = pdh_double(g_c_cpu_util, &any_ok);
        if (out->cpu_util_pct > 100.0) out->cpu_util_pct = 100.0;
        if (out->cpu_util_pct < 0.0) out->cpu_util_pct = 0.0;
        double pkg_mw = pdh_double(g_c_cpu_pkg_power, &any_ok);
        out->cpu_power_w = pkg_mw / 1000.0;

        double max_core_mw = 0.0;
        for (int i = 0; i < MAX_RAPL_CORES; i++) {
            double cmw = pdh_double(g_c_core_power[i], NULL);
            if (cmw > max_core_mw) max_core_mw = cmw;
        }
        out->cpu_core_max_w = max_core_mw / 1000.0;
        out->cpu_ok = any_ok ? 1u : 0u;
    }

    // CPU Temperature via AMD Ryzen Master SDK (when elevated)
    if (g_ryzen_ready && p_ryzen_read) {
        double t = 0.0, ppt = 0.0;
        if (p_ryzen_read(&t, &ppt) && t > 0.0) {
            out->cpu_temp_c = t;
            out->cpu_temp_ok = 1u;
        }
    }

    // GPU via NVML
    if (g_nvml_ready && g_nvml_dev) {
        unsigned int uval = 0;
        if (p_nvmlDeviceGetTemperature && p_nvmlDeviceGetTemperature(g_nvml_dev, 0, &uval) == 0) {
            out->gpu_temp_c = (double)uval;
        }
        if (p_nvmlDeviceGetPowerUsage && p_nvmlDeviceGetPowerUsage(g_nvml_dev, &uval) == 0) {
            out->gpu_power_w = (double)uval / 1000.0;
        }
        if (p_nvmlDeviceGetPowerManagementLimit && p_nvmlDeviceGetPowerManagementLimit(g_nvml_dev, &uval) == 0) {
            out->gpu_power_limit_w = (double)uval / 1000.0;
        }
        if (p_nvmlDeviceGetClockInfo) {
            if (p_nvmlDeviceGetClockInfo(g_nvml_dev, 0, &uval) == 0) out->gpu_clock_mhz = uval;
            if (p_nvmlDeviceGetClockInfo(g_nvml_dev, 2, &uval) == 0) out->gpu_mem_clock_mhz = uval;
        }
        if (p_nvmlDeviceGetFanSpeed && p_nvmlDeviceGetFanSpeed(g_nvml_dev, &uval) == 0) {
            out->gpu_fan_pct = uval;
        }
        if (p_nvmlDeviceGetUtilizationRates) {
            nvmlUtilization_t util = {0, 0};
            if (p_nvmlDeviceGetUtilizationRates(g_nvml_dev, &util) == 0) {
                out->gpu_util_pct = util.gpu;
                out->gpu_mem_util_pct = util.memory;
            }
        }
        if (p_nvmlDeviceGetMemoryInfo) {
            nvmlMemory_t mem = {0, 0, 0};
            if (p_nvmlDeviceGetMemoryInfo(g_nvml_dev, &mem) == 0) {
                out->gpu_vram_used_mb = (uint32_t)(mem.used / (1024ULL * 1024ULL));
                out->gpu_vram_total_mb = (uint32_t)(mem.total / (1024ULL * 1024ULL));
            }
        }
        if (p_nvmlDeviceGetThrottle) {
            unsigned long long reasons = 0;
            if (p_nvmlDeviceGetThrottle(g_nvml_dev, &reasons) == 0) {
                out->gpu_throttle_reasons = (uint64_t)reasons;
            }
        }
        out->gpu_ok = 1u;
    }

    return 1;
}

static void ensure_dir_recursive(const char* dir) {
    char tmp[512];
    size_t len = strlen(dir);
    if (len == 0 || len >= sizeof(tmp)) return;
    memcpy(tmp, dir, len + 1);
    size_t start = (len >= 2 && tmp[1] == ':') ? 3 : 0;
    for (size_t i = start; i < len; i++) {
        if (tmp[i] == '\\' || tmp[i] == '/') {
            if (i == 0) continue;
            char saved = tmp[i];
            tmp[i] = '\0';
            CreateDirectoryA(tmp, NULL);
            tmp[i] = saved;
        }
    }
    CreateDirectoryA(tmp, NULL);
}

// Appends one CSV row to <log_dir>\vitals-YYYY-MM-DD.csv and flushes to disk immediately.
int32_t vitals_log_append(const char* log_dir, const VitalsSample* s) {
    if (!log_dir || !s) return 0;
    ensure_dir_recursive(log_dir);

    char path[512];
    snprintf(path, sizeof(path), "%s\\vitals-%04u-%02u-%02u.csv",
             log_dir, s->year, s->month, s->day);

    HANDLE h = CreateFileA(
        path,
        FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );
    if (h == INVALID_HANDLE_VALUE) return 0;

    LARGE_INTEGER sz;
    sz.QuadPart = 0;
    GetFileSizeEx(h, &sz);

    char buf[1024];
    int n = 0;
    if (sz.QuadPart == 0) {
        static const char* hdr =
            "timestamp,cpu_temp_c,cpu_power_w,cpu_core_max_w,cpu_clock_mhz,cpu_util_pct,"
            "ram_used_gb,ram_total_gb,ram_util_pct,"
            "gpu_temp_c,gpu_power_w,gpu_power_limit_w,gpu_clock_mhz,gpu_mem_clock_mhz,"
            "gpu_util_pct,gpu_fan_pct,gpu_vram_used_mb,gpu_vram_total_mb,gpu_throttle_hex,total_power_w\r\n";
        DWORD written = 0;
        WriteFile(h, hdr, (DWORD)strlen(hdr), &written, NULL);
    }

    double total_w = s->cpu_power_w + s->gpu_power_w;
    n = snprintf(
        buf, sizeof(buf),
        "%04u-%02u-%02uT%02u:%02u:%02u,%.1f,%.2f,%.2f,%.1f,%.1f,%.2f,%.2f,%.1f,%.1f,%.2f,%.1f,%u,%u,%u,%u,%u,%u,0x%llx,%.2f\r\n",
        s->year, s->month, s->day, s->hour, s->minute, s->second,
        s->cpu_temp_c,
        s->cpu_power_w, s->cpu_core_max_w, s->cpu_clock_mhz, s->cpu_util_pct,
        s->ram_used_gb, s->ram_total_gb, s->ram_util_pct,
        s->gpu_temp_c, s->gpu_power_w, s->gpu_power_limit_w,
        s->gpu_clock_mhz, s->gpu_mem_clock_mhz,
        s->gpu_util_pct, s->gpu_fan_pct,
        s->gpu_vram_used_mb, s->gpu_vram_total_mb,
        (unsigned long long)s->gpu_throttle_reasons,
        total_w
    );

    if (n > 0) {
        DWORD written = 0;
        WriteFile(h, buf, (DWORD)n, &written, NULL);
        // Force physical flush so a hard reset (stop code 0) preserves the last sample.
        FlushFileBuffers(h);
    }

    CloseHandle(h);
    return 1;
}

void vitals_sleep_ms(uint32_t ms) {
    Sleep(ms);
}

// Loads up to max_count most recent samples from today's CSV file into out_buf.
int32_t vitals_load_today_csv(const char* log_dir, VitalsSample* out_buf, int32_t max_count) {
    if (!log_dir || !out_buf || max_count <= 0) return 0;

    SYSTEMTIME st;
    GetLocalTime(&st);
    char path[512];
    snprintf(path, sizeof(path), "%s\\vitals-%04u-%02u-%02u.csv",
             log_dir, (unsigned)st.wYear, (unsigned)st.wMonth, (unsigned)st.wDay);

    FILE* f = fopen(path, "r");
    if (!f) return 0;

    char line[1024];
    if (!fgets(line, sizeof(line), f)) {
        fclose(f);
        return 0;
    }

    int has_cpu_temp = (strstr(line, "cpu_temp_c") != NULL) ? 1 : 0;

    // Ring buffer into out_buf so we always keep the most recent max_count rows.
    int32_t total = 0;
    int32_t head = 0;
    while (fgets(line, sizeof(line), f)) {
        VitalsSample s;
        memset(&s, 0, sizeof(s));
        unsigned yr = 0, mo = 0, dy = 0, hr = 0, mn = 0, sc = 0;
        unsigned long long th = 0;
        double tot_w = 0.0;
        int parsed = 0;

        if (has_cpu_temp) {
            parsed = sscanf(
                line,
                "%u-%u-%uT%u:%u:%u,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%u,%u,%u,%u,%u,%u,0x%llx,%lf",
                &yr, &mo, &dy, &hr, &mn, &sc,
                &s.cpu_temp_c,
                &s.cpu_power_w, &s.cpu_core_max_w, &s.cpu_clock_mhz, &s.cpu_util_pct,
                &s.ram_used_gb, &s.ram_total_gb, &s.ram_util_pct,
                &s.gpu_temp_c, &s.gpu_power_w, &s.gpu_power_limit_w,
                &s.gpu_clock_mhz, &s.gpu_mem_clock_mhz,
                &s.gpu_util_pct, &s.gpu_fan_pct,
                &s.gpu_vram_used_mb, &s.gpu_vram_total_mb,
                &th, &tot_w
            );
            if (parsed < 24) continue;
            s.cpu_temp_ok = (s.cpu_temp_c > 0.0) ? 1u : 0u;
        } else {
            parsed = sscanf(
                line,
                "%u-%u-%uT%u:%u:%u,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%u,%u,%u,%u,%u,%u,0x%llx,%lf",
                &yr, &mo, &dy, &hr, &mn, &sc,
                &s.cpu_power_w, &s.cpu_core_max_w, &s.cpu_clock_mhz, &s.cpu_util_pct,
                &s.ram_used_gb, &s.ram_total_gb, &s.ram_util_pct,
                &s.gpu_temp_c, &s.gpu_power_w, &s.gpu_power_limit_w,
                &s.gpu_clock_mhz, &s.gpu_mem_clock_mhz,
                &s.gpu_util_pct, &s.gpu_fan_pct,
                &s.gpu_vram_used_mb, &s.gpu_vram_total_mb,
                &th, &tot_w
            );
            if (parsed < 23) continue;
            s.cpu_temp_ok = 0u;
        }

        s.year = yr; s.month = mo; s.day = dy;
        s.hour = hr; s.minute = mn; s.second = sc;
        s.cpu_ok = 1u;
        s.gpu_ok = 1u;
        s.gpu_throttle_reasons = (uint64_t)th;

        out_buf[head] = s;
        head = (head + 1) % max_count;
        total++;
    }
    fclose(f);

    int32_t count = (total < max_count) ? total : max_count;
    if (total > max_count && head != 0) {
        // Rotate ring buffer into chronological order in-place using a small temp copy.
        VitalsSample* tmp = (VitalsSample*)malloc((size_t)count * sizeof(VitalsSample));
        if (tmp) {
            int32_t tail_len = count - head;
            memcpy(tmp, out_buf + head, (size_t)tail_len * sizeof(VitalsSample));
            memcpy(tmp + tail_len, out_buf, (size_t)head * sizeof(VitalsSample));
            memcpy(out_buf, tmp, (size_t)count * sizeof(VitalsSample));
            free(tmp);
        }
    }
    return count;
}
