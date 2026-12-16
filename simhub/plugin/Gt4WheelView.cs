// Live wheel drawing in the GT4 tab: pressed buttons light up, knobs light at each detent, funky directions,
// paddles fill up. Reads the joystick report on its own thread (HidSharp) and sends nothing to the wheel. Control
// positions: Gt4Wheel.cs. C# 5, WPF.
// In Mode 1: key name on each button and knob that has one, selected control circled in white; a click on a
// control (or pressing it on the wheel) is reported to the keys panel (Gt4KeysPanel.cs).

using System;
using System.IO;
using System.Reflection;
using System.Threading;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;
using System.Windows.Threading;
using Path = System.Windows.Shapes.Path;
using HidSharp;

namespace Gt4Volant
{
    public class Gt4WheelView : Viewbox
    {
        static readonly Brush On = new SolidColorBrush(Color.FromArgb(220, 255, 140, 0));
        static readonly Brush Off = Brushes.Transparent;
        static readonly Brush Mark = new SolidColorBrush(Color.FromArgb(90, 225, 228, 233));
        static readonly Brush ToDo = new SolidColorBrush(Color.FromRgb(220, 45, 45));   // paddle to move
        static readonly Brush DoneBrush = new SolidColorBrush(Color.FromRgb(45, 180, 85)); // paddle done
        static readonly Brush ChipBack = new SolidColorBrush(Color.FromRgb(230, 232, 236)); // key name
        static readonly Brush ChipText = new SolidColorBrush(Color.FromRgb(24, 25, 28));
        static readonly Brush Selected = Brushes.White;                                     // selected control

        readonly Canvas _canvas = new Canvas { Width = Gt4WheelLayout.Width, Height = Gt4WheelLayout.Height };
        readonly TextBlock _status = new TextBlock { Foreground = Brushes.Gray, FontSize = 22 };
        readonly Ellipse[] _buttons = new Ellipse[Gt4WheelLayout.Buttons.Length];
        readonly Ellipse[] _knobs = new Ellipse[Gt4WheelLayout.Knobs.Length];
        readonly Ellipse[] _rings = new Ellipse[Gt4WheelLayout.Knobs.Length];
        readonly Ellipse[,] _dirs = new Ellipse[Gt4WheelLayout.Knobs.Length, 4];
        readonly Border[] _buttonChips = new Border[Gt4WheelLayout.Buttons.Length];
        readonly Ellipse[] _ledRings = new Ellipse[Gt4WheelLayout.Buttons.Length];  // LED color, around the button
        readonly Border[] _knobChips = new Border[Gt4WheelLayout.Knobs.Length];
        string[] _keyNames = new string[Gt4Keys.Count];  // key name of each button (index = button - 1), "" for none
        Brush[] _ledBrushes = new Brush[Gt4WheelLayout.Buttons.Length];  // LED color of each button, or null
        int _selected;                                   // control selected in the keys panel, 0: none
        uint _lastSeen;
        uint _pressed;  // pressed buttons read with the colors (every switch position), UI thread
        int _switch = -1;  // rear switch position (Gt4CalProtocol.Switch*), -1: unknown
        // Switch positions in wheel order, at the top of the drawing: the current one highlighted.
        static readonly int[] SwitchOrder = { Gt4CalProtocol.SwitchSet, Gt4CalProtocol.SwitchMode2, Gt4CalProtocol.SwitchMode1 };
        static readonly string[] SwitchNames = { "SET", "Mode 2: buttons 33-64", "Mode 1: keyboard" };
        readonly Border[] _switchChips = new Border[3];
        static readonly Brush SwitchOffBack = new SolidColorBrush(Color.FromRgb(24, 25, 28));
        static readonly Brush SwitchOffText = new SolidColorBrush(Color.FromRgb(150, 154, 160));
        static readonly Color PaddleColor = Color.FromRgb(24, 25, 28);   // as on the drawing
        static readonly Brush PaddleFill = new SolidColorBrush(PaddleColor);
        static readonly Brush PaddleEdge = new SolidColorBrush(Color.FromRgb(95, 99, 107));

        readonly Path _upLeft, _upRight;
        readonly Path _downLeft, _downRight;
        readonly DispatcherTimer _timer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(33) };

