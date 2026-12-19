#include <gtest/gtest.h>

#include <Logme/Backend/BufferBackend.h>
#include <Logme/File/DirectorySizeWatchdog.h>
#include <Logme/File/RetentionCleaner.h>
#include <Logme/Logger.h>

#ifdef USE_JSONCPP
#include <json/json.h>
#endif

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <regex>
#include <stdexcept>
#include <string>
#include <thread>

namespace fs = std::filesystem;

namespace
{
  std::atomic<unsigned> Counter(0);

  std::string EscapeRegex(const std::string& value)
  {
    std::string result;
    result.reserve(value.size() * 2);

    for (char ch : value)
    {
      switch (ch)
      {
        case '\\':
        case '^':
        case '$':
        case '.':
        case '|':
        case '?':
        case '*':
        case '+':
        case '(':
        case ')':
        case '[':
        case ']':
        case '{':
        case '}':
          result.push_back('\\');
          break;

        default:
          break;
      }

      result.push_back(ch);
    }

    return result;
  }

  fs::path MakeTestDirectory()
  {
    auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    unsigned id = Counter.fetch_add(1, std::memory_order_relaxed);

    fs::path dir = fs::temp_directory_path()
      / ("logme-retention-cleaner-test-" + std::to_string(now) + "-" + std::to_string(id));

    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);

    EXPECT_FALSE(ec);
    return dir;
  }

  void WriteFile(
    const fs::path& file
    , std::size_t size
    , std::chrono::hours age
  )
  {
    std::ofstream output(file, std::ios::binary);
    ASSERT_TRUE(output.good());

    for (std::size_t i = 0; i < size; ++i)
      output.put(static_cast<char>('a' + (i % 26)));

    output.close();
    ASSERT_TRUE(output.good());

    std::error_code ec;
    fs::last_write_time(
      file
      , fs::file_time_type::clock::now() - age
      , ec
    );

    ASSERT_FALSE(ec);
  }

  std::regex MakeLogPattern(const fs::path& dir)
  {
    std::string pattern = EscapeRegex(dir.string());
    pattern += R"([/\\][^/\\]+\.log(\.gz)?)";
    return std::regex(pattern);
  }

  class RetentionCleanerTest : public ::testing::Test
  {
  protected:
    fs::path Dir;

    void SetUp() override
    {
      Dir = MakeTestDirectory();
    }

    void TearDown() override
    {
      std::error_code ec;
      fs::remove_all(Dir, ec);
    }
  };

  class DirectorySizeWatchdogTest : public RetentionCleanerTest
  {
  protected:
    fs::path Oldest;
    fs::path Middle;
    fs::path Newest;

    template<class Predicate>
    bool WaitUntil(Predicate ready)
    {
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
      while (!ready())
      {
        if (std::chrono::steady_clock::now() >= deadline)
          return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
      }
      return true;
    }

    void WriteLogs(std::size_t oldestKiB, std::size_t middleKiB, std::size_t newestKiB)
    {
      Oldest = Dir / "oldest.log";
      Middle = Dir / "middle.log";
      Newest = Dir / "newest.log";

      WriteFile(Oldest, oldestKiB * 1024, std::chrono::hours(72));
      WriteFile(Middle, middleKiB * 1024, std::chrono::hours(48));
      WriteFile(Newest, newestKiB * 1024, std::chrono::hours(24));
    }

    void RunWatchdog(std::uint64_t limit, const fs::path& lastDeleted)
    {
      const auto target = Dir.string();
      Logme::DirectorySizeWatchdog watchdog(target, {});
      watchdog.SetExtensions({".log"});
      watchdog.SetMaximalSize(limit);
      watchdog.SetPeriodicity(60000);
      ASSERT_TRUE(watchdog.Run());

      // Stop can interrupt a batch, so wait for the last expected deletion.
      ASSERT_TRUE(WaitUntil([&] { return !fs::exists(lastDeleted); }));
      watchdog.Stop();
    }
  };
}

