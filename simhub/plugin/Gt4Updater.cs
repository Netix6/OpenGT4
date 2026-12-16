// Wheel update over USB with HidSharp (shipped with SimHub). The sequence itself is in Gt4Protocol.cs
// (Gt4Transfer), tested on the PC against a fake bootloader. Here: find the devices, switch the wheel to GT4BOOT,
// and refuse risky cases (SimPro open, bootloader already used, another wheel).

using System;
using System.Diagnostics;
using System.Threading;
using HidSharp;

namespace Gt4Volant
{
    public class Gt4Updater
    {
        const int OurVid = 0x1209, OurPid = 0x0001;         // our firmware (pid.codes shared test PID)
        const string OurName = "OpenGT4";
        const string OurOldName = "GT4 maison";             // name used by older OpenGT4 firmwares
        const int SimagicVid = 0x0483, SimagicPid = 0x0524; // Simagic firmware and GT4BOOT bootloader
        const string SimagicName = "GT4";                   // the GT1 has the same VID/PID: exact name required
        const string BootName = "GT4BOOT";

        // Only a fresh bootloader is written to: a transfer cut earlier (by us, by SimPro, before a SimHub restart) leaves
        // it a started block that the erase does not clear, and the image would be shifted. Fresh = seen appearing while
        // the plugin runs (after our 80 0C 54, or a replug), and not used yet.
        static readonly object s_lock = new object();
        static bool s_bootPresent = FindBootloader() != null;
        static bool s_bootFresh; // false at first: a GT4BOOT already there when SimHub starts is of unknown origin

        static Gt4Updater()
        {
            DeviceList.Local.Changed += delegate { RefreshBootState(); };
        }

        static void RefreshBootState()
        {
            lock (s_lock) {
                bool now = FindBootloader() != null;
                if (now && !s_bootPresent) {
                    s_bootFresh = true;
                } else if (!now) {
                    s_bootFresh = false;
                }
                s_bootPresent = now;
            }
        }

        // True, once, if the bootloader present is fresh (it then counts as used).
        static bool TakeFreshBootloader()
        {
            RefreshBootState();
            lock (s_lock) {
                bool fresh = s_bootPresent && s_bootFresh;
                s_bootFresh = false;
                return fresh;
            }
        }

        readonly Action<string> _status;
        readonly Action<int> _progress; // 0 to 100

        public Gt4Updater(Action<string> status, Action<int> progress)
        {
            _status = status;
            _progress = progress;
        }

        // Collection carrying feature report 0x80 (at least 11 bytes), with the exact product name.
        static HidDevice FindCommandDevice(int vid, int pid, string name)
        {
            foreach (HidDevice d in DeviceList.Local.GetHidDevices(vid, pid)) {
                try {
                    if (d.GetMaxFeatureReportLength() >= Gt4Protocol.ReportSize && d.GetProductName() == name) {
                        return d;
                    }
                } catch (Exception) {
                    // device going away: ignored
                }
            }
            return null;
        }

        static HidDevice FindBootloader() { return FindCommandDevice(SimagicVid, SimagicPid, BootName); }

        // Our firmware, under its current name or the old one (a wheel not updated yet).
        internal static HidDevice FindOurs()
        {
            return FindCommandDevice(OurVid, OurPid, OurName) ?? FindCommandDevice(OurVid, OurPid, OurOldName);
        }

        static HidDevice FindSimagic() { return FindCommandDevice(SimagicVid, SimagicPid, SimagicName); }

        // True if the plugged wheel runs the Simagic firmware (the plugin then asks for confirmation).
        public static bool RunningSimagic() { return FindOurs() == null && FindSimagic() != null; }

        static HidDevice WaitFor(Func<HidDevice> find, int timeoutMs)
        {
            DateTime end = DateTime.UtcNow.AddMilliseconds(timeoutMs);
            while (DateTime.UtcNow < end) {
                HidDevice d = find();
                if (d != null) {
                    return d;
                }
                Thread.Sleep(200);
            }
            return null;
        }

