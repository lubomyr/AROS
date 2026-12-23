package org.aros.bootstrap;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

import android.Manifest;
import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;
import android.provider.Settings;
import android.util.Log;

// Makes shared storage and removable media available as AROS disks.
// AROS mounts them itself, we only supply it with files for DEVS:DOSDrivers.
final class Storage
{
	private static final String PREFIX = "AND";

	// Names which already have a meaning in AROS
	private static final List<String> RESERVED = Arrays.asList("system", "ram disk", "ram", "sys", "c", "s", "l", "t",
		"libs", "devs", "fonts", "env", "envarc", "locale", "help", "keymaps", "printers", "clips", "images", "themes",
		"theme", "themeimages", "wanderer", "drivers", "emu", "con", "raw", "nil", "pipe", "audio", "classes");

	static boolean HasAccess(Context context)
	{
		if (Build.VERSION.SDK_INT >= 30)
			return Environment.isExternalStorageManager();

		return context.checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
	}

	// The activity is resumed when the user makes a decision.
	// Returns false if there's nothing to wait for.
	static boolean RequestAccess(Activity activity)
	{
		if (Build.VERSION.SDK_INT < 30)
		{
			activity.requestPermissions(new String[] {Manifest.permission.WRITE_EXTERNAL_STORAGE}, 0);
			return true;
		}

		try
		{
			activity.startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
											  Uri.fromParts("package", activity.getPackageName(), null)));
			return true;
		}
		catch (ActivityNotFoundException e)
		{
			Log.w("AROS", "No settings for this application, trying the common ones");
		}

		try
		{
			activity.startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
			return true;
		}
		catch (ActivityNotFoundException e)
		{
			Log.w("AROS", "This device can't give access to files");
			return false;
		}
	}

	private static File GetDirectory(StorageVolume v)
	{
		String state = v.getState();

		if (!Environment.MEDIA_MOUNTED.equals(state) && !Environment.MEDIA_MOUNTED_READ_ONLY.equals(state))
			return null;
		if (Build.VERSION.SDK_INT >= 30)
			return v.getDirectory();
		if (v.isPrimary())
			return Environment.getExternalStorageDirectory();

		return (v.getUuid() == null) ? null : new File("/storage", v.getUuid());
	}

	// AROS can't display all characters, and some of them are special
	static String GetName(String description, Set<String> used)
	{
		String base = (description == null) ? "" : description.replaceAll("[^A-Za-z0-9 _-]+", " ").replaceAll(" +", " ").trim();

		if (base.length() > 25)
			base = base.substring(0, 25).trim();
		if (!base.matches(".*[A-Za-z0-9].*"))
			base = "External";

		String name = base;

		for (int i = 2; RESERVED.contains(name.toLowerCase(Locale.ROOT)) || !used.add(name.toLowerCase(Locale.ROOT)); i++)
			name = base + " " + i;

		return name;
	}

	static String GetMountEntry(String name, String path, String charset)
	{
		return "FileSystem     = emul-handler\n" +
			   "Device         = \"" + name + ":" + path + "\"\n" +
			   "LowCyl         = 0\n" +
			   "HighCyl        = 0\n" +
			   "Surfaces       = 1\n" +
			   "BlocksPerTrack = 1\n" +
			   "DOSType        = 0x454D5500\n" +
			   "StackSize      = 16384\n" +
			   "Activate       = 1\n" +
			   "Control        = \"" + charset + "\"\n";
	}

	// Called before every start of AROS, because media could be changed
	static void Update(Context context, File root)
	{
		File dir = new File(root, "Devs/DOSDrivers");
		File[] old = dir.listFiles();

		if (old == null)
			return;

		for (File f : old)
		{
			if (f.getName().matches(PREFIX + "[0-9]+"))
				f.delete();
		}

		if (!HasAccess(context))
		{
			Log.d("AROS", "No access to shared storage");
			return;
		}

		StorageManager sm = (StorageManager)context.getSystemService(Context.STORAGE_SERVICE);
		Set<String> used = new HashSet<String>();
		int num = 0;

		for (StorageVolume v : sm.getStorageVolumes())
		{
			File path = GetDirectory(v);

			if ((path == null) || (path.list() == null))
			{
				Log.d("AROS", "Skipping unavailable volume, state: " + v.getState());
				continue;
			}

			String name = GetName(v.isPrimary() ? "Internal" : v.getDescription(context), used);

			Log.d("AROS", "Volume " + name + ": " + path);
			try (FileOutputStream out = new FileOutputStream(new File(dir, PREFIX + num)))
			{
				out.write(GetMountEntry(name, path.getPath(), CharacterSet.GetName(context)).getBytes(StandardCharsets.UTF_8));
				num++;
			}
			catch (IOException e)
			{
				Log.e("AROS", "Failed to add volume " + name, e);
			}
		}
	}
}
