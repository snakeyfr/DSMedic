// DS Medic - headless melonDS harness for the emulator integration tests.
//
// Boots a real .nds file (FreeBIOS, generated firmware, direct boot) with an
// SD card that is synced to a host folder, drives it with a small script and
// saves screenshots. The ROM prints the name of every screen it draws on the
// no$gba debug port ("DMSNAP:<name>"), so scripts can wait for screens the
// same way the simulator scripts do.
//
//   emu_harness ROM.nds OUTDIR [--sd DIR | --sd-image FILE] [--script FILE]
//                              [--sd-size MB] [--max-frames N] [--no-jit] [--log-all]
//                              [--net PORT | --net6 PORT]
//                              [--dsi | --nand FILE] [--dsi-files DIR] [--sd-slot]
//                              [--cut-nand-write N] [--boot-nand]
//
// The console is a DS Lite. --dsi makes it a DSi in DSi mode, --nand FILE a DSi
// with this NAND (encrypted, with the no$gba footer; it is written to). It
// starts with melonDS's free boot ROMs, so no file of a real console is
// needed. --dsi-files DIR uses biosdsi9.bin, biosdsi7.bin and firmware.bin of
// your own DSi instead. --cut-nand-write N: the power fails right before the
// Nth sector is written to the NAND. --boot-nand (with --dsi-files): the ROM is
// only a game card in the slot; the console starts with what is in its NAND, to
// see if its own menu still comes up after a repair.
//
// --sd DIR uses a fresh FAT image (--sd-size MB, default 64) synced with the
// folder DIR; --sd-image FILE uses an existing card image as it is (it is
// written to). It is the card of a flashcart (DLDI), or with --sd-slot the one
// in the DSi's own SD slot.
//
// --net PORT gives melonDS's access point a network (DHCP, DNS and TCP by
// libslirp). Nothing leaves this PC: every name leads here, and every TCP
// connection to PORT, whatever address and port the DS asked for. Without it
// the DS can join the access point but gets no address. --net6 is more like
// the network at home: its router takes half a second for each step of giving
// the DS an address, and it has IPv6 too, so the DS also gives itself an IPv6
// address, a few seconds later.
//
// Script commands (one per line, '#' comments):
//   wait N                 run N frames
//   press KEYS [N]         hold KEYS (A+B, START, ...) for N frames (default 4)
//   tap X Y [N]            touch the bottom screen for N frames (default 4)
//   drag X0 Y0 X1 Y1 N     stylus stroke over N frames
//   scribble               zig-zag over the whole touch screen (450 frames)
//   until NAME             run until the ROM has drawn screen NAME since the
//                          last input action; a trailing '*' matches a prefix
//   limit N                frame limit for the following 'until' commands
//   lid close|open         close or open the hinge
//   mic LEVEL              microphone input: 440 Hz sine, LEVEL = amplitude
//                          in 16-bit sample units (0 = silence)
//   battery N              DSi: the battery's code (15, 11, 7, 3, 1 or 0); DS: 0 = low, 1 = fine
//   charger on|off         DSi: plug it in or pull it out
//   power [N]              DSi: hold the POWER button for N frames (default 10)
//   shot NAME              save both screens to OUTDIR/NNN_NAME.png
//   quit                   stop; the SD folder is synced and the run ends
//
// Exit codes: 0 ok (quit, end of script, or the console was turned off, was
// restarted or lost its power), 2 usage, 3 ROM/SD load failure, 4 timeout in 'until',
// 5 emulation stopped unexpectedly, 6 frame limit reached.
// SPDX-License-Identifier: MIT

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
#include <zlib.h>

#include "Args.h"
#include "DSi.h"
#include "DSi_I2C.h"
#include "FreeBIOS.h"
#include "GPU.h"
#include "NDS.h"
#include "NDSCart.h"
#include "Platform.h"
#include "RTC.h"
#include "SPI.h"
#include "net/Net_Slirp.h"
#include <libslirp.h>

namespace fs = std::filesystem;
using namespace melonDS;

// ---------------------------------------------------------------------------
// harness state

static FILE *g_log;                 // OUTDIR/emulator.log
static bool g_log_all;              // also echo emulator messages to stderr
static std::vector<std::string> g_snaps; // every screen name, in order
static size_t g_snap_mark;          // first snapshot after the last input
static bool g_stopped;
static bool g_restart; // the console restarts itself: DS Medic was left, or the POWER button was tapped
static Platform::StopReason g_stop_reason = Platform::StopReason::Unknown;
static int g_mic_level;
static double g_mic_phase;
static Platform::FileHandle *g_nand; // the DSi's NAND
static long g_nand_writes;           // sectors written to it
static long g_cut_at;                // the power fails before this one
static bool g_power_cut;             // it did: nothing is written any more, neither to the NAND nor to the card

static void snap_seen(const char *name)
{
    g_snaps.emplace_back(name);
    if (g_log_all)
        fprintf(stderr, "[screen] %s\n", name);
}

// ---------------------------------------------------------------------------
// --net: what is behind melonDS's access point

static std::unique_ptr<Net_Slirp> g_net;
struct NetPacket
{
    long due; // frame
    std::vector<u8> data;
};
static std::deque<NetPacket> g_net_in; // for the DS
static int g_net_port;
static bool g_net6;
static long g_frame;

