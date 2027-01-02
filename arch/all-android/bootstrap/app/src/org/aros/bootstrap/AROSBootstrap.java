package org.aros.bootstrap;

import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileDescriptor;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

import android.app.ActivityManager;
import android.app.Application;
import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.os.Handler;
import android.util.Log;

final class BitmapData
{
	int	Left;
	int	Top;
	int	Width;
	int	Height;
	int BytesPerRow;
	long Address;
	ByteBuffer Buffer;
}

public class AROSBootstrap extends Application
{
	public int DisplayWidth;
	public int DisplayHeight;
	public int TitlebarSize;
	public int Orientation;
	// The same size in real pixels
	public int PixelWidth;
	public int PixelHeight;
	// Orientation of the current AROS screen
	private int ScreenOrientation = Configuration.ORIENTATION_UNDEFINED;
	public BitmapData Bitmap;
	// Displayed while there is no AROS screen
	public String StatusText;
	public AROSActivity ui;
	private DisplayServer Server;
	public Boolean started = false;
	// Access to shared storage is requested once, before the first start
	static final int ACCESS_NONE     = 0;
	static final int ACCESS_ASKING   = 1;	// Our question is on the screen
	static final int ACCESS_SETTINGS = 2;	// The user is in Android settings
	public int AccessState = ACCESS_NONE;
	private static final String STORAGE_ASKED = "StorageAsked";
	public Boolean NativeGraphics;
	private Handler handler;

	// Commands sent to us by AROS display driver
	static final int cmd_Nak    = -1;
	static final int cmd_Query  = 0x80000001;
	static final int cmd_Show   = 0x80000002;
	static final int cmd_Update = 0x00000003;
	static final int cmd_Scroll = 0x00000004;
	static final int cmd_Mouse  = 0x00000005;
	static final int cmd_Touch  = 0x00000006;
	static final int cmd_Key    = 0x00000007;
	static final int cmd_Flush  = 0x00000008;
	static final int cmd_Hello	= 0x80000009;
	static final int cmd_Char   = 0x0000000A;
	static final int cmd_Alert  = 0x00001000;

	// Current procotol version, must match display driver
	static final int PROTOCOL_VERSION = 4;

	// Some Linux signals
	static final int SIGUSR2 = 12;
	static final int SIGTERM = 15;

	@Override
	public void onCreate()
	{
        Log.d("AROS", "Started");

        started = false;
        handler = new Handler();
	}

	@Override
	public void onLowMemory()
	{
		Log.d("AROS", "Memory panic");

		if (Server != null)
			Server.ReplyCommand(cmd_Flush);
	}

	// Identifies AROS files packed into this version of the application
	private String InstalledVersion() throws Exception
	{
		return Long.toString(getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime);
	}

	private static String ReadVersion(File f)
	{
		try (FileInputStream in = new FileInputStream(f))
		{
			byte[] data = new byte[64];
			int len = in.read(data);

			return (len > 0) ? new String(data, 0, len) : "";
		}
		catch (IOException e)
		{
			return "";
		}
	}

	// Programs in Contrib keep settings in their own S directory.
	// A new version of the application must not replace them.
	static boolean IsSetting(String name)
	{
		return name.matches("Contrib/[^/]+/S/.+");
	}

	// Unpack AROS files from the application. Files added by the user are left alone.
	private void Unpack(File root) throws IOException
	{
		String base = root.getCanonicalPath() + File.separator;
		byte[] data = new byte[65536];

		try (ZipInputStream zip = new ZipInputStream(new BufferedInputStream(getAssets().open("AROS.zip"), 65536)))
		{
			ZipEntry e;

			while ((e = zip.getNextEntry()) != null)
			{
				File f = new File(root, e.getName());

				if (!(f.getCanonicalPath() + File.separator).startsWith(base))
					throw new IOException("Bad file name in the archive: " + e.getName());

				if (e.isDirectory())
				{
					f.mkdirs();
					continue;
				}

				if (IsSetting(e.getName()) && f.length() > 0)
					continue;

				f.getParentFile().mkdirs();
				try (OutputStream out = new FileOutputStream(f))
				{
					int len;

					while ((len = zip.read(data)) > 0)
						out.write(data, 0, len);
				}
			}
		}
	}

