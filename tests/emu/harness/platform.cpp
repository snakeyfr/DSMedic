// What melonDS asks its host for: files, messages, threads, time, microphone and camera.
// SPDX-License-Identifier: MIT
#include "harness.h"

#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <mutex>
#include <thread>

#include <unistd.h>

namespace fs = std::filesystem;

static double mic_phase;

static void snap_seen(const char *name)
{
    g.snaps.emplace_back(name);
    if (g.log_all)
        fprintf(stderr, "[screen] %s\n", name);
}

namespace melonDS::Platform
{

void SignalStop(StopReason reason, void *)
{
    g.stopped = true;
    g.stop_reason = reason;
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
    if (file == g.nand)
        g.nand = nullptr; // the next file may get the same address, and is not the NAND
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
    if (file == g.nand)
        nand_chip_reads(FilePosition(file) / 512);
    return fread(data, size, count, as_file(file));
}

bool FileFlush(FileHandle *file)
{
    return fflush(as_file(file)) == 0;
}

u64 FileWrite(const void *data, u64 size, u64 count, FileHandle *file)
{
    if (file == g.nand && ++g.nand_writes == g.cut_at)
        g.power_cut = g.stopped = true;
    if (g.power_cut)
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
        g.restart = g.stopped = true;
    if (g.log)
        fputs(buf, g.log);
    if (g.log_all || level == LogLevel::Error)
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

static const auto t0 = std::chrono::steady_clock::now();

void Sleep(u64 usecs)
{
    std::this_thread::sleep_for(std::chrono::microseconds(usecs));
}

u64 GetMSCount()
{
    return (u64)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
}

u64 GetUSCount()
{
    return (u64)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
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
    double amp = g.mic_level > 32767 ? 32767.0 : (double)g.mic_level;
    for (int i = 0; i < maxlength; i++)
    {
        data[i] = (s16)(amp * std::sin(mic_phase));
        mic_phase += 2.0 * M_PI * 440.0 / 47600.0;
        if (mic_phase > 2.0 * M_PI)
            mic_phase -= 2.0 * M_PI;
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
