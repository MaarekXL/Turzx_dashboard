using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;
using LibreHardwareMonitor.Hardware;
using Microsoft.Win32.SafeHandles;

internal static class SensorBridge
{
    // Sensor priorities adapted from PMN-Manager's Waveshare Windows agent.
    private static readonly string[] CpuTemperatures = {
        "CPU Package", "Core (Tdie)", "CPU (Tdie)", "Tdie", "Core (Tctl/Tdie)",
        "CPU (Tctl/Tdie)", "Tctl/Tdie", "Core Max", "Core Average", "Tctl"
    };
    private const string Z87mGaming = "MSI Z87M GAMING (MS-7866)";
    private const string Nct6779CpuFan = "/lpc/nct6779d/0/fan/1";

    [DllImport("kernel32.dll", EntryPoint = "CreateFileW", CharSet = CharSet.Unicode, SetLastError = true, ExactSpelling = true)]
    private static extern SafeFileHandle Open(string path, uint access, uint share, IntPtr security,
                                               uint mode, uint flags, IntPtr template);

    private static string DriverStatus()
    {
        using (var handle = Open(@"\\?\GLOBALROOT\Device\PawnIO", 0xC0000000, 3, IntPtr.Zero, 3, 0, IntPtr.Zero))
        {
            if (!handle.IsInvalid)
                return "available";
            int error = Marshal.GetLastWin32Error();
            if (error == 5)
                return "access_denied";
            return error == 2 || error == 3 ? "driver_unavailable" : "unavailable";
        }
    }

    private static int Main(string[] args)
    {
        if (args.Length == 1 && args[0] == "--self-test")
        {
            var sample = new[] {
                new Measurement("CPU Package", SensorType.Temperature, 0),
                new Measurement("Core (Tctl/Tdie)", SensorType.Temperature, 76),
                new Measurement("Core (Tdie)", SensorType.Temperature, 65),
                new Measurement("D3D 3D", SensorType.Load, 24),
                new Measurement("D3D Copy", SensorType.Load, 2)
            };
            double? temperature = Pick(sample, SensorType.Temperature, 0.1, 150, CpuTemperatures);
            var genericFans = new[] {
                new Measurement("Fan #1", SensorType.Fan, 1300, "/lpc/nct6779d/0/fan/0"),
                new Measurement("Fan #2", SensorType.Fan, 1800, Nct6779CpuFan)
            };
            return typeof(Computer).Assembly.GetName().Name == "LibreHardwareMonitorLib"
                && temperature == 65 && GraphicsLoad(sample) == 24
                && CpuFanSpeed(genericFans, Z87mGaming) == 1800
                && CpuFanSpeed(genericFans.Take(1), Z87mGaming) == null
                && CpuFanSpeed(genericFans, "Other motherboard") == null
                && CpuFanSpeed(genericFans.Concat(new[] { new Measurement("CPU Fan", SensorType.Fan, 0) }),
                    Z87mGaming) == 0
                && Pick(sample.Take(1), SensorType.Temperature, 0.1, 150, CpuTemperatures) == null ? 0 : 1;
        }

        int parentId;
        bool once = args.Length == 2 && args[0] == "--once";
        Console.OutputEncoding = new UTF8Encoding(false);
        try
        {
            if (once)
            {
                using (var output = new StreamWriter(args[1], false, new UTF8Encoding(false)))
                    Monitor(null, output);
            }
            else if (args.Length == 1 && int.TryParse(args[0], out parentId))
            {
                using (var parent = Process.GetProcessById(parentId))
                    Monitor(parent, Console.Out);
            }
            else
                return 2;
            return 0;
        }
        catch (Exception error)
        {
            Console.Error.WriteLine(error.Message);
            return 1;
        }
    }

    private sealed class Measurement
    {
        public readonly string Name;
        public readonly SensorType Type;
        public readonly double Value;
        public readonly string Identifier;

        public Measurement(string name, SensorType type, double value, string identifier = null)
        {
            Name = name;
            Type = type;
            Value = value;
            Identifier = identifier;
        }
    }

    private static IEnumerable<Measurement> ReadHardware(IHardware hardware)
    {
        bool updated = false;
        try
        {
            hardware.Update();
            updated = true;
        }
        catch (Exception error)
        {
            Console.Error.WriteLine(error.Message);
        }
        if (!updated)
            yield break;
        foreach (var sensor in hardware.Sensors)
        {
            var value = sensor.Value;
            if (value.HasValue && !float.IsNaN(value.Value) && !float.IsInfinity(value.Value))
                yield return new Measurement(sensor.Name, sensor.SensorType, value.Value,
                    sensor.SensorType == SensorType.Fan ? sensor.Identifier.ToString() : null);
        }
        foreach (var child in hardware.SubHardware)
        foreach (var measurement in ReadHardware(child))
            yield return measurement;
    }

    private static Measurement Find(IEnumerable<Measurement> sensors, SensorType type, double min,
                                    double max, params string[] names)
    {
        foreach (var name in names)
        {
            var reading = sensors.FirstOrDefault(sensor => sensor.Type == type && sensor.Value >= min
                && sensor.Value <= max && string.Equals(sensor.Name, name, StringComparison.OrdinalIgnoreCase));
            if (reading != null)
                return reading;
        }
        return null;
    }

    private static double? Pick(IEnumerable<Measurement> sensors, SensorType type, double min,
                                double max, params string[] names)
    {
        var reading = Find(sensors, type, min, max, names);
        return reading == null ? (double?)null : reading.Value;
    }

