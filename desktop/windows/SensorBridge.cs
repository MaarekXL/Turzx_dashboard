using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Security.Principal;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;
using LibreHardwareMonitor.Hardware;

internal static class SensorBridge
{
    private static int Main(string[] args)
    {
        if (args.Length != 1)
            return 2;
        if (args[0] == "--self-test")
        {
            var serializer = new JavaScriptSerializer();
            var sample = new Dictionary<string, double> { { "cpu_temp", 42.5 } };
            return typeof(Computer).Assembly.GetName().Name == "LibreHardwareMonitorLib"
                && serializer.Serialize(sample) == "{\"cpu_temp\":42.5}" ? 0 : 1;
        }

        int parentId;
        if (!int.TryParse(args[0], out parentId))
            return 2;
        using (var identity = WindowsIdentity.GetCurrent())
        {
            if (!new WindowsPrincipal(identity).IsInRole(WindowsBuiltInRole.Administrator))
                return 0;
        }

        try
        {
            using (var parent = Process.GetProcessById(parentId))
                Monitor(parent);
            return 0;
        }
        catch (Exception error)
        {
            Console.Error.WriteLine(error.Message);
            return 1;
        }
    }

    private static IEnumerable<ISensor> ReadHardware(IHardware hardware)
    {
        hardware.Update();
        return hardware.Sensors.Concat(hardware.SubHardware.SelectMany(ReadHardware));
    }

    private static void Put(Dictionary<string, double> result, string key, IEnumerable<ISensor> sensors,
                            SensorType type, string pattern, bool average = false)
    {
        var readings = sensors.Where(sensor => sensor.SensorType == type && sensor.Value.HasValue
            && Regex.IsMatch(sensor.Name, pattern, RegexOptions.IgnoreCase))
            .Select(sensor => (double)sensor.Value.Value)
            .Where(value => !double.IsNaN(value) && !double.IsInfinity(value))
            .ToArray();
        if (readings.Length > 0)
            result[key] = average ? readings.Average() / 1000 : readings[0];
    }

    private static void Monitor(Process parent)
    {
        var machine = new Computer
        {
            IsCpuEnabled = true,
            IsMotherboardEnabled = true,
            IsControllerEnabled = true
        };
        var serializer = new JavaScriptSerializer();
        try
        {
            machine.Open();
            do
            {
                var cpu = machine.Hardware.Where(hardware => hardware.HardwareType == HardwareType.Cpu)
                    .SelectMany(ReadHardware).ToArray();
                var board = machine.Hardware.Where(hardware => hardware.HardwareType != HardwareType.Cpu)
                    .SelectMany(ReadHardware).ToArray();
                var result = new Dictionary<string, double>();
                Put(result, "cpu_temp", cpu, SensorType.Temperature, "CPU Package|Tctl|Tdie|Core Max");
                Put(result, "cpu_power", cpu, SensorType.Power, "CPU Package|Package Power|PPT");
                Put(result, "cpu_clock", cpu, SensorType.Clock, "^CPU Core #\\d|^Core #\\d", true);
                Put(result, "cpu_fan", board, SensorType.Fan, "CPU");
                Console.WriteLine(serializer.Serialize(result));
            } while (!parent.WaitForExit(1000));
        }
        finally
        {
            machine.Close();
        }
    }
}
