// SimHub plugin for the OpenGT4 wheel. Everything sits on the OpenGT4 device page in SimHub: SimHub's LED editor,
// and the GT4 tab added here (wheel shortcuts, live wheel drawing, Mode 1 keys, clutch, stored colors, paddle
// calibration, firmware update and back to the Simagic firmware).
// At startup the plugin installs the device definition (simhub/device.json, embedded in the DLL), so the user
// only has to add the device in SimHub. A definition the user changed in SimHub's editor is left alone.

using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Threading;
using System.Windows;
using System.Windows.Controls;
using GameReaderCommon;
using Newtonsoft.Json.Linq;
using SimHub.Plugins;
using SimHub.Plugins.Devices;
using SimHub.Plugins.Devices.DeviceExtensions;

namespace Gt4Volant
{
    [PluginDescription("Settings and firmware updates for the OpenGT4 wheel, in the GT4 tab of its device page")]
    [PluginAuthor("gt4-firmware")]
    [PluginName("OpenGT4")]
    public class Gt4Plugin : IPlugin
    {
        public PluginManager PluginManager { get; set; }

        public void Init(PluginManager pluginManager)
        {
            try {
                Assembly dll = Assembly.GetExecutingAssembly();
                string content;
                using (Stream s = dll.GetManifestResourceStream("Gt4Volant.device.json"))
                using (var reader = new StreamReader(s)) {
                    content = reader.ReadToEnd();
                }
                // Wheel drawing: LED page background and device thumbnail.
                var pictures = new Dictionary<string, byte[]>();
                foreach (string name in new[] { "buttoneditor.png", "thumbnail.png" }) {
                    using (Stream s = dll.GetManifestResourceStream("Gt4Volant." + name))
                    using (var m = new MemoryStream()) {
                        if (s == null) {
                            SimHub.Logging.Current.Warn("OpenGT4: picture " + name + " missing from the DLL, not installed");
                            continue;
                        }
                        s.CopyTo(m);
                        pictures[name] = m.ToArray();
                    }
                }
                // Same path SimHub reads: relative to its working folder.
                string userDir = Path.GetFullPath(Path.Combine("DevicesDefinitions", "User"));
                Gt4Definition.Result r = Gt4Definition.Install(userDir, content, Gt4Definition.OlderVersions, pictures);
                if (r.Written + r.Pictures > 0) {
                    SimHub.Logging.Current.Info("OpenGT4: device definition installed or updated ("
                        + r.Written + " definition(s), " + r.Pictures + " picture(s)), used from the next SimHub start");
                }
                if (r.Unreadable > 0) {
                    SimHub.Logging.Current.Error("OpenGT4: " + r.Unreadable + " unreadable folder(s) in DevicesDefinitions/User"
                        + (r.Found == 0 ? "; device definition not installed" : ""));
                }
                if (r.PicturesFailed > 0) {
                    SimHub.Logging.Current.Warn("OpenGT4: " + r.PicturesFailed
                        + " picture(s) not written (file in use?), trying again at the next start");
                }
                if (r.PicturesKept > 0) {
                    SimHub.Logging.Current.Info("OpenGT4: " + r.PicturesKept + " picture(s) changed in SimHub, left as they are");
                }
                if (r.Kept > 0) {
                    SimHub.Logging.Current.Info("OpenGT4: device definition changed in SimHub, left as it is ("
                        + r.Kept + " folder(s))");
                }
            } catch (Exception e) {
                SimHub.Logging.Current.Error("OpenGT4: device definition not installed: " + e.Message);
            }
        }

        public void End(PluginManager pluginManager) { }
    }

    // SimHub looks for filters in plugin DLLs (DevicesPlugin.GetDeviceExtensionsFilters) and adds the tab to devices
    // made from our definition.
    public class Gt4ExtensionFilter : IDeviceExtensionFilter
    {
        public IEnumerable<Type> GetExtensionsTypes(DeviceInstance device)
        {
            if (device != null && device.DeviceDescriptor != null
                && Gt4Definition.IsOurDeviceType(device.DeviceDescriptor.DeviceTypeID)) {
                yield return typeof(Gt4Extension);
            }
        }
    }

