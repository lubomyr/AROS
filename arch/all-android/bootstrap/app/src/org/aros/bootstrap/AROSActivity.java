package org.aros.bootstrap;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.content.Context;
import android.content.DialogInterface;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Point;
import android.media.AudioManager;
import android.os.Bundle;
import android.text.InputType;
import android.util.Log;
import android.view.Display;
import android.view.InputDevice;
import android.view.KeyCharacterMap;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.PointerIcon;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.WindowManager;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import android.widget.RelativeLayout;
import android.widget.Toast;

import java.lang.String;
import java.text.Normalizer;
import java.util.HashSet;
import java.util.Set;

public class AROSActivity extends Activity
{
	static final int ID_ERROR_DIALOG = 0;
	static final int ID_ALERT_DIALOG = 1;

	static final int AT_DeadEnd = 0x80000000;

    private CharSequence errStr;
    private int alertCode;
    private DisplayView rootView;

    /** Called when the activity is first created. */
    @Override
    public void onCreate(Bundle savedInstanceState)
    {
    	Log.d("AROS.UI", "Activity created");

    	AROSBootstrap app = (AROSBootstrap) getApplication();

    	rootView = new DisplayView(this, app);
    	super.onCreate(savedInstanceState);
        setContentView(rootView);
        HideSystemBars();
        // Volume keys control our sound even while it's silent
        setVolumeControlStream(AudioManager.STREAM_MUSIC);

    	// Notify application object about our creation
    	app.ui = this;

    	// The previous activity has gone together with the question
    	if (app.AccessState == AROSBootstrap.ACCESS_ASKING)
    		AskStorageAccess();
    }

    @Override
    public void onResume()
    {
    	super.onResume();

    	// The user is back from Android settings
    	if (((AROSBootstrap)getApplication()).AccessState == AROSBootstrap.ACCESS_SETTINGS)
    		StorageAccessDecided();
    }

    private void StorageAccessDecided()
    {
    	// The device could be rotated while the user was away
    	rootView.MeasureScreen();
    	((AROSBootstrap)getApplication()).AccessDecided();
    }

    public void AskStorageAccess()
    {
    	final AROSBootstrap app = (AROSBootstrap)getApplication();

    	new AlertDialog.Builder(this).setTitle(R.string.storage_title).setMessage(R.string.storage_text).setCancelable(false)
    		.setPositiveButton(R.string.storage_allow, new DialogInterface.OnClickListener()
    		{
    			public void onClick(DialogInterface dialog, int which)
    			{
    				app.AccessState = AROSBootstrap.ACCESS_SETTINGS;
    				if (!Storage.RequestAccess(AROSActivity.this))
    					StorageAccessDecided();
    			}
    		})
    		.setNegativeButton(R.string.storage_deny, new DialogInterface.OnClickListener()
    		{
    			public void onClick(DialogInterface dialog, int which)
    			{
    				StorageAccessDecided();
    			}
    		}).show();
    }

    // AROS owns the whole screen. The bars temporarily appear after a swipe from the edge.
    private void HideSystemBars()
    {
    	rootView.setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE |
    			View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION |
    			View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION |
    			View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus)
    {
    	super.onWindowFocusChanged(hasFocus);
    	if (hasFocus)
    		HideSystemBars();
    }

    @Override
    public void onDestroy()
    {
		AROSBootstrap app = (AROSBootstrap) getApplication();

    	Log.d("AROS.UI", "Activity destroyed");

    	// Notify application about our death only if we are current activity.
    	// This is needed for correct activity instance switch (between PortraitActivity
    	// and LandscapeActivity). The activity isn't finished instantly when finish() is
    	//called on it, instead, it's finished with delay, after another activity takes its place.
    	if (app.ui == this)
    		app.ui = null;

    	super.onDestroy();
    }

    public void DisplayError(String text)
    {
    	errStr = text;
    	ShowDialog(ID_ERROR_DIALOG);
    }

    public void DisplayAlert(int code, String text)
    {
    	alertCode = code;
    	errStr = text;
    	ShowDialog(ID_ALERT_DIALOG);
    }
  
    public void Show(int id, BitmapData data)
    {
    	rootView.Show(data);
    }

