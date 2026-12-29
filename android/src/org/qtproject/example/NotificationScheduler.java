package org.qtproject.example;
import android.Manifest;
import android.app.Activity;
import android.app.AlarmManager;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;
import org.json.JSONArray;
import org.json.JSONObject;
import java.util.HashSet;
import java.util.Set;

public class NotificationScheduler {
    static final String ACTION_REMIND = "org.qtproject.example.ACTION_REMIND_V2";
    static final String EXTRA_ID = "reminder_id";
    private static final String PREFS = "mashghban_reminders_v2";
    private static PendingIntent pending(Context context, String id, int flags) {
        Intent intent = new Intent(context, ReminderReceiver.class).setAction(ACTION_REMIND);
        intent.setData(Uri.parse("mashghban://reminder/" + Uri.encode(id)));
        intent.putExtra(EXTRA_ID, id);
        return PendingIntent.getBroadcast(context, 0, intent, flags | PendingIntent.FLAG_IMMUTABLE);
    }
    private static void register(Context context, String id, long at) {
        AlarmManager alarm = (AlarmManager) context.getSystemService(Context.ALARM_SERVICE);
        if (alarm == null) return;
        PendingIntent intent = pending(context, id, PendingIntent.FLAG_UPDATE_CURRENT);
        try {
            if (Build.VERSION.SDK_INT < 31 || alarm.canScheduleExactAlarms()) alarm.setExactAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, at, intent);
            else alarm.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, at, intent);
        } catch (SecurityException revoked) { alarm.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, at, intent); }
    }
    private static void cancel(Context context, String id) {
        AlarmManager alarm = (AlarmManager) context.getSystemService(Context.ALARM_SERVICE);
        PendingIntent intent = pending(context, id, PendingIntent.FLAG_NO_CREATE);
        if (intent != null) { if (alarm != null) alarm.cancel(intent); intent.cancel(); }
        NotificationManager notifications = (NotificationManager) context.getSystemService(Context.NOTIFICATION_SERVICE);
        if (notifications != null) notifications.cancel(id, 0);
    }
    // Replace the full snapshot for completion, deletion, edits or language changes.
    public static synchronized void replace(Context context, String json) {
        try {
            JSONArray reminders = new JSONArray(json);
            SharedPreferences prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
            Set<String> next = new HashSet<>();
            for (int i = 0; i < reminders.length(); ++i) next.add(reminders.getJSONObject(i).getString("id"));
            for (String id : prefs.getAll().keySet()) if (!next.contains(id)) cancel(context, id);
            SharedPreferences.Editor edit = prefs.edit().clear();
            for (int i = 0; i < reminders.length(); ++i) {
                JSONObject reminder = reminders.getJSONObject(i);
                if (reminder.getLong("at") > System.currentTimeMillis()) edit.putString(reminder.getString("id"), reminder.toString());
            }
            if (!edit.commit()) throw new IllegalStateException("Cannot persist reminders");
            cancelLegacy(context);
            restore(context);
        } catch (Exception e) { android.util.Log.e("MashghBan", "Could not replace reminders", e); }
    }
    private static void cancelLegacy(Context context) {
        SharedPreferences old = context.getSharedPreferences("scheduled_notifications", Context.MODE_PRIVATE);
        AlarmManager alarm = (AlarmManager) context.getSystemService(Context.ALARM_SERVICE);
        for (String key : old.getAll().keySet()) {
            if (!key.startsWith("time_")) continue;
            try {
                int id = Integer.parseInt(key.substring(5));
                Intent intent = new Intent(context, ReminderReceiver.class).setAction("org.qtproject.example.ACTION_REMIND");
                PendingIntent pending = PendingIntent.getBroadcast(context, id, intent, PendingIntent.FLAG_NO_CREATE | PendingIntent.FLAG_IMMUTABLE);
                if (pending != null) { if (alarm != null) alarm.cancel(pending); pending.cancel(); }
            } catch (NumberFormatException ignored) { }
        }
        old.edit().clear().apply();
    }
    public static synchronized void restore(Context context) {
        SharedPreferences prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        for (String id : prefs.getAll().keySet()) {
            try {
                JSONObject reminder = new JSONObject(prefs.getString(id, "{}"));
                long at = reminder.getLong("at");
                if (at > System.currentTimeMillis()) register(context, id, at);
                else { cancel(context, id); prefs.edit().remove(id).apply(); }
            } catch (Exception e) { android.util.Log.e("MashghBan", "Could not restore reminder", e); }
        }
    }
    public static synchronized void deliver(Context context, String id) {
        SharedPreferences prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        String saved = prefs.getString(id, null);
        if (saved == null) return;
        try {
            JSONObject reminder = new JSONObject(saved);
            long now = System.currentTimeMillis();
            if (now < reminder.getLong("at") - 1000) return;
            if (now < Math.min(reminder.getLong("deadline"), reminder.getLong("at") + 5 * 60 * 1000)) {
                NotificationClient.notify(context, id, reminder.getString("title"), reminder.getString("body"));
            }
        } catch (Exception e) { android.util.Log.e("MashghBan", "Could not deliver reminder", e); }
        prefs.edit().remove(id).commit();
    }
    public static int permissionState(Context context) {
        NotificationManager notifications = (NotificationManager) context.getSystemService(Context.NOTIFICATION_SERVICE);
        if ((Build.VERSION.SDK_INT >= 33 && context.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
            || (Build.VERSION.SDK_INT >= 24 && notifications != null && !notifications.areNotificationsEnabled())) return 0;
        if (Build.VERSION.SDK_INT >= 26 && notifications != null) {
            android.app.NotificationChannel channel = notifications.getNotificationChannel(NotificationClient.CHANNEL_ID);
            if (channel != null && channel.getImportance() == NotificationManager.IMPORTANCE_NONE) return 0;
        }
        AlarmManager alarm = (AlarmManager) context.getSystemService(Context.ALARM_SERVICE);
        return Build.VERSION.SDK_INT >= 31 && alarm != null && !alarm.canScheduleExactAlarms() ? 1 : 2;
    }
    public static void requestPermissions(Context context) {
        if (!(context instanceof Activity)) return;
        Activity activity = (Activity) context;
        activity.runOnUiThread(() -> {
            if (Build.VERSION.SDK_INT >= 33 && context.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
                activity.requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, 1001);
                return;
            }
            AlarmManager alarm = (AlarmManager) context.getSystemService(Context.ALARM_SERVICE);
            if (Build.VERSION.SDK_INT >= 31 && alarm != null && !alarm.canScheduleExactAlarms()) {
                activity.startActivity(new Intent(Settings.ACTION_REQUEST_SCHEDULE_EXACT_ALARM, Uri.parse("package:" + context.getPackageName())));
            } else if (permissionState(context) == 0) {
                activity.startActivity(new Intent(Settings.ACTION_APP_NOTIFICATION_SETTINGS).putExtra(Settings.EXTRA_APP_PACKAGE, context.getPackageName()));
            }
        });
    }
}
