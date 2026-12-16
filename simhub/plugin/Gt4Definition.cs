// Installs the OpenGT4 device definition into SimHub: the plugin puts it in DevicesDefinitions\User itself, so
// nothing has to be created by hand. No SimHub or HidSharp: tested on the PC.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace Gt4Volant
{
    public static class Gt4Definition
    {
        // Identifier of simhub/device.json. SimHub turns it into the device type "<id>_UserProject".
        public const string DescriptorId = "24a4106f-0d06-4205-b85b-30b8bdd0dcb8";
        public const string FolderName = "OpenGT4";
        const string FileName = "device.json";
        // Next to device.json (SimHub reads only device.json): fingerprint of what the plugin wrote there.
        const string StampName = "device.json.opengt4";

        // Fingerprints of the versions shipped before the plugin installed the definition itself, placed by hand: they may
        // be replaced.
        public static readonly string[] OlderVersions = {
            "04fcda29a1853c27338e042996b590c8031199048ad9555af168e4fd9b564386",
        };

        public struct Result
        {
            public int Written; // files written (0: everything was up to date)
            public int Kept;    // definitions the user changed (SimHub editor), left alone
            public int Unreadable; // unreadable folders (then nothing is created if no folder of ours is seen)
            public int Pictures;   // pictures (buttoneditor.png, thumbnail.png) written
            public int PicturesKept;   // pictures the user changed, left alone
            public int PicturesFailed; // pictures not written (locked file, rights): retried at the next start
            public int Found;      // folders holding our definition
        }

        public static bool IsOurs(string json)
        {
            return json != null && Regex.IsMatch(json,
                "\"DescriptorUniqueId\"\\s*:\\s*\"" + DescriptorId + "\"", RegexOptions.IgnoreCase);
        }

        // True for a SimHub device type made from our definition ("<id>_UserProject", or another suffix if it is ever
        // installed differently).
        public static bool IsOurDeviceType(string deviceTypeId)
        {
            return deviceTypeId != null && deviceTypeId.StartsWith(DescriptorId + "_", StringComparison.OrdinalIgnoreCase);
        }

        // SimHub rewrites its files with CRLF: compare without BOM and with LF line endings.
        static string Normalize(string s) { return s.TrimStart('﻿').Replace("\r\n", "\n"); }

        // SHA-256 (lowercase hex) of the normalized text, in UTF-8.
        public static string Fingerprint(string s)
        {
            using (var sha = SHA256.Create()) {
                byte[] h = sha.ComputeHash(new UTF8Encoding(false).GetBytes(Normalize(s)));
                return string.Concat(h.Select(b => b.ToString("x2")));
            }
        }

        // Puts our definition (content) into userDir. A folder already holding our identifier is updated in place (SimHub
        // would otherwise see two with the same identifier), unless the user changed it since the plugin last wrote it
        // (neither a shipped version nor a plugin fingerprint): then it is left alone. Without a folder of ours, an
        // "OpenGT4" folder is created, or reused if it has no device.json ("OpenGT4 2"... if taken). An unreadable folder
        // is skipped and prevents creating a new one. SimHub reads its definitions only at startup: a change counts at the
        // next launch.
        public static Result Install(string userDir, string content, string[] olderVersions)
        {
            return Install(userDir, content, olderVersions, new Dictionary<string, byte[]>());
        }

        // Same, with the device pictures (file name to content), placed next to device.json: replaced when they differ and
        // the plugin had placed them (see WritePictures), except in a definition the user changed, where only missing ones
        // are added.
        public static Result Install(string userDir, string content, string[] olderVersions, IDictionary<string, byte[]> pictures)
        {
            if (content == null || !IsOurs(content)) {
                throw new ArgumentException("OpenGT4 definition expected", "content");
            }
            var result = new Result();
            Directory.CreateDirectory(userDir);
            int found = 0, unreadable = 0;
            string[] dirs = Directory.GetDirectories(userDir);
            Array.Sort(dirs, StringComparer.OrdinalIgnoreCase);
            foreach (string dir in dirs) {
                int r = Update(dir, content, olderVersions, pictures, ref result);
                if (r > 0) {
                    found++;
                } else if (r < 0) {
                    unreadable++;
                }
            }
            // An unreadable folder may be ours: do not create another one (duplicate identifier).
            if (found == 0 && unreadable == 0) {
                // Free "OpenGT4" folder, or one without device.json (empty): take it; otherwise "OpenGT4 2"...
                string dir = Path.Combine(userDir, FolderName);
                for (int n = 2; Directory.Exists(dir) && File.Exists(Path.Combine(dir, FileName)); n++) {
                    dir = Path.Combine(userDir, FolderName + " " + n);
                }
                Directory.CreateDirectory(dir);
                Write(dir, content);
                result.Written++;
                WritePictures(dir, pictures, false, ref result);
            }
            result.Unreadable = unreadable;
            result.Found = found;
            return result;
        }

        static string TryRead(string file)
        {
            try {
                return File.ReadAllText(file);
            } catch (IOException) {
                return null;
            } catch (UnauthorizedAccessException) {
                return null;
            }
        }

        // One folder of userDir: 1 if it holds our definition (updated if needed), 0 otherwise, -1 if unreadable. A write
        // error in our folder is thrown (no duplicate created next to it).
        static int Update(string dir, string content, string[] olderVersions, IDictionary<string, byte[]> pictures,
            ref Result result)
        {
            string file = Path.Combine(dir, FileName);
            if (!File.Exists(file)) {
                // Interrupted replace (only the temporary file is left): take this folder over.
                string tmp = file + ".tmp";
                if (!File.Exists(tmp)) {
                    return 0;
                }
                string partial = TryRead(tmp);
                if (partial == null) {
                    return -1;
                }
                if (!IsOurs(partial)) {
                    return 0;
                }
                Write(dir, content);
                result.Written++;
                WritePictures(dir, pictures, false, ref result);
                return 1;
            }
            string current = TryRead(file);
            if (current == null) {
                return -1;
            }
            if (!IsOurs(current)) {
                return 0;
            }
            if (Normalize(current) == Normalize(content)) {
                WritePictures(dir, pictures, false, ref result);
                return 1;
            }
            string print = Fingerprint(current);
            string stamp = Path.Combine(dir, StampName);
            string stamped = File.Exists(stamp) ? TryRead(stamp) : null;
            if (olderVersions.Contains(print) || (stamped != null && stamped.Trim() == print)) {
                Write(dir, content);
                result.Written++;
                WritePictures(dir, pictures, false, ref result);
            } else {
                result.Kept++;
                WritePictures(dir, pictures, true, ref result);
            }
            return 1;
        }

        // SHA-256 (lowercase hex) of binary content.
        static string Fingerprint(byte[] data)
        {
            using (var sha = SHA256.Create()) {
                return string.Concat(sha.ComputeHash(data).Select(b => b.ToString("x2")));
            }
        }

        // Puts the pictures in the folder: missing ones and, unless seulementManquantes, different ones, but only if the
        // plugin had placed them (fingerprint "<name>.opengt4" next to them): a picture the user changed is kept. Written
        // next to the file then swapped in, like device.json. A picture that cannot be read or written (locked, rights) is
        // skipped without blocking the rest.
        static void WritePictures(string dir, IDictionary<string, byte[]> pictures, bool seulementManquantes, ref Result result)
        {
            foreach (KeyValuePair<string, byte[]> kv in pictures) {
                string file = Path.Combine(dir, kv.Key);
                string stamp = file + ".opengt4";
                string tmp = file + ".tmp";
                string wanted = Fingerprint(kv.Value);
                try {
                    if (File.Exists(file)) {
                        if (seulementManquantes) {
                            continue;
                        }
                        string current = Fingerprint(File.ReadAllBytes(file));
                        if (current == wanted) {
                            // Up to date: write the fingerprint if missing (picture written before fingerprints existed, or interrupted).
                            string s = File.Exists(stamp) ? TryRead(stamp) : null;
                            if (s == null || s.Trim() != wanted) {
                                File.WriteAllText(stamp, wanted + "\n", new UTF8Encoding(false));
                            }
                            continue;
                        }
                        string stamped = File.Exists(stamp) ? TryRead(stamp) : null;
                        if (stamped == null || stamped.Trim() != current) {
                            result.PicturesKept++;
                            continue;
                        }
                    }
                    File.WriteAllBytes(tmp, kv.Value);
                    if (File.Exists(file)) {
                        File.Replace(tmp, file, null);
                    } else {
                        File.Move(tmp, file);
                    }
                    File.WriteAllText(stamp, wanted + "\n", new UTF8Encoding(false));
                    result.Pictures++;
                } catch (IOException) {
                    PictureFailed(tmp, ref result);
                } catch (UnauthorizedAccessException) {
                    PictureFailed(tmp, ref result);
                }
            }
        }

        // .NET Framework csc (C# 5) has no exception filters, hence this small helper shared by both catch blocks.
        static void PictureFailed(string tmp, ref Result result)
        {
            result.PicturesFailed++;
            try {
                File.Delete(tmp);
            } catch (IOException) {
            } catch (UnauthorizedAccessException) {
            }
        }

        // Writes next to the file then swaps it in (SimHub never reads a half-written file), then writes the fingerprint.
        static void Write(string dir, string content)
        {
            string file = Path.Combine(dir, FileName);
            string tmp = file + ".tmp";
            File.WriteAllText(tmp, content, new UTF8Encoding(false));
            if (File.Exists(file)) {
                File.Replace(tmp, file, null);
            } else {
                File.Move(tmp, file);
            }
            File.WriteAllText(Path.Combine(dir, StampName), Fingerprint(content) + "\n", new UTF8Encoding(false));
        }
    }
}
