#include <windows.h>
#include "IPlatform.h"
#include "IDeviceManager.h"
#include "ICPUEx.h"

static IPlatform* g_plat = nullptr;
static ICPUEx* g_cpu = nullptr;
static int g_inited = 0;

extern "C" __declspec(dllexport) int ryzen_temp_init(void) {
    if (g_inited) return g_cpu ? 1 : 0;
    g_inited = 1;
    IPlatform& p = GetPlatform();
    if (!p.Init(nullptr, true)) {
        return 0;
    }
    g_plat = &p;
    IDeviceManager& dm = p.GetIDeviceManager();
    g_cpu = static_cast<ICPUEx*>(dm.GetDevice(dtCPU, 0));
    return g_cpu ? 1 : 0;
}

extern "C" __declspec(dllexport) int ryzen_temp_read(double* temp_c_out, double* ppt_w_out) {
    if (!g_cpu) return 0;
    CPUParameters params;
    int rc = g_cpu->GetCPUParameters(params);
    if (rc != 0) return 0;
    if (temp_c_out) *temp_c_out = params.dTemperature;
    if (ppt_w_out) *ppt_w_out = (double)params.fPPTValue;
    return (params.dTemperature > 0.0 && params.dTemperature < 150.0) ? 1 : 0;
}

extern "C" __declspec(dllexport) void ryzen_temp_shutdown(void) {
    if (g_plat) {
        g_plat->UnInit();
        g_plat = nullptr;
    }
    g_cpu = nullptr;
    g_inited = 0;
}