// Net_Slirp.cpp and libslirp are compiled to call these three instead of
// slirp_new, getaddrinfo and connect.
extern "C" Slirp *harness_slirp_new(const SlirpConfig *cfg, const SlirpCb *cb, void *opaque)
{
    SlirpConfig c = *cfg;
    if (g_net6)
    {
        c.in6_enabled = true;
        c.vprefix_len = 64;
        inet_pton(AF_INET6, "fd00::", &c.vprefix_addr6);
        inet_pton(AF_INET6, "fd00::2", &c.vhost6);
        inet_pton(AF_INET6, "fd00::3", &c.vnameserver6);
    }
    return slirp_new(&c, cb, opaque);
}

extern "C" int harness_getaddrinfo(const char *, const char *, const struct addrinfo *, struct addrinfo **res)
{
    static struct sockaddr_in here;
    static struct addrinfo info;
    here.sin_family = AF_INET;
    here.sin_addr.s_addr = htonl(0x0A400001); // the gateway, which is this PC
    info.ai_family = AF_INET;
    info.ai_addr = reinterpret_cast<struct sockaddr *>(&here);
    info.ai_addrlen = sizeof(here);
    *res = &info;
    return 0;
}

extern "C" int harness_connect(int fd, const struct sockaddr *, socklen_t)
{
    struct sockaddr_in here = {};
    here.sin_family = AF_INET;
    here.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    here.sin_port = htons((u16)g_net_port);
    return connect(fd, reinterpret_cast<struct sockaddr *>(&here), sizeof(here));
}

static void net_in(const u8 *data, int len)
{
    NetPacket p{ g_frame, { data, data + len } };
    if (p.data[0] == 0x33 && p.data[1] == 0x33) // for everyone, in IPv6: melonDS's access point only knows FF:FF:...
        std::fill_n(p.data.begin(), 6, 0xFF);
    // IPv4, UDP, from port 67: the router hands out an address
    if (g_net6 && len > 0x24 && data[0x0C] == 8 && data[0x0D] == 0 && data[0x17] == 17 && data[0x23] == 67)
        p.due += 30;
    g_net_in.push_back(std::move(p));
}

static void net_start(int port, bool net6)
{
    g_net_port = port;
    g_net6 = net6;
    g_net = std::make_unique<Net_Slirp>(net_in);
}

// ---------------------------------------------------------------------------
// melonDS platform layer

