#include <algorithm>
#include <exception>
#include <filesystem>
#include <unordered_set>

#include <Logme/File/DirectorySizeWatchdog.h>
#include <Logme/Logme.h>
#include <Logme/Time/datetime.h>
#include <Logme/Utils.h>

using namespace Logme;

namespace fs = std::filesystem;

DirectorySizeWatchdog::DirectorySizeWatchdog(
  const std::string& target
  , TTestFileInUse testInUse
)
  : TargetDirectory(target)
  , TestInUse(testInUse)
  , MaximalSize(uint64_t(-1))
  , CheckPeriodicity(0)
  , StopFlag(false)
{
}

DirectorySizeWatchdog::~DirectorySizeWatchdog()
{
  Stop();
}

void DirectorySizeWatchdog::SetMaximalSize(uint64_t size)
{
  MaximalSize = size;
}

uint64_t DirectorySizeWatchdog::GetMaximalSize() const
{
  return MaximalSize;
}

void DirectorySizeWatchdog::SetPeriodicity(int periodicity)
{
  CheckPeriodicity = periodicity;
}

int DirectorySizeWatchdog::GetPeriodicity(int Periodicity) const
{
  (void)Periodicity;
  return CheckPeriodicity;
}

void DirectorySizeWatchdog::SetExtensions(const std::vector<std::string>& extensions)
{
  Extensions = extensions;
}

const std::vector<std::string> DirectorySizeWatchdog::GetExtensions() const
{
  return Extensions;
}

void DirectorySizeWatchdog::SetTestInUse(TTestFileInUse testInUse)
{
  TestInUse = testInUse;
}

void DirectorySizeWatchdog::Stop()
{
  if (!Worker.joinable())
    return;

  {
    std::lock_guard guard(Lock);
    StopFlag.store(true);
  }
  StopCondition.notify_one();
  Worker.join();
}

bool DirectorySizeWatchdog::Run()
{
  if (Worker.joinable())
    return false;

  if (Extensions.empty())
    return false;

  if (MaximalSize == 0 || MaximalSize == uint64_t(-1))
    return false;

  if (CheckPeriodicity == 0 || CheckPeriodicity == -1)
    return false;

  StopFlag = false;
  try
  {
    Worker = std::thread(&DirectorySizeWatchdog::WorkerProc, this);
  }
  catch (const std::exception& e)
  {
    LogmeE(CHINT, "Failed to start directory size watchdog: %s", e.what());
    return false;
  }

  return true;
}

void DirectorySizeWatchdog::WorkerProc()
{
  try
  {
    RenameThread(uint64_t(-1), "DirectorySizeWatchdog");
  }
  catch (...)
  {
    LogmeW(CHINT, "Failed to name directory size watchdog thread");
  }

  while (!StopFlag.load())
  {
    try
    {
      Monitor();
    }
    catch (const std::exception& e)
    {
      LogmeE(CHINT, "Log directory check failed for %s: %s", TargetDirectory.c_str(), e.what());
    }
    catch (...)
    {
      LogmeE(CHINT, "Log directory check failed for %s: unknown exception", TargetDirectory.c_str());
    }

    std::unique_lock<std::mutex> lock(Lock);
    StopCondition.wait_for(
      lock
      , std::chrono::milliseconds(CheckPeriodicity)
      , [this]{ return StopFlag.load(); }
    );
  }
}

bool DirectorySizeWatchdog::LimitExeeded(uintmax_t& total_size)
{
  if (Extensions.empty() || MaximalSize == 0 || MaximalSize == uint64_t(-1))
    return false;

  std::unordered_set<std::string> ext_set(Extensions.begin(), Extensions.end());

  std::error_code ec;
  total_size = 0;
  for (fs::recursive_directory_iterator it(TargetDirectory, fs::directory_options::skip_permission_denied, ec), end;
       !ec && it != end; it.increment(ec))
  {
    if (StopFlag.load())
      return false;

    if (!it->is_regular_file(ec) || !ext_set.contains(it->path().extension().string()))
      continue;

    // On Windows a directory entry can still show the size before an open log grew.
    const auto fsize = fs::file_size(it->path(), ec);
    if (!ec)
      total_size += fsize;
  }

  if (ec)
  {
    LogmeE(CHINT, "Unable to scan %s: %s", TargetDirectory.c_str(), ec.message().c_str());
    return false;
  }

  if (total_size > MaximalSize)
  {
    LogmeW(
      CHINT
      , "The log directory size limit has been exceeded %llu > %llu"
      , (unsigned long long)total_size
      , (unsigned long long)MaximalSize
    );

    return true;
  }

  return false;
}

