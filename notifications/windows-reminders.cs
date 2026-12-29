using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Security;
using System.Security.Cryptography;
using System.Text;
using System.Threading;
using System.Runtime.InteropServices;
using System.Web.Script.Serialization;
using Windows.UI.Notifications;
using Windows.Data.Xml.Dom;

// Windows owns these notifications after this compiled bridge exits.
internal static class Reminders
{
    private static string stage = "initializing";
    [DllImport("shell32.dll", CharSet = CharSet.Unicode)]
    private static extern int SetCurrentProcessExplicitAppUserModelID(string appId);
    private static string Escape(object value) { return SecurityElement.Escape(Convert.ToString(value)); }
    [STAThread]
    private static int Main(string[] args)
    {
        try
        {
            if (args.Length < 1 || args.Length > 2) throw new ArgumentException("A reminder snapshot is required.");
            string appId = args.Length == 2 ? args[1] : "MashghBan.Desktop";
            Marshal.ThrowExceptionForHR(SetCurrentProcessExplicitAppUserModelID(appId));
            if (args[0] == "--inspect") { Inspect(appId); return 0; }
            if (args[0] == "--clear-history") { ToastNotificationManager.History.Clear(appId); return 0; }
            using (var mutex = new Mutex(false, "Local\\" + appId + ".ReminderSchedule"))
            {
                bool acquired;
                try { acquired = mutex.WaitOne(TimeSpan.FromSeconds(10)); }
                catch (AbandonedMutexException) { acquired = true; }
                if (!acquired) throw new TimeoutException("Another reminder update is running.");
                try { Replace(args[0], appId); }
                finally { mutex.ReleaseMutex(); }
            }
            return 0;
        }
        catch (Exception error) { Console.Error.WriteLine(stage + ": " + error.Message); return 1; }
    }
    private static void Replace(string path, string appId)
    {
        var serializer = new JavaScriptSerializer { MaxJsonLength = 8 * 1024 * 1024 };
        var plan = serializer.Deserialize<Dictionary<string, object>>(File.ReadAllText(path, Encoding.UTF8));
        stage = "creating Windows notifier";
        var notifier = ToastNotificationManager.CreateToastNotifier(appId);
        stage = "reading existing Windows schedule";
        var reminders = (ArrayList)plan["reminders"];
        stage = "checking Windows permission";
        if (reminders.Count > 0)
        {
            notifier = EnsureRegistered(notifier, appId);
            if (notifier.Setting != NotificationSetting.Enabled)
                throw new InvalidOperationException("Notifications are disabled in Windows Settings.");
        }
        foreach (var previous in notifier.GetScheduledToastNotifications()) notifier.RemoveFromSchedule(previous);
        foreach (Dictionary<string, object> reminder in reminders)
        {
            stage = "building reminder";
            var delivery = DateTimeOffset.FromUnixTimeMilliseconds(Convert.ToInt64(reminder["at"]));
            if (delivery <= DateTimeOffset.Now) continue;
            string language = Convert.ToString(reminder["language"]) == "fa" ? "fa-IR" : "en-US";
            string url = "mashghban://assignment/" + Uri.EscapeDataString(Convert.ToString(reminder["assignmentId"]));
            var xml = new XmlDocument();
            xml.LoadXml("<toast activationType='protocol' launch='" + url + "'><visual><binding template='ToastGeneric' language='" + language + "'><text>" + Escape(reminder["title"]) + "</text><text>" + Escape(reminder["body"]) + "</text></binding></visual></toast>");
            var toast = new ScheduledToastNotification(xml, delivery);
            using (var hash = SHA256.Create())
                toast.Tag = BitConverter.ToString(hash.ComputeHash(Encoding.UTF8.GetBytes(Convert.ToString(reminder["assignmentId"]) + ":" + delivery.ToUnixTimeMilliseconds()))).Replace("-", "").Substring(0, 16);
            toast.Group = "MashghBan";
            toast.ExpirationTime = delivery.AddMinutes(5);
            stage = "scheduling in Windows";
            notifier.AddToSchedule(toast);
        }
        Console.WriteLine("OK:" + notifier.GetScheduledToastNotifications().Count);
    }
    private static ToastNotifier EnsureRegistered(ToastNotifier notifier, string appId)
    {
        try { var setting = notifier.Setting; return notifier; }
        catch (Exception error)
        {
            if (error.HResult != unchecked((int)0x80070490)) throw;
        }
        // Unpackaged apps must send one immediate toast before scheduled
        // toasts can be delivered. AddToSchedule alone accepts reminders but
        // Windows drops them at delivery with ERROR_NOT_FOUND (0x80070490).
        // This follows the Windows Community Toolkit's PreRegisterIdentityLessApp.
        stage = "initializing Windows notification delivery";
        var xml = new XmlDocument();
        xml.LoadXml("<toast><visual><binding template='ToastGeneric'><text>MashghBan</text></binding></visual></toast>");
        var registration = new ToastNotification(xml);
        registration.Tag = "mashghban-init";
        registration.Group = "MashghBan";
        registration.SuppressPopup = true;
        registration.ExpirationTime = DateTimeOffset.Now.AddSeconds(15);
        notifier.Show(registration);
        // Registration normally completes synchronously. Allow a brief delay
        // on a busy first launch, and report a failure instead of false success.
        for (int attempt = 0; ; ++attempt)
        {
            try
            {
                // Check the newly initialized identity before reporting success.
                var ready = ToastNotificationManager.CreateToastNotifier(appId);
                var setting = ready.Setting;
                ToastNotificationManager.History.Remove(registration.Tag, registration.Group, appId);
                return ready;
            }
            catch (Exception error)
            {
                if (error.HResult != unchecked((int)0x80070490) || attempt == 19) throw;
                Thread.Sleep(50);
            }
        }
    }
    private static void Inspect(string appId)
    {
        var notifier = ToastNotificationManager.CreateToastNotifier(appId);
        var history = new List<object>();
        foreach (var toast in ToastNotificationManager.History.GetHistory(appId))
            history.Add(new { tag = toast.Tag, group = toast.Group, xml = toast.Content.GetXml() });
        Console.WriteLine(new JavaScriptSerializer().Serialize(new {
            setting = notifier.Setting.ToString(),
            scheduledCount = notifier.GetScheduledToastNotifications().Count,
            history = history
        }));
    }
}