        // Shared with the reading thread (under _lock).
        readonly object _lock = new object();
        readonly Gt4WheelLatch _latch = new Gt4WheelLatch();
        Gt4WheelInput _last;
        int _generation;  // current reading thread; an older one stops

        // Wizard guidance (UI thread): bottom left, bottom right, top left, top right; 0 = nothing, 1 = to move (red),
        // 2 = done (green).
        int[] _guide = new int[4];

        // Click on a control of the drawing, and control moved on the wheel: button number.
        public event Action<int> ControlClicked;
        public event Action<int> ControlPressed;

        public Gt4WheelView()
        {
            Stretch = Stretch.Uniform;
            MaxWidth = 640;
            HorizontalAlignment = HorizontalAlignment.Left;
            Margin = new Thickness(0, 0, 0, 12);
            Child = _canvas;

            // Paddles first, then the drawing without paddles on top: they pass behind the plate and grips, as in SimHub's
            // drawing.
            _upLeft = AddPaddle(Gt4WheelLayout.PaddleUpLeft);
            _upRight = AddPaddle(Gt4WheelLayout.Mirror(Gt4WheelLayout.PaddleUpLeft));
            _downLeft = AddPaddle(Gt4WheelLayout.PaddleDownLeft);
            _downRight = AddPaddle(Gt4WheelLayout.Mirror(Gt4WheelLayout.PaddleDownLeft));
            var image = new Image { Width = Gt4WheelLayout.Width, Height = Gt4WheelLayout.Height, Source = LoadDrawing() };
            _canvas.Children.Add(image);

            for (int i = 0; i < _buttons.Length; i++) {
                Gt4WheelLayout.Round b = Gt4WheelLayout.Buttons[i];
                // LED ring around the button: the center stays free for the orange press highlight.
                _ledRings[i] = AddCircle(b.X, b.Y, b.R + 1);
                _ledRings[i].Fill = null;
                _ledRings[i].StrokeThickness = 6;
                _ledRings[i].IsHitTestVisible = false;
                _buttons[i] = AddCircle(b.X, b.Y, b.R - 4);
                Clickable(_buttons[i], b.Button);
            }
            int[,] offsets = { { -1, 0 }, { 0, -1 }, { 1, 0 }, { 0, 1 } };
            for (int i = 0; i < _knobs.Length; i++) {
                Gt4WheelLayout.Round k = Gt4WheelLayout.Knobs[i].Body;
                _knobs[i] = AddCircle(k.X, k.Y, k.R - 3);
                Clickable(_knobs[i], k.Button);
                // Ring and dots tight around the knob: the buttons above and below the funkys start 40 from their center.
                _rings[i] = AddCircle(k.X, k.Y, k.R + 3);
                _rings[i].Fill = null;
                _rings[i].StrokeThickness = 4;
                _rings[i].IsHitTestVisible = false;
                Gt4WheelLayout.Knob knob = Gt4WheelLayout.Knobs[i];
                if (knob.Left != 0) {
                    int[] dirs = { knob.Left, knob.Up, knob.Right, knob.Down };
                    for (int d = 0; d < 4; d++) {
                        int x = k.X + offsets[d, 0] * (k.R + 12), y = k.Y + offsets[d, 1] * (k.R + 12);
                        _dirs[i, d] = AddCircle(x, y, 5);
                        _dirs[i, d].Stroke = Mark;
                        _dirs[i, d].StrokeThickness = 2;
                        _dirs[i, d].IsHitTestVisible = false;
                        Clickable(AddCircle(x, y, 8), dirs[d]);  // click area larger than the dot
                    }
                }
            }
            for (int i = 0; i < _buttons.Length; i++) {
                _buttonChips[i] = AddChip();
            }
            for (int i = 0; i < _knobs.Length; i++) {
                _knobChips[i] = AddChip();
            }
            for (int i = 0; i < _switchChips.Length; i++) {
                _switchChips[i] = AddChip();
                _switchChips[i].BorderThickness = new Thickness(1);
                _switchChips[i].BorderBrush = SwitchOffText;
                _switchChips[i].Padding = new Thickness(8, 1, 8, 1);
            }
            Canvas.SetLeft(_status, 20);
            Canvas.SetTop(_status, Gt4WheelLayout.Height - 40);
            _canvas.Children.Add(_status);

            _timer.Tick += delegate { Refresh(); };
            Loaded += delegate { Start(); };
            Unloaded += delegate { Stop(); };
        }

