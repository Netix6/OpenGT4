// USB access to our firmware's feature reports (0x81 to 0x84) with HidSharp (shipped with SimHub). Formats are in
// Gt4Calibration.cs, Gt4Keys.cs and Gt4Wheel.cs. C# 5.

using System;
using HidSharp;

namespace Gt4Volant
{
    public sealed class Gt4CalDevice : IDisposable
    {
        readonly HidStream _s;
        readonly int _featureLen;
        readonly object _lock = new object();

        Gt4CalDevice(HidStream s, int featureLen)
        {
            _s = s;
            _featureLen = featureLen;
        }

        // Opened wheel, or null. tooOld: our firmware is there but has no report 0x81 (needs an update).
        public static Gt4CalDevice Open(out bool tooOld)
        {
            tooOld = false;
            HidDevice d = Gt4Updater.FindOurs();
            if (d == null) {
                return null;
            }
            int len;
            try {
                len = d.GetMaxFeatureReportLength();
            } catch (Exception) {
                return null;
            }
            if (len < Gt4CalProtocol.ReportSize) {
                tooOld = true;
                return null;
            }
            HidStream s;
            if (!d.TryOpen(out s)) {
                return null;
            }
            return new Gt4CalDevice(s, len);
        }

        // Wheel state, or null (answer from another protocol). Throws if the wheel is gone.
        public Gt4CalState Read()
        {
            // HidSharp wants a buffer the size of the collection's largest feature report.
            byte[] b = new byte[_featureLen];
            b[0] = Gt4CalProtocol.ReportId;
            lock (_lock) {
                _s.GetFeature(b);
            }
            return Gt4CalProtocol.Parse(b);
        }

        // Mode 1 keys (protocol 4 and up; older firmwares refuse these reports). Throws if the wheel is gone; null if its
        // answer is unreadable.
        public ushort[] ReadKeys()
        {
            var keys = new ushort[Gt4Keys.Count];
            foreach (byte id in new[] { Gt4Keys.ReportLow, Gt4Keys.ReportHigh }) {
                byte[] b = new byte[_featureLen];
                b[0] = id;
                lock (_lock) {
                    _s.GetFeature(b);
                }
                if (!Gt4Keys.Parse(b, keys)) {
                    return null;
                }
            }
            return keys;
        }

        // Colors of the 8 button LEDs (R, G, B of LEDs 1-8) and, with withPressed (protocol 6), buttons pressed since the
        // previous read. Protocol 5 and up. Throws if the wheel is gone; null if its answer is unreadable.
        public byte[] ReadLeds(bool withPressed, out uint pressed)
        {
            byte[] b = new byte[_featureLen];
            b[0] = Gt4WheelLayout.LedsReport;
            lock (_lock) {
                _s.GetFeature(b);
            }
            byte[] rgb;
            return Gt4WheelLayout.ParseLeds(b, withPressed, out rgb, out pressed) ? rgb : null;
        }

        // r: report built by Gt4CalProtocol.Command (through Gt4CalSender).
        public void Send(byte[] r)
        {
            byte[] b = new byte[_featureLen];
            Array.Copy(r, b, r.Length);
            lock (_lock) {
                _s.SetFeature(b);
            }
        }

        public void Dispose()
        {
            lock (_lock) {
                _s.Dispose();
            }
        }
    }
}