TEST_F(RetentionCleanerTest, MaxFilesKeepsNewestFiles)
{
  fs::path keep = Dir / "current.log";
  fs::path old1 = Dir / "old1.log";
  fs::path old2 = Dir / "old2.log";
  fs::path newest = Dir / "newest.log";

  WriteFile(keep, 1, std::chrono::hours(0));
  WriteFile(old1, 1, std::chrono::hours(72));
  WriteFile(old2, 1, std::chrono::hours(48));
  WriteFile(newest, 1, std::chrono::hours(24));

  Logme::RetentionOptions options;
  options.MaxFiles = 2;

  Logme::CleanFiles(MakeLogPattern(Dir), keep.string(), options);

  EXPECT_TRUE(fs::exists(keep));
  EXPECT_FALSE(fs::exists(old1));
  EXPECT_FALSE(fs::exists(old2));
  EXPECT_TRUE(fs::exists(newest));
}

TEST_F(RetentionCleanerTest, MaxFilesDoesNotDeleteKeepFileWhenKeepIsOld)
{
  fs::path keep = Dir / "current.log";
  fs::path old1 = Dir / "old1.log";
  fs::path old2 = Dir / "old2.log";
  fs::path newest = Dir / "newest.log";

  WriteFile(keep, 1, std::chrono::hours(96));
  WriteFile(old1, 1, std::chrono::hours(72));
  WriteFile(old2, 1, std::chrono::hours(48));
  WriteFile(newest, 1, std::chrono::hours(24));

  Logme::RetentionOptions options;
  options.MaxFiles = 2;

  Logme::CleanFiles(MakeLogPattern(Dir), keep.string(), options);

  EXPECT_TRUE(fs::exists(keep));
  EXPECT_FALSE(fs::exists(old1));
  EXPECT_FALSE(fs::exists(old2));
  EXPECT_TRUE(fs::exists(newest));
}

TEST_F(RetentionCleanerTest, MaxAgeDeletesOldFiles)
{
  fs::path keep = Dir / "current.log";
  fs::path oldFile = Dir / "old.log";
  fs::path recent = Dir / "recent.log";

  WriteFile(keep, 1, std::chrono::hours(0));
  WriteFile(oldFile, 1, std::chrono::hours(72));
  WriteFile(recent, 1, std::chrono::hours(1));

  Logme::RetentionOptions options;
  options.MaxAgeMs = 24ULL * 60ULL * 60ULL * 1000ULL;

  Logme::CleanFiles(MakeLogPattern(Dir), keep.string(), options);

  EXPECT_TRUE(fs::exists(keep));
  EXPECT_FALSE(fs::exists(oldFile));
  EXPECT_TRUE(fs::exists(recent));
}

TEST_F(RetentionCleanerTest, MaxTotalSizeDeletesOldestUntilBelowLimit)
{
  fs::path keep = Dir / "current.log";
  fs::path old1 = Dir / "old1.log";
  fs::path old2 = Dir / "old2.log";
  fs::path newest = Dir / "newest.log";

  WriteFile(keep, 3, std::chrono::hours(0));
  WriteFile(old1, 4, std::chrono::hours(72));
  WriteFile(old2, 4, std::chrono::hours(48));
  WriteFile(newest, 4, std::chrono::hours(24));

  Logme::RetentionOptions options;
  options.MaxTotalSize = 9;

  Logme::CleanFiles(MakeLogPattern(Dir), keep.string(), options);

  EXPECT_TRUE(fs::exists(keep));
  EXPECT_FALSE(fs::exists(old1));
  EXPECT_FALSE(fs::exists(old2));
  EXPECT_TRUE(fs::exists(newest));
}

TEST_F(RetentionCleanerTest, ZeroLimitsDisableRules)
{
  fs::path keep = Dir / "current.log";
  fs::path oldFile = Dir / "old.log";

  WriteFile(keep, 1, std::chrono::hours(0));
  WriteFile(oldFile, 1, std::chrono::hours(72));

  Logme::RetentionOptions options;

  Logme::CleanFiles(MakeLogPattern(Dir), keep.string(), options);

  EXPECT_TRUE(fs::exists(keep));
  EXPECT_TRUE(fs::exists(oldFile));
}