    private static double? GraphicsLoad(IEnumerable<Measurement> sensors)
    {
        return Pick(sensors, SensorType.Load, 0, 100, "GPU Core", "GPU Total", "GPU 3D")
            ?? sensors.Where(sensor => sensor.Type == SensorType.Load && sensor.Value >= 0
                && sensor.Value <= 100 && sensor.Name.StartsWith("D3D", StringComparison.OrdinalIgnoreCase))
                .Select(sensor => (double?)sensor.Value).DefaultIfEmpty().Max();
    }

    private static double? CpuFanSpeed(IEnumerable<Measurement> sensors, string motherboard)
    {
        var fans = sensors.Where(sensor => sensor.Type == SensorType.Fan);
        var named = fans.FirstOrDefault(sensor => sensor.Name.IndexOf("CPU", StringComparison.OrdinalIgnoreCase) >= 0);
        if (named != null)
            return named.Value;
        if (!string.Equals(motherboard, Z87mGaming, StringComparison.OrdinalIgnoreCase))
            return null;

        // NCT6779D channel 1 reads CPUFANIN from bank 4, index B2h (datasheet section 8.7.1).
        var tachometer = fans.FirstOrDefault(sensor => sensor.Identifier == Nct6779CpuFan);
        return tachometer == null ? (double?)null : tachometer.Value;
    }

    private static void Put(Dictionary<string, double> result, string key, double? value)
    {
        if (value.HasValue)
            result[key] = value.Value;
    }

    private static object ReadGpu(IHardware device, string vendor)
    {
        var sensors = ReadHardware(device).ToArray();
        var metrics = new Dictionary<string, double>();
        Put(metrics, "gpu_temp", Pick(sensors, SensorType.Temperature, 0.1, 150, "GPU Core", "GPU Temperature"));
        Put(metrics, "gpu_usage", GraphicsLoad(sensors));
        Put(metrics, "gpu_clock", Pick(sensors, SensorType.Clock, 0, 20000, "GPU Core", "GPU Clock", "GPU Render"));
        Put(metrics, "gpu_power", Pick(sensors, SensorType.Power, 0, 10000, "GPU Total", "GPU Board",
            "GPU Package", "GPU PPT", "GPU Power", "GPU Core"));
        Put(metrics, "gpu_fan", Pick(sensors, SensorType.Control, 0, 100, "GPU Fan", "GPU Fan 1"));
        var total = Pick(sensors, SensorType.SmallData, 0.1, 1000 * 1024,
            "GPU Memory Total", "D3D Dedicated Memory Total");
        var used = Pick(sensors, SensorType.SmallData, 0, 1000 * 1024,
            "GPU Memory Used", "D3D Dedicated Memory Used");
        Put(metrics, "vram_total", total / 1024);
        Put(metrics, "vram_used", used / 1024);
        if (total.HasValue && used.HasValue && used.Value <= total.Value)
            Put(metrics, "vram_percent", used.Value * 100 / total.Value);
        return new { key = "lhm:" + device.Identifier, name = device.Name, vendor = vendor, numbers = metrics };
    }

    private static void Monitor(Process parent, TextWriter output)
    {
        var machine = new Computer
        {
            IsCpuEnabled = true, IsGpuEnabled = true, IsMotherboardEnabled = true, IsControllerEnabled = true
        };
        var serializer = new JavaScriptSerializer();
        var driver = DriverStatus();
        try
        {
            machine.Open();
            var motherboard = machine.Hardware.FirstOrDefault(device => device.HardwareType == HardwareType.Motherboard);
            var motherboardName = motherboard == null ? null : motherboard.Name;
            do
            {
                var cpu = new List<Measurement>();
                var board = new List<Measurement>();
                var gpus = new List<object>();
                foreach (var device in machine.Hardware)
                {
                    switch (device.HardwareType)
                    {
                        case HardwareType.Cpu: cpu.AddRange(ReadHardware(device)); break;
                        case HardwareType.GpuNvidia: gpus.Add(ReadGpu(device, "nvidia")); break;
                        case HardwareType.GpuAmd: gpus.Add(ReadGpu(device, "amd")); break;
                        case HardwareType.GpuIntel: gpus.Add(ReadGpu(device, "intel")); break;
                        default: board.AddRange(ReadHardware(device)); break;
                    }
                }
                var numbers = new Dictionary<string, double>();
                var temperature = Find(cpu, SensorType.Temperature, 0.1, 150, CpuTemperatures);
                if (temperature != null)
                    numbers["cpu_temp"] = temperature.Value;
                Put(numbers, "cpu_power", Pick(cpu, SensorType.Power, 0.1, 1000,
                    "CPU Package", "Package", "Package Power", "PPT"));
                Put(numbers, "cpu_clock", cpu.Where(sensor => sensor.Type == SensorType.Clock && sensor.Value > 0
                        && Regex.IsMatch(sensor.Name, @"^(CPU )?Core #\d", RegexOptions.IgnoreCase))
                    .Select(sensor => (double?)sensor.Value / 1000).DefaultIfEmpty().Average());
                Put(numbers, "cpu_fan", CpuFanSpeed(board, motherboardName));
                output.WriteLine(serializer.Serialize(new {
                    numbers = numbers, gpus = gpus, driver = driver,
                    cpuSource = temperature == null ? null : temperature.Name
                }));
                output.Flush();
            } while (parent != null && !parent.WaitForExit(1000));
        }
        finally
        {
            machine.Close();
        }
    }
}