        static ImageSource LoadDrawing()
        {
            try {
                using (Stream s = Assembly.GetExecutingAssembly().GetManifestResourceStream("Gt4Volant.volant_devant.png")) {
                    if (s == null) {
                        return null;
                    }
                    var bmp = new BitmapImage();
                    bmp.BeginInit();
                    bmp.CacheOption = BitmapCacheOption.OnLoad;
                    bmp.StreamSource = s;
                    bmp.EndInit();
                    bmp.Freeze();
                    return bmp;
                }
            } catch (Exception) {
                return null;
            }
        }

        void Clickable(Shape shape, int button)
        {
            shape.Cursor = System.Windows.Input.Cursors.Hand;
            shape.MouseLeftButtonDown += (o, e) => {
                e.Handled = true;
                Action<int> h = ControlClicked;
                if (h != null) {
                    h(button);
                }
            };
        }

        Border AddChip()
        {
            var b = new Border {
                Background = ChipBack, CornerRadius = new CornerRadius(3), Padding = new Thickness(4, 0, 4, 0),
                IsHitTestVisible = false, Visibility = Visibility.Collapsed,
                Child = new TextBlock { Foreground = ChipText, FontSize = 17, FontWeight = FontWeights.SemiBold },
            };
            _canvas.Children.Add(b);
            return b;
        }

        // Name centered on (x, y); hidden when empty.
        static void PlaceChip(Border chip, string text, int x, int y)
        {
            ((TextBlock)chip.Child).Text = text;
            chip.Visibility = string.IsNullOrEmpty(text) ? Visibility.Collapsed : Visibility.Visible;
            chip.Measure(new Size(double.PositiveInfinity, double.PositiveInfinity));
            Canvas.SetLeft(chip, x - chip.DesiredSize.Width / 2);
            Canvas.SetTop(chip, y - chip.DesiredSize.Height / 2);
        }

        // rgb: R, G, B of LEDs 1-8 read from the wheel, or null (no colors: buttons not tinted).
        public void SetLeds(byte[] rgb)
        {
            var brushes = new Brush[_buttons.Length];
            for (int led = 0; rgb != null && led < Gt4WheelLayout.LedButton.Length && 3 * led + 2 < rgb.Length; led++) {
                byte r, g, b;
                Gt4WheelLayout.LedShown(rgb[3 * led], rgb[3 * led + 1], rgb[3 * led + 2], out r, out g, out b);
                for (int i = 0; i < _buttons.Length; i++) {
                    if (Gt4WheelLayout.Buttons[i].Button == Gt4WheelLayout.LedButton[led]) {
                        var brush = new SolidColorBrush(Color.FromRgb(r, g, b));
                        brush.Freeze();
                        brushes[i] = brush;
                    }
                }
            }
            _ledBrushes = brushes;
        }

        // Rear switch position read from the wheel (-1: unknown, nothing shown).
        public void SetSwitch(int pos)
        {
            _switch = pos;
        }

        // Buttons pressed according to the wheel, kept until the next read (50 ms): in Mode 1, buttons with a key are
        // missing from the joystick report.
        public void SetPressed(uint buttons)
        {
            _pressed = buttons;
        }

        // names: key name of each button (index = button - 1, "" for none); selected: control selected in the keys panel
        // (0: none).
        public void SetKeys(string[] names, int selected)
        {
            _keyNames = names;
            _selected = selected;
            Refresh();
        }

        // Key names only in Mode 1 (keyboard): elsewhere the buttons send something else.
        string KeyName(int button)
        {
            if (_switch != Gt4CalProtocol.SwitchMode1) {
                return "";
            }
            return button >= 1 && button <= _keyNames.Length && _keyNames[button - 1] != null ? _keyNames[button - 1] : "";
        }

        Ellipse AddCircle(int x, int y, int r)
        {
            var e = new Ellipse { Width = 2 * r, Height = 2 * r, Fill = Off };
            Canvas.SetLeft(e, x - r);
            Canvas.SetTop(e, y - r);
            _canvas.Children.Add(e);
            return e;
        }

