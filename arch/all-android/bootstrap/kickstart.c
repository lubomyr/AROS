/*
    Copyright (C) 1995-2016, The AROS Development Team. All rights reserved.
*/

#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/wait.h>

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* These macros are defined in both UNIX and AROS headers. Get rid of warnings. */
#undef __pure
#undef __const
#undef __pure2
#undef __deprecated
#undef SCHED_RR

#include <aros/kernel.h>
#include <runtime.h>

#include "android.h"
#include "hostcall.h"
#include "kickstart.h"
#include "platform.h"

#define D(x) x

extern void *HostIFace;

/*
 * This is Android-hosted kicker.
 * Android environment is the most alien one to AROS. It's proved to be impossible
 * to run AROS inside JNI because AROS task switching is no friend to threads.
 * However it's possible to run AROS as a separate process. This way it will be
 * completely detached and live on its own.
 *
 * The bootstrap itself still runs in JVM context, this makes it easier to
 * implement DisplayError().
 */

/* Interface with the display driver */
int DisplayPipe;
int InputPipe;

/* Sound data for the application, used by android.audio AHI driver */
int AudioPipe;

/* This is 340 ms of 16-bit stereo at 48 KHz. The driver normally keeps it about a half
   full: AudioTrack takes the data in large bursts. */
#define AUDIO_PIPE_SIZE 65536

/*
 * Text of an alert is passed here. Kickstart's own data is private to AROS process
 * (this way it stays intact for a warm reboot), so we would not see the text there.
 */
#define ALERT_BUFFER_SIZE 4096
char *AlertBuffer;
unsigned int AlertBufferSize;

/* This is where we remember our data */
static int (*EntryPoint)() = NULL;
static struct TagItem *BootMsg = NULL;
static pid_t AROS_pid = -1;

/*
 * A thread which waits for AROS process.
 * It will notify Java side when AROS process exits. Additionally it will free allocated memory
 * before performing a cold reboot.
 * We can't use SIGCHLD for this because it's impossible to call Java from
 * within a signal handler.
 */
static void *childWaiter(void *arg)
{
    pid_t pid = (pid_t)(intptr_t)arg;
    JNIEnv *env = GetJavaEnv();
    int i;

    while (waitpid(pid, &i, 0) == -1)
    {
        if (errno != EINTR)
        {
            D(kprintf("[Bootstrap] Failed to wait for AROS process: %s\n", strerror(errno)));
            (*Java_VM)->DetachCurrentThread(Java_VM);
            return NULL;
        }
    }

    if (WIFEXITED(i))
    {
        int code = WEXITSTATUS(i);

        D(kprintf("[Bootstrap] AROS process exited with code 0x%08X\n", code));

        /*
         * If the requested action is not a warm reboot, free all the RAM.
         * On cold reboot we will reload the kickstart from scratch.
         */
        if (code != STATUS_WARM_REBOOT)
            Host_FreeMem();

        /* Let the Java part to do the work */
        (*env)->CallVoidMethod(env, Java_Object, HandleExit_mid, code);
    }
    else
    {
        D(kprintf("[Bootstrap] AROS process terminated, status 0x%08X\n", i));
        DisplayError("AROS process terminated, status 0x%08X\n", i);
    }

    (*Java_VM)->DetachCurrentThread(Java_VM);
    return NULL;
}

/*
 * Just remember arguments and return with zero returncode.
 * This will signal to Java side that preparation (Load() method)
 * completed successfully. Next Java side can execute Kick() method
 * in order to actually run AROS.
 * This separation helps to implement warm restart. Kick() can be executed
 * multiple times.
 */
int kick(int (*addr)(), struct TagItem *msg)
{
    EntryPoint = addr;
    BootMsg    = msg;

    return 0;
}

/*
 * The actual kicker.
 * Similar to generic UNIX one, but waits for AROS to exit in a separate thread.
 * When this method successfully exits, a display pipe server is run on Java side.
 */
