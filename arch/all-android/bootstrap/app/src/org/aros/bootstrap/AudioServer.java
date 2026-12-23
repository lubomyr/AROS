package org.aros.bootstrap;

import java.io.FileDescriptor;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;
import android.os.Process;
import android.util.Log;

// Plays sound data sent by android.audio AHI driver. See android_audio.h in its sources
// for description of the format.
public class AudioServer extends Thread
{
	private static final int HeaderSize = 8;
	private static final int FrameSize  = 4;
	private static final int MaxLength  = 1 << 20;

	private FileInputStream pipe;
	private AudioTrack track;
	private int trackRate = 0;

	public AudioServer(FileDescriptor fd)
	{
		super("AROS audio");
		pipe = new FileInputStream(fd);
	}

	private boolean Read(byte[] data, int len) throws IOException
	{
		int pos = 0;

		while (pos < len)
		{
			int n = pipe.read(data, pos, len - pos);

			if (n <= 0)
				return false;
			pos += n;
		}
		return true;
	}

	private void Close()
	{
		if (track != null)
			track.release();
		track = null;
		trackRate = 0;
	}

	private void Open(int rate)
	{
		Close();

		// Don't repeat a failed attempt for every packet
		trackRate = rate;

		try
		{
			int size = AudioTrack.getMinBufferSize(rate, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_16BIT);

			track = new AudioTrack.Builder()
				.setAudioAttributes(new AudioAttributes.Builder()
					.setUsage(AudioAttributes.USAGE_MEDIA)
					.setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
					.build())
				.setAudioFormat(new AudioFormat.Builder()
					.setEncoding(AudioFormat.ENCODING_PCM_16BIT)
					.setSampleRate(rate)
					.setChannelMask(AudioFormat.CHANNEL_OUT_STEREO)
					.build())
				.setTransferMode(AudioTrack.MODE_STREAM)
				.setBufferSizeInBytes(size * 2)
				.build();
			Log.d("AROS.Audio", "Opened, " + rate + " Hz, " + track.getBufferSizeInFrames() + " frames in the buffer");
		}
		catch (Exception e)
		{
			Log.e("AROS.Audio", "Failed to open audio output, " + rate + " Hz", e);
			track = null;
		}
	}

	private void Play(byte[] data, int len, int rate) throws InterruptedException
	{
		if (rate != trackRate)
			Open(rate);

		if (track != null)
		{
			if (track.getPlayState() != AudioTrack.PLAYSTATE_PLAYING)
				track.play();

			int res = track.write(data, 0, len);

			if (res >= 0)
				return;

			// For example, the output device has changed. Reopen with the next packet.
			Log.d("AROS.Audio", "Write error " + res);
			Close();
		}

		// Without the sound AROS still needs correct timing
		Thread.sleep(len / FrameSize * 1000L / rate);
	}

	public void run()
	{
		byte[] header   = new byte[HeaderSize];
		ByteBuffer info = ByteBuffer.wrap(header).order(ByteOrder.nativeOrder());
		byte[] data     = new byte[0];

		Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO);

		try
		{
			while (Read(header, HeaderSize))
			{
				int rate = info.getInt(0);
				int len  = info.getInt(4);

				if (rate == 0)
				{
					// Plays what remains in the buffer and turns the output off
					if ((track != null) && (track.getPlayState() == AudioTrack.PLAYSTATE_PLAYING))
						track.stop();
					continue;
				}

				if ((rate < 0) || (len < 0) || (len > MaxLength))
				{
					Log.e("AROS.Audio", "Bad packet, rate " + rate + ", length " + len);
					break;
				}

				if (data.length < len)
					data = new byte[len];
				if (!Read(data, len))
					break;
				Play(data, len, rate);
			}
		}
		catch (Exception e)
		{
			Log.e("AROS.Audio", "Audio server failed", e);
		}

		Close();
		try
		{
			pipe.close();
		}
		catch (IOException e)
		{
		}
		Log.d("AROS.Audio", "Audio server finished");
	}
}