	private void SetStatus(String text)
	{
		StatusText = text;
		if (ui != null)
			ui.Show(0, null);
	}

	// The first start, called when screen size is known
	public void Boot()
	{
		if (AccessState != ACCESS_NONE)
			return;

		if (Storage.HasAccess(this) || getSharedPreferences("AROS", MODE_PRIVATE).getBoolean(STORAGE_ASKED, false))
			ColdBoot();
		else
		{
			AccessState = ACCESS_ASKING;
			ui.AskStorageAccess();
		}
	}

	// The user has made a decision. AROS starts in any case.
	public void AccessDecided()
	{
		if (AccessState == ACCESS_NONE)
			return;

		AccessState = ACCESS_NONE;
		getSharedPreferences("AROS", MODE_PRIVATE).edit().putBoolean(STORAGE_ASKED, true).apply();
		if (!started)
			ColdBoot();
	}

	// Applications can't use the root of shared storage any more, and AROS needs
	// a normal filesystem anyway. So use our private directory.
	private File GetRoot()
	{
		return new File(getFilesDir(), "AROS");
	}

	public void ColdBoot()
	{
		final File root    = GetRoot();
		final File stamp   = new File(getFilesDir(), "AROS.version");

		// Prevents second start while we are unpacking
		started = true;

		new Thread()
		{
			public void run()
			{
				String error = null;

				try
				{
					String version = InstalledVersion();

					if (!version.equals(ReadVersion(stamp)))
					{
						Log.d("AROS", "Unpacking AROS to " + root);
						handler.post(new Runnable() { public void run() { SetStatus(getString(R.string.unpacking)); } });
						Unpack(root);
						try (FileOutputStream out = new FileOutputStream(stamp))
						{
							out.write(version.getBytes());
						}
					}
				}
				catch (Exception e)
				{
					Log.e("AROS", "Failed to unpack AROS", e);
					error = "Failed to unpack AROS: " + e;
				}

				final String err = error;
				handler.post(new Runnable()
				{
					public void run()
					{
						SetStatus(null);
						if (err != null)
							DisplayError(err);
						else
							LoadAndBoot(root.getAbsolutePath());
					}
				});
			}
		}.start();
	}

	private void LoadAndBoot(String arosdir)
	{
	    Log.d("AROS", "Loading AROS, root path: " + arosdir);

	    int rc = Load(arosdir);

	    if (rc == 0)
	    	WarmBoot();
	}

	private void WarmBoot()
	{
	    FileDescriptor readfd  = new FileDescriptor();
	    FileDescriptor writefd = new FileDescriptor();
	    FileDescriptor audiofd = new FileDescriptor();

	    // Another display could be connected since the last start
	    if (ui != null)
	    	ui.MeasureScreen();

	    CharacterSet.Update(this, GetRoot());
	    Storage.Update(this, GetRoot());

	    Log.d("AROS", "Starting AROS...");

		int rc = Kick(readfd, writefd, audiofd);

		if (rc == 0)
		{
			started = true;

			// Initialize and run display server thread
	        AROSBootstrap.this.Server = new DisplayServer(AROSBootstrap.this, readfd, writefd);
	        AROSBootstrap.this.Server.start();

	        // It exits when AROS does
	        new AudioServer(audiofd).start();
		}
	}

	private void Reset()
	{
		// Drop the bitmap and signal this to UI
		Bitmap = null;
		ScreenOrientation = Configuration.ORIENTATION_UNDEFINED;
		if (ui != null)
			ui.Show(0, null);
	}

    // This can be called from any thread
    public void DisplayError(final String text)
    {
    	Log.e("AROS", text);

    	handler.post(new Runnable()
    	{
    		public void run()
    		{
    			if (ui != null)
    				ui.DisplayError(text);
    			else
    				System.exit(20);
    		}
    	});
    }

    public void HandleExit(int code)
    {
    	final int Status_WarmReboot = 0x8F;
    	final int Status_ColdReboot = 0x81;

    	Runnable cb = null;
 
    	Log.d("AROS", "AROS process exited with code " + code);

    	// Who knows in which thread context we are here...
    	// In order to get rid of problems, we post a restart call on UI thread using a handler.
    	switch (code)
    	{
    	case Status_WarmReboot:
    		cb = new WarmReboot();
    		break;
    	
    	case Status_ColdReboot:
    		cb = new ColdReboot();
    		break;

    	default:
    		cb = new PowerOff();
    		break;
    	}

    	handler.post(cb);
    }

