/* The call engine on WebRTC, as C functions only. libkannu_webrtc.so is built with clang against
 * the libc++ that LiveKit's build of WebRTC carries, and hides every symbol of it, so the rest of
 * the app keeps the system's C++ library. src/docs/design.md, under The Linux build, says why. */

#ifndef KANNU_WEBRTC_H
#define KANNU_WEBRTC_H

#include <stddef.h>
#include <stdint.h>

/* On Windows the engine is kannu_webrtc.dll, built with KANNU_WEBRTC_BUILD defined. */
#if defined(_WIN32) && defined(KANNU_WEBRTC_BUILD)
#define KANNU_CALL_API __declspec(dllexport)
#elif defined(_WIN32)
#define KANNU_CALL_API __declspec(dllimport)
#else
#define KANNU_CALL_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct KannuCallEngine KannuCallEngine;

typedef enum {
    KANNU_CALL_OK = 0,
    KANNU_CALL_FAILED = 1,
    KANNU_CALL_NOT_STARTED = 2,
    KANNU_CALL_NO_SUCH_LINK = 3,
    /* The audio device module found no device to record from. */
    KANNU_CALL_NO_MICROPHONE = 4,
    /* The person closed the desktop's picker without choosing what to share. */
    KANNU_CALL_NOTHING_PICKED = 5,
    /* The desktop offers no screen cast: no Wayland session, no portal, or the portal failed. */
    KANNU_CALL_NO_SCREEN = 6,
} KannuCallStatus;

typedef enum {
    /* The system's microphone and speakers, on Linux through PulseAudio or PipeWire in its place. */
    KANNU_CALL_AUDIO_DEVICES = 0,
    /* No audio device at all: the engine sends a low hum and plays nothing. For tests. */
    KANNU_CALL_AUDIO_SILENT = 1,
} KannuCallAudio;

typedef enum {
    KANNU_CALL_LINK_CONNECTING = 0,
    KANNU_CALL_LINK_CONNECTED = 1,
    KANNU_CALL_LINK_FAILED = 2,
} KannuCallLinkState;

/* Which way a link's sound and pictures go. */
typedef enum {
    /* The link is not connected. */
    KANNU_CALL_ROUTE_NONE = 0,
    /* From one device to the other. */
    KANNU_CALL_ROUTE_DIRECT = 1,
    /* Through a TURN server, this device's or the other's. */
    KANNU_CALL_ROUTE_TURN = 2,
    /* The same, with this device's way to its server over TCP. */
    KANNU_CALL_ROUTE_TURN_TCP = 3,
} KannuCallRoute;

/* The short sounds of a call. */
typedef enum {
    KANNU_CALL_CHIME_CAME = 0,
    KANNU_CALL_CHIME_WENT = 1,
    /* Of the push-to-talk key. */
    KANNU_CALL_CHIME_KEY_DOWN = 2,
    KANNU_CALL_CHIME_KEY_UP = 3,
} KannuCallChime;

/* What of the microphone's sound goes out. */
typedef enum {
    KANNU_CALL_SEND_ALL = 0,
    /* Speech, as the engine finds it. */
    KANNU_CALL_SEND_SPEECH = 1,
    /* What is at least so loud. */
    KANNU_CALL_SEND_LOUD = 2,
} KannuCallSending;

/* What a link that is said back does. */
typedef enum {
    /* For the person to say something. */
    KANNU_CALL_SAY_BACK_WAITING = 0,
    KANNU_CALL_SAY_BACK_KEEPING = 1,
    KANNU_CALL_SAY_BACK_PLAYING = 2,
} KannuCallSayBack;

typedef struct {
    KannuCallAudio audio;
    /* Nonzero: offers only this machine's loopback addresses, so a test stays off the network. */
    int loopback_only;
    const char* const* stun_servers;
    size_t stun_server_count;
    /* The addresses of one TURN server, such as turn:host:3478 and turn:host:3478?transport=tcp, and
     * what it asks for. A link uses it where the devices do not reach each other. */
    const char* const* turn_servers;
    size_t turn_server_count;
    const char* turn_user;
    const char* turn_password;
    /* Nonzero: a link goes through the TURN server or not at all. */
    int turn_only;
    /* How long an offer or an answer waits for the device's candidates. */
    uint32_t gathering_timeout_ms;
    /* A share whose source handed over nothing for this long sends its last picture again. Zero
     * is 1000. */
    uint32_t screen_refresh_ms;
    /* A link's screen is off once no picture arrived on it for this long. Zero is 3000. */
    uint32_t screen_timeout_ms;
} KannuCallOptions;

