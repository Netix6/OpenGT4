// Lower part of the GT4 tab: the 4 paddles live, the guided calibration wizard, one deadzone per end and per axis,
// the clutch, stored colors and the Mode 1 keys panel. A tried calibration applies in the wheel at once without
// writing flash; releasing a slider saves it. Commands go out one at a time (Gt4CalSender). C# 5, WPF without XAML.

using System;
using System.Diagnostics;
using System.Threading;
using System.Windows;
using System.Windows.Controls;

namespace Gt4Volant
{
    public class Gt4CalPanel : StackPanel
    {
        const int PollMs = 50;

        static readonly string[] Names = { "Bottom right (Z axis)", "Bottom left (Rx axis)", "Top right (button 13)", "Top left (button 14)" };

        readonly ProgressBar[] _bars = new ProgressBar[4];
        readonly TextBlock[] _values = new TextBlock[4];
        readonly bool[] _pressed = new bool[2];
        readonly TextBlock _mode = new TextBlock { TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 0, 0, 8) };
        readonly TextBlock _instruction = new TextBlock { TextWrapping = TextWrapping.Wrap, FontWeight = FontWeights.SemiBold, Margin = new Thickness(0, 8, 0, 4) };
        readonly TextBlock _message = new TextBlock { TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 6, 0, 0) };
        readonly Button _wizard = new Button { Content = "Calibrate…", Padding = new Thickness(12, 4, 12, 4) };
        readonly Button _stop = new Button { Content = "Stop", Padding = new Thickness(12, 4, 12, 4), Margin = new Thickness(8, 0, 0, 0) };
        readonly Button _revert = new Button { Content = "Back to the previous calibration", Padding = new Thickness(12, 4, 12, 4) };
        readonly Slider[] _dead = new Slider[4]; // axis 0 rest, axis 0 full, axis 1 rest, axis 1 full (% of travel)
        readonly TextBlock[] _deadText = new TextBlock[4];
        readonly StackPanel _deadPanel = new StackPanel { Margin = new Thickness(0, 8, 0, 0) };

        // Dual clutch (protocol 2 and up).
        readonly StackPanel _clutchPanel = new StackPanel { Margin = new Thickness(0, 16, 0, 0) };
        readonly TextBlock _clutchInfo = new TextBlock { TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 0, 0, 6) };
        readonly ProgressBar _yBar = new ProgressBar { Height = 14, Minimum = 0, Maximum = Gt4Cal.AxisMax, Margin = new Thickness(0, 3, 8, 3) };
        readonly TextBlock _yValue = new TextBlock { VerticalAlignment = VerticalAlignment.Center };
        readonly Slider _bite = new Slider { Minimum = 0, Maximum = Gt4CalProtocol.BiteMax, Width = 220, TickFrequency = 1, IsSnapToTickEnabled = true };
        readonly TextBlock _biteText = new TextBlock { Width = 60, Margin = new Thickness(8, 0, 0, 0), VerticalAlignment = VerticalAlignment.Center };
        readonly Button _setting = new Button { Padding = new Thickness(12, 4, 12, 4), Margin = new Thickness(0, 6, 0, 0), HorizontalAlignment = HorizontalAlignment.Left };
        readonly TextBlock _clutchHint = new TextBlock { TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 6, 0, 0) };
        bool _settingBite;
        readonly StackPanel _colorsPanel = new StackPanel { Margin = new Thickness(0, 16, 0, 0) };
        readonly TextBlock _colorsInfo = new TextBlock { TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 0, 0, 6) };
        readonly Button _keepColors = new Button { Content = "Store current colors", Padding = new Thickness(12, 4, 12, 4), Margin = new Thickness(0, 0, 8, 0) };
        readonly Button _whiteColors = new Button { Content = "Back to soft white", Padding = new Thickness(12, 4, 12, 4) };
        readonly System.Diagnostics.Stopwatch _recordClock = new System.Diagnostics.Stopwatch(); // duration of the last colors recording
        bool _pluginSetting;      // last state read: setting started by the plugin (to stop it on close)

        // Two locks: _devLock for the wheel (USB reads, sometimes slow) and the timer, _stateLock for the last state read
        // and the command to send. The UI thread only takes _stateLock, so it never waits for USB (the wheel does not
        // answer while it writes flash). Order: _devLock then _stateLock.
        readonly object _devLock = new object();
        readonly object _stateLock = new object();
        Gt4CalDevice _dev;        // under _devLock
        Timer _timer;             // under _devLock; one shot at a time, re-armed at the end of Poll
        bool _closed = true;      // under _devLock: page unloaded, Poll must not open anything
        Gt4CalState _state;       // under _stateLock
        bool _tooOld;             // under _stateLock
        ushort[] _keyTable;       // under _stateLock: Mode 1 keys read from the wheel, or null
        byte[] _leds;             // under _stateLock: button LED colors, or null
        uint _wheelPressed;       // under _stateLock: pressed buttons read with them
        byte[] _outbox;           // under _stateLock: command for the timer thread to send, or null
        volatile bool _keysWanted; // read the keys again (after a KEY command)
        readonly Gt4KeysPanel _keys;

        // UI thread only.
        readonly Gt4CalSender _sender = new Gt4CalSender();
        readonly Stopwatch _clock = Stopwatch.StartNew();
        readonly Gt4WheelView _view;  // wheel drawing: paddle to move in red, done in green
        Gt4GuidedWizard _guide;       // running wizard, or null
        volatile bool _fastPoll;      // during the wizard: read every 10 ms (a click lasts ~60 ms)
        Gt4Cal _before;               // calibration saved when the wizard started (null: automatic)
        bool _beforeKnown;            // false if it was unknown (wheel gone, trial not saved)
        Gt4Cal _previous;             // the one Back to the previous calibration restores (null: automatic)
        bool _hasPrevious;
        Gt4Cal _trial;            // calibration of the pending or in-flight command; null once all answered
        bool _settingSliders;

        public Gt4CalPanel(Gt4WheelView view)
        {
            _view = view;
            Children.Add(new TextBlock { Text = "Paddle calibration", FontSize = 16, FontWeight = FontWeights.SemiBold, Margin = new Thickness(0, 0, 0, 6) });
            Children.Add(_mode);

            var grid = new Grid();
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(170) });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(110) });
            for (int i = 0; i < 4; i++) {
                grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
                var name = new TextBlock { Text = Names[i], VerticalAlignment = VerticalAlignment.Center };
                _bars[i] = new ProgressBar { Height = 14, Minimum = 0, Maximum = Gt4Cal.AxisMax, Margin = new Thickness(0, 3, 8, 3) };
                _values[i] = new TextBlock { VerticalAlignment = VerticalAlignment.Center };
                Grid.SetRow(name, i);
                Grid.SetRow(_bars[i], i);
                Grid.SetColumn(_bars[i], 1);
                Grid.SetRow(_values[i], i);
                Grid.SetColumn(_values[i], 2);
                grid.Children.Add(name);
                grid.Children.Add(_bars[i]);
                grid.Children.Add(_values[i]);
            }
            Children.Add(grid);

            Children.Add(_instruction);
            var wizardButtons = new StackPanel { Orientation = Orientation.Horizontal };
            wizardButtons.Children.Add(_wizard);
            wizardButtons.Children.Add(_stop);
            Children.Add(wizardButtons);

            string[] deadNames = { "Bottom right: deadzone at rest", "Bottom right: deadzone at full pull",
                                   "Bottom left: deadzone at rest", "Bottom left: deadzone at full pull" };
            for (int i = 0; i < 4; i++) {
                var row = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 2, 0, 2) };
                row.Children.Add(new TextBlock { Text = deadNames[i], Width = 230, VerticalAlignment = VerticalAlignment.Center });
                _dead[i] = new Slider { Minimum = 0, Maximum = Gt4Cal.SliderMaxPercent, Width = 220, TickFrequency = 1, IsSnapToTickEnabled = true };
                _deadText[i] = new TextBlock { Width = 60, Margin = new Thickness(8, 0, 0, 0), VerticalAlignment = VerticalAlignment.Center };
                row.Children.Add(_dead[i]);
                row.Children.Add(_deadText[i]);
                _deadPanel.Children.Add(row);
                int index = i;
                _dead[i].ValueChanged += delegate { DeadzoneChanged(index); };
                _dead[i].PreviewMouseLeftButtonUp += delegate { SaveSliders(); };
            }
            Children.Add(_deadPanel);

            var saveButtons = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 8, 0, 0) };
            saveButtons.Children.Add(_revert);
            Children.Add(saveButtons);
            Children.Add(_message);

            _clutchPanel.Children.Add(new TextBlock { Text = "Clutch", FontSize = 16, FontWeight = FontWeights.SemiBold, Margin = new Thickness(0, 0, 0, 6) });
            _clutchPanel.Children.Add(_clutchInfo);
            var yRow = new Grid();
            yRow.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(170) });
            yRow.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            yRow.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(110) });
            var yName = new TextBlock { Text = "Dual clutch (Y axis)", VerticalAlignment = VerticalAlignment.Center };
            Grid.SetColumn(_yBar, 1);
            Grid.SetColumn(_yValue, 2);
            yRow.Children.Add(yName);
            yRow.Children.Add(_yBar);
            yRow.Children.Add(_yValue);
            _clutchPanel.Children.Add(yRow);
            var biteRow = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 4, 0, 0) };
            biteRow.Children.Add(new TextBlock { Text = "Bite point", Width = 230, VerticalAlignment = VerticalAlignment.Center });
            biteRow.Children.Add(_bite);
            biteRow.Children.Add(_biteText);
            _clutchPanel.Children.Add(biteRow);
            _clutchPanel.Children.Add(_setting);
            _clutchPanel.Children.Add(_clutchHint);
            Children.Add(_clutchPanel);
            _bite.ValueChanged += delegate { BiteChanged(); };

            _keys = new Gt4KeysPanel(view, (button, key, what) => {
                _sender.Queue(Gt4CalProtocol.CmdKey, null, what, (byte)(button - 1), key);
                Refresh();
            });

            _colorsPanel.Children.Add(new TextBlock { Text = "Colors without SimHub", FontSize = 16, FontWeight = FontWeights.SemiBold, Margin = new Thickness(0, 0, 0, 6) });
            _colorsPanel.Children.Add(_colorsInfo);
            var colorButtons = new StackPanel { Orientation = Orientation.Horizontal };
            colorButtons.Children.Add(_keepColors);
            colorButtons.Children.Add(_whiteColors);
            _colorsPanel.Children.Add(colorButtons);
            _colorsPanel.Children.Add(new TextBlock {
                TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 6, 0, 0),
                Text = "When SimHub is closed, the wheel plays the colors stored here. Store current colors records "
                    + "what SimHub shows now and keeps it as a loop of up to 12 s. Effects that follow the game, like "
                    + "RPM or flags, need SimHub."
            });
            Children.Add(_colorsPanel);

            // Tab order: keys right under the drawing (they are clicked on it), then clutch and colors; the rarely used paddle
            // calibration last.
            var palettes = new StackPanel { Margin = new Thickness(0, 16, 0, 0) };
            var all = new UIElement[Children.Count];
            Children.CopyTo(all, 0);
            Children.Clear();
            foreach (UIElement e in all) {
                if (e != _clutchPanel && e != _colorsPanel) {
                    palettes.Children.Add(e);
                }
            }
            _keys.Margin = new Thickness(0);
            Children.Add(_keys);
            Children.Add(_clutchPanel);
            Children.Add(_colorsPanel);
            Children.Add(palettes);
            _keepColors.Click += delegate { Queue(Gt4CalProtocol.CmdColors, null, "Store colors", 1); };
            _whiteColors.Click += delegate { Queue(Gt4CalProtocol.CmdColors, null, "Back to soft white", 0); };
            _setting.Click += delegate { SettingClick(); };

            _wizard.Click += delegate { WizardClick(); };
            _stop.Click += delegate { StopWizard(""); };
            _revert.Click += delegate {
                if (!_hasPrevious) {
                    return;
                }
                if (_previous != null) {
                    _trial = _previous;
                    Queue(Gt4CalProtocol.CmdSave, _previous, "Back to the previous calibration");
                } else {
                    _trial = null;
                    Queue(Gt4CalProtocol.CmdRevert, null, "Back to the automatic calibration", 1);
                }
                _previous = null;
                _hasPrevious = false;
            };

            // Loaded fires each time the tab shows again: one timer at a time.
            Loaded += delegate {
                lock (_devLock) {
                    _closed = false;
                    if (_timer == null) {
                        _timer = new Timer(Poll, null, 0, Timeout.Infinite);
                    }
                }
            };
            Unloaded += delegate { Close(); };
            Refresh();
        }

        void Close()
        {
            lock (_devLock) {
                _closed = true;
                // Setting started by the plugin: stop it (the wheel saves it if it changed). Otherwise the wheel stops it by itself
                // 2 s after the last read.
                if (_dev != null && _pluginSetting) {
                    try {
                        _dev.Send(Gt4CalProtocol.Command(Gt4CalProtocol.CmdSetting, 0xFE, null, 0));
                    } catch (Exception) {
                        // wheel already gone
                    }
                }
                if (_timer != null) {
                    _timer.Dispose();
                    _timer = null;
                }
                if (_dev != null) {
                    _dev.Dispose();
                    _dev = null;
                }
                lock (_stateLock) {
                    _state = null;
                }
            }
        }

        // Timer thread: sends the pending command, reads the wheel state (except during a USB update), then re-arms.
        void Poll(object unused)
        {
            lock (_devLock) {
                if (_closed) {
                    return;
                }
                Gt4CalState st = null;
                bool tooOld = false;
                ushort[] keys = null;
                bool keysRead = false;
                byte[] leds = null;
                uint pressed = 0;
                if (Gt4Page.Busy) {
                    if (_dev != null) {
                        _dev.Dispose();
                        _dev = null;
                    }
                } else {
                    try {
                        bool opened = false;
                        if (_dev == null) {
                            _dev = Gt4CalDevice.Open(out tooOld);
                            opened = _dev != null;
                        }
                        byte[] outgoing;
                        lock (_stateLock) {
                            outgoing = _outbox;
                            _outbox = null;
                        }
                        if (_dev != null && outgoing != null) {
                            try {
                                _dev.Send(outgoing);
                            } catch (Exception) {
                                // no answer: resent after Gt4CalSender.TimeoutMs
                            }
                        }
                        st = _dev != null ? _dev.Read() : null;
                        if (st != null && st.HasKeys && (opened || _keysWanted || Keys() == null)) {
                            _keysWanted = false;
                            keys = _dev.ReadKeys();
                            keysRead = true;
                        }
                        if (st != null && st.HasLeds) {
                            leds = _dev.ReadLeds(st.HasPressed, out pressed);
                        }
                    } catch (Exception) {
                        if (_dev != null) {
                            _dev.Dispose();
                        }
                        _dev = null;
                        st = null;
                    }
                }
                lock (_stateLock) {
                    _state = st;
                    _tooOld = tooOld;
                    _leds = leds;
                    _wheelPressed = pressed;
                    if (st == null || !st.HasKeys) {
                        _keyTable = null;
                    } else if (keysRead) {
                        _keyTable = keys;
                    }
                }
                if (_timer != null) {
                    _timer.Change(_fastPoll ? 10 : PollMs, Timeout.Infinite);
                }
            }
            try {
                Dispatcher.BeginInvoke(new Action(Refresh));
            } catch (Exception) {
                // page going away
            }
        }

        Gt4CalState State()
        {
            lock (_stateLock) {
                return _state;
            }
        }

        ushort[] Keys()
        {
            lock (_stateLock) {
                return _keyTable;
            }
        }

        bool TooOld()
        {
            lock (_stateLock) {
                return _tooOld;
            }
        }

        void Queue(byte cmd, Gt4Cal cal, string what)
        {
            Queue(cmd, cal, what, 0);
        }

        void Queue(byte cmd, Gt4Cal cal, string what, byte arg)
        {
            _sender.Queue(cmd, cal, what, arg);
            _message.Text = what + "…";
            Refresh();
        }

        // Advances the command sending from the last state read.
        void Pump(Gt4CalState s)
        {
            Gt4CalSender.Done done;
            byte[] report = _sender.Step(s, _clock.ElapsedMilliseconds, out done);
            if (done != null && done.Cmd == Gt4CalProtocol.CmdKey) {
                _keys.Done(done.What, done.Result);
                _keysWanted = true;
            } else if (done != null && done.Cmd == Gt4CalProtocol.CmdColors && done.Result == Gt4CalProtocol.ResultSilent) {
                _message.Text = "SimHub isn't sending colors to the wheel: turn on an effect in the LEDs tab, then try again.";
            } else if (done != null && done.What == "Store colors" && done.Result == Gt4CalProtocol.ResultOk) {
                _message.Text = "";  // the recording is tracked in the colors part
            } else if (done != null && done.Cmd == Gt4CalProtocol.CmdBite && done.Result == Gt4CalProtocol.ResultOk) {
                // Applied in memory only: the wheel writes it once, when the setting ends.
                _message.Text = "Bite point: " + _bite.Value + "%, saved when the setting ends.";
            } else if (done != null && done.Cmd == Gt4CalProtocol.CmdBite && done.Result == Gt4CalProtocol.ResultRefused) {
                // The wheel takes a bite point only during a setting: this one ended (knob press, 5 s idle, Finish).
                _message.Text = "Bite point: the setting has ended. Start it again to change the value.";
            } else if (done != null) {
                _message.Text = done.What + (done.Result == Gt4CalProtocol.ResultOk ? ": done."
                    : done.Result == Gt4CalProtocol.ResultRefused ? ": refused by the wheel (invalid values)."
                    : done.Result == Gt4CalProtocol.ResultFlash && done.Cmd == Gt4CalProtocol.CmdSave
                    ? ": writing to the wheel failed (the calibration stays until you unplug it)."
                    : done.Result == Gt4CalProtocol.ResultFlash ? ": writing to the wheel failed."
                    : done.Result == Gt4CalProtocol.ResultBusy ? ": the wheel was busy with another command. Try again."
                    : ": no answer from the wheel.");
            }
            if (report != null) {
                lock (_stateLock) {
                    _outbox = report;  // sent at the next read (Poll), PollMs later at most
                }
            }
            if (!_sender.Busy) {
                _trial = null;
            }
        }

        void Refresh()
        {
            Gt4CalState s = State();
            bool connected = s != null;
            Pump(s);
            // While colors are being recorded, the wheel holds back other commands.
            bool blocking = _sender.Blocking || (connected && s.Recording);

            if (!connected) {
                _mode.Text = TooOld() ? "The wheel's firmware is too old for calibration: update it at the bottom of this tab."
                                      : "Wheel not found (is it plugged in over USB?).";
            } else if (_sender.Busy) {
                _mode.Text = "Calibration: sending…";
            } else if (s.Unsaved) {
                _mode.Text = "Trying a deadzone, not saved yet: it is saved when you let go of the slider.";
            } else if (s.Saved) {
                _mode.Text = "Calibration saved on the wheel.";
            } else if (s.Manual) {
                _mode.Text = "Calibration set by the plugin, not saved on the wheel.";
            } else {
                _mode.Text = "Automatic calibration, nothing saved: click Calibrate… to set your paddles.";
            }

            for (int i = 0; i < 4; i++) {
                if (!connected) {
                    _bars[i].Value = 0;
                    _values[i].Text = "";
                    continue;
                }
                if (i < 2) {
                    int raw = s.AxisRaw(i);
                    int v = s.Cal.AxisValue(i, raw);
                    _bars[i].Value = v;
                    _values[i].Text = (v * 100 / Gt4Cal.AxisMax) + "%  (" + raw + ")";
                } else {
                    int b = i - 2;
                    int raw = s.ButtonRaw(b);
                    _pressed[b] = s.Cal.ButtonRest(b) > 0 && s.Cal.ButtonValue(b, raw, _pressed[b]);
                    _bars[i].Value = _pressed[b] ? Gt4Cal.AxisMax : 0;
                    _values[i].Text = (_pressed[b] ? "pressed" : "released") + "  (" + raw + ")";
                }
            }

            if (connected && _guide != null) {
                _guide.Feed(s, _clock.ElapsedMilliseconds);
                if (_guide.Current == Gt4GuidedWizard.Phase.Done) {
                    FinishGuide();
                }
            }
            ShowGuide();

            bool idle = connected && _guide == null && !blocking;
            bool editable = idle && (_trial != null || s.Manual);
            if (editable && !_dead[0].IsMouseCaptureWithin && !_dead[1].IsMouseCaptureWithin
                && !_dead[2].IsMouseCaptureWithin && !_dead[3].IsMouseCaptureWithin) {
                SetSliders(_trial ?? s.Cal);
            }
            _deadPanel.IsEnabled = editable;
            _wizard.IsEnabled = connected && !blocking && _guide == null;
            _stop.Visibility = _guide == null ? Visibility.Collapsed : Visibility.Visible;
            // Back to automatic only with a firmware that can forget the saved calibration.
            bool canRevert = _hasPrevious && (_previous != null || (connected && s.HasForget));
            _revert.Visibility = canRevert ? Visibility.Visible : Visibility.Collapsed;
            _revert.IsEnabled = idle;
            RefreshClutch(s, blocking);
            RefreshColors(s, blocking);
            _keys.Update(s, connected ? Keys() : null, blocking);
            if (_view != null) {
                lock (_stateLock) {
                    _view.SetLeds(_leds);
                    _view.SetPressed(_wheelPressed);
                    _view.SetSwitch(connected && s.HasClutch ? s.Switch : -1);
                }
            }
            _instruction.Text = GuideText();
        }

        void RefreshColors(Gt4CalState s, bool blocking)
        {
            bool shown = s != null && s.HasColors;
            _colorsPanel.Visibility = shown ? Visibility.Visible : Visibility.Collapsed;
            if (!shown) {
                return;
            }
            if (s.Recording && !_recordClock.IsRunning) {
                _recordClock.Restart();
            } else if (!s.Recording && _recordClock.IsRunning) {
                _recordClock.Stop();
            }
            // The wheel records 24 s at most: a recording that long kept a loop of nearly 12 s or, without a loop, the last
            // 12 s.
            bool full = _recordClock.ElapsedMilliseconds >= 23000;
            _colorsInfo.Text = s.Recording
                ? "Recording… Let the effect run: 4 s for fixed colors, up to 24 s for an animation."
                : s.RecordFailed
                ? "Nothing stored: SimHub stopped during the recording, or writing to the wheel failed. "
                    + (s.ColorsSaved ? "The colors stored before stay." : "Without SimHub, the wheel glows soft white.")
                : s.ColorsSaved && full
                ? "Stored as a 12 s loop (no shorter loop found). Random effects look fine; a longer regular effect "
                    + "jumps every 12 s."
                : s.ColorsSaved
                ? "Stored. The wheel shows these colors when SimHub is closed."
                : "Nothing stored: without SimHub, the wheel glows soft white. Set an effect in SimHub's LEDs tab, "
                    + "then store it.";
            _keepColors.IsEnabled = !blocking;
            _whiteColors.IsEnabled = !blocking;
            _whiteColors.Visibility = s.ColorsSaved ? Visibility.Visible : Visibility.Collapsed;
        }

        void RefreshClutch(Gt4CalState s, bool blocking)
        {
            bool shown = s != null && s.HasClutch;
            _clutchPanel.Visibility = shown ? Visibility.Visible : Visibility.Collapsed;
            if (!shown) {
                _pluginSetting = false;
                return;
            }
            _pluginSetting = s.PluginSetting;
            _clutchInfo.Text = "Bite point: " + s.Bite
                + " %. Games get both paddles as one clutch on the Y axis, and each paddle alone on Z and Rx.";
            int y = Gt4CalProtocol.Combine(s.Cal.AxisValue(0, s.AxisRaw(0)), s.Cal.AxisValue(1, s.AxisRaw(1)), s.Bite);
            _yBar.Value = y;
            _yValue.Text = (y * 100 / Gt4Cal.AxisMax) + " %";
            if (!_bite.IsMouseCaptureWithin && !_sender.Busy) {
                _settingBite = true;
                _bite.Value = s.Bite;
                _settingBite = false;
            }
            _biteText.Text = _bite.Value + " %";
            _bite.IsEnabled = s.Setting && !blocking;
            bool onWheel = s.Setting && !s.PluginSetting;  // setting started by the long press on the knob
            _setting.Content = s.PluginSetting ? "Finish" : "Set the bite point";
            _setting.IsEnabled = !blocking && !onWheel;
            _clutchHint.Text = s.Setting
                ? "Move the slider or turn the right knob. The LEDs show the bite point; it's saved when you finish"
                    + (onWheel ? " (press the knob, or 5 s without turning)." : ".")
                : "Or on the wheel: hold the right knob for 3 s, then turn it.";
        }

        void BiteChanged()
        {
            _biteText.Text = _bite.Value + " %";
            if (_settingBite) {
                return;
            }
            Queue(Gt4CalProtocol.CmdBite, null, "Bite point", (byte)_bite.Value);
        }

        void SettingClick()
        {
            Gt4CalState s = State();
            if (s == null) {
                return;
            }
            if (s.PluginSetting) {
                Queue(Gt4CalProtocol.CmdSetting, null, "End the bite point setting", 0);
            } else {
                Queue(Gt4CalProtocol.CmdSetting, null, "Start the bite point setting", 1);
            }
        }

        string GuideText()
        {
            if (_guide == null) {
                return "";
            }
            if (_guide.Current == Gt4GuidedWizard.Phase.Rest) {
                return _guide.Held ? "Let go of all the paddles." : "Don't touch anything for a second…";
            }
            int p = _guide.Paddle;
            return (_guide.WrongPaddle ? "Not that one. " : "")
                + (Gt4GuidedWizard.IsAxis(p) ? "Pull " + Gt4GuidedWizard.Names[p] + " all the way" : "Click " + Gt4GuidedWizard.Names[p])
                + ", " + Gt4GuidedWizard.Passes + " times (" + _guide.Count + "/" + Gt4GuidedWizard.Passes + ").";
        }

        // Paddles on the drawing: 0 = nothing, 1 = to move (red), 2 = done (green). Order: bottom left, bottom right, top
        // left, top right.
        void ShowGuide()
        {
            if (_view == null) {
                return;
            }
            var states = new int[4];
            if (_guide != null) {
                for (int p = 0; p < 4; p++) {
                    states[p] = _guide.Current == Gt4GuidedWizard.Phase.Rest ? 1
                        : _guide.Done(p) ? 2 : p == _guide.Paddle ? 1 : 0;
                }
            }
            _view.SetGuide(states);
        }

        // Wizard done: measured calibration, saved at once if the wheel will accept it.
        void FinishGuide()
        {
            Gt4Cal c = _guide.Result();
            _guide = null;
            _fastPoll = false;
            string problem = c.Problem();
            if (problem != null) {
                _message.Text = "Calibration not saved. " + problem + ". Try again.";
                return;
            }
            _previous = _before;
            _hasPrevious = _beforeKnown;
            _trial = c;
            Queue(Gt4CalProtocol.CmdSave, c, "Save the calibration");
        }

        // Calibration saved in the wheel right now: cal, or null for automatic. False when it cannot be known (wheel gone,
        // calibration tried and not saved).
        bool SavedNow(out Gt4Cal cal)
        {
            Gt4CalState s = State();
            cal = null;
            if (s == null || s.Unsaved) {
                return false;
            }
            if (s.Saved && s.Manual) {
                cal = s.Cal.Copy();
                return true;
            }
            return !s.Saved;
        }

        // Before a slider's first change: remembers the calibration to restore, taken before the trial (during the trial
        // the wheel no longer reports it).
        void RememberPrevious()
        {
            Gt4Cal c;
            if (!_hasPrevious && SavedNow(out c)) {
                _previous = c;
                _hasPrevious = true;
            }
        }

        void WizardClick()
        {
            _message.Text = "";
            _beforeKnown = SavedNow(out _before);
            _guide = new Gt4GuidedWizard();
            _fastPoll = true;
            Refresh();
        }

        void StopWizard(string why)
        {
            _guide = null;
            _fastPoll = false;
            _message.Text = why;
            Refresh();
        }

        // Slider released: the deadzone is saved in the wheel.
        void SaveSliders()
        {
            Gt4CalState s = State();
            Gt4Cal cal = _trial ?? (s != null && s.Manual ? s.Cal : null);
            if (cal == null || cal.Problem() != null) {
                return;
            }
            Queue(Gt4CalProtocol.CmdSave, cal, "Save the deadzone");
        }

        // Sliders in % of each axis travel.
        void SetSliders(Gt4Cal c)
        {
            _settingSliders = true;
            for (int a = 0; a < 2; a++) {
                _dead[2 * a].Value = c.DeadzonePercent(a, false);
                _dead[2 * a + 1].Value = c.DeadzonePercent(a, true);
            }
            for (int i = 0; i < 4; i++) {
                _deadText[i].Text = _dead[i].Value + " %";
            }
            _settingSliders = false;
        }

        // Only the moving slider changes its deadzone; the others keep their exact value. While a command is in flight the
        // position waits (only the last one goes out).
        void DeadzoneChanged(int index)
        {
            _deadText[index].Text = _dead[index].Value + " %";
            if (_settingSliders) {
                return;
            }
            Gt4CalState s = State();
            Gt4Cal base_ = _trial ?? (s != null && s.Manual ? s.Cal : null);
            if (base_ == null) {
                return;
            }
            Gt4Cal c = base_.WithDeadzone(index / 2, index % 2 == 1, _dead[index].Value);
            string problem = c.Problem();
            if (problem != null) {
                _message.Text = problem + ".";
                return;
            }
            RememberPrevious();
            _trial = c;
            // Mouse: try while dragging, save on release (SaveSliders). Keyboard: saved at once.
            if (_dead[index].IsMouseCaptureWithin) {
                Queue(Gt4CalProtocol.CmdApply, c, "Try the deadzone");
            } else {
                SaveSliders();
            }
        }
    }
}