    public void UpdateBitmap(Bitmap dest, BitmapData src, int x, int y, int width, int height)
    {
    	if (Bitmap.Buffer != null)
    	{
    		// Fallback for poor Android 2.1 and below users...
    		// It relies on the fact that Bitmap object and AROS bitmap sizes are
    		// no way different, including "shadow pixels" (padding up to 16).
    		// This means that - sorry, but no accelerated scrolling here...
    		// Anyway, this is slow enough even without scrolling... We can't refresh a portion.
    		// Only the whole bitmap...
    		Bitmap.Buffer.rewind();
    		dest.copyPixelsFromBuffer(Bitmap.Buffer);
    	}
    	else
    	{
    		// A quick native method, utilizing Android 2.2+ native Bitmap API
        	GetBitmap(dest, src.Address, x, y, width, height, src.BytesPerRow);
    	}
    }

	// An address is always the last parameter. 64-bit AROS sends it as two words, lower one first.
	private static long GetAddress(int[] params, int idx)
	{
		long addr = params[idx] & 0xFFFFFFFFL;

		if (params.length > idx + 1)
			addr |= (long)params[idx + 1] << 32;

		return addr;
	}

	// Starts an activity with orientation of the current AROS screen
	public void SelectActivity()
	{
		Class<?> ActivityClass;

		switch (ScreenOrientation)
		{
			// These two classes have their orientations locked in AndroidManifest.xml.
			// This way we can prevent unwanted screen rotation. Since AROS currently has no rotation
			// support, AROS programs can't re-layout them on the fly because of resolution change
			// (x:y becoming y:x).
		case Configuration.ORIENTATION_PORTRAIT:
			ActivityClass = PortraitActivity.class;
			break;

		case Configuration.ORIENTATION_LANDSCAPE:
			ActivityClass = LandscapeActivity.class;
			break;

		default:
			return;
		}

		if (ui != null)
		{
			// An external display has its own orientation, and the device can be held in any way
			if ((ui.getClass() == ActivityClass) || ui.HasExternalScreen())
				return;

			// If we want to chage the orientation, and the UI is running, we need to finish current activity first.
			Log.d("AROS", "Orientation change needed, closing current activity");
			ui.finish();
			ui = null;
		}

		// If we have no interface, we create a new one, with requested orientation.
		// One more effect of this two-step mechanism: if AROS is hidden in the background,
		// but some program wants to open a screen, AROS will pop up.
		Intent myIntent = new Intent(this, ActivityClass);

		myIntent.setFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
		Log.d("AROS", "Starting up activity "+ ActivityClass);
		startActivity(myIntent);
	}

	private void DoCommand(int cmd, int[] params)
	{
		switch (cmd)
		{
		case cmd_Query:
			Log.d("AROS", "cmd_Query(" + params[0] + ")");

			Server.ReplyCommand(cmd, DisplayWidth, DisplayHeight, TitlebarSize, Orientation, PixelWidth, PixelHeight);
			break;

		case cmd_Show:
			Log.d("AROS", "cmd_Show(" + params[0] + ", " + params[6] + ", " + params[7] + ")");

			if (GetAddress(params, 7) == 0)
			{
				// Drop the displayed bitmap (if any)
				Bitmap = null;
			}
			else
			{
				// Create Java reflection of AROS bitmap
				Bitmap = new BitmapData();

				Bitmap.Left		   = params[1];
				Bitmap.Top		   = params[2];
				Bitmap.Width	   = params[3];
				Bitmap.Height	   = params[4];
				Bitmap.BytesPerRow = params[5];
				Bitmap.Address     = GetAddress(params, 7);

				if (!HaveNativeGraphics())
					Bitmap.Buffer = MapMemory(Bitmap.Address, Bitmap.BytesPerRow * Bitmap.Height);
			}

			if (params[6] != Configuration.ORIENTATION_UNDEFINED)
				ScreenOrientation = params[6];
			SelectActivity();

			// Just signal the view to update. A new activity will pick up our Bitmap when created.
			if (ui != null)
				ui.Show(params[0], Bitmap);
			Server.ReplyCommand(cmd);
			break;

		case cmd_Update:
			if ((ui != null) && (Bitmap != null))
			{
				BitmapView view = ui.GetBitmap(params[0]);

				view.Update(Bitmap, params[1], params[2], params[3], params[4]);
			}
			// This command doesn't need a reply
			break;

		case cmd_Alert:
			Log.d("AROS", "Alert code " + params[0]);

			byte[] textBuf = GetString(GetAddress(params, 1));
			String text = new String(textBuf);

			Log.d("AROS", text);
			if (ui != null)
				ui.DisplayAlert(params[0], text);
			break;

		case cmd_Hello:
			Log.d("AROS", "Hello from client version " + params[0]);
			if (params[0] == PROTOCOL_VERSION)
			{
				Server.ReplyCommand(cmd);
				break;
			}
			// Wrong protocol version, fallthrough

		default:
			Log.d("AROS", "Unknown command " + cmd);

			Server.ReplyCommand(cmd_Nak, cmd);
			break;
		}
	}

