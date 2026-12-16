// Paddle calibration and plugin commands: the wheel's feature report 0x81 and the GT4 tab wizard. Same format and
// rules as the firmware (src/settings_logic.h, src/paddles_logic.h).
// Pure logic, no HidSharp: tested on the PC. C# 5.

using System;
using System.Collections.Generic;
using System.Linq;

namespace Gt4Volant
{
    // 12 ADC values (0-4095) in firmware order: bottom right (rest, full, rest deadzone, full deadzone), bottom left
    // (same), top right (rest, threshold), top left (rest, threshold).
    public class Gt4Cal
    {
        public const int Words = 12;
        public readonly ushort[] W = new ushort[Words];

        // Firmware rules (paddles_cal_valid).
        public const int AxisMax = 4095;
        public const int MinRange = 300;
        public const int MinUseful = 100;
        public const int MaxDeadzone = 1000;
        public const int MinDeadRest = 50;  // the calibrated rest is an average: without it the axis would leave 0
        public const int MinFull = 600;     // full at least here: a sensor at 0 stays a fault
        public const int MinDrop = 100;
        public const int MaxDrop = 600;     // the click (about 2 x the drop) must stay above the fault level
        public const int MinPress = 800;    // threshold at least here: a sensor at 0 stays a fault

        // Deadzone sliders of the tab: in % of the travel, at most SliderMaxPercent.
        public const int SliderMaxPercent = 50;

        public Gt4Cal Copy()
        {
            var c = new Gt4Cal();
            Array.Copy(W, c.W, Words);
            return c;
        }

        // Axis 0 = bottom right (Z), 1 = bottom left (Rx). Button 0 = top right (13), 1 = top left (14).
        public int AxisRest(int a) { return W[4 * a]; }
        public int AxisFull(int a) { return W[4 * a + 1]; }
        public int DeadRest(int a) { return W[4 * a + 2]; }
        public int DeadFull(int a) { return W[4 * a + 3]; }
        public int ButtonRest(int b) { return W[8 + 2 * b]; }
        public int ButtonPress(int b) { return W[9 + 2 * b]; }

        public void SetAxis(int a, int rest, int full, int deadRest, int deadFull)
        {
            W[4 * a] = Clamp(rest);
            W[4 * a + 1] = Clamp(full);
            W[4 * a + 2] = Clamp(deadRest);
            W[4 * a + 3] = Clamp(deadFull);
        }

        public void SetButton(int b, int rest, int press)
        {
            W[8 + 2 * b] = Clamp(rest);
            W[9 + 2 * b] = Clamp(press);
        }

        static ushort Clamp(int v) { return (ushort)Math.Max(0, Math.Min(65535, v)); }

        // Copy where only the given deadzone changes (in % of the axis travel); the other three keep their exact value.
        // Rest side: never under MinDeadRest points.
        public Gt4Cal WithDeadzone(int a, bool fullSide, double percent)
        {
            percent = Math.Max(0, Math.Min(SliderMaxPercent, percent));
            int points = (int)Math.Round(Math.Max(0, AxisRest(a) - AxisFull(a)) * percent / 100.0);
            Gt4Cal c = Copy();
            if (fullSide) {
                c.SetAxis(a, AxisRest(a), AxisFull(a), DeadRest(a), points);
            } else {
                c.SetAxis(a, AxisRest(a), AxisFull(a), Math.Max(MinDeadRest, points), DeadFull(a));
            }
            return c;
        }

        // Deadzone in % of the travel, to place the sliders.
        public double DeadzonePercent(int a, bool fullSide)
        {
            int range = Math.Max(1, AxisRest(a) - AxisFull(a));
            return Math.Round(100.0 * (fullSide ? DeadFull(a) : DeadRest(a)) / range);
        }

        // null if the firmware will accept it, otherwise the reason in plain words.
        public string Problem()
        {
            string[] axisNames = { "Bottom right paddle", "Bottom left paddle" };
            string[] buttonNames = { "Top right paddle", "Top left paddle" };
            for (int a = 0; a < 2; a++) {
                int rest = AxisRest(a), full = AxisFull(a);
                if (rest > AxisMax || full + MinRange > rest) {
                    return axisNames[a] + ": travel too short (pull it all the way during calibration)";
                }
                if (full < MinFull) {
                    return axisNames[a] + ": full pull reads too low (check the sensor)";
                }
                if (DeadRest(a) < MinDeadRest) {
                    return axisNames[a] + ": rest deadzone too small (" + MinDeadRest + " points at least)";
                }
                if (DeadRest(a) > MaxDeadzone || DeadFull(a) > MaxDeadzone
                    || DeadRest(a) + DeadFull(a) + MinUseful > rest - full) {
                    return axisNames[a] + ": deadzones too large";
                }
            }
            for (int b = 0; b < 2; b++) {
                int rest = ButtonRest(b), press = ButtonPress(b);
                if (rest > AxisMax || press >= rest || rest - press < MinDrop) {
                    return buttonNames[b] + ": click not seen (click firmly during calibration)";
                }
                if (rest - press > MaxDrop) {
                    return buttonNames[b] + ": click too deep (click without pressing hard)";
                }
                if (press < MinPress) {
                    return buttonNames[b] + ": threshold too low (check the sensor)";
                }
            }
            return null;
        }

