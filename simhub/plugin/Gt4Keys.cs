// Mode 1 keys (rear switch): firmware format (src/keys_logic.h), feature reports 0x82 and 0x83, and conversion of a
// PC key (scan code) to the HID code the wheel sends. The HID code is a key position: Windows maps it back to the
// PC's layout, AZERTY included. Pure logic, no WPF or HidSharp: tested on the PC. C# 5.

using System;
using System.Collections.Generic;

namespace Gt4Volant
{
    public static class Gt4Keys
    {
        public const int Count = 32;            // one per report button (button n = index n - 1)
        public const ushort None = 0;
        public const int UsageMin = 0x04, UsageMax = 0xA4;
        public const byte ReportLow = 0x82;     // buttons 1-16
        public const byte ReportHigh = 0x83;    // buttons 17-32
        public const int ReportSize = 33;       // ID included
        public const int PerReport = 16;

        // Modifiers: high byte of the key, as byte 1 of the HID keyboard report.
        public const int CtrlLeft = 0x01, ShiftLeft = 0x02, AltLeft = 0x04, WinLeft = 0x08;
        public const int CtrlRight = 0x10, ShiftRight = 0x20, AltRight = 0x40, WinRight = 0x80;

        public static int Usage(ushort key) { return key & 0xFF; }
        public static int Mods(ushort key) { return key >> 8; }
        public static ushort Make(int usage, int mods) { return (ushort)((usage & 0xFF) | ((mods & 0xFF) << 8)); }

        // Top paddles (gear shifts): never a key.
        public static bool Fixed(int button) { return button == 13 || button == 14; }

        // Same rule as the firmware's keys_valid.
        public static bool Valid(int button, ushort key)
        {
            if (button < 1 || button > Count) {
                return false;
            }
            if (key == None) {
                return true;
            }
            int u = Usage(key);
            return !Fixed(button) && (u == 0 || (u >= UsageMin && u <= UsageMax));
        }

        // Report 0x82 or 0x83 read (buffer of at least ReportSize bytes): stores its 16 keys in keys.
        public static bool Parse(byte[] r, ushort[] keys)
        {
            if (r == null || r.Length < ReportSize || (r[0] != ReportLow && r[0] != ReportHigh) || keys.Length < Count) {
                return false;
            }
            int first = r[0] == ReportHigh ? PerReport : 0;
            for (int i = 0; i < PerReport; i++) {
                keys[first + i] = (ushort)(r[1 + 2 * i] | (r[2 + 2 * i] << 8));
            }
            return true;
        }

        // Windows scan codes (set 1; 0xE0xx for extended keys) and keyboard page HID codes. Modifiers are separate
        // (ModifierScans). Pause and media keys are not in the keyboard page: refused.
        static readonly int[,] ScanToUsage = {
            { 0x01, 0x29 }, { 0x02, 0x1E }, { 0x03, 0x1F }, { 0x04, 0x20 }, { 0x05, 0x21 }, { 0x06, 0x22 },
            { 0x07, 0x23 }, { 0x08, 0x24 }, { 0x09, 0x25 }, { 0x0A, 0x26 }, { 0x0B, 0x27 }, { 0x0C, 0x2D },
            { 0x0D, 0x2E }, { 0x0E, 0x2A }, { 0x0F, 0x2B }, { 0x10, 0x14 }, { 0x11, 0x1A }, { 0x12, 0x08 },
            { 0x13, 0x15 }, { 0x14, 0x17 }, { 0x15, 0x1C }, { 0x16, 0x18 }, { 0x17, 0x0C }, { 0x18, 0x12 },
            { 0x19, 0x13 }, { 0x1A, 0x2F }, { 0x1B, 0x30 }, { 0x1C, 0x28 }, { 0x1E, 0x04 }, { 0x1F, 0x16 },
            { 0x20, 0x07 }, { 0x21, 0x09 }, { 0x22, 0x0A }, { 0x23, 0x0B }, { 0x24, 0x0D }, { 0x25, 0x0E },
            { 0x26, 0x0F }, { 0x27, 0x33 }, { 0x28, 0x34 }, { 0x29, 0x35 }, { 0x2B, 0x31 }, { 0x2C, 0x1D },
            { 0x2D, 0x1B }, { 0x2E, 0x06 }, { 0x2F, 0x19 }, { 0x30, 0x05 }, { 0x31, 0x11 }, { 0x32, 0x10 },
            { 0x33, 0x36 }, { 0x34, 0x37 }, { 0x35, 0x38 }, { 0x37, 0x55 }, { 0x39, 0x2C }, { 0x3A, 0x39 },
            { 0x3B, 0x3A }, { 0x3C, 0x3B }, { 0x3D, 0x3C }, { 0x3E, 0x3D }, { 0x3F, 0x3E }, { 0x40, 0x3F },
            { 0x41, 0x40 }, { 0x42, 0x41 }, { 0x43, 0x42 }, { 0x44, 0x43 }, { 0x45, 0x53 }, { 0x46, 0x47 },
            { 0x47, 0x5F }, { 0x48, 0x60 }, { 0x49, 0x61 }, { 0x4A, 0x56 }, { 0x4B, 0x5C }, { 0x4C, 0x5D },
            { 0x4D, 0x5E }, { 0x4E, 0x57 }, { 0x4F, 0x59 }, { 0x50, 0x5A }, { 0x51, 0x5B }, { 0x52, 0x62 },
            { 0x53, 0x63 }, { 0x56, 0x64 }, { 0x57, 0x44 }, { 0x58, 0x45 }, { 0x64, 0x68 }, { 0x65, 0x69 },
            { 0x66, 0x6A }, { 0x67, 0x6B }, { 0x68, 0x6C }, { 0x69, 0x6D }, { 0x6A, 0x6E }, { 0x6B, 0x6F },
            { 0x6C, 0x70 }, { 0x6D, 0x71 }, { 0x6E, 0x72 }, { 0x76, 0x73 },
            { 0xE01C, 0x58 }, { 0xE035, 0x54 }, { 0xE037, 0x46 }, { 0xE047, 0x4A }, { 0xE048, 0x52 },
            { 0xE049, 0x4B }, { 0xE04B, 0x50 }, { 0xE04D, 0x4F }, { 0xE04F, 0x4D }, { 0xE050, 0x51 },
            { 0xE051, 0x4E }, { 0xE052, 0x49 }, { 0xE053, 0x4C }, { 0xE05D, 0x65 },
        };

