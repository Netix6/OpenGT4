// Live wheel in the GT4 tab: joystick report parsing and the position of each control on the wheel drawing
// (simhub/buttoneditor.png, 1000 x 575). Pure logic, no WPF or HidSharp: tested on the PC. C# 5.

using System;
using System.Collections.Generic;

namespace Gt4Volant
{
    // Joystick input report (ID 1): 16-bit X, Y, Z, Rx axes, then 64 buttons (17 bytes; the 13-byte, 32-button report
    // of older firmwares is still read).
    public class Gt4WheelInput
    {
        public const byte ReportId = 1;
        public const int ReportSize = 13;     // shortest accepted
        public const int ReportSize64 = 17;

        public uint Buttons;   // bit n = button n + 1, Mode 2 layer (33-64) folded onto the physical button
        public uint Layer;     // buttons 33-64 as sent (switch on Mode 2)
        public int AxisY;      // dual clutch
        public int AxisZ;      // bottom right paddle
        public int AxisRx;     // bottom left paddle

        public bool Pressed(int button) { return (Buttons & (1u << (button - 1))) != 0; }

        // null if this is not a joystick report.
        public static Gt4WheelInput Parse(byte[] r, int length)
        {
            if (r == null || length < ReportSize || r.Length < ReportSize || r[0] != ReportId) {
                return null;
            }
            var i = new Gt4WheelInput();
            i.AxisY = r[3] | (r[4] << 8);
            i.AxisZ = r[5] | (r[6] << 8);
            i.AxisRx = r[7] | (r[8] << 8);
            i.Buttons = (uint)(r[9] | (r[10] << 8) | (r[11] << 16) | (r[12] << 24));
            if (length >= ReportSize64 && r.Length >= ReportSize64) {
                i.Layer = (uint)(r[13] | (r[14] << 8) | (r[15] << 16) | (r[16] << 24));
                i.Buttons |= i.Layer;
            }
            return i;
        }
    }

    // Keeps every press until the next refresh, so an encoder detent (30 ms) shows even though the tab redraws every
    // 33 ms.
    public class Gt4WheelLatch
    {
        uint _seen;
        uint _current;

        public void Update(uint buttons)
        {
            _current = buttons;
            _seen |= buttons;
        }

        // Buttons pressed since the previous call (or still pressed).
        public uint Take()
        {
            uint r = _seen | _current;
            _seen = _current;
            return r;
        }
    }

    // Control positions on the drawing (drawing coordinates, 1000 x 575, seen from the driver's seat).
    public static class Gt4WheelLayout
    {
        public const int Width = 1000, Height = 575;
        public const int Axis = 497;  // symmetry axis of the drawing

        public class Round
        {
            public int X, Y, R;
            public int Button;  // button pressed when the control is pushed (0: none)
            public Round(int x, int y, int r, int button) { X = x; Y = y; R = r; Button = button; }
        }

        // Lit buttons: left top to bottom 7, 8, 6, 5; right 4, 3, 2, 1.
        public static readonly Round[] Buttons = {
            new Round(162, 71, 30, 7), new Round(277, 154, 30, 8), new Round(273, 306, 30, 6), new Round(305, 382, 30, 5),
            new Round(832, 71, 30, 4), new Round(717, 154, 30, 3), new Round(721, 306, 30, 2), new Round(689, 382, 30, 1),
        };

        // Button under each LED (LEDs 1-8, src/leds_logic.h: left bottom to top 1, 2, 4, 3; right top to bottom 5-8), and
        // the feature report that gives their colors.
        public static readonly int[] LedButton = { 5, 6, 7, 8, 4, 3, 2, 1 };
        public const byte LedsReport = 0x84;