namespace melonDS::Platform
{

void SignalStop(StopReason reason, void *)
{
    g_stopped = true;
    g_stop_reason = reason;
}

std::string GetLocalFilePath(const std::string &filename)
{
    return filename;
}

static FILE *as_file(FileHandle *f)
{
    return reinterpret_cast<FILE *>(f);
}

FileHandle *OpenFile(const std::string &path, FileMode mode)
{
    if ((mode & (FileMode::ReadWrite | FileMode::Append)) == FileMode::None)
        return nullptr;
    bool exists = fs::exists(fs::u8path(path));
    std::string m;
    if (mode & FileMode::Append)
        m = "a";
    else if (!(mode & FileMode::Write))
        m = "r";
    else if (mode & FileMode::NoCreate)
    {
        if (!exists)
            return nullptr;
        m = "r";
    }
    else if ((mode & FileMode::Preserve) && exists)
        m = "r";
    else
        m = "w";
    if ((mode & FileMode::Write) && m == "r")
        m += '+'; // read-write without truncating
    else if ((mode & FileMode::ReadWrite) == FileMode::ReadWrite)
        m += '+';
    if (!(mode & FileMode::Text))
        m += 'b';
    return reinterpret_cast<FileHandle *>(fopen(path.c_str(), m.c_str()));
}

FileHandle *OpenLocalFile(const std::string &path, FileMode mode)
{
    return OpenFile(path, mode);
}

bool FileExists(const std::string &name)
{
    std::error_code ec;
    return fs::is_regular_file(fs::u8path(name), ec);
}

bool LocalFileExists(const std::string &name)
{
    return FileExists(name);
}

bool CheckFileWritable(const std::string &filepath)
{
    if (FileExists(filepath))
        return access(filepath.c_str(), W_OK) == 0;
    fs::path dir = fs::u8path(filepath).parent_path();
    return access(dir.empty() ? "." : dir.c_str(), W_OK) == 0;
}

bool CheckLocalFileWritable(const std::string &filepath)
{
    return CheckFileWritable(filepath);
}

bool CloseFile(FileHandle *file)
{
    return fclose(as_file(file)) == 0;
}

bool IsEndOfFile(FileHandle *file)
{
    return feof(as_file(file)) != 0;
}

bool FileReadLine(char *str, int count, FileHandle *file)
{
    return fgets(str, count, as_file(file)) != nullptr;
}

u64 FilePosition(FileHandle *file)
{
    return (u64)ftello(as_file(file));
}

bool FileSeek(FileHandle *file, s64 offset, FileSeekOrigin origin)
{
    int w = origin == FileSeekOrigin::Start ? SEEK_SET : origin == FileSeekOrigin::Current ? SEEK_CUR : SEEK_END;
    return fseeko(as_file(file), (off_t)offset, w) == 0;
}

void FileRewind(FileHandle *file)
{
    rewind(as_file(file));
}

u64 FileRead(void *data, u64 size, u64 count, FileHandle *file)
{
    return fread(data, size, count, as_file(file));
}

bool FileFlush(FileHandle *file)
{
    return fflush(as_file(file)) == 0;
}

u64 FileWrite(const void *data, u64 size, u64 count, FileHandle *file)
{
    if (file == g_nand && ++g_nand_writes == g_cut_at)
        g_power_cut = g_stopped = true;
    if (g_power_cut)
        return count;
    return fwrite(data, size, count, as_file(file));
}

u64 FileWriteFormatted(FileHandle *file, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vfprintf(as_file(file), fmt, ap);
    va_end(ap);
    return n < 0 ? 0 : (u64)n;
}

u64 FileLength(FileHandle *file)
{
    FILE *f = as_file(file);
    off_t pos = ftello(f);
    fseeko(f, 0, SEEK_END);
    off_t len = ftello(f);
    fseeko(f, pos, SEEK_SET);
    return (u64)len;
}

void Log(LogLevel level, const char *fmt, ...)
{
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    // screen names from the ROM's debug port
    for (char *p = strstr(buf, "DMSNAP:"); p; p = strstr(p, "DMSNAP:"))
    {
        p += 7;
        char *e = p + strcspn(p, "\r\n");
        std::string name(p, e);
        snap_seen(name.c_str());
        p = e;
    }
    if (strncmp(buf, "BPTWL: soft-reset", 17) == 0)
        g_restart = g_stopped = true;
    if (g_log)
        fputs(buf, g_log);
    if (g_log_all || level == LogLevel::Error)
        fputs(buf, stderr);
}

struct Thread
{
    std::thread t;
};

Thread *Thread_Create(std::function<void()> func)
{
    return new Thread{ std::thread(std::move(func)) };
}

void Thread_Free(Thread *thread)
{
    if (thread->t.joinable())
        thread->t.detach();
    delete thread;
}

void Thread_Wait(Thread *thread)
{
    if (thread->t.joinable())
        thread->t.join();
}

struct Semaphore
{
    std::mutex m;
    std::condition_variable cv;
    int count = 0;
};

Semaphore *Semaphore_Create()
{
    return new Semaphore;
}

void Semaphore_Free(Semaphore *sema)
{
    delete sema;
}

void Semaphore_Reset(Semaphore *sema)
{
    std::lock_guard<std::mutex> l(sema->m);
    sema->count = 0;
}

void Semaphore_Wait(Semaphore *sema)
{
    std::unique_lock<std::mutex> l(sema->m);
    sema->cv.wait(l, [sema] { return sema->count > 0; });
    sema->count--;
}

bool Semaphore_TryWait(Semaphore *sema, int timeout_ms)
{
    std::unique_lock<std::mutex> l(sema->m);
    if (timeout_ms > 0 &&
        !sema->cv.wait_for(l, std::chrono::milliseconds(timeout_ms), [sema] { return sema->count > 0; }))
        return false;
    if (sema->count <= 0)
        return false;
    sema->count--;
    return true;
}

void Semaphore_Post(Semaphore *sema, int count)
{
    {
        std::lock_guard<std::mutex> l(sema->m);
        sema->count += count;
    }
    sema->cv.notify_all();
}

struct Mutex
{
    std::mutex m;
};

Mutex *Mutex_Create()
{
    return new Mutex;
}

void Mutex_Free(Mutex *mutex)
{
    delete mutex;
}

void Mutex_Lock(Mutex *mutex)
{
    mutex->m.lock();
}

void Mutex_Unlock(Mutex *mutex)
{
    mutex->m.unlock();
}

bool Mutex_TryLock(Mutex *mutex)
{
    return mutex->m.try_lock();
}

static const auto g_t0 = std::chrono::steady_clock::now();

void Sleep(u64 usecs)
{
    std::this_thread::sleep_for(std::chrono::microseconds(usecs));
}

u64 GetMSCount()
{
    return (u64)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - g_t0).count();
}

u64 GetUSCount()
{
    return (u64)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - g_t0).count();
}

void WriteNDSSave(const u8 *, u32, u32, u32, void *) {}
void WriteGBASave(const u8 *, u32, u32, u32, void *) {}
void WriteFirmware(const Firmware &, u32, u32, void *) {}
void WriteDateTime(int, int, int, int, int, int, void *) {}

// local multiplayer: nobody else is out there
void MP_Begin(void *) {}
void MP_End(void *) {}
int MP_SendPacket(u8 *, int len, u64, void *) { return len; }
int MP_RecvPacket(u8 *, u64 *, void *) { return 0; }
int MP_SendCmd(u8 *, int len, u64, void *) { return len; }
int MP_SendReply(u8 *, int len, u64, u16, void *) { return len; }
int MP_SendAck(u8 *, int len, u64, void *) { return len; }
int MP_RecvHostPacket(u8 *, u64 *, void *) { return 0; }
u16 MP_RecvReplies(u8 *, u64, u16, void *) { return 0; }

int Net_SendPacket(u8 *data, int len, void *)
{
    if (len > 0x0D && data[0x0C] == 0x86 && data[0x0D] == 0xDD)
        fprintf(stderr, "[net] IPv6 from the DS\n"); // run_online.py looks for it
    return g_net ? g_net->SendPacket(data, len) : len;
}

int Net_RecvPacket(u8 *data, void *)
{
    if (!g_net)
        return 0;
    g_net->RecvCheck();
    auto p = std::find_if(g_net_in.begin(), g_net_in.end(), [](const NetPacket &x) { return x.due <= g_frame; });
    if (p == g_net_in.end())
        return 0;
    int len = (int)p->data.size();
    memcpy(data, p->data.data(), p->data.size());
    g_net_in.erase(p);
    return len;
}

void Camera_Start(int, void *) {}
void Camera_Stop(int, void *) {}