        // Axis value (0-4095) the firmware gives for this reading, like paddle_axis_step with a fixed calibration: used
        // for the preview in the tab.
        public int AxisValue(int a, int adc)
        {
            int full = AxisFull(a);
            int limit = full > 500 ? full - 500 : 0; // PADDLE_FULL_EXTENSION
            if (adc < limit) {
                return 0;
            }
            int hi = AxisRest(a) - DeadRest(a);
            int lo = full + DeadFull(a);
            if (hi <= lo || adc >= hi) {
                return 0;
            }
            if (adc <= lo) {
                return AxisMax;
            }
            return (hi - adc) * AxisMax / (hi - lo);
        }

        // Pressed or not for this reading, starting from the previous state (like paddle_button_step).
        public bool ButtonValue(int b, int adc, bool wasPressed)
        {
            int press = ButtonPress(b);
            int release = press + (ButtonRest(b) - press) / 3;
            if (adc < press - 700) {
                return false;
            }
            if (!wasPressed && adc < press) {
                return true;
            }
            if (wasPressed && adc > release) {
                return false;
            }
            return wasPressed;
        }
    }

    // What the wheel returns (GET_REPORT 0x81).
    public class Gt4CalState
    {
        public bool Manual;     // the calibration in use came from the plugin
        public bool Saved;      // a calibration is saved in the wheel
        public bool Unsaved;    // the calibration in use was tried and not saved
        public int[] Raw = new int[4]; // ADC values, firmware order: top right, bottom right, bottom left, top left
        public Gt4Cal Cal = new Gt4Cal();
        public int Count;       // commands handled (mod 256)
        public int Result;      // result of the last answered command (Gt4CalProtocol.Result*)
        public int Seq;         // that command's number (picked by the plugin, never 0)
        public int Protocol;
        // Protocol 2 (rear switch and dual clutch):
        public bool Setting;        // bite point setting active (long press or plugin)
        public bool PluginSetting;  // setting started by the plugin
        public int Bite;            // bite point in %
        public int Switch;          // Gt4CalProtocol.Switch*
        // Protocol 3 (stored colors):
        public bool ColorsSaved;    // colors are stored in the wheel
        public bool Recording;      // recording what SimHub shows
        public bool RecordFailed;   // the last recording kept nothing (SimHub stopped, or flash failed)

        public bool HasClutch { get { return Protocol >= 2; } }
        public bool HasColors { get { return Protocol >= 3; } }
        public bool HasKeys { get { return Protocol >= 4; } }   // Mode 1 keys (reports 0x82 and 0x83)
        public bool HasLeds { get { return Protocol >= 5; } }   // LED colors (report 0x84)
        public bool HasPressed { get { return Protocol >= 6; } } // pressed buttons, after the colors
        public bool HasForget { get { return Protocol >= 7; } }  // CmdRevert with argument 1: back to automatic

        // Values in tab order: axis 0 (bottom right), axis 1 (bottom left), button 0 (top right), button 1 (top left).
        public int AxisRaw(int a) { return a == 0 ? Raw[1] : Raw[2]; }
        public int ButtonRaw(int b) { return b == 0 ? Raw[0] : Raw[3]; }
    }

    public static class Gt4CalProtocol
    {
        public const byte ReportId = 0x81;
        public const int ReportSize = 40;  // ID included
        public const int Protocol = 7;     // 1 to 6: older firmwares, still accepted

        public const int SwitchNone = 0, SwitchSet = 1, SwitchMode1 = 2, SwitchMode2 = 3;
        public const int BiteMax = 100;

        public const byte CmdApply = 1;
        public const byte CmdSave = 2;
        public const byte CmdRevert = 3;   // argument 0: saved calibration; 1: forget it, back to automatic
        public const byte CmdSetting = 4;  // argument 1: bite point setting; 0: end (saved if changed)
        public const byte CmdBite = 5;     // argument: bite point in %, during a setting
        public const byte CmdColors = 6;   // argument 1: store what SimHub shows (4 to 24 s of recording); 0: back to white
        public const byte CmdKey = 7;      // argument: button index (button - 1), bytes 4-5: its key (Gt4Keys), saved