    public BitmapView GetBitmap(int id)
    {
    	return rootView.GetBitmap(id);
    }

    // The dialog is built every time, because its text changes
    private void ShowDialog(int id)
    {
    	if (!isFinishing())
    		BuildDialog(id).show();
    }

    private Dialog BuildDialog(int id)
    {
		AlertDialog.Builder b = new AlertDialog.Builder(this);
		DialogInterface.OnClickListener okEvent;
		int okTitle;
 
    	switch (id)
    	{
    	case ID_ERROR_DIALOG:
    		b.setTitle(R.string.error);
    		okEvent = new DialogInterface.OnClickListener()
        	{	
    			public void onClick(DialogInterface dialog, int which)
    			{
    				System.exit(0);
    			}
    		};
    		
        	okTitle = R.string.ok;
    		break;

    	case ID_ALERT_DIALOG:
    		b.setTitle(R.string.guru);

    		okEvent = new DialogInterface.OnClickListener()
    		{
    			public void onClick(DialogInterface dialog, int which)
    			{
    				AROSBootstrap app = (AROSBootstrap) getApplication();

    				app.Resume();
   				}
   			};

   			if ((alertCode & AT_DeadEnd) != 0)
   			{   				
   				DialogInterface.OnClickListener cancelEvent = new DialogInterface.OnClickListener()
   	    		{
   	    			public void onClick(DialogInterface dialog, int which)
   	    			{
   	    				AROSBootstrap app = (AROSBootstrap) getApplication();

   	    				app.Quit();
   	   				}
   	   			};

   	        	b.setNegativeButton(R.string.shutdown, cancelEvent);
   	        	okTitle = R.string.reboot;
    		}
   			else
   			{
   				okTitle = R.string.resume;
   			}
    		break;

    	default:
    		return null;
    		
    	}

    	b.setMessage(errStr);
    	b.setCancelable(false);
    	b.setPositiveButton(okTitle, okEvent);
    	
    	return b.create();
    }
}

// This is our display class
class DisplayView extends RelativeLayout
{
	private AROSBootstrap main;
	private BitmapView bitmap;
	private KeyboardButton keyboard;
	private PointerModeButton pointerMode;
	private boolean relative;
	private PointerInput pointer;
	private int mouseX, mouseY;
	private int mouseButtons = 0;
	private int mouseKeys    = 0;

	// Keys which AROS knows to be held down
	private Set<Integer> held = new HashSet<Integer>();
	// Keys which have been reported in some other way and not released yet
	private Set<Integer> typed = new HashSet<Integer>();
	// Text which hasn't been sent yet. Keyboard buffer in AROS is small, so long texts are sent in portions.
	private StringBuilder pending = new StringBuilder();
	private final Runnable sendText = new Runnable()
	{
		public void run()
		{
			SendText(Math.min(pending.length(), 8));
			if (pending.length() > 0)
				postDelayed(this, 40);
		}
	};
	private KeyCharacterMap defaultMap = KeyCharacterMap.load(KeyCharacterMap.VIRTUAL_KEYBOARD);

	static final int IECODE_UP_PREFIX = 0x80;
	static final String RELATIVE_POINTER = "RelativePointer";

