package org.aros.bootstrap;

// Places AROS screen in the middle of a view. Proportions are always kept, so unused space
// can be left at two sides. Contains no Android code, this allows to test it separately.
class ScreenFit
{
	// Up to this part of the size is lost if a whole scale is used instead of the exact one
	private static final float WHOLE_LOSS = 0.02f;

	int Width, Height;		// AROS screen
	float Scale = 1;		// The number of real pixels in one AROS pixel
	float Left, Top;
	boolean Whole = true;	// All AROS pixels have the same size, no smoothing needed

	void Set(int viewWidth, int viewHeight, int width, int height)
	{
		Width  = Math.max(1, width);
		Height = Math.max(1, height);
		Scale  = Math.min((float)viewWidth / Width, (float)viewHeight / Height);
		if (Scale <= 0)
			Scale = 1;

		// The size was rounded when it was calculated, don't blur the picture because of this
		float whole = (float)Math.floor(Scale + 0.001f);

		Whole = (whole >= 1) && (Scale - whole <= Scale * WHOLE_LOSS);
		if (Whole)
			Scale = whole;

		Left = (float)Math.floor((viewWidth  - Width  * Scale) / 2);
		Top  = (float)Math.floor((viewHeight - Height * Scale) / 2);
	}

	private static float Limit(float v, int size)
	{
		return Math.max(0, Math.min(size - 1, v));
	}

	// Coordinates on AROS screen. Points outside of it belong to the nearest edge.
	float X(float x)
	{
		return Limit((x - Left) / Scale, Width);
	}

	float Y(float y)
	{
		return Limit((y - Top) / Scale, Height);
	}
}