void Camera_CaptureFrame(int num, u32 *frame, int width, int height, bool yuv, void *)
{
    // a plain mid-grey picture with a little gradient
    for (int y = 0; y < height; y++)
        for (int x = 0; x < (yuv ? width / 2 : width); x++)
        {
            u32 l = (u32)(96 + (x + y + num * 16) % 64);
            frame[y * (yuv ? width / 2 : width) + x] = yuv ? (l | (128u << 8) | (l << 16) | (128u << 24))
                                                           : (0xFF000000u | (l << 16) | (l << 8) | l);
        }
}

void Mic_Start(void *) {}
void Mic_Stop(void *) {}

int Mic_ReadInput(s16 *data, int maxlength, void *)
{
    // 440 Hz sine at 47.6 kHz
    double amp = g_mic_level > 32767 ? 32767.0 : (double)g_mic_level;
    for (int i = 0; i < maxlength; i++)
    {
        data[i] = (s16)(amp * std::sin(g_mic_phase));
        g_mic_phase += 2.0 * M_PI * 440.0 / 47600.0;
        if (g_mic_phase > 2.0 * M_PI)
            g_mic_phase -= 2.0 * M_PI;
    }
    return maxlength;
}

AACDecoder *AAC_Init()
{
    return nullptr;
}

void AAC_DeInit(AACDecoder *) {}

bool AAC_Configure(AACDecoder *, int, int)
{
    return false;
}

bool AAC_DecodeFrame(AACDecoder *, const void *, int, void *, int)
{
    return false;
}

bool Addon_KeyDown(KeyType, void *)
{
    return false;
}

void Addon_RumbleStart(u32, void *) {}
void Addon_RumbleStop(void *) {}

float Addon_MotionQuery(MotionQueryType, void *)
{
    return 0.0f;
}

DynamicLibrary *DynamicLibrary_Load(const char *)
{
    return nullptr;
}

void DynamicLibrary_Unload(DynamicLibrary *) {}

void *DynamicLibrary_LoadFunction(DynamicLibrary *, const char *)
{
    return nullptr;
}

} // namespace melonDS::Platform

// ---------------------------------------------------------------------------
// screenshots

enum
{
    SCR_W = 256,
    SCR_H = 192,
    GAP = 6
};

static void png_chunk(FILE *f, const char *type, const unsigned char *data, uint32_t len)
{
    unsigned char hdr[8] = { (unsigned char)(len >> 24), (unsigned char)(len >> 16), (unsigned char)(len >> 8),
                             (unsigned char)len,         (unsigned char)type[0],    (unsigned char)type[1],
                             (unsigned char)type[2],     (unsigned char)type[3] };
    fwrite(hdr, 1, 8, f);
    if (len)
        fwrite(data, 1, len, f);
    uLong crc = crc32(0, hdr + 4, 4);
    if (len)
        crc = crc32(crc, data, len);
    unsigned char c[4] = { (unsigned char)(crc >> 24), (unsigned char)(crc >> 16), (unsigned char)(crc >> 8),
                           (unsigned char)crc };
    fwrite(c, 1, 4, f);
}

static bool write_png(const std::string &path, int w, int h, const std::vector<unsigned char> &rgb)
{
    std::vector<unsigned char> raw;
    raw.reserve((size_t)(w * 3 + 1) * h);
    for (int y = 0; y < h; y++)
    {
        raw.push_back(0);
        raw.insert(raw.end(), rgb.begin() + (size_t)y * w * 3, rgb.begin() + (size_t)(y + 1) * w * 3);
    }
    uLongf zlen = compressBound(raw.size());
    std::vector<unsigned char> z(zlen);
    if (compress2(z.data(), &zlen, raw.data(), raw.size(), 9) != Z_OK)
        return false;
    FILE *f = fopen(path.c_str(), "wb");
    if (!f)
        return false;
    static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    fwrite(sig, 1, 8, f);
    unsigned char ihdr[13] = { (unsigned char)(w >> 24), (unsigned char)(w >> 16), (unsigned char)(w >> 8),
                               (unsigned char)w,         (unsigned char)(h >> 24), (unsigned char)(h >> 16),
                               (unsigned char)(h >> 8),  (unsigned char)h,         8, 2, 0, 0, 0 };
    png_chunk(f, "IHDR", ihdr, 13);
    png_chunk(f, "IDAT", z.data(), (uint32_t)zlen);
    png_chunk(f, "IEND", nullptr, 0);
    return fclose(f) == 0;
}

// Copies the front buffers (0xAARRGGBB, top then bottom) into rgb.
static bool grab_screens(NDS &nds, std::vector<unsigned char> &rgb)
{
    void *top = nullptr, *bot = nullptr;
    if (!nds.GPU.GetFramebuffers(&top, &bot) || !top || !bot)
        return false;
    int h = SCR_H * 2 + GAP;
    rgb.assign((size_t)SCR_W * h * 3, 0x30);
    for (int s = 0; s < 2; s++)
    {
        const u32 *src = static_cast<const u32 *>(s ? bot : top);
        int y0 = s ? SCR_H + GAP : 0;
        for (int y = 0; y < SCR_H; y++)
            for (int x = 0; x < SCR_W; x++)
            {
                u32 c = src[y * SCR_W + x];
                unsigned char *p = &rgb[((size_t)(y0 + y) * SCR_W + x) * 3];
                p[0] = (unsigned char)(c >> 16);
                p[1] = (unsigned char)(c >> 8);
                p[2] = (unsigned char)c;
            }
    }
    return true;
}

// ---------------------------------------------------------------------------
// script

