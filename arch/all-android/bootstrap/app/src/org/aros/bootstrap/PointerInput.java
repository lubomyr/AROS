package org.aros.bootstrap;

// Converts mouse and touchscreen state to pointer events for AROS.
// This class doesn't depend on Android, only the names of actions are the same.
//
// Touchscreen gestures in absolute mode:
// One finger  - left mouse button
// Two fingers - right mouse button, held while both fingers are down. The pointer
//               follows the first finger, so menu items can be reached by sliding.
//
// In relative mode the screen works like a touchpad:
// Sliding a finger          - moves the pointer
// Tap                       - left click
// Tap, then touch and slide - left button is held
// Two fingers               - right button, held while both fingers are down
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
	// These are used only in relative mode
	private static final int TOUCHED = 4;	// One finger, can become a tap
	private static final int MOVING  = 5;	// One finger, no buttons
	private static final int TAPPED  = 6;	// No fingers, the left button is still held
	private static final int HELD    = 7;	// Touched again after a tap, the left button is held

	// A longer touch is not a tap. This is also the time to touch the screen again
	// after a tap in order to start dragging.
	static final int TAP_TIME = 200;

	// Pointer speed relative to the finger
	private static final float SPEED = 1.5f;

	private final Output out;
	private int state = IDLE;
	private boolean relative = false;
	private float startX, startY;
	// Exact pointer position and the last finger position for relative mode
	private float posX, posY, fingerX, fingerY;
	private boolean slopPassed;
	private int lastX = -1, lastY = -1;
	private int mouseButtons = 0;
	private float wheelX = 0, wheelY = 0;

	// Movement, in AROS pixels, which is not considered a jitter
	int Slop = 4;

	// Screen size, limits the movement in relative mode
	int Width = 640, Height = 480;

	PointerInput(Output o)
	{
		out = o;
	}

	void SetRelative(boolean on)
	{
		Cancel();
		relative = on;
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
		if (state == TAPPED)
			Cancel();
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

	private boolean WithinSlop(float x, float y)
	{
		return (Math.abs(x - startX) <= Slop) && (Math.abs(y - startY) <= Slop);
	}

	private void FirstFingerRelative()
	{
		slopPassed = false;
		if (state == TAPPED)
			state = HELD;
		else
		{
			Cancel();
			state = TOUCHED;
			if (lastX < 0)
				Move(Width / 2, Height / 2);
		}
		posX = lastX;
		posY = lastY;
		out.StartTimer(TAP_TIME);
	}

	private void MoveRelative(float x, float y)
	{
		if (!slopPassed)
		{
			if (WithinSlop(x, y))
				return;
			// Start from here, otherwise the pointer would jump
			slopPassed = true;
			fingerX = x;
			fingerY = y;
			if ((state == TOUCHED) || (state == HELD))
			{
				out.StopTimer();
				state = (state == HELD) ? LEFT : MOVING;
			}
			return;
		}

		posX = Math.max(0, Math.min(Width - 1, posX + (x - fingerX) * SPEED));
		posY = Math.max(0, Math.min(Height - 1, posY + (y - fingerY) * SPEED));
		fingerX = x;
		fingerY = y;
		Move((int)posX, (int)posY);
	}

	// The button is released later, to let the user start dragging
	private void Tap()
	{
		Button(BUTTON_LEFT, true);
		state = TAPPED;
		out.StartTimer(TAP_TIME);
	}

	void FirstFinger(float x, float y)
	{
		startX = x;
		startY = y;
		if (relative)
		{
			FirstFingerRelative();
			return;
		}
		Cancel();
		Move((int)x, (int)y);
		state  = PENDING;
		out.StartTimer(SECOND_FINGER_TIME);
	}

	void SecondFinger()
	{
		// A late finger must not interrupt dragging
		if (state == HELD)
			Button(BUTTON_LEFT, false);
		if ((state == PENDING) || (state == TOUCHED) || (state == MOVING) || (state == HELD))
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
		switch (state)
		{
		case PENDING:
			PressLeft();
			break;

		case TOUCHED:
			state = MOVING;
			break;

		case TAPPED:
			Cancel();
			break;

		case HELD:
			state = LEFT;
			break;
		}
	}

	// Position of the first finger
	void FingerMoved(float x, float y)
	{
		if (relative)
		{
			if (state != IDLE)
				MoveRelative(x, y);
			return;
		}
		if (state == PENDING)
		{
			if (WithinSlop(x, y))
				return;
			// The object has to be picked up where it was touched
			PressLeft();
		}
		if (state != IDLE)
			Move((int)x, (int)y);
	}

	void FingerUp(boolean first)
	{
		// While dragging with the first finger others mean nothing
		if ((state == LEFT) && !first)
			return;
		if (state == HELD)
			// The second tap of a double click
			Button(BUTTON_LEFT, false);
		if ((state == TOUCHED) || (state == HELD))
		{
			Tap();
			return;
		}
		if (state == PENDING)
			PressLeft();
		Cancel();
	}

	// Ends the gesture without a click
	void Cancel()
	{
		out.StopTimer();
		if ((state == LEFT) || (state == TAPPED) || (state == HELD))
			Button(BUTTON_LEFT, false);
		else if (state == RIGHT)
			Button(BUTTON_RIGHT, false);
		state = IDLE;
	}
}