        static void RefuseIfSimPro()
        {
            if (Process.GetProcessesByName("simpro3").Length > 0) {
                throw new Exception("SimPro is open: close it first, it would also offer to write to the wheel");
            }
        }

        // HidSharp wants a buffer the size of the collection's largest feature report: pad to it.
        class HidLink : IBootLink
        {
            readonly HidStream _s;
            readonly int _featureLen;
            readonly byte[] _buf;

            public HidLink(HidDevice d, HidStream s)
            {
                _s = s;
                _featureLen = d.GetMaxFeatureReportLength();
                _buf = new byte[Math.Max(64, d.GetMaxInputReportLength())];
            }

            public void SetFeature(byte[] report)
            {
                byte[] b = new byte[_featureLen];
                Array.Copy(report, b, report.Length);
                _s.SetFeature(b);
            }

            public byte[] Read(int timeoutMs)
            {
                _s.ReadTimeout = Math.Max(1, timeoutMs);
                try {
                    int n = _s.Read(_buf, 0, _buf.Length);
                    byte[] r = new byte[n];
                    Array.Copy(_buf, r, n);
                    return r;
                } catch (TimeoutException) {
                    return null;
                }
            }
        }

        static void SendEnter(HidDevice wheel)
        {
            HidStream s;
            if (!wheel.TryOpen(out s)) {
                throw new Exception("can't open the wheel");
            }
            using (s) {
                try {
                    new HidLink(wheel, s).SetFeature(Gt4Protocol.EnterBootloader());
                } catch (Exception) {
                    // The wheel resets as soon as the request completes, so an error here is not necessarily one.
                }
            }
        }

        // Sends 80 0C 54 to the running wheel (our firmware, or Simagic's if allowSimagic). False if there is none.
        public bool EnterBootloader(bool allowSimagic)
        {
            HidDevice wheel = FindOurs();
            if (wheel == null && allowSimagic) {
                wheel = FindSimagic();
            }
            if (wheel == null) {
                return false;
            }
            SendEnter(wheel);
            return true;
        }

        // file: the OpenGT4 .bin as is (firmware, then its trailer, checked and stripped before sending).
        public void Update(byte[] file, bool allowSimagic)
        {
            string refused;
            byte[] image = Gt4Protocol.Unwrap(file, out refused);
            if (image != null) {
                refused = Gt4Protocol.CheckImage(image);
            }
            if (refused != null) {
                throw new Exception("file refused: " + refused);
            }
            RefuseIfSimPro();

            RefreshBootState();
            HidDevice boot = FindBootloader();
            if (boot == null) {
                _status("Switching the wheel to update mode…");
                if (!EnterBootloader(allowSimagic)) {
                    throw new Exception("wheel not found (is it plugged in over USB?)");
                }
                boot = WaitFor(FindBootloader, 10000);
                if (boot == null) {
                    throw new Exception("the wheel didn't switch to GT4BOOT");
                }
            }
            if (!TakeFreshBootloader()) {
                throw new Exception("the wheel was already in update mode (an earlier update may have been cut off): "
                    + "unplug it, plug it back in, then start again");
            }

            HidStream s;
            if (!boot.TryOpen(out s)) {
                throw new Exception("can't open GT4BOOT");
            }
            using (s) {
                var link = new HidLink(boot, s);
                if (!Gt4Transfer.Hello(link)) {
                    throw new Exception("this bootloader doesn't answer like the GT4's: nothing was written");
                }
                _status("Erasing, then writing…");
                Gt4Transfer.Write(link, image, _progress);
            }

            _status("Restarting the wheel…");
            if (WaitFor(FindOurs, 15000) == null) {
                throw new Exception("firmware written, but the wheel doesn't come back: unplug it and plug it back in");
            }
        }
    }
}
