#pragma once

#include <string>
#include "ulib/fileutil.h"

// A file written whole or not at all (docs/agent/document-library.md, "Atomic save").  Everything is written
//  to a temp file beside the target (".<name>.<pid>-<n>.sumi-tmp", a dot file so no library scan lists it);
//  commit() flushes it to disk, fsyncs it and renames it over the target, so a kill, a full disk or a failed
//  write at any point leaves the old file untouched (or no file), never half of the new one.
//
// name() is the target's name, so a Document that saves through this stream sees the path it was asked for
//  (extension, fileName()).  Before commit() the underlying FILE is the temp file; after it, the stream is
//  an ordinary FileStream open on the target ("rb+"), which a Document keeps as its blockStream to load
//  pages from.  Destroyed (or abort()ed) without a commit(), the temp file is removed.
//
// The core is built without RTTI, so Document recognizes one of these among IOStreams with find().
class AtomicFileStream : public FileStream
{
public:
  explicit AtomicFileStream(const char* path);
  ~AtomicFileStream() override;

  const char* name() const override { return targetName.c_str(); }
  size_t write(const void* src, size_t len) override;

  // flush + fsync, then replace the target; false (temp removed, target untouched) if any write failed
  bool commit();
  // drop the temp file; nothing happens to the target.  Idempotent, and a no-op after commit()
  void abort();
  bool isCommitted() const { return committed; }
  const std::string& tempPath() const { return tempName; }

  // the AtomicFileStream strm is, or NULL
  static AtomicFileStream* find(IOStream* strm);
  // the whole of data as path, atomically
  static bool writeFile(const char* path, const void* data, size_t len);
  static bool writeFile(const char* path, const std::string& data)
    { return writeFile(path, data.data(), data.size()); }

  static const char* TEMP_SUFFIX;
  // test hook: writes fail (short count) once this many bytes have gone to the temp file; < 0 = off
  static long long failWritesAfter;

  std::string targetName;  // as given, and what name() reports
  std::string targetPath;  // where the rename lands: targetName with a symlink resolved

private:
  void removeStaleTemps() const;

  std::string tempName;
  long long bytesWritten = 0;
  bool writeFailed = false;
  bool committed = false;
  bool aborted = false;
};