	public DisplayView(Context context, AROSBootstrap app)
	{
		super(context);
		main = app;

		// The bitmap view here magically appears to have the same size as DisplayView
		// and positioned at (0, 0). Thanks to RelativeLayout.
		bitmap = new BitmapView(context, app);
		addView(bitmap);

		// Bottom left corner is the only one where AROS screens and windows have no gadgets
		keyboard = new KeyboardButton(context);
		keyboard.setOnClickListener(new View.OnClickListener()
		{
			public void onClick(View v)
			{
				ToggleKeyboard();
			}
		});
		keyboard.setOnLongClickListener(new View.OnLongClickListener()
		{
			public boolean onLongClick(View v)
			{
				AskCharacterSet();
				return true;
			}
		});
		AddButton(keyboard, 0);

		pointerMode = new PointerModeButton(context);
		pointerMode.setOnClickListener(new View.OnClickListener()
		{
			public void onClick(View v)
			{
				SetRelative(!relative);
				GetSettings().edit().putBoolean(RELATIVE_POINTER, relative).apply();
				Toast.makeText(getContext(), relative ? R.string.pointer_relative : R.string.pointer_absolute,
							   Toast.LENGTH_SHORT).show();
			}
		});
		AddButton(pointerMode, 1);

		// The second finger belongs to the gesture even if it lands on the button
		setMotionEventSplittingEnabled(false);

		pointer = new PointerInput(new PointerInput.Output()
		{
			private final Runnable timeout = new Runnable()
			{
				public void run()
				{
					pointer.Timeout();
				}
			};

			public void Report(int x, int y, int action, int button)
			{
				main.ReportTouch(x, y, action, button);
			}

			public void StartTimer(int ms)
			{
				StopTimer();
				postDelayed(timeout, ms);
			}

			public void StopTimer()
			{
				removeCallbacks(timeout);
			}
		});

		SetRelative(GetSettings().getBoolean(RELATIVE_POINTER, false));

		// AROS draws its own mouse pointer
		PointerIcon none = PointerIcon.getSystemIcon(context, PointerIcon.TYPE_NULL);
		setPointerIcon(none);
		bitmap.setPointerIcon(none);

		setId(0);
		setFocusable(true);
		setFocusableInTouchMode(true);
		requestFocus();
	}

	// Buttons are placed in a row, starting from the bottom left corner
	private void AddButton(ScreenButton b, int position)
	{
		int size = (int)(ScreenButton.SIZE * getResources().getDisplayMetrics().density);
		RelativeLayout.LayoutParams lp = new RelativeLayout.LayoutParams(size, size);

		lp.addRule(RelativeLayout.ALIGN_PARENT_BOTTOM);
		lp.addRule(RelativeLayout.ALIGN_PARENT_LEFT);
		lp.leftMargin = size * position;
		addView(b, lp);
	}

	private SharedPreferences GetSettings()
	{
		return getContext().getSharedPreferences("AROS", Context.MODE_PRIVATE);
	}

	private void AskCharacterSet()
	{
		new AlertDialog.Builder(getContext()).setTitle(R.string.charset_title)
			.setSingleChoiceItems(R.array.charsets, GetSettings().getInt(CharacterSet.SETTING, CharacterSet.AUTO),
								  new DialogInterface.OnClickListener()
			{
				public void onClick(DialogInterface dialog, int which)
				{
					GetSettings().edit().putInt(CharacterSet.SETTING, which).apply();
					dialog.dismiss();
					Toast.makeText(getContext(), R.string.charset_restart, Toast.LENGTH_LONG).show();
				}
			}).show();
	}

	private void SetRelative(boolean on)
	{
		relative = on;
		pointer.SetRelative(on);
		pointerMode.SetRelative(on);
	}

	public void Show(BitmapData data)
	{
		bitmap.Show(data);
	}

	public BitmapView GetBitmap(int id)
	{
		return bitmap;
	}

	@Override
	protected void onSizeChanged(int w, int h, int oldw, int oldh)
	{
		super.onSizeChanged(w, h, oldw, oldh);
	
		if (!main.started)
		{
			MeasureScreen();
			// Start up AROS
			main.Boot();
		}
	}

	public void MeasureScreen()
	{
		// We get here only once, before AROS is booted up.
		// Here we need to detect three constants:
		// - Total screen width
		// - Total screen height
		// - Size of screen titlebar (Android's one, do not confuse with AROS one)
		// These three constants allow AROS to determine screen size in both portrait
		// and landscape variants. This allows us to represent two orientations as two different
		// screenmodes
		WindowManager wm = (WindowManager)getContext().getSystemService(Context.WINDOW_SERVICE);
		Display d = wm.getDefaultDisplay(); 
		Point size = new Point();

		d.getRealSize(size);

		// AROS has no notion of high density displays, so enlarge its pixels.
		// Its interface needs approximately 500 pixels in the smaller direction.
		main.Scale = Math.max(1, Math.min(size.x, size.y) / 500);

		int displayWidth  = size.x / main.Scale;
		int displayHeight = size.y / main.Scale;
		int o = getResources().getConfiguration().orientation;

		// System bars are hidden
		main.TitlebarSize  = 0;
		main.DisplayWidth  = displayWidth;
		main.DisplayHeight = displayHeight;
		main.Orientation   = o;

		Log.d("AROS.Boot", "Screen size: " + displayWidth + "x" + displayHeight +
			  ", Titlebar size: "+ main.TitlebarSize + ", Orientation: " + o);
	}

