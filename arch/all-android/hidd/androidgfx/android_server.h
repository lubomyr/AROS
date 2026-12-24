#include <aros/cpu.h>

#define cmd_Nak	       -1
#define cmd_Query      0x80000001
#define cmd_Show       0x80000002
#define cmd_Update     0x00000003
#define cmd_Scroll     0x00000004
#define cmd_Mouse      0x00000005
#define cmd_Touch      0x00000006
#define cmd_Key	       0x00000007
#define cmd_Flush      0x00000008
#define cmd_Hello      0x80000009
#define cmd_Char       0x0000000A

#define CMD_NEED_REPLY 0x80000000

#define STATUS_ACK	0
#define STATUS_NAK	1

#define PROTOCOL_VERSION 4	/* Current protocol version */

/*
 * Display server data packets consist of ULONGs. This makes it simpler to parse them in Java code.
 *
 * Java doesn't have "pointer-sized" data type, it has either 32 bits (int) or 64 bits (long).
 * Commands which need an address store it at the end of the packet. On 64-bit systems there is one
 * ULONG more, with upper half of the address. The server recognizes it by increased length.
 *
 * The general conventions are:
 * - We send commands and get responses and event notifications from the server.
 * - Some of commands need responses from the server. We (and server) just know what commands these are.
 *   CMD_NEED_REPLY flag exists just for simplicity. We can't just add it to some command.
 * - We never respond somehow on event notifications.
 * - If the server doesn't recognize some command, it will always send back NAK reply. It's up to us to
 *   ignore this NAK if we don't wait for any response.
 * - The first command sent to server must be cmd_Hello. This way we verify protocol version. The server
 *   will respond with NAK if it doesn't understand us.
 */

/*
 * This is raw packet header.
 * It is used for both requests and responses.
 */
struct Request
{
    ULONG cmd;			/* Command code		*/
    ULONG len;			/* Number of parameters	*/
    /* ULONG parameters follow */
};

/* This structure is used to query a request which needs a response.*/
struct WaitRequest
{
    struct MinNode  node;
    struct Task    *owner;
    ULONG	    signal;	/* Reply signal		*/
    ULONG	    status;	/* Delivery status	*/
    /* Encapsulated packet header */
    ULONG	    cmd;
    ULONG	    len;
};

/* Partucilar forms of command requests */

/* Query display size (v4) */
struct QueryRequest
{
    struct WaitRequest req;		/* cmd_Query, 1				*/
    /* Request parameters */
    ULONG	       id;		/* Display ID, currently always zero	*/
    /* Response data (24 bytes) */
    ULONG	       width;		/* Full display size			*/
    ULONG	       height;
    ULONG	       titlebar;	/* Android screenbar size		*/
    ULONG	       orientation;	/* Orientation in which size was taken	*/
    ULONG	       pixelwidth;	/* Size in real pixels, the above one	*/
    ULONG	       pixelheight;	/* is chosen to be comfortable		*/
};

/* Show a single bitmap on display (v2) */
struct ShowRequest
{
    struct WaitRequest req;		/* cmd_Show, SHOW_REQUEST_LEN		*/
    /* Request */
    ULONG	       displayid;	/* DisplayID, currently always zero	*/
    ULONG	       left;		/* Offset				*/
    ULONG	       top;
    ULONG	       width;		/* Size					*/
    ULONG	       height;
    ULONG	       mod;		/* Bytes per line			*/
    ULONG	       orientation;	/* Orientation				*/
    ULONG	       addr;		/* Start address			*/
#if (__WORDSIZE == 64)
    ULONG	       addr_high;
#endif
    /* Response has no data, only echo */
};

#if (__WORDSIZE == 64)
#define SHOW_REQUEST_LEN 9
#define SET_SHOW_ADDR(r, a) do { (r)->addr = (ULONG)(a); (r)->addr_high = (ULONG)((IPTR)(a) >> 32); } while(0)
#else
#define SHOW_REQUEST_LEN 8
#define SET_SHOW_ADDR(r, a) ((r)->addr = (a))
#endif

/*
 * The following requests don't use WaitRequest because they don't need to be replied.
 * They are used with SendRequest() function.
 */

/* Update screen region */
struct UpdateRequest
{
    struct Request req;		/* cmd_Update, 5			*/
    /* Request */
    ULONG	   id;		/* Bitmap ID, reserved			*/
    ULONG	   left;	/* Rectangle to update			*/
    ULONG	   top;
    ULONG	   width;
    ULONG	   height;
};

/* Scroll a bitmap */
struct ScrollRequest
{
    struct Request req;		/* cmd_Scroll, 3			*/
    /* Request */
    ULONG	   id;		/* Bitmap ID, reserved			*/
    ULONG	   left;	/* New offset				*/
    ULONG	   top;
};

/* Initial handshake and protocol version verification */
struct HelloRequest
{
    struct WaitRequest req;	/* cmd_Hello, 1				*/
    ULONG	       version;	/* Protocol version			*/
};

/* Mouse/touchscreen event data */
struct PointerEvent
{
    ULONG x;
    ULONG y;
    ULONG action;	/* For cmd_Touch bits 8 - 15 hold button number (v3) */
};

#define POINTER_ACTION(a) ((a) & 0xFF)
#define POINTER_BUTTON(a) (((a) >> 8) & 0xFF)

struct KeyEvent
{
    ULONG code;
    ULONG flags;
};

void agfxInt(int pipe, int mode, void *data);
void SendRequest(struct Request *req, struct agfx_staticdata *xsd);
void DoRequest(struct WaitRequest *req, struct agfx_staticdata *xsd);