        static readonly int[,] ModifierScans = {
            { 0x1D, CtrlLeft }, { 0x2A, ShiftLeft }, { 0x38, AltLeft }, { 0xE05B, WinLeft },
            { 0xE01D, CtrlRight }, { 0x36, ShiftRight }, { 0xE038, AltRight }, { 0xE05C, WinRight },
        };

        // HID code for this scan code, or 0 (a key the wheel cannot send).
        public static int UsageFromScan(int scan)
        {
            for (int i = 0; i < ScanToUsage.GetLength(0); i++) {
                if (ScanToUsage[i, 0] == scan) {
                    return ScanToUsage[i, 1];
                }
            }
            return 0;
        }

        // Scan code for this HID code, or 0.
        public static int ScanFromUsage(int usage)
        {
            for (int i = 0; i < ScanToUsage.GetLength(0); i++) {
                if (ScanToUsage[i, 1] == usage) {
                    return ScanToUsage[i, 0];
                }
            }
            return 0;
        }

        // Modifier bit for this scan code, or 0.
        public static int ModifierFromScan(int scan)
        {
            for (int i = 0; i < ModifierScans.GetLength(0); i++) {
                if (ModifierScans[i, 0] == scan) {
                    return ModifierScans[i, 1];
                }
            }
            return 0;
        }

        static readonly string[] ModNames = { "Ctrl", "Shift", "Alt", "Win", "Right Ctrl", "Right Shift", "AltGr", "Right Win" };

        // Displayed name: modifiers then key ("Ctrl+F1"). keyName gives the Windows name of a scan code (in the PC's
        // language), or null.
        public static string Name(ushort key, Func<int, string> keyName)
        {
            if (key == None) {
                return "";
            }
            var parts = new List<string>();
            for (int b = 0; b < 8; b++) {
                if ((Mods(key) & (1 << b)) != 0) {
                    parts.Add(ModNames[b]);
                }
            }
            int u = Usage(key);
            if (u != 0) {
                int scan = ScanFromUsage(u);
                string n = scan != 0 && keyName != null ? keyName(scan) : null;
                parts.Add(string.IsNullOrEmpty(n) ? "key " + u.ToString("X2") : n);
            }
            return string.Join("+", parts);
        }
    }

    // Wheel controls that can take a key, with their name in the tab (position on the drawing: Gt4WheelLayout).
    public static class Gt4Controls
    {
        public static string Name(int button)
        {
            if (button >= 1 && button <= 8) {
                return "Button " + button;
            }
            string[] knobNames = { "Left funky", "Left knob", "Right knob", "Right funky" };
            for (int i = 0; i < Gt4WheelLayout.Knobs.Length; i++) {
                Gt4WheelLayout.Knob k = Gt4WheelLayout.Knobs[i];
                string what = button == k.Body.Button ? "press" : button == k.TurnA ? "turn one way"
                    : button == k.TurnB ? "turn the other way" : button == k.Left ? "left" : button == k.Up ? "up"
                    : button == k.Right ? "right" : button == k.Down ? "down" : null;
                if (what != null && button != 0) {
                    return knobNames[i] + ": " + what;
                }
            }
            return null;
        }

        // Every control that can take a key, in the tab's list order.
        public static List<int> All()
        {
            var list = new List<int>();
            for (int b = 1; b <= 8; b++) {
                list.Add(b);
            }
            foreach (Gt4WheelLayout.Knob k in Gt4WheelLayout.Knobs) {
                foreach (int b in new[] { k.Body.Button, k.Up, k.Down, k.Left, k.Right, k.TurnA, k.TurnB }) {
                    if (b != 0) {
                        list.Add(b);
                    }
                }
            }
            return list;
        }
    }
}