    // GT4 tab of the device page. No setting to keep in the device profile yet.
    public class Gt4Extension : DeviceExtension
    {
        public override string ExtentionTabTitle { get { return "GT4"; } }

        public override void LoadDefaultSettings() { }

        public override JToken GetSettings() { return new JObject(); }

        public override void SetSettings(JToken settings, bool isDefault) { }

        public override void Init(PluginManager pluginManager) { }

        public override void End(PluginManager pluginManager) { }

        public override void DataUpdate(PluginManager pluginManager, ref GameData data) { }

        public override Control CreateSettingControl() { return new Gt4Page(); }

        public override IEnumerable<DynamicButtonAction> GetDynamicButtonActions() { return new DynamicButtonAction[0]; }
    }

    // State shared by every page: SimHub can recreate the tab during an update, and the new page then shows the same
    // progress, message and disabled buttons.
    public class Gt4Page : UserControl
    {
        readonly Button _update = new Button { Content = "Update firmware…", Padding = new Thickness(12, 4, 12, 4) };
        readonly Button _simagic = new Button { Content = "Back to Simagic firmware", Padding = new Thickness(12, 4, 12, 4) };
        readonly ProgressBar _bar = new ProgressBar { Height = 16, Minimum = 0, Maximum = 100 };
        readonly TextBlock _text = new TextBlock { TextWrapping = TextWrapping.Wrap };

        static readonly object s_lock = new object();
        static bool s_busy; // one operation at a time
        static string s_status = "";
        static int s_progress;
        static event Action s_changed;

        // True during an update or a switch back to the Simagic firmware: the other parts stop reading the wheel.
        public static bool Busy
        {
            get {
                lock (s_lock) {
                    return s_busy;
                }
            }
        }

        public Gt4Page()
        {
            var buttons = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(0, 0, 0, 12) };
            _simagic.Margin = new Thickness(12, 0, 0, 0);
            buttons.Children.Add(_update);
            buttons.Children.Add(_simagic);

            // Most used first: shortcuts, live wheel and settings, then the rarely used update.
            var page = new StackPanel { Margin = new Thickness(16), MaxWidth = 640, HorizontalAlignment = HorizontalAlignment.Left };
            page.Children.Add(Shortcuts());
            var wheel = new Gt4WheelView();
            page.Children.Add(wheel);
            page.Children.Add(new Gt4CalPanel(wheel));
            page.Children.Add(new Separator { Margin = new Thickness(0, 16, 0, 16) });
            page.Children.Add(new TextBlock { Text = "Firmware", FontSize = 16, FontWeight = FontWeights.SemiBold, Margin = new Thickness(0, 0, 0, 6) });
            page.Children.Add(new TextBlock {
                Text = "Pick a .bin built from OpenGT4. Keep the wheel plugged in while it writes, about 10 s. If the "
                    + "update stops halfway, the wheel stays in update mode: unplug it, plug it back in, then update "
                    + "again.",
                TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 0, 0, 12) });
            page.Children.Add(buttons);
            page.Children.Add(_bar);
            _text.Margin = new Thickness(0, 8, 0, 0);
            page.Children.Add(_text);
            Content = page;