struct Line
{
    int no;
    std::string cmd;
    std::vector<std::string> a;
};

static std::vector<Line> load_script(const std::string &path)
{
    std::vector<Line> out;
    FILE *f = fopen(path.c_str(), "r");
    if (!f)
    {
        fprintf(stderr, "cannot open script %s\n", path.c_str());
        exit(2);
    }
    char buf[512];
    int no = 0;
    while (fgets(buf, sizeof(buf), f))
    {
        no++;
        char *h = strchr(buf, '#');
        if (h)
            *h = '\0';
        Line l;
        l.no = no;
        for (char *t = strtok(buf, " \t\r\n"); t; t = strtok(nullptr, " \t\r\n"))
        {
            if (l.cmd.empty())
                l.cmd = t;
            else
                l.a.emplace_back(t);
        }
        if (!l.cmd.empty())
            out.push_back(l);
    }
    fclose(f);
    return out;
}

// melonDS key mask bits (active low): A B SELECT START RIGHT LEFT UP DOWN R L X Y
static u32 parse_keys(const std::string &s)
{
    static const char *names[12] = { "A", "B", "SELECT", "START", "RIGHT", "LEFT", "UP", "DOWN", "R", "L", "X", "Y" };
    u32 k = 0;
    size_t i = 0;
    while (i <= s.size())
    {
        size_t j = s.find('+', i);
        if (j == std::string::npos)
            j = s.size();
        std::string t = s.substr(i, j - i);
        bool found = false;
        for (int b = 0; b < 12; b++)
            if (t == names[b])
            {
                k |= 1u << b;
                found = true;
            }
        if (!found)
        {
            fprintf(stderr, "unknown key '%s'\n", t.c_str());
            exit(2);
        }
        i = j + 1;
    }
    return k;
}

static bool name_match(const std::string &pattern, const std::string &name)
{
    if (!pattern.empty() && pattern.back() == '*')
        return name.compare(0, pattern.size() - 1, pattern, 0, pattern.size() - 1) == 0;
    return name == pattern;
}

struct Options
{
    std::string rom, out, sd, sd_image, script;
    u64 sd_mb = 64;
    long max_frames = 400000;
    bool jit = true;
    bool fw_bad_copy = false;   // settings copy B damaged (its CRC no longer matches)
    bool fw_bad_copies = false; // both settings copies damaged
    std::string save_fw;        // the firmware chip's contents at the end go to this file
    bool rtc_reset = false;   // the clock lost power: 2000-01-01 00:00, 12-hour mode
    bool rtc_low = false;     // its power was only low: the date is still there
    int net_port = 0;
    bool net6 = false;
    bool dsi = false;      // a DSi in DSi mode
    std::string nand;      // its NAND
    std::string dsi_files; // boot ROMs and firmware of a real one
    bool sd_slot = false;  // the card is in the console, not in a flashcart
    bool boot_nand = false; // it starts from its NAND, not with the ROM
};

static void usage()
{
    fprintf(stderr,
            "usage: emu_harness ROM.nds OUTDIR [--sd DIR | --sd-image FILE] [--script FILE]\n"
            "                   [--sd-size MB] [--max-frames N] [--no-jit] [--log-all]\n"
            "                   [--fw-bad-copy] [--rtc-reset | --rtc-low] [--net PORT | --net6 PORT]\n"
            "                   [--dsi | --nand FILE] [--dsi-files DIR] [--sd-slot] [--cut-nand-write N]\n"
            "                   [--boot-nand] [--fw-bad-copies] [--save-firmware FILE]\n");
    exit(2);
}

static Options parse_args(int argc, char **argv)
{
    Options o;
    std::vector<std::string> pos;
    for (int i = 1; i < argc; i++)
    {
        std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc)
                usage();
            return argv[++i];
        };
        if (a == "--sd")
            o.sd = next();
        else if (a == "--sd-image")
            o.sd_image = next();
        else if (a == "--script")
            o.script = next();
        else if (a == "--sd-size")
            o.sd_mb = std::stoull(next());
        else if (a == "--max-frames")
            o.max_frames = std::stol(next());
        else if (a == "--no-jit")
            o.jit = false;
        else if (a == "--log-all")
            g_log_all = true;
        else if (a == "--fw-bad-copy")
            o.fw_bad_copy = true;
        else if (a == "--fw-bad-copies")
            o.fw_bad_copy = o.fw_bad_copies = true;
        else if (a == "--save-firmware")
            o.save_fw = next();
        else if (a == "--rtc-reset")
            o.rtc_reset = true;
        else if (a == "--rtc-low")
            o.rtc_low = true;
        else if (a == "--net" || a == "--net6")
        {
            o.net6 = a == "--net6";
            o.net_port = std::stoi(next());
        }
        else if (a == "--dsi")
            o.dsi = true;
        else if (a == "--nand")
        {
            o.dsi = true;
            o.nand = next();
        }
        else if (a == "--dsi-files")
            o.dsi_files = next();
        else if (a == "--sd-slot")
            o.sd_slot = true;
        else if (a == "--boot-nand")
            o.boot_nand = true;
        else if (a == "--cut-nand-write")
            g_cut_at = std::stol(next());
        else if (a.size() > 1 && a[0] == '-')
            usage();
        else
            pos.push_back(a);
    }
    if (pos.size() != 2 || (!o.sd.empty() && !o.sd_image.empty()) || (!o.dsi && (o.sd_slot || !o.dsi_files.empty())) ||
        (o.boot_nand && (o.nand.empty() || o.dsi_files.empty())))
        usage();
    o.rom = pos[0];
    o.out = pos[1];
    return o;
}