/* One picture of a screen: 4 bytes a pixel, blue, green, red and one unused, which is libyuv's
 * ARGB and Qt's RGB32 on this machine. */
typedef struct {
    uint32_t width;
    uint32_t height;
    /* Bytes from the start of one row to the start of the next. */
    uint32_t stride;
    const uint8_t* pixels;
} KannuCallPicture;

/* Each runs on a thread of the engine's or WebRTC's own, or inside the engine call that caused
 * it, never after kannu_call_engine_free has returned. None may call the engine. */
typedef struct {
    void (*on_link)(void* context, const char* link, KannuCallLinkState state);
    /* Pictures began to arrive on a link, or stopped. */
    void (*on_screen)(void* context, const char* link, int on);
    /* A picture that arrived on a watched link, valid only while the callback runs. */
    void (*on_picture)(void* context, const char* link, const KannuCallPicture* picture);
} KannuCallCallbacks;

/* Strings the engine hands out are freed with kannu_call_string_free, never with free(). */
KANNU_CALL_API
void kannu_call_string_free(char* text);

/* Null when WebRTC's threads could not start. */
KANNU_CALL_API
KannuCallEngine* kannu_call_engine_new(const KannuCallOptions* options,
                                       const KannuCallCallbacks* callbacks, void* context);
/* Closes every link and stops WebRTC's threads. */
KANNU_CALL_API
void kannu_call_engine_free(KannuCallEngine* engine);

/* Makes the peer connection factory and the audio track. With KANNU_CALL_AUDIO_DEVICES the
 * microphone opens once a link begins sending, not here. */
KANNU_CALL_API
KannuCallStatus kannu_call_engine_start(KannuCallEngine* engine, char** error);
/* Closes every link, ends the share and releases the audio device. The engine can start
 * again. */
KANNU_CALL_API
void kannu_call_engine_stop(KannuCallEngine* engine);
/* Muted, the microphone is closed and no sound goes out. The links stay, and neither a link that
 * opens nor a device that returns opens the microphone. */
KANNU_CALL_API
void kannu_call_engine_set_muted(KannuCallEngine* engine, int muted);
/* Stopped, the sound that arrives on a link is not played; the link stays. A link starts out
 * playing. */
KANNU_CALL_API
KannuCallStatus kannu_call_engine_set_playing(KannuCallEngine* engine, const char* link,
                                             int playing);
KANNU_CALL_API
KannuCallStatus kannu_call_engine_is_playing(KannuCallEngine* engine, const char* link,
                                            int* playing);
/* How loud the sound that arrives on a link is played, in percent, from 0 to 200. A link starts
 * out at 100, and one that is stopped stays silent. The loudness kannu_call_engine_sound tells is
 * the sender's, whatever the volume. */
KANNU_CALL_API
KannuCallStatus kannu_call_engine_set_volume(KannuCallEngine* engine, const char* link,
                                            int percent);
/* Whether what the microphone records goes out, as it does at first. While not, the microphone
 * stays open and no sound packet is sent, from delay_ms after the call on. Muted, it is closed
 * whatever this says. Holds from one start to the next, before the first too, and waits for
 * nothing. */
KANNU_CALL_API
void kannu_call_engine_set_talking(KannuCallEngine* engine, int talking, uint32_t delay_ms);
/* What of it goes out while talking: everything at first. In the place of the rest go packets of
 * silence, and all sound goes out 60 ms later than with KANNU_CALL_SEND_ALL. quietest is for
 * KANNU_CALL_SEND_LOUD, in decibels below the loudest there is. Holds and waits as the above. */
KANNU_CALL_API
void kannu_call_engine_set_sending(KannuCallEngine* engine, KannuCallSending sending,
                                   int quietest);
/* Whether the newest sound of the microphone went out as it was. */
KANNU_CALL_API
int kannu_call_engine_is_sending(KannuCallEngine* engine);
/* Whether steady noise is taken out of the microphone's sound, as at first. Holds as the above. */
KANNU_CALL_API
void kannu_call_engine_set_noise_suppression(KannuCallEngine* engine, int on);
/* Plays a chime through the speaker, to this person alone: the echo canceller knows of it, and it
 * goes out on no link. It plays to its end when the last link closes meanwhile, and not at all
 * where no speaker is open. Two of a kind at once are one. Waits for nothing. */