TEST_F(RetentionCleanerTest, CompressedFilesAreMatchedWhenPatternAllowsGzip)
{
  fs::path keep = Dir / "current.log";
  fs::path oldLog = Dir / "old.log";
  fs::path oldGzip = Dir / "old-gzip.log.gz";

  WriteFile(keep, 1, std::chrono::hours(0));
  WriteFile(oldLog, 1, std::chrono::hours(72));
  WriteFile(oldGzip, 1, std::chrono::hours(48));

  Logme::RetentionOptions options;
  options.MaxFiles = 1;

  Logme::CleanFiles(MakeLogPattern(Dir), keep.string(), options);

  EXPECT_TRUE(fs::exists(keep));
  EXPECT_FALSE(fs::exists(oldLog));
  EXPECT_FALSE(fs::exists(oldGzip));
}

TEST(RetentionCleaner, MissingDirectoryDoesNotFail)
{
  fs::path dir = fs::temp_directory_path() / "logme-retention-cleaner-missing-directory";
  fs::path keep = dir / "current.log";

  std::error_code ec;
  fs::remove_all(dir, ec);

  Logme::RetentionOptions options;
  options.MaxFiles = 1;

  EXPECT_NO_THROW(Logme::CleanFiles(MakeLogPattern(dir), keep.string(), options));
}

TEST_F(DirectorySizeWatchdogTest, DeletesOldestFileFirst)
{
  ASSERT_NO_FATAL_FAILURE(WriteLogs(10, 10, 10));
  ASSERT_NO_FATAL_FAILURE(RunWatchdog(20 * 1024, Oldest));

  EXPECT_FALSE(fs::exists(Oldest));
  EXPECT_TRUE(fs::exists(Middle));
  EXPECT_TRUE(fs::exists(Newest));
}

TEST_F(DirectorySizeWatchdogTest, EnforcesLimitWhenExcessIsSmallerThanOneFile)
{
  const std::uint64_t limit = 29 * 1024;
  ASSERT_NO_FATAL_FAILURE(WriteLogs(10, 10, 10));
  ASSERT_NO_FATAL_FAILURE(RunWatchdog(limit, Oldest));

  std::uintmax_t remaining = 0;
  for (const auto& file : fs::directory_iterator(Dir))
    remaining += file.file_size();

  EXPECT_LE(remaining, limit);
}

TEST_F(DirectorySizeWatchdogTest, DeletesNextOldestFileWhenFirstIsTooSmall)
{
  ASSERT_NO_FATAL_FAILURE(WriteLogs(3, 10, 15));
  ASSERT_NO_FATAL_FAILURE(RunWatchdog(20 * 1024, Middle));

  EXPECT_FALSE(fs::exists(Oldest));
  EXPECT_FALSE(fs::exists(Middle));
  EXPECT_TRUE(fs::exists(Newest));
}

TEST_F(DirectorySizeWatchdogTest, RetriesAfterCallbackExceptionAndSkipsActiveFile)
{
  ASSERT_NO_FATAL_FAILURE(WriteLogs(10, 10, 10));
  const auto target = Dir.string();
  bool first = true;
  Logme::DirectorySizeWatchdog watchdog(target, [&](const std::string& path) {
    if (first)
    {
      first = false;
      throw std::runtime_error("injected file check failure");
    }
    return fs::path(path) == Oldest;
  });
  watchdog.SetExtensions({".log"});
  watchdog.SetMaximalSize(20 * 1024);
  watchdog.SetPeriodicity(20);
  ASSERT_TRUE(watchdog.Run());
  ASSERT_TRUE(WaitUntil([&] { return !fs::exists(Middle); }));
  watchdog.Stop();

  EXPECT_FALSE(first);
  EXPECT_TRUE(fs::exists(Oldest));
  EXPECT_TRUE(fs::exists(Newest));
}

TEST_F(DirectorySizeWatchdogTest, CountsBytesAppendedToAnOpenLog)
{
  const auto old = Dir / "old.log";
  const auto active = Dir / "active.log";
  ASSERT_NO_FATAL_FAILURE(WriteFile(old, 1024, std::chrono::hours(2)));
  ASSERT_NO_FATAL_FAILURE(WriteFile(active, 1024, std::chrono::hours(1)));
  std::ofstream writer(active, std::ios::binary | std::ios::app);
  ASSERT_TRUE(writer << std::string(2048, 'x') << std::flush);

  const auto target = Dir.string();
  Logme::DirectorySizeWatchdog watchdog(target, [&](const std::string& path) {
    return fs::path(path) == active;
  });
  watchdog.SetExtensions({".log"});
  watchdog.SetMaximalSize(3072);
  watchdog.SetPeriodicity(60000);
  ASSERT_TRUE(watchdog.Run());
  EXPECT_TRUE(WaitUntil([&] { return !fs::exists(old); }));
  EXPECT_TRUE(fs::exists(active));
}