        public const int ResultOk = 0;
        public const int ResultRefused = 1;
        public const int ResultFlash = 2;
        public const int ResultBusy = 3;   // another command was in progress: nothing done, resend
        public const int ResultSilent = 4; // store colors: SimHub sends no colors to the wheel

        const int SetSeqOffset = 2, SetArgOffset = 3, SetKeyOffset = 4;
        const int RawOffset = 2, ValuesOffset = 10, CountOffset = 34, ResultOffset = 35, ProtoOffset = 36, SeqOffset = 37;
        const int BiteOffset = 38, SwitchOffset = 39;

        // seq: command number, echoed by the wheel with the answer (byte 37). Never 0: that is the number the wheel shows
        // at startup, before any command.
        public static byte[] Command(byte cmd, byte seq, Gt4Cal cal)
        {
            return Command(cmd, seq, cal, 0);
        }

        // arg: command argument (byte 3).
        public static byte[] Command(byte cmd, byte seq, Gt4Cal cal, byte arg)
        {
            return Command(cmd, seq, cal, arg, Gt4Keys.None);
        }

        // key: CmdKey key (bytes 4-5, low byte first).
        public static byte[] Command(byte cmd, byte seq, Gt4Cal cal, byte arg, ushort key)
        {
            byte[] r = new byte[ReportSize];
            r[0] = ReportId;
            r[1] = cmd;
            r[SetSeqOffset] = seq;
            r[SetArgOffset] = arg;
            r[SetKeyOffset] = (byte)(key & 0xFF);
            r[SetKeyOffset + 1] = (byte)(key >> 8);
            if (cal != null) {
                for (int i = 0; i < Gt4Cal.Words; i++) {
                    r[ValuesOffset + 2 * i] = (byte)(cal.W[i] & 0xFF);
                    r[ValuesOffset + 2 * i + 1] = (byte)(cal.W[i] >> 8);
                }
            }
            return r;
        }

        // null if the report is not a report 0x81 of a known protocol.
        public static Gt4CalState Parse(byte[] r)
        {
            if (r == null || r.Length < ReportSize || r[0] != ReportId || r[ProtoOffset] < 1 || r[ProtoOffset] > Protocol) {
                return null;
            }
            var s = new Gt4CalState();
            s.Manual = (r[1] & 0x01) != 0;
            s.Saved = (r[1] & 0x02) != 0;
            s.Unsaved = (r[1] & 0x04) != 0;
            for (int i = 0; i < 4; i++) {
                s.Raw[i] = r[RawOffset + 2 * i] | (r[RawOffset + 2 * i + 1] << 8);
            }
            for (int i = 0; i < Gt4Cal.Words; i++) {
                s.Cal.W[i] = (ushort)(r[ValuesOffset + 2 * i] | (r[ValuesOffset + 2 * i + 1] << 8));
            }
            s.Count = r[CountOffset];
            s.Result = r[ResultOffset];
            s.Protocol = r[ProtoOffset];
            s.Seq = r[SeqOffset];
            if (s.HasClutch) {
                s.Setting = (r[1] & 0x08) != 0;
                s.PluginSetting = (r[1] & 0x10) != 0;
                s.Bite = r[BiteOffset];
                s.Switch = r[SwitchOffset];
            }
            if (s.HasColors) {
                s.ColorsSaved = (r[1] & 0x20) != 0;
                s.Recording = (r[1] & 0x40) != 0;
                s.RecordFailed = (r[1] & 0x80) != 0;
            }
            return s;
        }

        // Dual clutch Y axis, like the firmware's clutch_combine: max(least pulled, bite point x most pulled), axes 0-4095.
        public static int Combine(int a, int b, int bite)
        {
            int hi = Math.Max(a, b), lo = Math.Min(a, b);
            bite = Math.Max(0, Math.Min(BiteMax, bite));
            return Math.Max(lo, hi * bite / BiteMax);
        }
    }

    // Sends commands to the wheel one at a time: the next waits until the wheel answered the previous one (its number
    // comes back in the report). Resent if the wheel answers BUSY or does not answer within TimeoutMs; given up after
    // MaxTries sends. A command not sent yet is replaced by the next one, so when a slider moves fast only its last
    // position goes out. Pure logic, tested on the PC.
    public class Gt4CalSender
    {
        public const int TimeoutMs = 500;
        public const int MaxTries = 5;
        public const int ResultNoAnswer = -1;