	@Override
	public boolean onTrackballEvent(MotionEvent e)
	{
		// Trackball reports "normalized" offsets. According to a documentation,
		// 1.0 stands for a single DPAD key press, and "trackball may report more fine-graned values"
		// Since we don't know what's "more fine-graned", and there seem to be no exact definition
		// of these units, we just take a sign of offsets.
		int x = (int)Math.signum(e.getX());
		int y = (int)Math.signum(e.getY());
		int action = e.getAction();

//		Log.v("AROS.Input", "Trackball action " + action + " at (" + e.getX() + ", " + e.getY() + ")");

		main.ReportMouse(x, y, action);
		return true;
	}

	private static boolean IsMouse(MotionEvent e)
	{
		return e.isFromSource(InputDevice.SOURCE_MOUSE);
	}

	private void HandleMouse(MotionEvent e)
	{
		int buttons = e.getButtonState();
		int action  = e.getActionMasked();

		// Some devices don't tell which button is pressed
		if ((buttons == 0) && ((action == MotionEvent.ACTION_DOWN) || (action == MotionEvent.ACTION_MOVE)))
			buttons = MotionEvent.BUTTON_PRIMARY;
		if (action == MotionEvent.ACTION_CANCEL)
			buttons = 0;

		mouseX = (int)e.getX() / main.Scale;
		mouseY = (int)e.getY() / main.Scale;
		mouseButtons = buttons;
		pointer.Mouse(mouseX, mouseY, mouseButtons | mouseKeys);
	}

	@Override
	public boolean onTouchEvent(MotionEvent e)
	{
		if (IsMouse(e))
		{
			HandleMouse(e);
			return true;
		}

		float x = e.getX() / main.Scale;
		float y = e.getY() / main.Scale;

		switch (e.getActionMasked())
		{
		case MotionEvent.ACTION_DOWN:
			pointer.Slop = ViewConfiguration.get(getContext()).getScaledTouchSlop() / main.Scale;
			pointer.Width  = main.DisplayWidth;
			pointer.Height = main.DisplayHeight;
			pointer.FirstFinger(x, y);
			break;

		case MotionEvent.ACTION_POINTER_DOWN:
			pointer.SecondFinger();
			break;

		case MotionEvent.ACTION_MOVE:
			pointer.FingerMoved(x, y);
			break;

		case MotionEvent.ACTION_POINTER_UP:
			pointer.FingerUp(e.getActionIndex() == 0);
			break;

		case MotionEvent.ACTION_UP:
			pointer.FingerUp(true);
			break;

		case MotionEvent.ACTION_CANCEL:
			pointer.Cancel();
			break;
		}

		return true;
	}

	// Mouse movement without buttons, additional buttons and the wheel
	@Override
	public boolean dispatchGenericMotionEvent(MotionEvent e)
	{
		if (!IsMouse(e))
			return super.dispatchGenericMotionEvent(e);

		if (e.getActionMasked() == MotionEvent.ACTION_SCROLL)
			pointer.Wheel(e.getAxisValue(MotionEvent.AXIS_HSCROLL), -e.getAxisValue(MotionEvent.AXIS_VSCROLL));
		else if ((e.getActionMasked() == MotionEvent.ACTION_BUTTON_PRESS) && (mouseButtons == 0) &&
				 (keyboard.Contains(e.getX(), e.getY()) || pointerMode.Contains(e.getX(), e.getY())))
			// Our button has been clicked, AROS must not see this
			return true;
		else
			HandleMouse(e);
		return true;
	}

	// Some devices report the right mouse button as "Back" key
	private boolean ReportMouseKey(int code, KeyEvent e, boolean down)
	{
		if ((code != KeyEvent.KEYCODE_BACK) || !e.isFromSource(InputDevice.SOURCE_MOUSE))
			return false;

		mouseKeys = down ? MotionEvent.BUTTON_SECONDARY : 0;
		pointer.Mouse(mouseX, mouseY, mouseButtons | mouseKeys);
		return true;
	}