void DirectorySizeWatchdog::InsertSorted(
  std::deque<FileInfo>& files
  , const FileInfo& new_file
  , uintmax_t excess
  , uintmax_t max_batch_size
)
{
  auto pos = std::upper_bound(
    files.begin()
    , files.end()
    , new_file
    , [](const FileInfo& a, const FileInfo& b){ 
      return a.LastWrite < b.LastWrite; 
    }
  );
  
  files.insert(pos, new_file);

  // Keep the oldest files needed to cover the excess, even if the last one exceeds the batch size.
  uintmax_t current_size = 0;
  for (auto it = files.begin(); it != files.end(); ++it)
  {
    if (current_size >= excess && current_size + it->Size > max_batch_size)
    {
      files.erase(it, files.end());
      break;
    }

    current_size += it->Size;
  }
}

void DirectorySizeWatchdog::DeleteFiles(
  const std::deque<FileInfo>& files
)
{
  const auto start = GetTimeInMillisec64();
  size_t deleted = 0;
  size_t errors = 0;
  uintmax_t bytes = 0;

  for (const auto& file : files)
  {
    if (StopFlag.load())
      break;

    std::error_code ec;
    if (fs::remove(file.Path, ec))
    {
      ++deleted;
      bytes += file.Size;
    }
    else if (ec && ++errors <= 10)
    {
      LogmeE(CHINT, "Unable to delete %s: %s", file.Path.string().c_str(), ec.message().c_str());
    }
  }

  LogmeI(
    CHINT
    , "Log file deletion: files=%zu, bytes=%llu, elapsed=%llu ms, errors=%zu"
    , deleted
    , (unsigned long long)bytes
    , (unsigned long long)(GetTimeInMillisec64() - start)
    , errors
  );
}

std::deque<DirectorySizeWatchdog::FileInfo> DirectorySizeWatchdog::Collect(
  uintmax_t total_size
)
{
  const uintmax_t excess = total_size - MaximalSize;
  const uintmax_t reserve = std::min<uintmax_t>(MaximalSize / 20, 32ULL * 1024 * 1024);
  const uintmax_t max_batch_size = excess + reserve;

  std::unordered_set<std::string> ext_set(Extensions.begin(), Extensions.end());

  std::deque<FileInfo> candidate_files;

  std::error_code ec;
  for (fs::recursive_directory_iterator it(TargetDirectory, fs::directory_options::skip_permission_denied, ec), end;
       !ec && it != end; it.increment(ec))
  {
    if (StopFlag.load())
      return {};

    const auto& entry = *it;
    if (!entry.is_regular_file(ec) || !ext_set.contains(entry.path().extension().string()))
      continue;

    if (TestInUse && TestInUse(entry.path().string()))
      continue;

    const auto fsize = entry.file_size(ec);
    if (ec)
      continue;

    const auto ftime = entry.last_write_time(ec);
    if (ec)
      continue;
    auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
      ftime - decltype(ftime)::clock::now() + std::chrono::system_clock::now()
    );
    InsertSorted(
      candidate_files
      , { fsize, entry.path(), sctp }
      , excess
      , max_batch_size
    );
  }

  if (ec)
  {
    LogmeE(CHINT, "Unable to scan %s: %s", TargetDirectory.c_str(), ec.message().c_str());
    return {};
  }

  return candidate_files;
}

void DirectorySizeWatchdog::Monitor()
{
  uintmax_t total_size = 0;
  if (!LimitExeeded(total_size) || StopFlag.load())
    return;

  auto candidate = Collect(total_size);
  if (!StopFlag.load())
    DeleteFiles(candidate);
}