int Java_org_aros_bootstrap_AROSBootstrap_Kick(JNIEnv* env, jobject this, jobject readfd, jobject writefd, jobject audiofd)
{
    pthread_t waiter;
    sigset_t sigs;
    int displaypipe[2];
    int inputpipe[2];
    int audiopipe[2];
    int i;
    jclass class_fdesc = (*env)->GetObjectClass(env, readfd);
    /*
     * In Sun JVM this is 'fd' field, in Android it's 'descriptor'.
     * This is the only place which can be considered a hack. I hope Android guys
     * won't change this.
     */
    jfieldID field_fd = (*env)->GetFieldID(env, class_fdesc, "descriptor", "I");

    if (!field_fd)
    {
        DisplayError("Failed to set up pipe descriptor objects");
        return -1;
    }

    if (!AlertBuffer)
    {
        void *mem = mmap(NULL, ALERT_BUFFER_SIZE, PROT_READ|PROT_WRITE, MAP_ANON|MAP_SHARED, -1, 0);

        if (mem != MAP_FAILED)
        {
            AlertBuffer     = mem;
            AlertBufferSize = ALERT_BUFFER_SIZE;
        }
    }

    if (pipe(displaypipe))
    {
        DisplayError("Failed to create display pipe: %s", strerror(errno));
        return -1;
    }
    
    if (pipe(inputpipe))
    {
        close(displaypipe[0]);
        close(displaypipe[1]);

        DisplayError("Failed to create input pipe: %s", strerror(errno));
        return -1;
    }

    if (pipe(audiopipe))
    {
        close(displaypipe[0]);
        close(displaypipe[1]);
        close(inputpipe[0]);
        close(inputpipe[1]);

        DisplayError("Failed to create audio pipe: %s", strerror(errno));
        return -1;
    }
    fcntl(audiopipe[1], F_SETPIPE_SZ, AUDIO_PIPE_SIZE);
    /* AROS process must never block, or all its tasks will */
    fcntl(audiopipe[1], F_SETFL, O_NONBLOCK);

    D(kprintf("[Bootstrap] Launching kickstart...\n"));
    AROS_pid = fork();

    switch (AROS_pid)
    {
    case -1:
        close(displaypipe[0]);
        close(displaypipe[1]);
        close(inputpipe[0]);
        close(inputpipe[1]);
        close(audiopipe[0]);
        close(audiopipe[1]);

        DisplayError("Failed to run kickstart!");
        return -1;

    case 0:
        /* Set up client side of pipes */
        DisplayPipe = displaypipe[1];
        InputPipe   = inputpipe[0];
        AudioPipe   = audiopipe[1];
        close(displaypipe[0]);
        close(inputpipe[1]);
        close(audiopipe[0]);

        /* Don't outlive the application, and drop signal mask of Java VM */
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        sigemptyset(&sigs);
        sigprocmask(SIG_SETMASK, &sigs, NULL);

        /* Drivers check for errors. AROS must survive if the application stops playing the sound. */
        signal(SIGPIPE, SIG_IGN);

#ifdef __aarch64__
        HostCall_Init(HostIFace);
#endif
        D(kprintf("[Bootstrap] entering kernel at %p...\n", EntryPoint));
        i = EntryPoint(BootMsg, AROS_BOOT_MAGIC);
        /* This is a copy of Java VM process, it must not run its exit handlers */
        _exit(i);
    }

    D(kprintf("[Bootstrap] AROS PID %d, bootstrap PID %d\n", AROS_pid, getpid()));

    /* Set up server side of pipes */
    (*env)->SetIntField(env, readfd, field_fd, displaypipe[0]);
    (*env)->SetIntField(env, writefd, field_fd, inputpipe[1]);
    (*env)->SetIntField(env, audiofd, field_fd, audiopipe[0]);
    close(displaypipe[1]);
    close(inputpipe[0]);
    close(audiopipe[1]);

    i = pthread_create(&waiter, NULL, childWaiter, (void *)(intptr_t)AROS_pid);
    if (i)
        D(kprintf("[Bootstrap] Failed to start waiter thread: %s\n", strerror(i)));
    else
        pthread_detach(waiter);

    /* Return to JVM with success indication */
    return 0;
}

/* A small method which allows display server to send signals to AROS process */
int Java_org_aros_bootstrap_AROSBootstrap_Kill(JNIEnv* env, jobject this, jint signal)
{
    int res = kill(AROS_pid, signal);

    D(kprintf("[Bootstrap] kill(%d, %d) returned %d, errno %d\n", AROS_pid, signal, res, errno));
    return res;
}