	// Without these two methods on-screen keyboard doesn't send anything to us
	@Override
	public boolean onCheckIsTextEditor()
	{
		return true;
	}

	@Override
	public InputConnection onCreateInputConnection(EditorInfo attrs)
	{
		// This type means that we want plain key events
		attrs.inputType  = InputType.TYPE_NULL;
		attrs.imeOptions = EditorInfo.IME_FLAG_NO_FULLSCREEN | EditorInfo.IME_FLAG_NO_EXTRACT_UI;

		return new BaseInputConnection(this, false)
		{
			// We have no text here, AROS has it
			@Override
			public boolean deleteSurroundingText(int before, int after)
			{
				for (int i = 0; i < Math.min(before, 100); i++)
					PressKey(KeyEvent.KEYCODE_DEL);
				return true;
			}
		};
	}

	private void PressKey(int code)
	{
		main.ReportKey(code, 0);
		main.ReportKey(code, IECODE_UP_PREFIX);
	}

	private boolean IsHeld(int left, int right)
	{
		return held.contains(left) || held.contains(right);
	}

	// AROS has its own keymaps and gets plain keys from us. This works as long as the key means the same
	// as on American keyboard. Returns the character if the key alone doesn't tell it to AROS.
	private int GetCharacter(int code, KeyEvent e)
	{
		int c = e.getUnicodeChar();

		if (e.isCtrlPressed() || e.isMetaPressed() || (c < ' ') || (c > 0xFFFF))
			return 0;

		// For example a Cyrillic letter
		if (c != defaultMap.get(code, e.getMetaState()))
			return c;

		// On-screen keyboards may set Shift only as a flag of the event, without pressing the key
		if (e.isShiftPressed() != IsHeld(KeyEvent.KEYCODE_SHIFT_LEFT, KeyEvent.KEYCODE_SHIFT_RIGHT))
			return c;

		// Caps Lock is handled by Android
		if (e.isCapsLockOn() && Character.isLetter(c))
			return c;

		switch (code)
		{
		// There are no such keys on Amiga keyboard
		case KeyEvent.KEYCODE_AT:
		case KeyEvent.KEYCODE_PLUS:
		case KeyEvent.KEYCODE_STAR:
		case KeyEvent.KEYCODE_POUND:
			return c;
		}
		return 0;
	}

	// Presses the key together with modifiers which are set in the event, but aren't held down.
	// Returns false if there are none.
	private boolean PressWithModifiers(int code, KeyEvent e)
	{
		boolean shift = e.isShiftPressed() && !IsHeld(KeyEvent.KEYCODE_SHIFT_LEFT, KeyEvent.KEYCODE_SHIFT_RIGHT);
		boolean ctrl  = e.isCtrlPressed() && !IsHeld(KeyEvent.KEYCODE_CTRL_LEFT, KeyEvent.KEYCODE_CTRL_RIGHT);

		if (KeyEvent.isModifierKey(code) || !(shift || ctrl))
			return false;

		if (ctrl)
			main.ReportKey(KeyEvent.KEYCODE_CTRL_LEFT, 0);
		if (shift)
			main.ReportKey(KeyEvent.KEYCODE_SHIFT_LEFT, 0);
		PressKey(code);
		if (shift)
			main.ReportKey(KeyEvent.KEYCODE_SHIFT_LEFT, IECODE_UP_PREFIX);
		if (ctrl)
			main.ReportKey(KeyEvent.KEYCODE_CTRL_LEFT, IECODE_UP_PREFIX);
		return true;
	}

	// On-screen keyboards send text this way if it can't be typed using American keyboard
	@Override
	public boolean onKeyMultiple(int code, int count, KeyEvent e)
	{
		String text = e.getCharacters();

		if ((code != KeyEvent.KEYCODE_UNKNOWN) || (text == null))
			return super.onKeyMultiple(code, count, e);

		text = Normalizer.normalize(text, Normalizer.Form.NFC);
		if (pending.length() > 0)
			pending.append(text);
		else
		{
			pending.append(text);
			sendText.run();
		}
		return true;
	}

	private void SendText(int count)
	{
		for (char c : pending.substring(0, count).toCharArray())
		{
			if (c == '\n')
				PressKey(KeyEvent.KEYCODE_ENTER);
			else
				main.ReportChar(c);
		}
		pending.delete(0, count);
	}

