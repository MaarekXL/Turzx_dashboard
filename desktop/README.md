# TURZX Dashboard for Windows and Linux

The Qt 6 application runs a live dashboard on the **USBPCMonitor 3.5″ Rev A**. It uses USB serial to drive the 480 × 320 screen. Automatic detection looks for `USB35INCHIPSV2` or USB VID/PID `1A86:5722`, then validates the model's reply.

## Install

Download a successful [Desktop builds](https://github.com/MaarekXL/Turzx_dashboard/actions/workflows/desktop.yml) run's artifact. GitHub requires sign-in for Actions artifact downloads.

- **Windows x64.** Download the `turzx-dashboard-windows-setup-x64` artifact, extract the ZIP and run `TURZX-Dashboard-Setup-x64.exe`. Choose **English** or **Français** in setup. It installs for your account, adds a Start menu shortcut and registers an uninstaller. **Run TURZX with administrator privileges (recommended)** is checked by default. Windows asks for approval when you launch the installed app so it can access protected CPU sensors. You can also use the portable `turzx-dashboard-windows-x64` artifact and run `bin/turzx-dashboard.exe` after extraction.
- **Ubuntu 24.04 x64.** Extract the compressed tarball inside the artifact. Install `libqt6widgets6t64`, `libqt6serialport6` and `qt6-qpa-plugins` with APT, then run `bin/turzx-dashboard` from the extracted directory. Build from source for other Linux distributions or architectures.

Close the manufacturer's application or any running Python dashboard before opening the same serial port. On Linux, your user needs access to the serial device. For Ubuntu's usual `dialout` group, run `sudo usermod -aG dialout "$USER"` and sign out and back in. Check the actual device's group if your distribution uses different permissions.

## Use the dashboard

- **System tray.** Open the window, turn the screen on or off, pick a brightness preset or change the active theme. This menu is available on desktops that provide a system tray. Close the window to leave the app in the tray, or use **Quit** to release the port.
- **Display controls.** Choose automatic or manual port detection, set orientation, adjust screen brightness from 0 to 50% with the slider or percentage field, and choose a refresh interval. Portrait modes rotate the landscape composition. **Clear & pause** clears the screen until you resume, re-enable the screen or apply a theme. **Reset** re-identifies the screen after it restarts.
- **Preview.** Select a theme to preview it with current readings. **Apply theme** sends it to the LCD. You can also launch with `--preview-only` to use the theme interface without opening USB serial. Use `--start-minimized` to start in the tray when available.
- **Language.** Use **Display → Language** or **Écran → Langue** to switch between English and French. The app reloads the window and remembers your choice. On first launch, it uses the installer language or the system language for a portable build.

Basic CPU, memory, disk, network and system telemetry runs natively on each platform. Use **Display → Graphics card** to select a detected NVIDIA, AMD or Intel adapter. The dashboard uses NVML for NVIDIA readings and LibreHardwareMonitor for vendor sensors on Windows. Linux uses the driver's readable DRM and `hwmon` attributes. The values available depend on the adapter and driver.

On Windows, the sensor bridge looks for Intel package or core temperatures and AMD Tdie/Tctl readings supported by LibreHardwareMonitor. Clear the setup option or decline the Windows prompt to run with standard permissions. If PawnIO denies access, click **Enable CPU sensors** in the window and approve the prompt to restart the dashboard with administrator rights for that session. If the status says **PawnIO unavailable**, check the [PawnIO driver](https://github.com/namazso/PawnIO.Setup/releases). Linux reads CPU temperatures from kernel `hwmon` and package energy from `powercap` where available. Missing readings display **—**. The Windows sensor priorities follow [PMN-Manager's Waveshare agent](https://github.com/MaarekXL/PMN-Manager/tree/main/agent/windows-sensors).

## Import a theme

Use **Preview a file…** and select a PNG for a static screen or a version 1 JSON manifest for a live layout. A manifest can reference a PNG next to it. The app checks the layout, metrics and artwork, then shows the staged result in the current orientation. Switch **Use sample data** on to check the layout even when readings are unavailable. **Add to library** saves the validated content. Then select **Apply theme** to send it to the LCD.

The **Help** tab includes the PNG and JSON walkthrough in English and French. You can preview the sample directly or save [its JSON source](assets/theme-example.json) as a starting point. The bundled native layouts for Cyber, Apollo Core and BIOS Demon Core live in [assets](assets).

For layouts from the manufacturer's software, import the PNG background and describe its live widgets in a JSON manifest. The manufacturer's proprietary theme files require conversion.

```json
{
  "version": 1,
  "name": "Minimal clock",
  "description": "Time and CPU usage",
  "background": "background.png",
  "accent": "#7de9c4",
  "widgets": [
    { "type": "text", "rect": [22, 24, 230, 46], "metric": "clock", "size": 28 },
    { "type": "bar", "rect": [22, 82, 150, 8], "metric": "cpu_usage" }
  ]
}
```

Coordinates are `[x, y, width, height]` on a 480 × 320 canvas. Widgets are drawn in file order. Supported types are `panel`, `text`, `bar` and `spark`. Text can show a literal `value` or a `metric` with an optional `label`, `unit`, `precision`, `size` and `color`. Bars and sparklines accept a numeric metric and optional `max`. The `background` field is optional. PNGs are scaled to fit the canvas while preserving their aspect ratio.

| Group | Metric keys |
| --- | --- |
| CPU | `cpu_name`, `cpu_usage`, `cpu_temp`, `cpu_power`, `cpu_clock` (GHz), `cpu_fan` (RPM) |
| GPU | `gpu_name`, `gpu_usage`, `gpu_temp`, `gpu_power`, `gpu_clock` (MHz), `gpu_fan` (%) |
| Memory and storage | `ram_used`, `ram_total`, `ram_percent`, `vram_used`, `vram_total`, `vram_percent`, `disk_used`, `disk_total`, `disk_usage` |
| Network and system | `net_down`, `net_up` (MiB/s), `host`, `os`, `clock`, `date`, `uptime` |

Memory and storage capacities are in GiB. Temperatures are in °C and power readings are in watts.

## Build from source

You need Qt 6.4 or newer with **Widgets**, **Serial Port** and **Linguist Tools**, CMake 3.21 or newer, and a C11/C++17 toolchain. On Windows, use an x64 Visual Studio developer shell and the matching Qt MSVC SDK.

```powershell
cmake -S . -B build -A x64 -DCMAKE_PREFIX_PATH="C:/Qt/6.8.3/msvc2022_64"
cmake --build build --config Release
# Add your Qt SDK's bin directory to PATH for CTest.
$env:PATH = "C:\Qt\6.8.3\msvc2022_64\bin;$env:PATH"
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix (Join-Path $PWD 'stage')
```

To build the Windows installer, install Inno Setup 6 and pass the compiler and staging paths to the build script.

```powershell
./desktop/windows/build-installer.ps1 -Iscc "C:\Program Files (x86)\Inno Setup 6\ISCC.exe" -Stage stage -Output installer
```

On Ubuntu 24.04 or Debian, install `build-essential cmake ninja-build qt6-base-dev libqt6serialport6-dev qt6-tools-dev qt6-translations-l10n`. Python 3 enables the optional Linux serial integration test.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix "$HOME/.local"
```

The automated checks cover C packet encoding, theme imports and rendering, and application startup in preview mode. On Linux a pseudo-terminal also exercises the real Qt serial code through identification, power off and on, a partial update, clear and resume, and reset and reconnection.

The Rev A protocol is derived from [turing-smart-screen-python](https://github.com/mathoudebine/turing-smart-screen-python). See the [project license](../LICENSE) and the [LibreHardwareMonitor notices](../external/LibreHardwareMonitor/LICENSE).
