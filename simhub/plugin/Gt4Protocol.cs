// Protocol of the Simagic USB bootloader (GT4BOOT), captured from an update done by SimPro: 11-byte feature
// reports (ID 0x80 included), answers as input reports 0x80 on endpoint 1.
// Pure logic, no HidSharp: tested on the PC.
// Written for the .NET Framework C# 5 compiler (csc.exe, ships with Windows).

using System;
using System.Collections.Generic;

namespace Gt4Volant
{
    public static class Gt4Protocol
    {
        public const int ReportSize = 11;     // ID included, as the original firmware
        public const byte ReportId = 0x80;

        // Firmware: 0x08008000 to 0x0801E000 (what the bootloader erases and writes, 88 KB).
        public const uint AppStart = 0x08008000u;
        public const uint AppEnd = 0x0801E000u;
        public const int AppMaxSize = (int)(AppEnd - AppStart);

        public const int PacketsPerAck = 25;  // 25 packets of 8 bytes = 200 bytes, then the bootloader writes

        // Expected answers (bytes 2-3, low byte first).
        public const ushort ReplyVersion = 0x0456; // to 80 0C 23 01 and 80 0C 21 03
        public const ushort ReplyOk = 0x0654;      // 80 0F 54 06: erase, block written, finish

        // 11-byte report: 80, command, the given bytes, then zeros.
        public static byte[] Report(byte command, params byte[] data)
        {
            if (data.Length > ReportSize - 2) {
                throw new ArgumentException("report too long");
            }
            byte[] r = new byte[ReportSize];
            r[0] = ReportId;
            r[1] = command;
            Array.Copy(data, 0, r, 2, data.Length);
            return r;
        }

        // Switch to the bootloader, understood by our firmware and the Simagic firmware (as SimPro sends it).
        public static byte[] EnterBootloader() { return Report(0x0C, 0x54, 0x02); }

        public static byte[] Hello1() { return Report(0x0C, 0x23, 0x01); }
        public static byte[] Hello2() { return Report(0x0C, 0x21, 0x03); }
        public static byte[] Erase() { return Report(0x0F, 0x25, 0x01); }
        public static byte[] Finish() { return Report(0x0F, 0x01, 0x03); }

        // True if an input report is the expected answer: 80, command, value (low byte first).
        public static bool IsReply(byte[] report, byte command, ushort value)
        {
            return report != null && report.Length >= 4 && report[0] == ReportId && report[1] == command
                && report[2] == (byte)(value & 0xFF) && report[3] == (byte)(value >> 8);
        }

        // Trailer added by tools/fw_trailer.c: "OGT4", then the zip CRC-32 of everything before.
        public const int TrailerSize = 8;
        static readonly byte[] TrailerMagic = { (byte)'O', (byte)'G', (byte)'T', (byte)'4' };

        public static uint Crc32(byte[] data, int length)
        {
            uint c = 0xFFFFFFFFu;
            for (int i = 0; i < length; i++) {
                c ^= data[i];
                for (int k = 0; k < 8; k++) {
                    c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
                }
            }
            return ~c;
        }

        // The firmware without its trailer, or null with the reason: not an OpenGT4 .bin, or damaged.
        public static byte[] Unwrap(byte[] file, out string refused)
        {
            refused = null;
            if (file == null || file.Length <= TrailerSize) {
                refused = "empty or too short file";
                return null;
            }
            int n = file.Length - TrailerSize;
            for (int i = 0; i < TrailerMagic.Length; i++) {
                if (file[n + i] != TrailerMagic[i]) {
                    refused = "not an OpenGT4 firmware (no signature at the end of the file)";
                    return null;
                }
            }
            if (BitConverter.ToUInt32(file, n + TrailerMagic.Length) != Crc32(file, n)) {
                refused = "damaged file (wrong checksum)";
                return null;
            }
            byte[] image = new byte[n];
            Array.Copy(file, image, n);
            return image;
        }

        // null if the file can be sent, otherwise the reason. A wrong file (linked at 0x08000000, a full 512 KB backup,
        // something that is not a firmware) would leave the wheel without an application, stuck in GT4BOOT, so it is
        // refused before anything is erased.
        public static string CheckImage(byte[] image)
        {
            if (image == null || image.Length < 8) {
                return "empty or too short file";
            }
            if (image.Length > AppMaxSize) {
                return "file too large (" + image.Length + " bytes, " + AppMaxSize + " at most)";
            }
            uint sp = BitConverter.ToUInt32(image, 0);
            uint reset = BitConverter.ToUInt32(image, 4);
            // Same test the bootloader runs before jumping to the application.
            if ((sp & 0x2FFE0000u) != 0x20000000u) {
                return "initial stack 0x" + sp.ToString("X8") + " refused by the bootloader: not a firmware for this wheel";
            }
            if ((reset & 1u) == 0 || reset < AppStart || reset >= AppStart + (uint)image.Length) {
                return "entry point 0x" + reset.ToString("X8") + " outside the file: firmware not linked at 0x08008000";
            }
            return null;
        }