            _update.Click += delegate { StartUpdate(); };
            _simagic.Click += delegate { StartSimagic(); };
            Action changed = () => Dispatcher.BeginInvoke(new Action(Refresh));
            Loaded += delegate { s_changed += changed; Refresh(); };
            Unloaded += delegate { s_changed -= changed; };
        }

        // Gestures done on the wheel without the PC: nobody can guess them.
        static UIElement Shortcuts()
        {
            string[,] rows = {
                { "Bite point", "Hold the right knob for 3 s, then turn it. Press the knob again, or wait 5 s, to save." },
                { "Rescue update", "If the wheel stops working, hold button 4 and the right funky up while plugging it in, for "
                    + "2 s. It then stays in update mode, even after a replug, until you update it below." },
                { "Rear switch", "SET: buttons 1 to 32. Mode 2: the same controls as buttons 33 to 64. Mode 1: the keyboard "
                    + "keys set below." },
            };
            var grid = new Grid();
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(150) });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            for (int i = 0; i < rows.GetLength(0); i++) {
                grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
                var name = new TextBlock { Text = rows[i, 0], FontWeight = FontWeights.SemiBold, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 3, 8, 3) };
                var how = new TextBlock { Text = rows[i, 1], TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 3, 0, 3) };
                Grid.SetRow(name, i);
                Grid.SetRow(how, i);
                Grid.SetColumn(how, 1);
                grid.Children.Add(name);
                grid.Children.Add(how);
            }
            var box = new StackPanel();
            box.Children.Add(new TextBlock { Text = "On the wheel", FontSize = 16, FontWeight = FontWeights.SemiBold, Margin = new Thickness(0, 0, 0, 6) });
            box.Children.Add(grid);
            return new Border {
                Child = box, BorderBrush = System.Windows.Media.Brushes.Gray, BorderThickness = new Thickness(1),
                CornerRadius = new CornerRadius(4), Padding = new Thickness(12, 8, 12, 8), Margin = new Thickness(0, 0, 0, 16),
            };
        }

        void Refresh()
        {
            lock (s_lock) {
                _text.Text = s_status;
                _bar.Value = s_progress;
                _update.IsEnabled = _simagic.IsEnabled = !s_busy;
            }
        }

        static void Notify()
        {
            Action a = s_changed;
            if (a != null) {
                a();
            }
        }

        static void Status(string s)
        {
            lock (s_lock) {
                s_status = s;
            }
            Notify();
        }

        static void Progress(int p)
        {
            lock (s_lock) {
                s_progress = p;
            }
            Notify();
        }

        static void Run(Action work)
        {
            lock (s_lock) {
                if (s_busy) {
                    return;
                }
                s_busy = true;
            }
            Notify();
            var t = new Thread(() => {
                try {
                    work();
                } catch (Exception e) {
                    Status("Failed: " + e.Message);
                } finally {
                    lock (s_lock) {
                        s_busy = false;
                    }
                    Notify();
                }
            });
            t.IsBackground = true;
            t.Start();
        }

        void StartUpdate()
        {
            var dlg = new Microsoft.Win32.OpenFileDialog { Filter = "Firmware (*.bin)|*.bin", Title = "Choose an OpenGT4 firmware" };
            if (dlg.ShowDialog() != true) {
                return;
            }
            string path = dlg.FileName;
            // Wheel on the Simagic firmware: replace it only after confirmation. An error here (unreadable USB devices) must
            // not reach SimHub: it shows in the tab.
            bool simagic;
            try {
                simagic = Gt4Updater.RunningSimagic();
            } catch (Exception e) {
                Status("Failed: " + e.Message);
                return;
            }
            if (simagic && MessageBox.Show("The wheel runs the Simagic firmware. Replace it with " + Path.GetFileName(path)
                    + "? SimPro can put the Simagic firmware back later.", "OpenGT4",
                    MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes) {
                return;
            }
            Progress(0);
            Run(() => {
                byte[] image = File.ReadAllBytes(path);
                new Gt4Updater(Status, Progress).Update(image, simagic);
                Status("Firmware updated: " + Path.GetFileName(path) + " (" + image.Length + " bytes).");
            });
        }

        void StartSimagic()
        {
            Run(() => {
                if (!new Gt4Updater(Status, Progress).EnterBootloader(false)) {
                    throw new Exception("wheel not found (is it plugged in over USB?)");
                }
                Status("Wheel in update mode (GT4BOOT). Open SimPro or Simagic's All Wheel Updater to put the Simagic firmware back.");
            });
        }
    }
}
