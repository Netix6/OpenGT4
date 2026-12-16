// Keyboard part of the GT4 tab (rear switch Mode 1): pick a control (click it on the drawing, or in the list), then
// press the PC key it will send. The key goes to the wheel at once, which saves it (KEY command, sent by
// Gt4CalPanel). Key format: Gt4Keys.cs. C# 5, WPF.

using System;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;

namespace Gt4Volant
{
    public class Gt4KeysPanel : StackPanel
    {
        readonly Gt4WheelView _view;
        readonly Action<int, ushort, string> _queue;  // button, key, message text
        readonly TextBlock _prompt = new TextBlock { TextWrapping = TextWrapping.Wrap, FontWeight = FontWeights.SemiBold, Margin = new Thickness(0, 6, 0, 0) };
        readonly TextBlock _message = new TextBlock { TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 6, 0, 0) };
        readonly ComboBox _list = new ComboBox { Width = 320, Margin = new Thickness(0, 0, 8, 0) };
        readonly Button _change = new Button { Content = "Set key…", Padding = new Thickness(12, 4, 12, 4), Margin = new Thickness(0, 0, 8, 0) };
        readonly Button _clear = new Button { Content = "Remove key", Padding = new Thickness(12, 4, 12, 4) };

        ushort[] _keys;           // keys read from the wheel, or null
        string[] _names = new string[Gt4Keys.Count];
        bool _connected, _blocking;
        int _selected;            // selected control (button number), 0: none
        bool _capturing;          // waiting for a PC key
        int _heldMods;            // modifiers pressed since the wait started
        bool _otherKey;           // a non-modifier key was seen during the wait
        bool _fillingList;

        public Gt4KeysPanel(Gt4WheelView view, Action<int, ushort, string> queue)
        {
            _view = view;
            _queue = queue;
            Focusable = true;
            Margin = new Thickness(0, 16, 0, 0);
            Children.Add(new TextBlock { Text = "Keyboard (Mode 1)", FontSize = 16, FontWeight = FontWeights.SemiBold, Margin = new Thickness(0, 0, 0, 6) });
            Children.Add(new TextBlock {
                TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 0, 0, 6),
                Text = "In Mode 1, a control with a key types that key instead of acting as a controller button. "
                    + "Controls without a key stay controller buttons, and the top paddles always shift gears."
            });
            var row = new StackPanel { Orientation = Orientation.Horizontal };
            foreach (int b in Gt4Controls.All()) {
                _list.Items.Add(new ComboBoxItem { Tag = b, Content = Gt4Controls.Name(b) });
            }
            row.Children.Add(_list);
            row.Children.Add(_change);
            row.Children.Add(_clear);
            Children.Add(row);
            Children.Add(_prompt);
            Children.Add(_message);