KANNU_CALL_API
void kannu_call_engine_play_chime(KannuCallEngine* engine, KannuCallChime chime);

/* Each returns the description complete with this device's candidates, or with those found when
 * the gathering timeout ran out. A link of the same name is replaced. */
KANNU_CALL_API
KannuCallStatus kannu_call_engine_offer(KannuCallEngine* engine, const char* link, char** sdp,
                                        char** error);
KANNU_CALL_API
KannuCallStatus kannu_call_engine_answer(KannuCallEngine* engine, const char* link,
                                         const char* offer, char** sdp, char** error);
KANNU_CALL_API
KannuCallStatus kannu_call_engine_accept(KannuCallEngine* engine, const char* link,
                                         const char* answer, char** error);
KANNU_CALL_API
void kannu_call_engine_close(KannuCallEngine* engine, const char* link);

/* Audio packets a link has sent and received, and the energy of the sound it has played, as
 * WebRTC's statistics count them. The energy stands still while it plays silence. */
KANNU_CALL_API
KannuCallStatus kannu_call_engine_audio_counters(KannuCallEngine* engine, const char* link,
                                                 uint64_t* sent, uint64_t* received,
                                                 double* played);
/* Which way a link goes now. */
KANNU_CALL_API
KannuCallStatus kannu_call_engine_route(KannuCallEngine* engine, const char* link,
                                        KannuCallRoute* route);

/* What tells whether the other device speaks and whether its microphone is closed. */
typedef struct {
    /* The sound packets that arrived since the link was opened, and a count of all that did, the
     * checks by which the two ends keep the link open included. */
    uint64_t sounds;
    uint64_t signs;
    /* How loud the newest sound played was, as its sender wrote it into the packet: decibels below
     * the loudest there is, 127 for silence. -1 before the first, and for a sender that writes
     * none. It stands still while no sound arrives. */
    int loudness;
} KannuCallSound;

KANNU_CALL_API
KannuCallStatus kannu_call_engine_sound(KannuCallEngine* engine, const char* link,
                                        KannuCallSound* sound);
/* The same of what this device sends, after echo cancellation and the rest. -1 while the
 * microphone is closed, and always with the silent audio device. */
KANNU_CALL_API
int kannu_call_engine_own_loudness(KannuCallEngine* engine);

/* For a link of this device to itself, whose own sound is stopped: what arrives on it is kept from
 * the person's first word on, and played to them once they paused. One link at a time. */
KANNU_CALL_API
KannuCallStatus kannu_call_engine_say_back(KannuCallEngine* engine, const char* link);
KANNU_CALL_API
KannuCallSayBack kannu_call_engine_say_back_state(KannuCallEngine* engine);

typedef enum {
    KANNU_CALL_MICROPHONE = 0,
    KANNU_CALL_SPEAKER = 1,
} KannuCallDeviceKind;

/* Names each microphone and speaker of the system through on_device before it returns, the
 * system's default left out. id is the sound system's own stable name for the device, name what
 * it calls it for people, both UTF-8 and valid only while the callback runs. Opens no device.
 * On Linux it fails when no sound server is there or it does not answer within 2 seconds, and so
 * does starting a call. */
KANNU_CALL_API
KannuCallStatus kannu_call_devices_list(void (*on_device)(void* context, KannuCallDeviceKind kind,
                                                          const char* id, const char* name),
                                        void* context, char** error);
/* The devices to record from and play through, by their ids, for the call that runs and for
 * later ones. A device is looked for each time the ids are set and each time a link opens it, so
 * they are set again whenever the devices were read, also when they are the same.
 * Null, empty and the id of a device that is not there or does not open are the system's default,
 * and with no device there none opens.
 * What did not open, the default included, is tried again once the devices or the ids have
 * changed. */
KANNU_CALL_API
void kannu_call_engine_set_devices(KannuCallEngine* engine, const char* microphone,
                                   const char* speaker);
/* The ids of the devices that record and play, empty for the system's default and null while none
 * does, as before the first link and where none opened. */
KANNU_CALL_API
void kannu_call_engine_devices(KannuCallEngine* engine, char** microphone, char** speaker);