        // Rounded polygon, as on the drawing: at each vertex a curve starts "radius" before the
        // vertex on one side and ends "radius" after it on the other.
        Path AddPaddle(int[][] verts)
        {
            var fig = new PathFigure { IsClosed = true, IsFilled = true };
            int n = verts.Length;
            for (int i = 0; i < n; i++) {
                int[] prev = verts[(i - 1 + n) % n], cur = verts[i], next = verts[(i + 1) % n];
                double r = cur[2];
                double d1x = prev[0] - cur[0], d1y = prev[1] - cur[1], l1 = Math.Sqrt(d1x * d1x + d1y * d1y);
                double d2x = next[0] - cur[0], d2y = next[1] - cur[1], l2 = Math.Sqrt(d2x * d2x + d2y * d2y);
                var a = new Point(cur[0] + d1x * r / l1, cur[1] + d1y * r / l1);
                var c = new Point(cur[0] + d2x * r / l2, cur[1] + d2y * r / l2);
                var v = new Point(cur[0], cur[1]);
                if (i == 0) {
                    fig.StartPoint = a;
                } else {
                    fig.Segments.Add(new LineSegment(a, true));
                }
                fig.Segments.Add(new BezierSegment(v, v, c, true));
            }
            var geo = new PathGeometry();
            geo.Figures.Add(fig);
            var p = new Path { Data = geo, Fill = PaddleFill, Stroke = PaddleEdge, StrokeThickness = 2 };
            _canvas.Children.Add(p);
            return p;
        }

        public void SetGuide(int[] states)
        {
            _guide = states;
            Refresh();
        }

        Brush GuideBrush(int paddle)
        {
            return _guide[paddle] == 1 ? ToDo : _guide[paddle] == 2 ? DoneBrush : PaddleFill;
        }

        void Start()
        {
            int gen;
            lock (_lock) {
                gen = ++_generation;
            }
            var t = new Thread(() => ReadLoop(gen)) { IsBackground = true, Name = "OpenGT4 joystick" };
            t.Start();
            _timer.Start();
            Refresh();
        }

        void Stop()
        {
            _timer.Stop();
            lock (_lock) {
                _generation++;
                _last = null;
            }
        }

        bool Current(int gen)
        {
            lock (_lock) {
                return gen == _generation;
            }
        }

        // Reading thread: opens the joystick (except during a USB update) and keeps the last report.
        void ReadLoop(int gen)
        {
            while (Current(gen)) {
                HidDevice d = Gt4Page.Busy ? null : Gt4Updater.FindOurs();
                HidStream s = null;
                if (d == null || !d.TryOpen(out s)) {
                    Thread.Sleep(500);
                    continue;
                }
                using (s) {
                    s.ReadTimeout = 300;
                    byte[] buf = new byte[Math.Max(64, d.GetMaxInputReportLength())];
                    while (Current(gen) && !Gt4Page.Busy) {
                        int n;
                        try {
                            n = s.Read(buf, 0, buf.Length);
                        } catch (TimeoutException) {
                            continue;
                        } catch (Exception) {
                            break;  // wheel unplugged
                        }
                        Gt4WheelInput input = Gt4WheelInput.Parse(buf, n);
                        if (input != null) {
                            lock (_lock) {
                                if (gen == _generation) {
                                    _latch.Update(input.Buttons);
                                    _last = input;
                                }
                            }
                        }
                    }
                }
                lock (_lock) {
                    if (gen == _generation) {
                        _last = null;
                    }
                }
            }
        }