	private void ToggleKeyboard()
	{
		InputMethodManager imm = (InputMethodManager)getContext().getSystemService(Context.INPUT_METHOD_SERVICE);

		requestFocus();
		imm.toggleSoftInput(InputMethodManager.SHOW_FORCED, 0);
	}

	// These keys control sound volume, this is done by Android
	private static boolean IsVolumeKey(int code)
	{
		return (code == KeyEvent.KEYCODE_VOLUME_UP) || (code == KeyEvent.KEYCODE_VOLUME_DOWN) ||
			   (code == KeyEvent.KEYCODE_VOLUME_MUTE);
	}

	@Override
	public boolean onKeyDown(int code, KeyEvent e)
	{
		if (IsVolumeKey(code))
			return super.onKeyDown(code, e);
		if (ReportMouseKey(code, e, true))
			return true;

		// Keep the order
		SendText(pending.length());

		int c = GetCharacter(code, e);

		if (c != 0)
		{
			// Autorepeat is also welcome here
			typed.add(code);
			main.ReportChar((char)c);
			return true;
		}

		if (PressWithModifiers(code, e))
		{
			typed.add(code);
			return true;
		}

		// Android autorepeats keys if held down. Here we suppress this.
		if (held.add(code) || (e.getRepeatCount() == 0))
		{
//			Log.v("AROS.Input", "KeyDown " + code);

			main.ReportKey(code, 0);
		}
		return true;
	}

	@Override
	public boolean onKeyUp(int code, KeyEvent e)
	{
		if (IsVolumeKey(code))
			return super.onKeyUp(code, e);
		if (ReportMouseKey(code, e, false))
			return true;
		if (typed.remove(code))
			return true;

//		Log.v("AROS.Input", "KeyUp " + code);

		if (!held.remove(code))
		{
			// XPeria quirk: Backspace doesn't generate KeyDown event, only KeyUp
			main.ReportKey(code, 0);
		}

		main.ReportKey(code, IECODE_UP_PREFIX);

		return true;
	}
}

// Semi-transparent button over AROS screen
abstract class ScreenButton extends View
{
	// The recommended minimum for touch targets, in dp
	static final int SIZE = 48;

	private Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
	private float dp;

	public ScreenButton(Context context, int description)
	{
		super(context);
		dp = getResources().getDisplayMetrics().density;
		setContentDescription(context.getString(description));
		// Key events must always go to DisplayView
		setFocusable(false);
	}

	public boolean Contains(float x, float y)
	{
		return (x >= getLeft()) && (x < getRight()) && (y >= getTop()) && (y < getBottom());
	}

	@Override
	protected void drawableStateChanged()
	{
		super.drawableStateChanged();
		invalidate();
	}

	@Override
	protected void onDraw(Canvas c)
	{
		int alpha = isPressed() ? 0xE0 : 0x80;

		// All sizes are in dp
		c.scale(dp, dp);

		paint.setColor(0x202020 | (alpha << 24));
		c.drawRoundRect(6, 10, 42, 38, 5, 5, paint);

		paint.setColor(0xFFFFFF | (alpha << 24));
		DrawIcon(c, paint);
	}

	protected abstract void DrawIcon(Canvas c, Paint paint);
}

// Shows and hides Android's on-screen keyboard
class KeyboardButton extends ScreenButton
{
	public KeyboardButton(Context context)
	{
		super(context, R.string.keyboard);
	}

	@Override
	protected void DrawIcon(Canvas c, Paint paint)
	{
		for (int row = 0; row < 2; row++)
		{
			for (int i = 0; i < 5; i++)
				c.drawRect(11 + i * 5.5f, 15 + row * 6, 15 + i * 5.5f, 19 + row * 6, paint);
		}
		c.drawRect(16.5f, 28, 31.5f, 32, paint);
	}
}

// Switches between absolute and relative pointer modes, shows the current one
class PointerModeButton extends ScreenButton
{
	private boolean relative;
	private Path arrow = new Path();