        public class Done
        {
            public byte Cmd;
            public string What;
            public int Result;  // Gt4CalProtocol.Result*, or ResultNoAnswer
        }

        class Pending
        {
            public byte Cmd;
            public byte Arg;
            public ushort Key;
            public Gt4Cal Cal;
            public string What;
            public byte Seq;
            public int Tries;
            public long SentAt;
        }

        Pending _flight; // sent, answer expected
        Pending _next;   // not sent yet
        byte _seq;

        public bool Busy { get { return _flight != null || _next != null; } }

        // True if a save, a revert, or a setting start or end is waiting or awaiting its answer: those must not be
        // replaced by a slider position.
        public bool Blocking
        {
            get { return IsBlocking(_flight) || IsBlocking(_next); }
        }

        static bool IsBlocking(Pending p)
        {
            return p != null && p.Cmd != Gt4CalProtocol.CmdApply && p.Cmd != Gt4CalProtocol.CmdBite;
        }

        public void Queue(byte cmd, Gt4Cal cal, string what)
        {
            Queue(cmd, cal, what, 0);
        }

        public void Queue(byte cmd, Gt4Cal cal, string what, byte arg)
        {
            Queue(cmd, cal, what, arg, Gt4Keys.None);
        }

        public void Queue(byte cmd, Gt4Cal cal, string what, byte arg, ushort key)
        {
            _next = new Pending { Cmd = cmd, Arg = arg, Key = key, Cal = cal == null ? null : cal.Copy(), What = what };
        }

        // Call at each state read (s: null if the wheel is gone) and right after Queue. Returns the report to send now (or
        // null); done: the command that just finished, or null.
        public byte[] Step(Gt4CalState s, long nowMs, out Done done)
        {
            done = null;
            if (s == null) {
                Pending lost = _flight ?? _next;
                if (lost != null) {
                    done = new Done { Cmd = lost.Cmd, What = lost.What, Result = ResultNoAnswer };
                }
                _flight = null;
                _next = null;
                return null;
            }
            if (_flight != null) {
                bool answered = s.Seq == _flight.Seq;
                if (answered && s.Result != Gt4CalProtocol.ResultBusy) {
                    done = new Done { Cmd = _flight.Cmd, What = _flight.What, Result = s.Result };
                    _flight = null;
                } else if (answered || nowMs - _flight.SentAt >= TimeoutMs) {
                    if (_flight.Tries >= MaxTries) {
                        done = new Done { Cmd = _flight.Cmd, What = _flight.What,
                                          Result = answered ? Gt4CalProtocol.ResultBusy : ResultNoAnswer };
                        _flight = null;
                    } else {
                        return Send(_flight, s, nowMs);
                    }
                } else {
                    return null;
                }
            }
            if (_flight == null && _next != null) {
                _flight = _next;
                _next = null;
                return Send(_flight, s, nowMs);
            }
            return null;
        }

        // Each send takes a new number, neither 0 nor the one the wheel already shows, or an old answer would pass for
        // this command's.
        byte[] Send(Pending p, Gt4CalState s, long nowMs)
        {
            do {
                _seq = (byte)(_seq % 255 + 1);
            } while (_seq == s.Seq);
            p.Seq = _seq;
            p.Tries++;
            p.SentAt = nowMs;
            return Gt4CalProtocol.Command(p.Cmd, p.Seq, p.Cal, p.Arg, p.Key);
        }
    }

    // Guided wizard (no Next button): fed every state read, it moves on by itself.
    // 1. Rest: taken once the 4 paddles stay still for SteadyMs and not far below the wheel's known rest, so a paddle
    //    held still is not taken for rest.
    // 2. One paddle at a time (bottom left, bottom right, top left, top right), Passes passes each: a pass = the paddle
    //    moves far from rest and comes back. If another paddle moves, nothing counts.
    // Axis full: the lowest value seen. Button threshold: midway between rest and the lowest click.
    public class Gt4GuidedWizard
    {
        public const int Passes = 3;
        public const int SteadyMs = 1000;
        public const int SteadyNoise = 80;   // allowed movement at rest (ADC noise)
        public const int AxisPull = 300;     // bottom paddle: a pass counts once it moved 300
        public const int ButtonPull = 150;   // top paddle: a click counts once it moved 150
        public const int Back = 80;          // back: within 80 of rest
        public const int Other = 200;        // another paddle moved over 200: wrong paddle
        public const int DefaultDeadzone = 100;

        public enum Phase { Rest, Paddle, Done }

