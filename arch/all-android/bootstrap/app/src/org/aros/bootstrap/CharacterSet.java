package org.aros.bootstrap;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.CharBuffer;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.Charset;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.List;

import android.content.Context;
import android.os.LocaleList;
import android.util.Log;

// AROS uses 8-bit characters. Here we choose what the upper half of them means.
// This affects file names on shared storage and system fonts.
final class CharacterSet
{
	static final String SETTING = "CharacterSet";
	static final int AUTO     = 0;
	static final int LATIN    = 1;
	static final int CYRILLIC = 2;

	private static final String CYRILLIC_NAME = "windows-1251";
	private static final String LATIN_NAME    = "ISO-8859-1";

	// The keymap where all characters of the set can be typed
	private static final String CYRILLIC_KEYMAP = "pc104_us1251";
	private static final String LATIN_KEYMAP    = "usa";

	// Layout of input.prefs
	private static final int KEYMAP_SHORT = 0;
	private static final int KEYMAP_LONG  = 48;
	private static final int INPT_SIZE    = 116;

	// Similar characters
	private static final String SPECIAL     = "\u2018\u2019\u02BC\u201C\u201D\u201E\u2013\u2014\u00A0";
	private static final String REPLACEMENT = "'''\"\"\"-- ";

	// What the running AROS uses
	private static String current = LATIN_NAME;

	private static final List<String> LANGUAGES = Arrays.asList("uk", "be", "bg", "mk", "ru", "sr");

	// Standard AROS fonts are bitmap ones and contain only Latin letters. These are replacements for them.
	private static final String[][] FONTS =
	{
		{"arial",	  "Open Sans Regular"},
		{"ttcourier", "DejaVuSansMono"   }
	};

	// Size correction from .otag file. With this one characters of the console font
	// have the same width as in the original.
	private static final int OT_YSizeFactor = 0x80001011;
	private static final int FIXED_FACTOR   = (18 << 16) | 19;

	private static boolean IsCyrillic(Context context)
	{
		int setting = context.getSharedPreferences("AROS", Context.MODE_PRIVATE).getInt(SETTING, AUTO);

		if (setting != AUTO)
			return setting == CYRILLIC;

		LocaleList locales = LocaleList.getDefault();

		for (int i = 0; i < locales.size(); i++)
		{
			if (LANGUAGES.contains(locales.get(i).getLanguage()) && !"Latn".equals(locales.get(i).getScript()))
				return true;
		}
		return false;
	}

	// The name is for emul-handler
	static String GetName(Context context)
	{
		return IsCyrillic(context) ? CYRILLIC_NAME : LATIN_NAME;
	}

	// Returns -1 if AROS doesn't have this character
	static int Encode(char c)
	{
		try
		{
			// The encoder reports errors instead of replacing characters
			return Charset.forName(current).newEncoder().encode(CharBuffer.wrap(new char[] {c})).get() & 0xFF;
		}
		catch (CharacterCodingException e)
		{
			int i = SPECIAL.indexOf(c);

			return (i < 0) ? -1 : REPLACEMENT.charAt(i);
		}
	}

	private static byte[] Read(File f) throws IOException
	{
		try (InputStream in = new FileInputStream(f))
		{
			ByteArrayOutputStream out = new ByteArrayOutputStream();
			byte[] data = new byte[4096];
			int len;

			while ((len = in.read(data)) > 0)
				out.write(data, 0, len);
			return out.toByteArray();
		}
	}

	// Returns true if the file has been changed
	private static boolean Write(File f, byte[] data) throws IOException
	{
		if (f.exists() && Arrays.equals(Read(f), data))
			return false;

		try (FileOutputStream out = new FileOutputStream(f))
		{
			out.write(data);
		}
		return true;
	}

	// Returns true if there was something to move
	private static boolean MoveFiles(File from, File to) throws IOException
	{
		File[] files = from.listFiles();

		if (files == null)
			return false;

		to.mkdirs();
		for (File f : files)
		{
			if (!f.renameTo(new File(to, f.getName())))
				throw new IOException("Can't move " + f);
		}
		from.delete();
		return true;
	}

	// Unicode values of all 256 characters, used by freetype2.library
	private static byte[] GetCodepage()
	{
		ByteBuffer table = ByteBuffer.allocate(512).order(ByteOrder.nativeOrder());

		for (int i = 0; i < 256; i++)
		{
			char c = new String(new byte[] {(byte)i}, Charset.forName(CYRILLIC_NAME)).charAt(0);

			table.putChar((c == '\uFFFD') ? (char)i : c);
		}
		return table.array();
	}

	private static byte[] SetFactor(byte[] otag, int factor)
	{
		ByteBuffer data = ByteBuffer.wrap(otag);

		for (int i = 0; (i + 8 <= otag.length) && (data.getInt(i) != 0); i += 8)
		{
			if (data.getInt(i) == OT_YSizeFactor)
				data.putInt(i + 4, factor);
		}
		return otag;
	}