	public PointerModeButton(Context context)
	{
		super(context, R.string.pointer_mode);

		arrow.moveTo(19, 14);
		arrow.lineTo(19, 31);
		arrow.lineTo(23, 27);
		arrow.lineTo(26, 34);
		arrow.lineTo(29, 33);
		arrow.lineTo(26, 26);
		arrow.lineTo(31, 26);
		arrow.close();
	}

	public void SetRelative(boolean on)
	{
		relative = on;
		invalidate();
	}

	@Override
	protected void DrawIcon(Canvas c, Paint paint)
	{
		if (relative)
			c.drawPath(arrow, paint);
		else
		{
			// A touched point
			c.drawCircle(24, 24, 4, paint);
			paint.setStyle(Paint.Style.STROKE);
			paint.setStrokeWidth(2);
			c.drawCircle(24, 24, 9, paint);
			paint.setStyle(Paint.Style.FILL);
		}
	}
}

// This is our bitmap class
class BitmapView extends View
{
	private AROSBootstrap main;
	private Bitmap pixbuf = null;
	private Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);

	public BitmapView(Context context, AROSBootstrap app)
	{
		super(context);
		main = app;

		BitmapData bm = app.Bitmap;
		Show(bm);
		if (pixbuf != null)
		{
			// The activity has been recreated after the program was running
			// in the background for a long time.
			// Make sure we have the recent bitmap data.
			main.UpdateBitmap(pixbuf, bm, 0, 0, bm.Width, bm.Height);
		}
	}

	public void Show(BitmapData bm)
	{
		if (bm == null)
		{
//			Log.d("AROS.UI", "Show(NULL)");
			// Drop our bitmap object
			pixbuf = null;
			// Enforce a redraw. AROS will not call Update() here.
			invalidate();
		}
		else
		{
			Log.d("AROS.UI", "Show (" + bm.Width + " x " + bm.Height + ")");
			pixbuf = Bitmap.createBitmap(bm.Width, bm.Height, Bitmap.Config.ARGB_8888);

			// Explicitly disable alpha channel on the bitmap.
			// AROS provides us with a == 0 in pixel data. On some devices it was reported to produce blank screen.
			// setHasAlpha() is declared public since API level 12, however it seems to be present, but private,
			// in earlier versions too. Just in case, it's surrounded by try...catch.
			try
			{
				pixbuf.setHasAlpha(false);
			}
			catch (Exception e)
			{
				Log.d("AROS.UI", "setHasAlpha() not supported");
			}

			// Sometimes screen invalidation happens between this and first Update method call.
			// This causes bad visual effect (black screen flashes for a moment.
			// Here we instantly get initial contents to prevent this.
			main.UpdateBitmap(pixbuf, bm, 0, 0, bm.Width, bm.Height);
		}
	}

	public void Update(BitmapData bm, int x, int y, int width, int height)
	{
//		Log.d("AROS.UI", "Update (" + x + ", " + y + ", " + width + ", " + height + ")");

		// Copy a portion from AROS memory to our bitmap object
		// Unfortunately we can't create a direct bitmap placed at
		// a specified memory location, so we can't get around this copy.
		// Using int[] is even worse, we also can't create a direct int[].
		// Additionally, using int[] proved to be very slow
		if (pixbuf == null)
			return;

		// Don't let a bad rectangle write outside of the bitmap
		if (x < 0) { width += x; x = 0; }
		if (y < 0) { height += y; y = 0; }
		width  = Math.min(width, bm.Width - x);
		height = Math.min(height, bm.Height - y);
		if (width <= 0 || height <= 0)
			return;

		main.UpdateBitmap(pixbuf, bm, x, y, width, height);
		invalidate();
	}

	@Override
	protected void onDraw(Canvas c)
	{
//		Log.d("AROS.UI", "onDraw( " + pixbuf +" )");
		if (pixbuf == null)
		{
			c.drawColor(0xFF000000);
			if (main.StatusText != null)
			{
				paint.setColor(0xFFFFFFFF);
				paint.setTextAlign(Paint.Align.CENTER);
				paint.setTextSize(16 * getResources().getDisplayMetrics().density);
				c.drawText(main.StatusText, getWidth() / 2, getHeight() / 2, paint);
			}
		}
		else
		{
			c.scale(main.Scale, main.Scale);
			c.drawBitmap(pixbuf, 0, 0, null);
		}
	}
}