        void Refresh()
        {
            Gt4WheelInput input;
            uint seen;
            lock (_lock) {
                input = _last;
                seen = input != null ? _latch.Take() | _pressed : 0;
            }
            _status.Text = input == null ? "Wheel not found (is it plugged in over USB?)" : "";
            Func<int, bool> on = b => b != 0 && (seen & (1u << (b - 1))) != 0;
            Func<int, bool> hasKey = b => b != 0 && KeyName(b) != "";
            Func<int, bool> chosen = b => b != 0 && b == _selected;

            for (int i = 0; i < _buttons.Length; i++) {
                Gt4WheelLayout.Round b = Gt4WheelLayout.Buttons[i];
                _buttons[i].Fill = on(b.Button) ? On : Off;
                _ledRings[i].Stroke = _ledBrushes[i];
                _buttons[i].Stroke = chosen(b.Button) ? Selected : null;
                _buttons[i].StrokeThickness = 4;
                PlaceChip(_buttonChips[i], KeyName(b.Button), b.X, b.Y);
            }
            for (int i = 0; i < _knobs.Length; i++) {
                Gt4WheelLayout.Knob k = Gt4WheelLayout.Knobs[i];
                _knobs[i].Fill = on(k.Body.Button) ? On : Off;
                _knobs[i].Stroke = chosen(k.Body.Button) ? Selected : null;
                _knobs[i].StrokeThickness = 4;
                PlaceChip(_knobChips[i], KeyName(k.Body.Button), k.Body.X, k.Body.Y);
                // Ring: orange on a detent, white if a direction is selected, grey if a direction has a key.
                _rings[i].Stroke = on(k.TurnA) || on(k.TurnB) ? On : chosen(k.TurnA) || chosen(k.TurnB) ? Selected
                    : hasKey(k.TurnA) || hasKey(k.TurnB) ? ChipBack : Off;
                if (k.Left != 0) {
                    int[] dirs = { k.Left, k.Up, k.Right, k.Down };
                    for (int d = 0; d < 4; d++) {
                        _dirs[i, d].Fill = on(dirs[d]) ? On : hasKey(dirs[d]) ? ChipBack : Off;
                        _dirs[i, d].Stroke = chosen(dirs[d]) ? Selected : Mark;
                        _dirs[i, d].StrokeThickness = chosen(dirs[d]) ? 3 : 2;
                    }
                }
            }
            ShowSwitch();
            uint rising = seen & ~_lastSeen;
            _lastSeen = seen;
            Action<int> pressed = ControlPressed;
            for (int b = 1; b <= Gt4Keys.Count && pressed != null; b++) {
                if ((rising & (1u << (b - 1))) != 0) {
                    pressed(b);
                }
            }
            _upLeft.Fill = on(14) ? On : GuideBrush(2);
            _upRight.Fill = on(13) ? On : GuideBrush(3);
            _downLeft.Fill = AxisBrush(input == null ? 0 : input.AxisRx, GuideBrush(0));
            _downRight.Fill = AxisBrush(input == null ? 0 : input.AxisZ, GuideBrush(1));
        }

        // Three positions side by side at the top of the drawing, centered on the wheel axis.
        void ShowSwitch()
        {
            const int gap = 10, y = 22;
            double total = -gap;
            for (int i = 0; i < _switchChips.Length; i++) {
                bool active = SwitchOrder[i] == _switch;
                PlaceChip(_switchChips[i], _switch < 0 ? "" : SwitchNames[i], 0, y);
                _switchChips[i].Background = active ? ChipBack : SwitchOffBack;
                ((TextBlock)_switchChips[i].Child).Foreground = active ? ChipText : SwitchOffText;
                total += _switchChips[i].DesiredSize.Width + gap;
            }
            double x = Gt4WheelLayout.Axis - total / 2;
            for (int i = 0; i < _switchChips.Length; i++) {
                Canvas.SetLeft(_switchChips[i], x);
                x += _switchChips[i].DesiredSize.Width + gap;
            }
        }

        // Bottom paddle: filled from the bottom according to the axis (0-4095), fully when pulled all the way.
        static Brush AxisBrush(int axis, Brush rest)
        {
            if (axis <= 0) {
                return rest;
            }
            double f = Math.Min(1.0, axis / (double)Gt4Cal.AxisMax);
            var b = new LinearGradientBrush { StartPoint = new Point(0, 1), EndPoint = new Point(0, 0) };
            b.GradientStops.Add(new GradientStop(((SolidColorBrush)On).Color, 0));
            b.GradientStops.Add(new GradientStop(((SolidColorBrush)On).Color, f));
            b.GradientStops.Add(new GradientStop(PaddleColor, f));
            b.GradientStops.Add(new GradientStop(PaddleColor, 1));
            return b;
        }
    }
}