/* Puts a screen's video track on every link, and on every link opened or answered until
 * kannu_call_engine_share_stop. */
KANNU_CALL_API
KannuCallStatus kannu_call_engine_share_start(KannuCallEngine* engine);
/* How much of a share goes out. A better picture costs this device more. */
typedef enum {
    KANNU_CALL_SHARE_NORMAL = 0,
    KANNU_CALL_SHARE_LIGHTER = 1,
    KANNU_CALL_SHARE_HIGHER = 2,
} KannuCallShareQuality;

/* What stays when the device or the connection cannot keep up: the picture rate, for which the
 * picture gets coarser and smaller, or its sharpness and size, for which pictures are left out. */
typedef enum {
    KANNU_CALL_SHARE_MOVEMENT = 0,
    KANNU_CALL_SHARE_SHARPNESS = 1,
} KannuCallSharePriority;

/* The most a quality sends on each link. */
typedef struct {
    uint32_t longest_side;
    uint32_t pictures_per_second;
    uint32_t bits_per_second;
} KannuCallShareLimits;

KANNU_CALL_API
KannuCallShareLimits kannu_call_share_limits(KannuCallShareQuality quality);
/* For the share that runs, on its links as they are, and for later ones. */
KANNU_CALL_API
void kannu_call_engine_set_share(KannuCallEngine* engine, KannuCallShareQuality quality,
                                 KannuCallSharePriority priority);

/* What goes out of a share on one link, as WebRTC's statistics count it, and the most that may,
 * as the link's sender was told, its longest_side left at 0. */
typedef struct {
    uint64_t pictures;
    uint32_t width;
    uint32_t height;
    /* What WebRTC plans to spend, within the limit and what the link carries. */
    uint32_t bits_per_second;
    KannuCallSharePriority priority;
    KannuCallShareLimits most;
    /* Not 0 when the sender was told to send no fewer pictures on a busy computer. */
    int keeps_rate;
} KannuCallShareCounters;

KANNU_CALL_API
KannuCallStatus kannu_call_engine_share_counters(KannuCallEngine* engine, const char* link,
                                                 KannuCallShareCounters* counters);
/* Sends a picture of the share, with its sides made even and as large as the quality allows,
 * and again while no newer one comes: every 100 ms for 3 seconds, then at the refresh interval.
 * Dropped while nothing is shared. */
KANNU_CALL_API
void kannu_call_engine_share_picture(KannuCallEngine* engine, const KannuCallPicture* picture);
KANNU_CALL_API
void kannu_call_engine_share_stop(KannuCallEngine* engine);
/* While a link is watched, on_picture receives its pictures, the newest one at once. */
KANNU_CALL_API
void kannu_call_engine_watch_screen(KannuCallEngine* engine, const char* link, int watching);

/* The desktop's own screen picker and capture: xdg-desktop-portal's ScreenCast, offering a
 * screen or a window, with the pointer drawn in, its pictures through PipeWire. */
typedef struct KannuCallPortal KannuCallPortal;

/* on_picture runs on PipeWire's thread, its picture valid only while it runs. on_end runs once,
 * on the portal's thread, when the capture ends by itself. Neither may call the portal. */
KANNU_CALL_API
KannuCallPortal* kannu_call_portal_new(void (*on_picture)(void* context,
                                                          const KannuCallPicture* picture),
                                       void (*on_end)(void* context), void* context);
/* Brings up the picker and blocks until the person has chosen, or closed it:
 * KANNU_CALL_NOTHING_PICKED, or KANNU_CALL_NO_SCREEN with error set. A capture that runs is
 * stopped first. */
KANNU_CALL_API
KannuCallStatus kannu_call_portal_start(KannuCallPortal* portal, char** error);
/* The most pictures a second to capture, 30 until set, for the capture that runs and for later
 * ones. */
KANNU_CALL_API
void kannu_call_portal_set_rate(KannuCallPortal* portal, uint32_t pictures_per_second);
/* Ends the capture and closes the portal's session. No callback runs after it returns. A start that
 * waits for the person on another thread returns KANNU_CALL_NOTHING_PICKED. */
KANNU_CALL_API
void kannu_call_portal_stop(KannuCallPortal* portal);
KANNU_CALL_API
void kannu_call_portal_free(KannuCallPortal* portal);

#ifdef __cplusplus
}
#endif

#endif
