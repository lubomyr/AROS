package org.aros.bootstrap;

// Converts mouse and touchscreen state to pointer events for AROS.
// This class doesn't depend on Android, only the names of actions are the same.
//
// Touchscreen gestures:
// One finger  - left mouse button
// Two fingers - right mouse button, held while both fingers are down. The pointer
//               follows the first finger, so menu items can be reached by sliding.
class PointerInput
{
	interface Output
	{
		void Report(int x, int y, int action, int button);
		// Call Timeout() after the given time, replaces the previous request
		void StartTimer(int ms);
		void StopTimer();
	}

	static final int ACTION_DOWN   = 0;
	static final int ACTION_UP     = 1;
	static final int ACTION_MOVE   = 2;
	static final int ACTION_SCROLL = 8;

	static final int BUTTON_LEFT   = 0;
	static final int BUTTON_RIGHT  = 1;
	static final int NUM_BUTTONS   = 3;

	// Fingers never touch the screen at once. The left button is pressed only
	// if the second finger doesn't appear during this time (in milliseconds).
	static final int SECOND_FINGER_TIME = 100;

	private static final int IDLE    = 0;	// No fingers, or the gesture is over
	private static final int PENDING = 1;	// One finger, we don't know the button yet
	private static final int LEFT    = 2;
	private static final int RIGHT   = 3;

	private final Output out;
	private int state = IDLE;
	private int startX, startY;
	private int lastX = -1, lastY = -1;
	private int mouseButtons = 0;
	private float wheelX = 0, wheelY = 0;

	// Movement, in AROS pixels, which is not considered a jitter
	int Slop = 4;

	PointerInput(Output o)
	{
		out = o;
	}

	private void Move(int x, int y)
	{
		if ((x != lastX) || (y != lastY))
		{
			lastX = x;
			lastY = y;
			out.Report(x, y, ACTION_MOVE, 0);
		}
	}

	private void Button(int button, boolean down)
	{
		out.Report(lastX, lastY, down ? ACTION_DOWN : ACTION_UP, button);
	}

	// Buttons are a mask, bit 0 is the left one. Only changes are reported.
	void Mouse(int x, int y, int buttons)
	{
		Move(x, y);
		for (int i = 0; i < NUM_BUTTONS; i++)
		{
			int mask = 1 << i;

			if (((buttons ^ mouseButtons) & mask) != 0)
				Button(i, (buttons & mask) != 0);
		}
		mouseButtons = buttons;
	}

	// Positive values mean right and down. Smooth wheels report fractions.
	void Wheel(float x, float y)
	{
		wheelX += x;
		wheelY += y;

		int dx = (int)wheelX;
		int dy = (int)wheelY;

		if ((dx != 0) || (dy != 0))
		{
			wheelX -= dx;
			wheelY -= dy;
			out.Report(dx, dy, ACTION_SCROLL, 0);
		}
	}

	void FirstFinger(int x, int y)
	{
		Cancel();
		Move(x, y);
		startX = x;
		startY = y;
		state  = PENDING;
		out.StartTimer(SECOND_FINGER_TIME);
	}

	void SecondFinger()
	{
		// A late finger must not interrupt dragging
		if (state == PENDING)
		{
			out.StopTimer();
			state = RIGHT;
			Button(BUTTON_RIGHT, true);
		}
	}

	private void PressLeft()
	{
		out.StopTimer();
		state = LEFT;
		Button(BUTTON_LEFT, true);
	}

	void Timeout()
	{
		if (state == PENDING)
			PressLeft();
	}

	// Position of the first finger
	void FingerMoved(int x, int y)
	{
		if (state == PENDING)
		{
			if ((Math.abs(x - startX) <= Slop) && (Math.abs(y - startY) <= Slop))
				return;
			// The object has to be picked up where it was touched
			PressLeft();
		}
		if (state != IDLE)
			Move(x, y);
	}

	void FingerUp(boolean first)
	{
		// While dragging with the first finger others mean nothing
		if ((state == LEFT) && !first)
			return;
		if (state == PENDING)
			PressLeft();
		Cancel();
	}

	// Ends the gesture without a click
	void Cancel()
	{
		out.StopTimer();
		if (state == LEFT)
			Button(BUTTON_LEFT, false);
		else if (state == RIGHT)
			Button(BUTTON_RIGHT, false);
		state = IDLE;
	}
}