class Runner
{
public:
    Runner(NDS &nds, const Options &o) : nds(nds), o(o) {}

    // Runs the script; returns the exit code.
    int run(const std::vector<Line> &lines)
    {
        for (const Line &l : lines)
        {
            int rc = step(l);
            if (rc >= 0)
                return rc;
        }
        return finish(0, "end of script");
    }

    long frames = 0;

private:
    NDS &nds;
    const Options &o;
    long until_limit = 30000;
    int shot_no = 0;
    u32 held = 0;
    bool power_held = false; // the POWER button of a DSi

    DSi_BPTWL *bptwl()
    {
        return static_cast<DSi &>(nds).I2C.GetBPTWL();
    }

    int finish(int rc, const std::string &why)
    {
        shot(rc == 0 ? "final" : "aborted");
        FILE *f = fopen((o.out + "/result.txt").c_str(), "w");
        if (f)
        {
            fprintf(f, "rc=%d\nframes=%ld\nreason=%s\nlast_screen=%s\nnand_writes=%ld\n", rc, frames, why.c_str(),
                    g_snaps.empty() ? "-" : g_snaps.back().c_str(), g_nand_writes);
            fclose(f);
        }
        fprintf(stderr, "%s: %s after %ld frames (last screen: %s)\n", rc ? "FAIL" : "done", why.c_str(), frames,
                g_snaps.empty() ? "-" : g_snaps.back().c_str());
        return rc;
    }

    // One emulated frame with the current input. Returns false when the
    // emulation stopped.
    bool frame()
    {
        if (g_stopped || !nds.IsRunning())
            return false;
        nds.SetKeyMask(0xFFF & ~held);
        if (power_held)
            bptwl()->SetPowerButtonHeld((double)frames / 60);
        nds.RunFrame();
        g_frame = ++frames;
        return !g_stopped;
    }

    int run_frames(long n)
    {
        for (long i = 0; i < n; i++)
        {
            if (!frame())
                return stopped();
            if (frames >= o.max_frames)
                return finish(6, "frame limit reached");
        }
        return -1;
    }

    int stopped()
    {
        if (g_power_cut)
        {
            g_power_cut = false; // from here on the files of this run are written
            return finish(0, "power cut");
        }
        if (g_restart)
            return finish(0, "console restarted");
        if (g_stop_reason == Platform::StopReason::PowerOff)
            return finish(0, "console powered off");
        return finish(5, "emulation stopped (reason " + std::to_string((int)g_stop_reason) + ")");
    }

    void shot(const std::string &name)
    {
        std::vector<unsigned char> rgb;
        if (!grab_screens(nds, rgb))
            return;
        char fn[32];
        snprintf(fn, sizeof(fn), "%03d_", shot_no++);
        std::string base = fn;
        for (char c : name)
            base += (c == ' ' || c == '/' || c == '&' || c == '(' || c == ')') ? '_' : c;
        base += ".png";
        write_png(o.out + "/" + base, SCR_W, SCR_H * 2 + GAP, rgb);
        FILE *f = fopen((o.out + "/screens.txt").c_str(), "a");
        if (f)
        {
            fprintf(f, "%s\n", base.c_str());
            fclose(f);
        }
    }

    int step(const Line &l)
    {
        auto arg = [&](size_t i, long def) -> long { return i < l.a.size() ? std::stol(l.a[i]) : def; };
        const std::string &c = l.cmd;
        if (c == "press" || c == "tap" || c == "drag" || c == "scribble")
            g_snap_mark = g_snaps.size();
        if (c == "wait")
            return run_frames(arg(0, 1));
        if (c == "press")
        {
            if (l.a.empty())
                return finish(2, "press without keys (line " + std::to_string(l.no) + ")");
            held = parse_keys(l.a[0]);
            int rc = run_frames(arg(1, 4));
            held = 0;
            return rc >= 0 ? rc : run_frames(4);
        }
        if (c == "tap")
        {
            nds.TouchScreen((u16)arg(0, 128), (u16)arg(1, 96));
            int rc = run_frames(arg(2, 4));
            nds.ReleaseScreen();
            return rc >= 0 ? rc : run_frames(4);
        }
        if (c == "drag")
        {
            long x0 = arg(0, 0), y0 = arg(1, 0), x1 = arg(2, 0), y1 = arg(3, 0), n = std::max(1L, arg(4, 30));
            for (long i = 0; i <= n; i++)
            {
                nds.TouchScreen((u16)(x0 + (x1 - x0) * i / n), (u16)(y0 + (y1 - y0) * i / n));
                int rc = run_frames(1);
                if (rc >= 0)
                    return rc;
            }
            nds.ReleaseScreen();
            return run_frames(4);
        }
        if (c == "scribble")
        {
            // same path as the simulator: rows 8 px apart, 15 px steps
            for (int f = 0; f < 25 * 18; f++)
            {
                int row = f / 18, col = f % 18;
                int x = (row & 1) ? 253 - col * 15 : 2 + col * 15;
                int y = std::min(2 + row * 8, SCR_H - 2);
                nds.TouchScreen((u16)x, (u16)y);
                int rc = run_frames(1);
                if (rc >= 0)
                    return rc;
            }
            nds.ReleaseScreen();
            return run_frames(4);
        }
        if (c == "until")
        {
            std::string want;
            for (size_t i = 0; i < l.a.size(); i++)
                want += (i ? " " : "") + l.a[i];
            for (long n = 0;; n++)
            {
                for (size_t i = g_snap_mark; i < g_snaps.size(); i++)
                    if (name_match(want, g_snaps[i]))
                        return run_frames(4); // let the screen settle and pass wait_release()
                if (n >= until_limit)
                    return finish(4, "timeout waiting for screen '" + want + "'");
                int rc = run_frames(1);
                if (rc >= 0)
                    return rc;
            }
        }
        if (c == "limit")
        {
            until_limit = arg(0, 30000);
            return -1;
        }
        if (c == "lid")
        {
            nds.SetLidClosed(!l.a.empty() && l.a[0] == "close");
            return -1;
        }
        if (c == "mic")
        {
            g_mic_level = (int)arg(0, 0);
            return -1;
        }
        if (c == "battery") // DSi: 0-15 as the power chip gives it, DS: 0 = low, 1 = fine
        {
            if (o.dsi)
                bptwl()->SetBatteryLevel((u8)arg(0, 15));
            else
                nds.SPI.GetPowerMan()->SetBatteryLevelOkay(arg(0, 1) != 0);
            return -1;
        }
        if ((c == "charger" || c == "power") && !o.dsi)
            return finish(2, "'" + c + "' needs a DSi (line " + std::to_string(l.no) + ")");
        if (c == "charger")
        {
            bptwl()->SetBatteryCharging(!l.a.empty() && l.a[0] == "on");
            return -1;
        }
        if (c == "power") // the POWER button, held for N frames
        {
            power_held = true;
            int rc = run_frames(arg(0, 10));
            power_held = false;
            if (rc >= 0)
                return rc;
            bptwl()->SetPowerButtonReleased((double)frames / 60);
            return run_frames(1);
        }
        if (c == "shot")
        {
            shot(l.a.empty() ? "shot" : l.a[0]);
            return -1;
        }
        if (c == "quit")
            return finish(0, "quit");
        return finish(2, "unknown command '" + c + "' (line " + std::to_string(l.no) + ")");
    }
};