	public void ReportMouse(int x, int y, int action)
	{
		if (Server == null)
			return;
		Server.ReplyCommand(cmd_Mouse, x, y, action);
	}

	// The button is meaningful only if it's pressed or released: 0 - left, 1 - right, 2 - middle.
	// Wheel events have movement in x and y instead of coordinates.
	public void ReportTouch(int x, int y, int action, int button)
	{
		if (Server == null)
			return;
		Server.ReplyCommand(cmd_Touch, x, y, action | (button << 8));
	}

	public void ReportKey(int code, int flags)
	{
		if (Server == null)
			return;
		Server.ReplyCommand(cmd_Key, code, flags);
	}

	// The character is converted to the set used by AROS and ignored if it isn't there
	public void ReportChar(char c)
	{
		int code = CharacterSet.Encode(c);

		if ((Server != null) && (code >= 0))
			Server.ReplyCommand(cmd_Char, code);
	}

	public void Resume()
	{
		int res = Kill(SIGUSR2);

		Log.d("AROS", "Resuming process, result: " + res);

	}

	public void Quit()
	{
		Kill(SIGTERM);
		System.exit(0);
	}

    // This orders processing of a command from server
    class ServerCommand implements Runnable
    {
    	private int Command;
    	private int[] Parameters;

    	public ServerCommand(int cmd, int... params)
    	{
    		Command = cmd;
    		Parameters = params;
    	}

    	public void run()
    	{
    		// It's tedious to type AROSBootstrap.this. every time,
    		// so i simply forward the event to outer class.
			AROSBootstrap.this.DoCommand(Command, Parameters);
    	}
    }

    // Close all windows first. If the process just exits while a window is being opened,
    // Android takes this for a crash and starts the application again.
    class PowerOff implements Runnable
    {
    	private static final int EXIT_DELAY = 300;

    	public void run()
    	{
    		ActivityManager am = (ActivityManager)getSystemService(ACTIVITY_SERVICE);

    		for (ActivityManager.AppTask task : am.getAppTasks())
    			task.finishAndRemoveTask();

    		handler.postDelayed(new Runnable() { public void run() { System.exit(0); } }, EXIT_DELAY);
    	}
    }

    class WarmReboot implements Runnable
    {
    	public void run()
    	{
    		AROSBootstrap.this.Reset();
    		AROSBootstrap.this.WarmBoot();
    	}
    }

    class ColdReboot implements Runnable
    {
    	public void run()
    	{
    		AROSBootstrap.this.Reset();
    		AROSBootstrap.this.ColdBoot();
    	}
    }

    static
    {
        System.loadLibrary("AROSBootstrap");
    }

	// libAROSBootstrap native methods
    private native int Load(String dir);
    private native int Kick(FileDescriptor rfd, FileDescriptor wfd, FileDescriptor audiofd);
    private native int Kill(int signal);
    private native ByteBuffer MapMemory(long addr, int size);
    private native byte[] GetString(long addr);
    private native int GetBitmap(Bitmap obj, long addr, int x, int y, int width, int height, int bytesPerLine);
    private native boolean HaveNativeGraphics();
}