        // Paddles in wizard order.
        public const int BottomLeft = 0, BottomRight = 1, TopLeft = 2, TopRight = 3;
        public static readonly string[] Names = { "the bottom left paddle", "the bottom right paddle",
                                                  "the top left paddle", "the top right paddle" };

        readonly int[] _rest = new int[4];
        readonly int[] _low = new int[4];
        readonly int[] _ref = new int[4];
        readonly long[] _sum = new long[4];
        int _samples;
        long _since = -1;
        bool _down;

        public Phase Current { get; private set; }
        public int Paddle { get; private set; }      // current paddle (Phase.Paddle)
        public int Count { get; private set; }       // passes counted for this paddle
        public bool WrongPaddle { get; private set; } // another paddle moves

        public static bool IsAxis(int paddle) { return paddle < 2; }

        // The wheel's known rest for this paddle (calibration in use), or 0 if it has none yet.
        static int KnownRest(Gt4CalState s, int paddle)
        {
            switch (paddle) {
            case BottomLeft: return s.Cal.AxisRest(1);
            case BottomRight: return s.Cal.AxisRest(0);
            case TopLeft: return s.Cal.ButtonRest(1);
            default: return s.Cal.ButtonRest(0);
            }
        }

        // True while a paddle is far below its known rest (waiting for it to be released).
        public bool Held { get; private set; }

        public static int Raw(Gt4CalState s, int paddle)
        {
            switch (paddle) {
            case BottomLeft: return s.AxisRaw(1);
            case BottomRight: return s.AxisRaw(0);
            case TopLeft: return s.ButtonRaw(1);
            default: return s.ButtonRaw(0);
            }
        }

        public bool Done(int paddle)
        {
            return Current == Phase.Done || (Current == Phase.Paddle && paddle < Paddle);
        }

        public void Feed(Gt4CalState s, long nowMs)
        {
            if (Current == Phase.Rest) {
                Held = false;
                for (int q = 0; q < 4; q++) {
                    int known = KnownRest(s, q);
                    if (known > 0 && Raw(s, q) < known - (IsAxis(q) ? AxisPull : ButtonPull)) {
                        Held = true;
                    }
                }
                if (Held) {
                    _since = -1;
                    return;
                }
                bool steady = _since >= 0;
                for (int q = 0; q < 4 && steady; q++) {
                    steady = Math.Abs(Raw(s, q) - _ref[q]) <= SteadyNoise;
                }
                if (!steady) {
                    for (int q = 0; q < 4; q++) {
                        _ref[q] = Raw(s, q);
                        _sum[q] = 0;
                    }
                    _samples = 0;
                    _since = nowMs;
                }
                for (int q = 0; q < 4; q++) {
                    _sum[q] += Raw(s, q);
                }
                _samples++;
                if (nowMs - _since >= SteadyMs && _samples >= 5) {
                    for (int q = 0; q < 4; q++) {
                        _rest[q] = (int)Math.Round((double)_sum[q] / _samples);
                        _low[q] = _rest[q];
                    }
                    Current = Phase.Paddle;
                    Paddle = 0;
                    Count = 0;
                }
                return;
            }
            if (Current != Phase.Paddle) {
                return;
            }
            int p = Paddle;
            WrongPaddle = false;
            for (int q = 0; q < 4; q++) {
                if (q != p && Raw(s, q) < _rest[q] - Other) {
                    WrongPaddle = true;
                }
            }
            if (WrongPaddle) {
                return;
            }
            int r = Raw(s, p);
            if (!_down && r < _rest[p] - (IsAxis(p) ? AxisPull : ButtonPull)) {
                _down = true;
            }
            if (_down) {
                _low[p] = Math.Min(_low[p], r);
                if (r > _rest[p] - Back) {
                    _down = false;
                    Count++;
                    if (Count >= Passes) {
                        Paddle++;
                        Count = 0;
                        if (Paddle == 4) {
                            Current = Phase.Done;
                        }
                    }
                }
            }
        }

        // Measured calibration (Problem() tells whether the wheel will accept it).
        public Gt4Cal Result()
        {
            var c = new Gt4Cal();
            c.SetAxis(0, _rest[BottomRight], _low[BottomRight], DefaultDeadzone, DefaultDeadzone);
            c.SetAxis(1, _rest[BottomLeft], _low[BottomLeft], DefaultDeadzone, DefaultDeadzone);
            c.SetButton(0, _rest[TopRight], (_rest[TopRight] + _low[TopRight]) / 2);
            c.SetButton(1, _rest[TopLeft], (_rest[TopLeft] + _low[TopLeft]) / 2);
            return c;
        }
    }
}