            _list.SelectionChanged += delegate {
                var item = _list.SelectedItem as ComboBoxItem;
                if (!_fillingList && item != null) {
                    Select((int)item.Tag, false);
                }
            };
            _change.Click += delegate { StartCapture(); };
            _clear.Click += delegate { Send(Gt4Keys.None); };
            view.ControlClicked += b => Select(b, true);
            // While waiting, moving another control on the wheel selects it instead: that is how a knob direction is picked
            // without searching the list.
            view.ControlPressed += b => {
                if (_capturing && b != _selected) {
                    Select(b, true);
                }
            };
            PreviewKeyDown += (o, e) => KeyDownWhileCapturing(e);
            PreviewKeyUp += (o, e) => KeyUpWhileCapturing(e);
            // Only when the panel itself loses the keyboard (the event also bubbles up from its buttons).
            LostKeyboardFocus += (o, e) => {
                if (e.OriginalSource == this) {
                    StopCapture();
                }
            };
        }

        bool CanEdit { get { return _connected && _keys != null && !_blocking && _selected != 0; } }

        // Called by Gt4CalPanel at each state read. s: null if the wheel is gone; keys: keys read, or null.
        public void Update(Gt4CalState s, ushort[] keys, bool blocking)
        {
            bool shown = s != null && s.HasKeys;
            Visibility = shown ? Visibility.Visible : Visibility.Collapsed;
            _connected = shown;
            _blocking = blocking;
            if (!shown || keys == null) {
                StopCapture();
            }
            if (keys != _keys) {
                _keys = keys;
                FillNames();
            }
            _list.IsEnabled = _connected;
            RefreshTexts();
        }

        // Wheel answer to a KEY command.
        public void Done(string what, int result)
        {
            _message.Text = what + (result == Gt4CalProtocol.ResultOk ? ": saved on the wheel."
                : result == Gt4CalProtocol.ResultRefused ? ": refused by the wheel."
                : result == Gt4CalProtocol.ResultFlash ? ": writing to the wheel failed, nothing changed."
                : result == Gt4CalProtocol.ResultBusy ? ": the wheel was busy with another command. Try again."
                : ": no answer from the wheel.");
        }

        void FillNames()
        {
            _fillingList = true;
            for (int b = 1; b <= Gt4Keys.Count; b++) {
                _names[b - 1] = _keys != null ? Gt4Keys.Name(_keys[b - 1], WindowsKeyName) : "";
            }
            foreach (ComboBoxItem item in _list.Items) {
                int b = (int)item.Tag;
                item.Content = Gt4Controls.Name(b) + (_names[b - 1] != "" ? ": " + _names[b - 1] : "");
            }
            _fillingList = false;
            _view.SetKeys((string[])_names.Clone(), _selected);
        }

        string PromptText()
        {
            if (!_connected) {
                return "";
            }
            if (_capturing) {
                return "Press the key for " + Gt4Controls.Name(_selected) + ", or Esc to cancel. Moving another control "
                    + "on the wheel selects that one instead.";
            }
            if (_selected != 0) {
                string n = _names[_selected - 1];
                return Gt4Controls.Name(_selected) + ": " + (n != "" ? n : "no key (controller button).");
            }
            return "Click a control on the drawing or pick it in the list. Knob turns are only in the list.";
        }

        void Select(int button, bool capture)
        {
            if (Gt4Controls.Name(button) == null) {
                return;
            }
            _selected = button;
            _fillingList = true;
            foreach (ComboBoxItem item in _list.Items) {
                if ((int)item.Tag == button) {
                    _list.SelectedItem = item;
                }
            }
            _fillingList = false;
            _view.SetKeys((string[])_names.Clone(), _selected);
            if (capture) {
                StartCapture();
            }
            RefreshTexts();
        }

        void StartCapture()
        {
            if (!CanEdit) {
                return;
            }
            _capturing = true;
            _heldMods = 0;
            _otherKey = false;
            _message.Text = "";
            Keyboard.Focus(this);
            RefreshTexts();
        }

        void StopCapture()
        {
            if (_capturing) {
                _capturing = false;
                RefreshTexts();
            }
        }

        // Updates texts and buttons without waiting for the next state read.
        void RefreshTexts()
        {
            _change.IsEnabled = CanEdit && !_capturing;
            _clear.Visibility = _selected != 0 && _names[_selected - 1] != "" ? Visibility.Visible : Visibility.Collapsed;
            _clear.IsEnabled = CanEdit;
            _prompt.Text = PromptText();
        }

        void Send(ushort key)
        {
            _capturing = false;
            if (!CanEdit || !Gt4Keys.Valid(_selected, key)) {
                RefreshTexts();
                return;
            }
            string what = Gt4Controls.Name(_selected) + (key == Gt4Keys.None ? ": key removed"
                : ": " + Gt4Keys.Name(key, WindowsKeyName));
            _message.Text = what + "…";
            _queue(_selected, key, what);
            RefreshTexts();
        }

        void KeyDownWhileCapturing(KeyEventArgs e)
        {
            if (!_capturing) {
                return;
            }
            e.Handled = true;  // SimHub does not see the key
            int scan = ScanCode(e);
            if (RealKey(e) == Key.Escape) {
                StopCapture();
                return;
            }
            int mod = Gt4Keys.ModifierFromScan(scan);
            if (mod != 0) {
                _heldMods |= mod;
                return;
            }
            _otherKey = true;
            int usage = Gt4Keys.UsageFromScan(scan);
            if (usage == 0) {
                _message.Text = "The wheel can't send this key: choose another one.";
                return;
            }
            Send(Gt4Keys.Make(usage, _heldMods));
        }

        // Modifiers alone (Shift, Ctrl...): taken on release, if no other key was pressed.
        void KeyUpWhileCapturing(KeyEventArgs e)
        {
            if (!_capturing) {
                return;
            }
            e.Handled = true;
            if (Gt4Keys.ModifierFromScan(ScanCode(e)) != 0 && !_otherKey && _heldMods != 0) {
                Send(Gt4Keys.Make(0, _heldMods));
            }
        }

        static Key RealKey(KeyEventArgs e)
        {
            return e.Key == Key.System ? e.SystemKey : e.Key == Key.ImeProcessed ? e.ImeProcessedKey
                : e.Key == Key.DeadCharProcessed ? e.DeadCharProcessedKey : e.Key;
        }

        [DllImport("user32.dll")]
        static extern uint MapVirtualKey(uint code, uint mapType);

        [DllImport("user32.dll", CharSet = CharSet.Unicode)]
        static extern int GetKeyNameText(int lParam, StringBuilder name, int size);

        const uint MapVkToScanEx = 4;  // MAPVK_VK_TO_VSC_EX: 0xE0xx for an extended key

        // Scan code from the keyboard (internal WPF properties): only it tells keypad Enter from Enter, or keypad 8 (NumLock
        // off) from the Up arrow. Otherwise derived from the virtual key.
        static readonly PropertyInfo ScanProperty =
            typeof(KeyEventArgs).GetProperty("ScanCode", BindingFlags.Instance | BindingFlags.NonPublic);
        static readonly PropertyInfo ExtendedProperty =
            typeof(KeyEventArgs).GetProperty("IsExtendedKey", BindingFlags.Instance | BindingFlags.NonPublic);

        static int ScanCode(KeyEventArgs e)
        {
            Key k = RealKey(e);
            // Pause and NumLock share scan code 0x45 (Pause with the E1 prefix, NumLock with the extended flag): Pause is not in
            // the keyboard page, NumLock uses the table's 0x45.
            if (k == Key.Pause) {
                return 0;
            }
            if (k == Key.NumLock) {
                return 0x45;
            }
            if (ScanProperty != null && ExtendedProperty != null) {
                try {
                    int scan = (int)ScanProperty.GetValue(e, null) & 0xFF;
                    if (scan != 0) {
                        return ((bool)ExtendedProperty.GetValue(e, null) ? 0xE000 : 0) | scan;
                    }
                } catch (Exception) {
                    // WPF without these properties: virtual key below
                }
            }
            int vk = KeyInterop.VirtualKeyFromKey(k);
            return vk == 0 ? 0 : (int)MapVirtualKey((uint)vk, MapVkToScanEx);
        }

        // Windows name of the key, in the PC's language and layout ("A", "Esc", "F1").
        static string WindowsKeyName(int scan)
        {
            int lParam = ((scan & 0xFF) << 16) | ((scan & 0xFF00) == 0xE000 ? 1 << 24 : 0);
            var name = new StringBuilder(64);
            int n = GetKeyNameText(lParam, name, name.Capacity);
            if (n <= 0) {
                return null;
            }
            string s = name.ToString();
            return s.Length > 1 ? s.Substring(0, 1).ToUpper() + s.Substring(1).ToLower() : s;
        }
    }
}