        // Report 0x84 read: colors of LEDs 1-8, then (protocol 6) buttons pressed since the previous read, in every switch
        // position.
        public static bool ParseLeds(byte[] r, bool withPressed, out byte[] rgb, out uint pressed)
        {
            int n = 3 * LedButton.Length;
            rgb = null;
            pressed = 0;
            if (r == null || r.Length < 1 + n + 4 || r[0] != LedsReport) {
                return false;
            }
            rgb = new byte[n];
            Array.Copy(r, 1, rgb, 0, n);
            if (withPressed) {
                pressed = (uint)(r[1 + n] | (r[2 + n] << 8) | (r[3 + n] << 16) | (r[4 + n] << 24));
            }
            return true;
        }

        // Ring color of a LED: the wheel's PWM (0 to LedPwmMax, src/leds_logic.h) stretched to 0-255, never darker than
        // the button background so the drawing's white edge stays hidden when the LED goes off.
        public const int LedPwmMax = 100;
        public const int LedFloorR = 24, LedFloorG = 25, LedFloorB = 28;

        public static void LedShown(int r, int g, int b, out byte sr, out byte sg, out byte sb)
        {
            sr = (byte)Math.Max(LedFloorR, Stretch(r));
            sg = (byte)Math.Max(LedFloorG, Stretch(g));
            sb = (byte)Math.Max(LedFloorB, Stretch(b));
        }

        static int Stretch(int pwm) { return Math.Min(255, (Math.Max(0, pwm) * 255 + LedPwmMax / 2) / LedPwmMax); }

        // Knobs: left funky, left encoder, right encoder, right funky.
        public class Knob
        {
            public Round Body;
            public int TurnA, TurnB;               // buttons sent when turning
            public int Left, Up, Right, Down;      // directions (funkys only, else 0)
            public Knob(Round body, int turnA, int turnB, int left, int up, int right, int down)
            {
                Body = body; TurnA = turnA; TurnB = turnB; Left = left; Up = up; Right = right; Down = down;
            }
        }

        public static readonly Knob[] Knobs = {
            new Knob(new Round(259, 235, 20, 18), 31, 32, 17, 22, 23, 20),
            new Knob(new Round(379, 235, 26, 19), 11, 12, 0, 0, 0, 0),
            new Knob(new Round(615, 235, 26, 21), 9, 10, 0, 0, 0, 0),
            new Knob(new Round(735, 235, 20, 26), 15, 16, 25, 29, 30, 28),
        };

        // Left paddles, as on the drawing: vertices { x, y, corner radius }. The right
        // ones are their mirror. Top: buttons 14 (left) and 13 (right); bottom: Rx (left) and Z (right) axes. The plugin
        // draws them under simhub/volant_devant.png (the drawing without paddles).
        public static readonly int[][] PaddleUpLeft = {
            new[] { 152, 175, 6 }, new[] { 223, 175, 4 }, new[] { 223, 217, 3 },
            new[] { 199, 217, 4 }, new[] { 195, 293, 10 }, new[] { 153, 293, 10 },
        };
        public static readonly int[][] PaddleDownLeft = {
            new[] { 133, 326, 6 }, new[] { 252, 318, 6 }, new[] { 252, 359, 4 },
            new[] { 181, 365, 4 }, new[] { 172, 401, 8 }, new[] { 134, 401, 10 },
        };

        public static int[][] Mirror(int[][] verts)
        {
            var m = new int[verts.Length][];
            for (int i = 0; i < verts.Length; i++) {
                m[i] = new[] { 2 * Axis - verts[i][0], verts[i][1], verts[i][2] };
            }
            return m;
        }

        // Every button the drawing shows (24 and 27 are not wired).
        public static ICollection<int> Shown()
        {
            var s = new HashSet<int> { 13, 14 };
            foreach (Round b in Buttons) {
                s.Add(b.Button);
            }
            foreach (Knob k in Knobs) {
                foreach (int b in new[] { k.Body.Button, k.TurnA, k.TurnB, k.Left, k.Up, k.Right, k.Down }) {
                    if (b != 0) {
                        s.Add(b);
                    }
                }
            }
            return s;
        }
    }
}