static std::vector<u8> load_file(const std::string &path)
{
    FILE *f = fopen(path.c_str(), "rb");
    std::vector<u8> d;
    if (f)
    {
        fseek(f, 0, SEEK_END);
        d.resize((size_t)ftell(f));
        fseek(f, 0, SEEK_SET);
        d.resize(fread(d.data(), 1, d.size(), f));
        fclose(f);
    }
    if (d.empty())
    {
        fprintf(stderr, "cannot read %s\n", path.c_str());
        exit(3);
    }
    return d;
}

static std::unique_ptr<DSiBIOSImage> load_dsi_rom(const std::string &path)
{
    std::vector<u8> d = load_file(path);
    auto bios = std::make_unique<DSiBIOSImage>();
    memcpy(bios->data(), d.data(), std::min(d.size(), bios->size()));
    return bios;
}

// melonDS's free DSi boot ROM, plus the function that the NAND needs (bios_sha1.c).
static std::unique_ptr<DSiBIOSImage> free_dsi_rom7()
{
    static const u8 code[] =
#include "bios_sha1.h"
        ;
    const u32 at = 0x2100, back = 0x10; // where the code goes; in it, the word for the way back
    auto bios = std::make_unique<DSiBIOSImage>(FreeBIOSGetTwlArm7());
    u8 *b = bios->data();
    // the ROM's list of functions follows "ldr pc, [pc, r12, lsl #2]" and a nop
    static const u8 jump[] = { 0x0C, 0xF1, 0x9F, 0xE7, 0x00, 0x00, 0xA0, 0xE1 };
    u8 *list = std::search(b, b + at, jump, jump + sizeof(jump)) + sizeof(jump);
    bool room = std::all_of(b + at, b + at + sizeof(code), [](u8 x) { return x == 0; });
    if (list >= b + at || !room)
    {
        fprintf(stderr, "the free boot ROM is not the one that bios_sha1.c was written for\n");
        exit(3);
    }
    memcpy(b + at, code, sizeof(code));
    memcpy(b + at + back, list + 0x27 * 4, 4);
    memcpy(list + 0x27 * 4, &at, 4);
    return bios;
}

// A DSi. card: what is in its SD slot; the ROM is put on it, too.
static std::unique_ptr<NDS> make_dsi(NDSArgs &&args, const Options &o, std::optional<FATStorageArgs> &&card,
                                     const std::vector<u8> &rom, const std::string &romname)
{
    DSiArgs d{};
    static_cast<NDSArgs &>(d) = std::move(args);
    if (o.dsi_files.empty())
    {
        d.ARM9iBIOS = std::make_unique<DSiBIOSImage>(FreeBIOSGetTwlArm9());
        d.ARM7iBIOS = free_dsi_rom7();
        d.Firmware = Firmware(1);
    }
    else
    {
        d.ARM9iBIOS = load_dsi_rom(o.dsi_files + "/biosdsi9.bin");
        d.ARM7iBIOS = load_dsi_rom(o.dsi_files + "/biosdsi7.bin");
        std::vector<u8> fw = load_file(o.dsi_files + "/firmware.bin");
        d.Firmware = Firmware(fw.data(), (u32)fw.size());
    }
    if (!o.nand.empty())
    {
        Platform::FileHandle *f = g_nand = Platform::OpenFile(o.nand, Platform::FileMode::ReadWriteExisting);
        if (f)
            d.NANDImage.emplace(f, &(*d.ARM7iBIOS)[0x8308]);
        if (!d.NANDImage || !*d.NANDImage)
        {
            fprintf(stderr, "no DSi NAND image: %s\n", o.nand.c_str());
            exit(3);
        }
    }
    if (card)
    {
        d.DSiSDCard.emplace(std::move(*card));
        std::vector<u8> copy = rom;
        d.DSiSDCard->InjectFile(romname, copy.data(), (u32)copy.size());
    }
    return std::make_unique<DSi>(std::move(d));
}

