#include "atomicfile.h"
#include <mutex>
#include <atomic>
#include <vector>
#include <algorithm>
#include <errno.h>
#include "ulib/platformutil.h"
#include "ulib/stringutil.h"

#if PLATFORM_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>  // _commit, _fileno
#include <process.h>  // _getpid
#else
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#endif

const char* AtomicFileStream::TEMP_SUFFIX = ".sumi-tmp";
long long AtomicFileStream::failWritesAfter = -1;

static std::mutex& registryMutex() { static std::mutex mutex; return mutex; }
static std::vector<AtomicFileStream*>& registry() { static std::vector<AtomicFileStream*> streams; return streams; }

AtomicFileStream* AtomicFileStream::find(IOStream* strm)
{
  if(!strm || strm->type() != FILESTREAM)
    return NULL;
  std::lock_guard<std::mutex> lock(registryMutex());
  auto& streams = registry();
  auto found = std::find(streams.begin(), streams.end(), strm);
  return found != streams.end() ? *found : NULL;
}

// fsync: the data must be on disk before the rename makes it the file, or a power cut after the rename can
//  leave a renamed but empty file (ext4 delayed allocation, APFS)
static bool syncFile(FILE* file)
{
#if PLATFORM_WIN
  return _commit(_fileno(file)) == 0;
#else
  int fd = fileno(file);
#if PLATFORM_OSX || PLATFORM_IOS
  // fsync() on Apple platforms only reaches the drive's cache; F_FULLFSYNC flushes that too
  if(fcntl(fd, F_FULLFSYNC) != -1)
    return true;
#endif
  // a filesystem that cannot sync (some FUSE mounts) is not a reason to refuse the save
  return fsync(fd) == 0 || errno == EINVAL || errno == ENOTSUP;
#endif
}

// the rename itself is a change to the directory; best effort
static void syncDir(const std::string& dir)
{
#if !PLATFORM_WIN && !PLATFORM_EMSCRIPTEN
  int fd = open(dir.empty() ? "." : dir.c_str(), O_RDONLY);
  if(fd >= 0) {
    fsync(fd);
    close(fd);
  }
#endif
}

static bool replaceFile(const std::string& src, const std::string& dest)
{
#if PLATFORM_WIN
  std::wstring srcw = utf8_to_wstr(src.c_str()), destw = utf8_to_wstr(dest.c_str());
  // ReplaceFile keeps the target's attributes and ACL; it needs the target to exist
  if(GetFileAttributesW(destw.c_str()) != INVALID_FILE_ATTRIBUTES
      && ReplaceFileW(destw.c_str(), srcw.c_str(), NULL, REPLACEFILE_IGNORE_MERGE_ERRORS, NULL, NULL))
    return true;
  return MoveFileExW(srcw.c_str(), destw.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
  return rename(src.c_str(), dest.c_str()) == 0;
#endif
}

AtomicFileStream::AtomicFileStream(const char* path) : FileStream("", "rb"), targetName(path), targetPath(path)
{
  file = NULL;  // FileStream("") opened nothing
  {
    std::lock_guard<std::mutex> lock(registryMutex());
    registry().push_back(this);
  }
  if(targetName.empty())
    return;
  bool targetExists = false;
#if PLATFORM_WIN
  DWORD attrs = GetFileAttributesW(utf8_to_wstr(targetPath.c_str()).c_str());
  targetExists = attrs != INVALID_FILE_ATTRIBUTES;
  if(targetExists && (attrs & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY))) {
    PLATFORM_LOG("Atomic save: %s is read-only\n", targetPath.c_str());
    return;
  }
#else
  struct stat linkStat;
  if(lstat(targetPath.c_str(), &linkStat) == 0 && S_ISLNK(linkStat.st_mode)) {
    // write through the link to the file it names, rather than replacing the link with a file
    char* resolved = realpath(targetPath.c_str(), NULL);
    if(resolved) {
      targetPath = resolved;
      free(resolved);
    }
  }
  struct stat targetStat;
  targetExists = stat(targetPath.c_str(), &targetStat) == 0;
  // a file we could not have written in place is not replaced either (a rename only needs the folder)
  if(targetExists && (S_ISDIR(targetStat.st_mode) || access(targetPath.c_str(), W_OK) != 0)) {
    PLATFORM_LOG("Atomic save: %s is not writable\n", targetPath.c_str());
    return;
  }
#endif

  FSPath target(targetPath);
  std::string base = target.fileName().substr(0, 200);  // keep the temp name under NAME_MAX
  std::string dir = target.parentPath();
  static std::atomic<int> serial(0);
#if PLATFORM_WIN
  int pid = _getpid();
#else
  int pid = int(getpid());
#endif
  for(int attempt = 0; attempt < 16 && !file; ++attempt) {
    std::string tempFileName = fstring(".%s.%d-%d%s", base.c_str(), pid, ++serial, TEMP_SUFFIX);
    tempName = dir.empty() ? tempFileName : FSPath(dir, tempFileName).path;
#if PLATFORM_WIN
    if(GetFileAttributesW(utf8_to_wstr(tempName.c_str()).c_str()) != INVALID_FILE_ATTRIBUTES)
      continue;
    file = fopen(tempName.c_str(), "wb+");
#else
    int fd = ::open(tempName.c_str(), O_RDWR | O_CREAT | O_EXCL, 0666);
    if(fd < 0) {
      if(errno == EEXIST)
        continue;
      break;
    }
    // the replacement keeps the original's permissions (owner and group cannot be kept without root)
    if(targetExists)
      fchmod(fd, targetStat.st_mode & 07777);
    file = fdopen(fd, "wb+");
    if(!file)
      ::close(fd);
#endif
  }
  if(file)
    filename = tempName;
  else {
    PLATFORM_LOG("Atomic save: cannot create a temp file beside %s\n", targetPath.c_str());
    tempName.clear();
  }
}