	private static String GetString(byte[] data, int offset, int size)
	{
		int len = 0;

		while ((len < size) && (data[offset + len] != 0))
			len++;
		return new String(data, offset, len, StandardCharsets.ISO_8859_1);
	}

	private static void PutString(byte[] data, int offset, int size, String s)
	{
		Arrays.fill(data, offset, offset + size, (byte)0);
		System.arraycopy(s.getBytes(StandardCharsets.ISO_8859_1), 0, data, offset, s.length());
	}

	// The same settings which AROS has without this file
	private static byte[] DefaultInputPrefs()
	{
		ByteBuffer data = ByteBuffer.allocate(12 + 8 + 6 + 8 + INPT_SIZE);

		data.put("FORM".getBytes()).putInt(data.capacity() - 8).put("PREF".getBytes());
		data.put("PRHD".getBytes()).putInt(6).put(new byte[6]);
		data.put("INPT".getBytes()).putInt(INPT_SIZE);
		data.position(data.position() + 16);
		data.putShort((short)1);			// Pointer ticks
		data.putInt(0).putInt(500000);		// Double click
		data.putInt(0).putInt(500000);		// Key repeat delay
		data.putInt(0).putInt(40000);		// Key repeat speed
		data.putShort((short)1);			// Mouse acceleration
		return data.array();
	}

	// Change the keymap unless the user has chosen some special one
	private static void SetKeymap(File prefs, boolean cyrillic) throws IOException
	{
		if (!prefs.exists() && !cyrillic)
			return;

		prefs.getParentFile().mkdirs();

		byte[] data = prefs.exists() ? Read(prefs) : DefaultInputPrefs();
		ByteBuffer buf = ByteBuffer.wrap(data);

		for (int i = 12; i + 8 <= data.length; )
		{
			int size = buf.getInt(i + 4);

			if (size < 0 || size > data.length - i - 8)
				break;
			if (GetString(data, i, 4).equals("INPT") && (size >= INPT_SIZE))
			{
				int inpt = i + 8;
				String name = GetString(data, inpt + KEYMAP_LONG, 64);

				if (name.isEmpty())
					name = GetString(data, inpt + KEYMAP_SHORT, 16);
				if (cyrillic ? (name.isEmpty() || name.equals(LATIN_KEYMAP) || name.equals("pc104_usa")) : name.equals(CYRILLIC_KEYMAP))
				{
					String keymap = cyrillic ? CYRILLIC_KEYMAP : LATIN_KEYMAP;

					PutString(data, inpt + KEYMAP_SHORT, 16, keymap);
					PutString(data, inpt + KEYMAP_LONG, 64, keymap);
					Write(prefs, data);
				}
				return;
			}
			i += 8 + size + (size & 1);
		}
	}

	// Called before every start of AROS. Its files could be replaced since the last one.
	static void Update(Context context, File root)
	{
		File env   = new File(root, "Prefs/Env-Archive");
		File fonts = new File(root, "Fonts");
		File saved = new File(context.getFilesDir(), "LatinFonts");
		File name  = new File(env, "CHARSET");
		File table = new File(env, "ftcodepage");
		boolean cyrillic = IsCyrillic(context);
		boolean changed  = false;

		current = GetName(context);
		Log.d("AROS", "Character set: " + current);
		try
		{
			for (String[] font : FONTS)
			{
				File bitmap = new File(fonts, font[0]);
				File header = new File(fonts, font[0] + ".font");
				File otag   = new File(fonts, font[0] + ".otag");

				if (cyrillic)
				{
					byte[] newHeader = Read(new File(fonts, font[1] + ".font"));
					byte[] newOtag   = Read(new File(fonts, font[1] + ".otag"));

					if (font[0].equals("ttcourier"))
						SetFactor(newOtag, FIXED_FACTOR);
					changed |= MoveFiles(bitmap, new File(saved, font[0]));
					changed |= Write(header, newHeader);
					changed |= Write(otag, newOtag);
				}
				else if (MoveFiles(new File(saved, font[0]), bitmap))
				{
					header.delete();
					otag.delete();
					// Without this file AROS creates headers for all bitmap fonts
					new File(fonts, "fixed.font").delete();
					changed = true;
				}
			}

			if (cyrillic)
			{
				Write(table, GetCodepage());
				Write(name, CYRILLIC_NAME.getBytes());
			}
			else if (table.delete())
				name.delete();

			SetKeymap(new File(env, "SYS/input.prefs"), cyrillic);
		}
		catch (IOException e)
		{
			Log.e("AROS", "Failed to set up character set", e);
		}

		// AROS keeps the list of fonts here
		if (changed)
			new File(fonts, "fontcache").delete();
	}
}
