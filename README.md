# Vitals

A lightweight, native Windows hardware monitor and crash-safe CSV telemetry logger written in [Blood](https://blood-lang.org/).

## Features

- **Native GPU-accelerated UI** built with Blood's `ui` / `ui.app` packages — single ~1.5 MB executable, no Electron, no browser engine.
- **Responsive 4×2 live dashboard** in a clean orange-and-gray dark theme that scales smoothly as you resize the window:
  - **GPU:** Temperature (°C), Power (W / % TDP), VRAM (GB), Core & Memory Clocks, Fan %, Utilization %, NVML hardware/thermal throttle status
  - **CPU:** Die Temperature (°C, optional via AMD Ryzen Master SDK), Package & Max-Core Power (W via Windows RAPL/PDH), Actual Frequency (MHz), Load (%)
  - **System:** Combined CPU + GPU Power (W), System RAM (GB / %)
- **Interactive charts & history:**
  - **Drag to scrub** across any chart to inspect historical values and exact `HH:MM:SS` timestamps synced across all metrics.
  - **Click any chart to enlarge** into a full-window view with Window Min / Avg / Peak stats and quick metric switching (`Esc` to return).
  - **Adjustable time windows** (`1m`, `5m`, `15m`, `1h`, `All`) preloaded from today's CSV log on startup.
- **Custom Windows icon & taskbar pinning:** Multi-resolution icon (`assets/vitals.ico`, generated via `scripts/gen_icon.py` and embedded via `scripts/embed_icon.py`) plus explicit `AppUserModelID` for clean taskbar grouping and pinning.
- **Crash-safe CSV logging:** Appends daily rotating CSV files (`logs/vitals-YYYY-MM-DD.csv`) using `FILE_APPEND_DATA` + `FlushFileBuffers` on every sample so sudden resets preserve the last reading on disk.
- **Headless CLI mode:** Run without a window for silent background logging.

## Requirements

- Windows 10/11 (x86-64)
- [Blood](https://blood-lang.org/) compiler + Clang/LLVM 16+ (`clang`, `lld-link`)
- NVIDIA driver (`nvml.dll`, loaded dynamically at runtime)
- *(Optional, for AMD Ryzen CPU die temperature)* AMD Ryzen Master SDK (`AMDRyzenMasterDriverV29` + `Platform.dll` / `Device.dll`) and running elevated as Administrator

## Building

```powershell
blood check
blood build -o vitals.exe
```

### Optional: AMD Ryzen CPU Temperature Helper

If you have the AMD Ryzen Master SDK installed at `C:\Program Files\AMD\RyzenMasterSDK`:

```powershell
clang++ -shared -O2 `
  -I"C:\Program Files\AMD\RyzenMasterSDK\include" `
  c\ryzen_temp.cpp `
  -L"C:\Program Files\AMD\RyzenMasterSDK\lib" -lPlatform -lDevice `
  -o ryzen_temp.dll
```

Place `ryzen_temp.dll`, `Platform.dll`, and `Device.dll` next to `vitals.exe` and run `vitals.exe` as Administrator. Without it (or when run non-elevated), all other sensors continue working normally.

## Usage

```powershell
# Launch the desktop UI (logs every 1s to .\logs\vitals-YYYY-MM-DD.csv)
.\vitals.exe

# Headless background logging
.\vitals.exe --headless --interval 1

# Capture a fixed number of samples and exit
.\vitals.exe --samples 5 --interval 1
```

## License

MIT — see [LICENSE](LICENSE).