TEST_F(DirectorySizeWatchdogTest, RetriesAfterMissingDirectory)
{
  const auto missing = Dir / "missing";
  const auto target = missing.string();
  Logme::DirectorySizeWatchdog watchdog(target, {});
  watchdog.SetExtensions({".log"});
  watchdog.SetMaximalSize(1);
  watchdog.SetPeriodicity(20);
  ASSERT_TRUE(watchdog.Run());
  // Give the first check time to observe the missing root, also in builds
  // where the library is compiled without internal logging.
  std::this_thread::sleep_for(std::chrono::milliseconds(100));

  ASSERT_TRUE(fs::create_directories(missing / "nested"));
  const auto file = missing / "nested" / "old.log";
  ASSERT_NO_FATAL_FAILURE(WriteFile(Dir / "old.log", 1024, std::chrono::hours(1)));
  fs::rename(Dir / "old.log", file);
  EXPECT_TRUE(WaitUntil([&] { return !fs::exists(file); }));
}

#ifdef USE_JSONCPP
TEST_F(DirectorySizeWatchdogTest, ReloadDisablesAndRestartsMonitoring)
{
  Json::Value config;
  auto& home = config["home-directory"];
  home["path"] = Dir.string();
  auto& dog = home["watch-dog"];
  dog["enable"] = true;
  dog["max-size"] = 1;
  dog["check-periodicity"] = 20;
  dog["file-extension"].append(".log");

  const auto file = Dir / "old.log";
  ASSERT_NO_FATAL_FAILURE(WriteFile(file, 1024, std::chrono::hours(1)));
  Logme::Logger logger;
  std::string error;
  ASSERT_TRUE(logger.LoadConfiguration(config.toStyledString(), "", &error)) << error;
  ASSERT_TRUE(WaitUntil([&] { return !fs::exists(file); }));

  dog["enable"] = false;
  ASSERT_TRUE(logger.LoadConfiguration(config.toStyledString(), "", &error)) << error;
  ASSERT_NO_FATAL_FAILURE(WriteFile(file, 1024, std::chrono::hours(1)));
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  ASSERT_TRUE(fs::exists(file));

  dog["enable"] = true;
  dog["check-periodicity"] = 60000;
  ASSERT_TRUE(logger.LoadConfiguration(config.toStyledString(), "", &error)) << error;
  EXPECT_TRUE(WaitUntil([&] { return !fs::exists(file); }));
}
#endif

#if defined(_WIN32) && defined(_DEBUG)
TEST_F(DirectorySizeWatchdogTest, LimitsDeleteErrorsAndReportsSuccessfulBytes)
{
  std::ifstream locked[12];
  for (int i = 0; i < 12; ++i)
  {
    const auto path = Dir / (std::to_string(i) + ".log");
    ASSERT_NO_FATAL_FAILURE(WriteFile(path, 2, std::chrono::hours(2)));
    locked[i].open(path);
    ASSERT_TRUE(locked[i]);
  }
  const auto freeFile = Dir / "free.log";
  ASSERT_NO_FATAL_FAILURE(WriteFile(freeFile, 1024, std::chrono::hours(1)));
  auto channel = Logme::Instance->CreateChannel(CHINT);
  auto buffer = std::make_shared<Logme::BufferBackend>(channel);
  channel->AddBackend(buffer);
  RunWatchdog(1, freeFile);
  channel->RemoveBackend(buffer);

  const std::string log(buffer->Buffer.begin(), buffer->Buffer.end());
  size_t errors = 0;
  for (auto pos = log.find("Unable to delete"); pos != log.npos; pos = log.find("Unable to delete", pos + 1))
    ++errors;
  EXPECT_EQ(errors, 10u) << log;
  EXPECT_NE(log.find("Log file deletion: files=1, bytes=1024, elapsed="), log.npos);
  EXPECT_NE(log.find(" ms, errors=12"), log.npos);
  EXPECT_EQ(log.find("was deleted"), log.npos);
}
#endif
