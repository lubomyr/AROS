package org.aros.bootstrap;

import java.io.FileDescriptor;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.IntBuffer;

import android.os.Handler;
import android.util.Log;


public class DisplayServer extends Thread
{
	private static final int BufferSize = 256;

	private Handler handler;
	private FileInputStream DisplayPipe;
	private FileOutputStream InputPipe;
	private AROSBootstrap main;
	private ByteBuffer rxbuf;
	private IntBuffer rxdata;
	private ByteBuffer txbuf;
	private IntBuffer txdata;

	public DisplayServer(AROSBootstrap parent, FileDescriptor displayfd, FileDescriptor inputfd)
	{
		main        = parent;
		handler     = new Handler();
		DisplayPipe = new FileInputStream(displayfd);
		InputPipe   = new FileOutputStream(inputfd);

		// Allocate buffers only once. This helps to speed up the server.
		rxbuf = ByteBuffer.allocate(BufferSize);
		txbuf = ByteBuffer.allocate(BufferSize);
		rxbuf.order(ByteOrder.nativeOrder());
		txbuf.order(ByteOrder.nativeOrder());
		rxdata = rxbuf.asIntBuffer();
		txdata = txbuf.asIntBuffer();
	}

	public void ReplyCommand(int cmd, int... response)
	{
		int len = response.length + 2;
 
        txdata.rewind();
        txdata.put(cmd);
        txdata.put(response.length);
        txdata.put(response);
 
        try
        {
			InputPipe.write(txbuf.array(), 0, len * 4);
		}
        catch (IOException e)
        {
        	// AROS has just exited, HandleExit() decides what to do next
        	Log.d("AROS.Server", "Error writing input pipe");
		}
	}

	public void run()
	{
		Log.d("AROS.Server", "Display server started");

		for(;;)
		{
			int[] cmd, args;

			cmd = ReadData(2);
			if (cmd == null)
				return;

			args = ReadData(cmd[1]);
			if (args == null)
				return;

			AROSBootstrap.ServerCommand cmdObj = main.new ServerCommand(cmd[0], args);
			handler.post(cmdObj);
		}
	}

	private int[] ReadData(int len)
	{	
		int res = 0;
		int rawlen = len * 4;

		if (rawlen > BufferSize)
		{
			Log.d("AROS.Server", "Bad packet length " + len);
			return null;
		}

		try
		{
			// A pipe can return less data than requested
			while (res < rawlen)
			{
				int n = DisplayPipe.read(rxbuf.array(), res, rawlen - res);

				if (n <= 0)
					break;
				res += n;
			}
		}
		catch (IOException e)
		{
			res = -1;
		}
	
		if (res != rawlen)
		{
			Log.d("AROS.Server", "Error reading pipe (wanted " + len + ", got " + res + ")");
			return null;
		}

		int[] data = new int[len];

		rxdata.rewind();
		rxdata.get(data);
		return data;
	}
}