// What a loader leaves in memory for a program that it started from the DSi's SD card: its path.
static void set_path(NDS &nds, const std::string &path)
{
    const NDSHeader &h = nds.NDSCartSlot.GetCart()->GetHeader();
    u32 at = (h.ARM9RAMAddress + h.ARM9Size + 0xF) & ~0xFu;
    std::vector<char> text(path.begin(), path.end());
    text.resize((path.size() / 4 + 1) * 4);
    for (size_t i = 0; i < text.size(); i += 4)
    {
        u32 w;
        memcpy(&w, &text[i], 4);
        nds.ARM9Write32(at + (u32)i, w);
    }
    nds.ARM9Write32(0x02FFFE70, 0x5F617267); // "_arg"
    nds.ARM9Write32(0x02FFFE74, at);
    nds.ARM9Write32(0x02FFFE78, (u32)path.size() + 1);
}

int main(int argc, char **argv)
{
    Options o = parse_args(argc, argv);
    std::error_code ec;
    fs::create_directories(o.out, ec);
    g_log = fopen((o.out + "/emulator.log").c_str(), "w");

    std::vector<u8> rom = load_file(o.rom);
    std::string romname = fs::path(o.rom).filename().string();
    std::optional<FATStorageArgs> card;
    if (!o.sd.empty())
    {
        fs::create_directories(o.sd, ec);
        // a fresh image every run, synced from (and back to) the folder
        std::string img = o.out + "/sd.img";
        fs::remove(img, ec);
        fs::remove(img + ".idx", ec);
        card = FATStorageArgs{ img, o.sd_mb * 1024 * 1024, false, fs::absolute(o.sd).string() };
    }
    else if (!o.sd_image.empty())
    {
        if (!fs::is_regular_file(o.sd_image, ec))
        {
            fprintf(stderr, "no card image %s\n", o.sd_image.c_str());
            return 3;
        }
        card = FATStorageArgs{ o.sd_image, 0, false, std::nullopt };
    }
    NDSCart::NDSCartArgs cartargs;
    if (card && !o.sd_slot)
    {
        cartargs.SDCard = std::move(*card);
        card.reset();
    }
    auto cartrom = std::make_unique<u8[]>(rom.size());
    memcpy(cartrom.get(), rom.data(), rom.size());
    auto cart = NDSCart::ParseROM(std::move(cartrom), (u32)rom.size(), nullptr, std::move(cartargs));
    if (!cart)
    {
        fprintf(stderr, "melonDS could not parse %s\n", o.rom.c_str());
        return 3;
    }

    if (o.net_port)
        net_start(o.net_port, o.net6);

    NDSArgs args;
    if (!o.jit)
        args.JIT = std::nullopt;
    int rc;
    {
        auto nds = o.dsi ? make_dsi(std::move(args), o, std::move(card), rom, romname)
                         : std::make_unique<NDS>(std::move(args));
        nds->SetNDSCart(std::move(cart));
        nds->Reset();
        // fixed clock so runs are repeatable
        nds->RTC.SetDateTime(2026, 12, 20, 12, 0, 0);
        if (o.rtc_reset)
        {
            nds->RTC.SetDateTime(2000, 1, 1, 0, 0, 0);
            RTC::StateData st;
            nds->RTC.GetState(st);
            st.StatusReg1 = 0x80; // power-loss flag, 12-hour mode
            nds->RTC.SetState(st);
        }
        if (o.rtc_low)
        {
            RTC::StateData st;
            nds->RTC.GetState(st);
            st.StatusReg1 |= 0x40; // low-voltage flag
            nds->RTC.SetState(st);
        }
        // faults go in after Reset(), which recomputes the firmware checksums
        if (o.fw_bad_copy)
            nds->GetFirmware().GetUserData()[1].Bytes[0x02] ^= 0x01; // only in memory
        if (o.fw_bad_copies)
            nds->GetFirmware().GetUserData()[0].Bytes[0x02] ^= 0x01;
        if (!o.boot_nand)
            nds->SetupDirectBoot(romname);
        if (o.sd_slot && !o.boot_nand)
            set_path(*nds, "sd:/" + romname);
        nds->Start();

        Runner r(*nds, o);
        std::vector<Line> lines;
        if (!o.script.empty())
            lines = load_script(o.script);
        rc = r.run(lines);

        FILE *sf = fopen((o.out + "/snapshots.txt").c_str(), "w");
        if (sf)
        {
            for (const std::string &s : g_snaps)
                fprintf(sf, "%s\n", s.c_str());
            fclose(sf);
        }
        FILE *ff = o.save_fw.empty() ? nullptr : fopen(o.save_fw.c_str(), "wb");
        if (ff)
        {
            fwrite(nds->GetFirmware().Buffer(), 1, nds->GetFirmware().Length(), ff);
            fclose(ff);
        }
        nds->Stop();
        // destroying the console saves the SD image back to the folder
    }
    g_net.reset(); // connections that are still open end here, and are logged
    if (g_log)
        fclose(g_log);
    g_log = nullptr;
    return rc;
}
