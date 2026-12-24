package org.aros.bootstrap;

import android.app.Presentation;
import android.content.Context;
import android.hardware.display.DisplayManager;
import android.os.Bundle;
import android.view.Display;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowManager;

// Shows AROS on a display connected with a cable or wirelessly.
// Without this Android repeats there what the device's own screen shows.
class ExternalScreen extends Presentation
{
	static final String SETTING = "ExternalMirror";

	BitmapView Picture;
	private View keys;

	ExternalScreen(Context context, Display display, AROSBootstrap app, View keyHandler)
	{
		super(context, display);
		Picture = new BitmapView(getContext(), app);
		keys = keyHandler;
	}

	@Override
	protected void onCreate(Bundle savedInstanceState)
	{
		super.onCreate(savedInstanceState);
		// We are focusable, otherwise we can't hide Android's bars. On-screen keyboard belongs to the activity.
		getWindow().addFlags(WindowManager.LayoutParams.FLAG_ALT_FOCUSABLE_IM | WindowManager.LayoutParams.FLAG_FULLSCREEN);
		setCancelable(false);
		Picture.setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE |
				View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION |
				View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION |
				View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
		setContentView(Picture);
	}

	// Our window can get keys, but they are always handled by the activity
	@Override
	public boolean dispatchKeyEvent(KeyEvent e)
	{
		return keys.dispatchKeyEvent(e);
	}

	// Returns a display to use, or null if there's none or the user wants to see the same on both
	static Display Find(Context context, int own)
	{
		if (context.getSharedPreferences("AROS", Context.MODE_PRIVATE).getBoolean(SETTING, false))
			return null;

		DisplayManager dm = (DisplayManager)context.getSystemService(Context.DISPLAY_SERVICE);

		for (Display d : dm.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION))
		{
			if (d.isValid() && (d.getDisplayId() != own))
				return d;
		}
		return null;
	}
}