AtomicFileStream::~AtomicFileStream()
{
  abort();
  std::lock_guard<std::mutex> lock(registryMutex());
  auto& streams = registry();
  streams.erase(std::remove(streams.begin(), streams.end(), this), streams.end());
}

size_t AtomicFileStream::write(const void* src, size_t len)
{
  if(committed)
    return FileStream::write(src, len);
  if(!file)
    return 0;
  size_t allowed = len;
  if(failWritesAfter >= 0)
    allowed = size_t(std::max(0LL, std::min((long long)len, failWritesAfter - bytesWritten)));
  size_t written = allowed > 0 ? FileStream::write(src, allowed) : 0;
  bytesWritten += written;
  // remembered, since not every writer checks what write() returns
  if(written < len)
    writeFailed = true;
  return written;
}

bool AtomicFileStream::commit()
{
  if(committed)
    return true;
  if(!file || aborted)
    return false;
  bool ok = !writeFailed && fflush(file) == 0 && !ferror(file) && syncFile(file);
  ok = fclose(file) == 0 && ok;
  file = NULL;
  ok = ok && replaceFile(tempName, targetPath);
  if(!ok) {
    PLATFORM_LOG("Atomic save: writing %s failed, the old file is kept\n", targetPath.c_str());
    abort();
    return false;
  }
  syncDir(FSPath(targetPath).parentPath());
  committed = true;
  filename = targetPath;
  // from here an ordinary stream on the new file (a Document reads unloaded pages through it)
  if(!open("rb+"))
    open("rb");
  removeStaleTemps();
  return true;
}

void AtomicFileStream::abort()
{
  if(committed || aborted)
    return;
  aborted = true;
  if(file)
    fclose(file);
  file = NULL;
  if(!tempName.empty())
    removeFile(tempName);
}

// temp files a killed save left behind for this target; only old ones, in case another instance is saving
void AtomicFileStream::removeStaleTemps() const
{
  FSPath target(targetPath);
  std::string prefix = "." + target.fileName().substr(0, 200) + ".";
  std::string dir = target.parentPath();
  Timestamp now = mSecSinceEpoch()/1000;  // getFileMTime() is in seconds
  for(const std::string& entry : lsDirectory(FSPath(dir.empty() ? "." : dir))) {
    if(entry.size() <= prefix.size() + strlen(TEMP_SUFFIX) || entry.compare(0, prefix.size(), prefix) != 0
        || entry.compare(entry.size() - strlen(TEMP_SUFFIX), std::string::npos, TEMP_SUFFIX) != 0)
      continue;
    FSPath stale(dir, entry);
    Timestamp modified = getFileMTime(stale);
    if(modified > 0 && now - modified > 10*60)
      removeFile(stale.path);
  }
}

bool AtomicFileStream::writeFile(const char* path, const void* data, size_t len)
{
  AtomicFileStream strm(path);
  return strm.is_open() && strm.write(data, len) == len && strm.commit();
}