        // Full expected answer to 80 0C 23 01, as captured from the GT4 bootloader (Nations MCU). Another bootloader
        // (other wheel, other MCU) would answer differently, and nothing is written to it.
        public static readonly byte[] Hello1Reply = { 0x80, 0x0C, 0x56, 0x04, 0, 0, 0, 0, 0, 0, 0 };

        // True if the received report starts with the expected bytes.
        public static bool IsExactly(byte[] report, byte[] expected)
        {
            if (report == null || report.Length < expected.Length) {
                return false;
            }
            for (int i = 0; i < expected.Length; i++) {
                if (report[i] != expected[i]) {
                    return false;
                }
            }
            return true;
        }

        // Data packets 80 0E: 8 bytes each, swapped in pairs (the bootloader puts them back in order), the last one
        // padded with 0xFF (erased flash).
        public static List<byte[]> DataPackets(byte[] image)
        {
            int padded = (image.Length + 7) / 8 * 8;
            var packets = new List<byte[]>(padded / 8);
            for (int offset = 0; offset < padded; offset += 8) {
                byte[] d = new byte[8];
                for (int i = 0; i < 8; i++) {
                    int src = offset + (i ^ 1);
                    d[i] = src < image.Length ? image[src] : (byte)0xFF;
                }
                packets.Add(Report(0x0E, d));
            }
            return packets;
        }
    }

    // Link to the bootloader: HidSharp in the plugin (Gt4Updater.cs), a fake bootloader in the tests.
    public interface IBootLink
    {
        void SetFeature(byte[] report);  // 11 bytes, ID 0x80 included
        byte[] Read(int timeoutMs);      // one input report (ID first), or null after timeoutMs
    }

    // SimPro's sequence once in GT4BOOT. The bootloader must be fresh (no cut transfer before): it keeps a started
    // block in memory that the erase does not clear.
    public static class Gt4Transfer
    {
        static void Expect(IBootLink link, byte command, ushort value, int timeoutMs, string step)
        {
            DateTime end = DateTime.UtcNow.AddMilliseconds(timeoutMs);
            while (DateTime.UtcNow < end) {
                byte[] r = link.Read(Math.Max(1, (int)(end - DateTime.UtcNow).TotalMilliseconds));
                if (Gt4Protocol.IsReply(r, command, value)) {
                    return;
                }
            }
            throw new Exception("no answer from the bootloader (" + step + ")");
        }

        // Handshake: false if this is not the expected bootloader (nothing was erased).
        public static bool Hello(IBootLink link)
        {
            link.SetFeature(Gt4Protocol.Hello1());
            DateTime end = DateTime.UtcNow.AddMilliseconds(2000);
            while (DateTime.UtcNow < end) {
                byte[] r = link.Read(Math.Max(1, (int)(end - DateTime.UtcNow).TotalMilliseconds));
                // Answer to 80 0C (except 80 0C 55 02, which the bootloader sends by itself at startup).
                if (r != null && r.Length >= 3 && r[0] == Gt4Protocol.ReportId && r[1] == 0x0C && r[2] != 0x55) {
                    if (!Gt4Protocol.IsExactly(r, Gt4Protocol.Hello1Reply)) {
                        return false;
                    }
                    link.SetFeature(Gt4Protocol.Hello2());
                    Expect(link, 0x0C, Gt4Protocol.ReplyVersion, 2000, "80 0C 21 03");
                    return true;
                }
            }
            return false;
        }

        // Erase, data in blocks of 25 packets (acknowledged after each), finish. The bootloader then jumps to the new
        // firmware.
        public static void Write(IBootLink link, byte[] image, Action<int> progress)
        {
            link.SetFeature(Gt4Protocol.Erase());
            Expect(link, 0x0F, Gt4Protocol.ReplyOk, 10000, "erase");
            List<byte[]> packets = Gt4Protocol.DataPackets(image);
            for (int i = 0; i < packets.Count; i++) {
                link.SetFeature(packets[i]);
                if ((i + 1) % Gt4Protocol.PacketsPerAck == 0) {
                    Expect(link, 0x0F, Gt4Protocol.ReplyOk, 3000, "block " + ((i + 1) / Gt4Protocol.PacketsPerAck));
                    progress((i + 1) * 100 / packets.Count);
                }
            }
            link.SetFeature(Gt4Protocol.Finish());
            Expect(link, 0x0F, Gt4Protocol.ReplyOk, 3000, "end");
            progress(100);
        }
    }
}
