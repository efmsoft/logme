#include <gtest/gtest.h>

#include <Logme/Backend/FileBackend.h>
#include <Logme/Logme.h>

#include "../../logme/source/File/FileTimeRotationPolicy.h"

#include <atomic>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

namespace
{
  std::atomic<unsigned> FileIndex(0);

  std::filesystem::path MakeBasePath(const char* name)
  {
    auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    auto index = FileIndex.fetch_add(1, std::memory_order_relaxed);
    auto file = std::string("logme-size-limit-")
      + name
      + "-"
      + std::to_string(now)
      + "-"
      + std::to_string(index);

    return std::filesystem::temp_directory_path() / file;
  }


  std::time_t MakeLocalTime(
    int year
    , int month
    , int day
    , int hour
    , int minute = 0
    , int second = 0
  )
  {
    struct tm tmValue {};
    tmValue.tm_year = year - 1900;
    tmValue.tm_mon = month - 1;
    tmValue.tm_mday = day;
    tmValue.tm_hour = hour;
    tmValue.tm_min = minute;
    tmValue.tm_sec = second;
    tmValue.tm_isdst = -1;

    return mktime(&tmValue);
  }

  std::string CurrentDateString()
  {
    const time_t now = time(nullptr);
    struct tm tmNow {};
#ifdef _WIN32
    localtime_s(&tmNow, &now);
    struct tm* localTime = &tmNow;
#else
    struct tm* localTime = localtime_r(&now, &tmNow);
#endif

    char buffer[32];
    strftime(buffer, sizeof(buffer), "%Y-%m-%d", localTime);
    return buffer;
  }

  std::string ReadFile(const std::filesystem::path& path)
  {
    std::ifstream input(path, std::ios::binary);
    return std::string(
      std::istreambuf_iterator<char>(input)
      , std::istreambuf_iterator<char>()
    );
  }

  void WriteFile(
    const std::filesystem::path& path
    , const std::string& text
    , std::chrono::hours age = std::chrono::hours(0)
  )
  {
    std::ofstream output(path, std::ios::binary);
    ASSERT_TRUE(output.good());
    output << text;
    output.close();
    ASSERT_TRUE(output.good());

    std::error_code ec;
    std::filesystem::last_write_time(
      path
      , std::filesystem::file_time_type::clock::now() - age
      , ec
    );
    ASSERT_FALSE(ec);
  }

  void RemoveIfExists(const std::filesystem::path& path)
  {
    std::error_code ec;
    std::filesystem::remove(path, ec);
  }

  struct FileFixture
  {
    std::string ChannelName;
    Logme::ID ChannelId;
    Logme::ChannelPtr Channel;
    std::shared_ptr<Logme::FileBackend> Backend;
    std::filesystem::path Base;
    std::filesystem::path Active;
    std::filesystem::path Archive1;
    std::filesystem::path Archive2;
    std::filesystem::path Archive3;
    std::filesystem::path Archive1Gz;
    std::filesystem::path DateArchive1;
    std::filesystem::path DateArchive2;
    std::filesystem::path OldDateArchive99;
    std::string ArchivePattern;

    FileFixture(
      const char* name
      , Logme::SizeLimitPolicy policy
      , int maxParts
      , bool cleanOnStart = true
      , bool applyConfig = true
    )
      : ChannelName(name)
      , ChannelId{ChannelName.c_str()}
      , Base(MakeBasePath(name))
      , Active(Base.string() + ".log")
      , Archive1(Base.string() + ".1.log")
      , Archive2(Base.string() + ".2.log")
      , Archive3(Base.string() + ".3.log")
      , Archive1Gz(Base.string() + ".1.log.gz")
      , DateArchive1(Base.string() + "." + CurrentDateString() + ".1.log")
      , DateArchive2(Base.string() + "." + CurrentDateString() + ".2.log")
      , OldDateArchive99(Base.string() + ".1999-01-01.99.log")
      , ArchivePattern(Base.string() + ".{index}.log")
    {
      RemoveIfExists(Active);
      RemoveIfExists(Archive1);
      RemoveIfExists(Archive2);
      RemoveIfExists(Archive3);
      RemoveIfExists(Archive1Gz);
      RemoveIfExists(DateArchive1);
      RemoveIfExists(DateArchive2);
      RemoveIfExists(OldDateArchive99);

      Logme::OutputFlags flags;
      flags.Value = 0;

      Channel = Logme::Instance->CreateChannel(
        ChannelId
        , flags
        , Logme::LEVEL_DEBUG
      );
      Channel->RemoveBackends();
      Channel->SetFlags(flags);
      Channel->SetFilterLevel(Logme::LEVEL_DEBUG);

      Backend = std::make_shared<Logme::FileBackend>(Channel);

      if (applyConfig)
        ApplyConfig(policy, maxParts, cleanOnStart);
    }

    ~FileFixture()
    {
      if (Backend)
        Backend->Flush();

      if (Channel)
        Channel->RemoveBackends();

      RemoveIfExists(Active);
      RemoveIfExists(Archive1);
      RemoveIfExists(Archive2);
      RemoveIfExists(Archive3);
      RemoveIfExists(Archive1Gz);
      RemoveIfExists(DateArchive1);
      RemoveIfExists(DateArchive2);
      RemoveIfExists(OldDateArchive99);
    }

    void UseDateArchive()
    {
      ArchivePattern = Base.string() + ".{date}.{index}.log";
    }

    void ApplyConfig(
      Logme::SizeLimitPolicy policy
      , int maxParts
      , bool cleanOnStart = true
      , bool dailyRotation = false
    )
    {
      auto config = std::make_shared<Logme::FileBackendConfig>();
      config->Async = false;
      config->Append = false;
      config->MaxSize = 2048;
      config->Filename = Active.string();
      config->OnSizeLimit = policy;
      config->DailyRotation = dailyRotation;
      config->MaxParts = maxParts;
      config->RetentionCleanOnStart = cleanOnStart;
      if (policy == Logme::SIZE_LIMIT_ROTATE)
        config->ArchiveFilename = ArchivePattern;

      EXPECT_TRUE(Backend->ApplyConfig(config));
      Channel->AddBackend(Backend);
    }

    void Write(const std::string& text)
    {
      Backend->AppendString(text.c_str(), text.size());
      Backend->Flush();
    }
  };
}

TEST(SizeLimitPolicy, DefaultPolicyKeepsTruncateBehavior)
{
  FileFixture fixture(
    "truncate-default"
    , Logme::SIZE_LIMIT_TRUNCATE
    , 0
  );

  fixture.Write(std::string(1500, 'A'));
  fixture.Write(std::string(1500, 'B'));
  fixture.Write(std::string(1500, 'C'));

  EXPECT_TRUE(std::filesystem::exists(fixture.Active));
  EXPECT_FALSE(std::filesystem::exists(fixture.Archive1));
  EXPECT_FALSE(std::filesystem::exists(fixture.Archive2));
}

TEST(SizeLimitPolicy, RotatePolicyCreatesArchiveAndReopensActiveFile)
{
  FileFixture fixture(
    "rotate"
    , Logme::SIZE_LIMIT_ROTATE
    , 0
  );

  const std::string first(1500, 'A');
  const std::string second(1500, 'B');

  fixture.Write(first);
  fixture.Write(second);

  ASSERT_TRUE(std::filesystem::exists(fixture.Active));
  ASSERT_TRUE(std::filesystem::exists(fixture.Archive1));

  EXPECT_EQ(ReadFile(fixture.Archive1), first);
  EXPECT_EQ(ReadFile(fixture.Active), second);
}

TEST(SizeLimitPolicy, RotatePolicyAppliesMaxFilesRetention)
{
  FileFixture fixture(
    "rotate-retention"
    , Logme::SIZE_LIMIT_ROTATE
    , 2
  );

  const std::string first(1500, 'A');
  const std::string second(1500, 'B');
  const std::string third(1500, 'C');

  fixture.Write(first);
  fixture.Write(second);
  fixture.Write(third);

  EXPECT_TRUE(std::filesystem::exists(fixture.Active));
  EXPECT_FALSE(std::filesystem::exists(fixture.Archive1));
  ASSERT_TRUE(std::filesystem::exists(fixture.Archive2));
  EXPECT_EQ(ReadFile(fixture.Archive2), second);
  EXPECT_EQ(ReadFile(fixture.Active), third);
}

TEST(SizeLimitPolicy, RotatePolicyContinuesArchiveIndexAfterRestart)
{
  FileFixture fixture(
    "rotate-restart"
    , Logme::SIZE_LIMIT_ROTATE
    , 0
    , true
    , false
  );

  WriteFile(fixture.Archive1, "existing-one", std::chrono::hours(2));
  WriteFile(fixture.Archive2, "existing-two", std::chrono::hours(1));

  fixture.ApplyConfig(Logme::SIZE_LIMIT_ROTATE, 0);

  const std::string first(1500, 'A');
  const std::string second(1500, 'B');

  fixture.Write(first);
  fixture.Write(second);

  EXPECT_EQ(ReadFile(fixture.Archive1), "existing-one");
  EXPECT_EQ(ReadFile(fixture.Archive2), "existing-two");
  ASSERT_TRUE(std::filesystem::exists(fixture.Archive3));
  EXPECT_EQ(ReadFile(fixture.Archive3), first);
  EXPECT_EQ(ReadFile(fixture.Active), second);
}

TEST(SizeLimitPolicy, RotatePolicySkipsExistingCompressedArchiveName)
{
  FileFixture fixture(
    "rotate-skip-gzip"
    , Logme::SIZE_LIMIT_ROTATE
    , 0
    , true
    , false
  );

  WriteFile(fixture.Archive1Gz, "existing-gzip-name");

  fixture.ApplyConfig(Logme::SIZE_LIMIT_ROTATE, 0);

  const std::string first(1500, 'A');
  const std::string second(1500, 'B');

  fixture.Write(first);
  fixture.Write(second);

  EXPECT_TRUE(std::filesystem::exists(fixture.Archive1Gz));
  EXPECT_FALSE(std::filesystem::exists(fixture.Archive1));
  ASSERT_TRUE(std::filesystem::exists(fixture.Archive2));
  EXPECT_EQ(ReadFile(fixture.Archive2), first);
}

TEST(SizeLimitPolicy, CleanOnStartAppliesMaxFilesRetention)
{
  FileFixture fixture(
    "clean-on-start"
    , Logme::SIZE_LIMIT_ROTATE
    , 2
    , true
    , false
  );

  WriteFile(fixture.Archive1, "old", std::chrono::hours(2));
  WriteFile(fixture.Archive2, "new", std::chrono::hours(1));

  fixture.ApplyConfig(Logme::SIZE_LIMIT_ROTATE, 2, true);

  EXPECT_FALSE(std::filesystem::exists(fixture.Archive1));
  ASSERT_TRUE(std::filesystem::exists(fixture.Archive2));
  EXPECT_EQ(ReadFile(fixture.Archive2), "new");
  EXPECT_TRUE(std::filesystem::exists(fixture.Active));
}

TEST(SizeLimitPolicy, CleanOnStartCanBeDisabled)
{
  FileFixture fixture(
    "clean-on-start-disabled"
    , Logme::SIZE_LIMIT_ROTATE
    , 2
    , false
    , false
  );

  WriteFile(fixture.Archive1, "old", std::chrono::hours(2));
  WriteFile(fixture.Archive2, "new", std::chrono::hours(1));

  fixture.ApplyConfig(Logme::SIZE_LIMIT_ROTATE, 2, false);

  EXPECT_TRUE(std::filesystem::exists(fixture.Archive1));
  EXPECT_TRUE(std::filesystem::exists(fixture.Archive2));
  EXPECT_TRUE(std::filesystem::exists(fixture.Active));

  const std::string first(1500, 'A');
  const std::string second(1500, 'B');
  fixture.Write(first);
  fixture.Write(second);

  EXPECT_FALSE(std::filesystem::exists(fixture.Archive1));
  EXPECT_FALSE(std::filesystem::exists(fixture.Archive2));
  EXPECT_EQ(ReadFile(fixture.Archive3), first);
  EXPECT_EQ(ReadFile(fixture.Active), second);
}

TEST(SizeLimitPolicy, DateArchivePatternIncrementsIndexWithinCurrentDate)
{
  FileFixture fixture(
    "rotate-date-index"
    , Logme::SIZE_LIMIT_ROTATE
    , 0
    , true
    , false
  );

  fixture.UseDateArchive();
  fixture.ApplyConfig(Logme::SIZE_LIMIT_ROTATE, 0, true, true);

  const std::string first(1500, 'A');
  const std::string second(1500, 'B');
  const std::string third(1500, 'C');

  fixture.Write(first);
  fixture.Write(second);
  fixture.Write(third);

  ASSERT_TRUE(std::filesystem::exists(fixture.DateArchive1));
  ASSERT_TRUE(std::filesystem::exists(fixture.DateArchive2));
  EXPECT_EQ(ReadFile(fixture.DateArchive1), first);
  EXPECT_EQ(ReadFile(fixture.DateArchive2), second);
  EXPECT_EQ(ReadFile(fixture.Active), third);
}

TEST(SizeLimitPolicy, DateArchiveStartupRecoveryIgnoresOtherDates)
{
  FileFixture fixture(
    "rotate-date-restart"
    , Logme::SIZE_LIMIT_ROTATE
    , 0
    , true
    , false
  );

  fixture.UseDateArchive();
  WriteFile(fixture.OldDateArchive99, "old-date-high-index");
  WriteFile(fixture.DateArchive1, "current-date-existing");

  fixture.ApplyConfig(Logme::SIZE_LIMIT_ROTATE, 0, true, true);

  const std::string first(1500, 'A');
  const std::string second(1500, 'B');

  fixture.Write(first);
  fixture.Write(second);

  EXPECT_EQ(ReadFile(fixture.OldDateArchive99), "old-date-high-index");
  EXPECT_EQ(ReadFile(fixture.DateArchive1), "current-date-existing");
  ASSERT_TRUE(std::filesystem::exists(fixture.DateArchive2));
  EXPECT_EQ(ReadFile(fixture.DateArchive2), first);
  EXPECT_EQ(ReadFile(fixture.Active), second);
}


TEST(SizeLimitPolicy, HourlyRotationPolicyUsesHourPeriodStart)
{
  Logme::FileTimeRotationPolicy policy;
  const std::time_t start = MakeLocalTime(2026, 6, 17, 10, 15, 0);
  const std::time_t nextHour = MakeLocalTime(2026, 6, 17, 11, 0, 0);

  policy.Configure(Logme::TIME_ROTATION_HOURLY, start);

  std::time_t completedArchiveTime = 0;
  EXPECT_FALSE(policy.ShouldRotate(nextHour - 1, completedArchiveTime));
  EXPECT_TRUE(policy.ShouldRotate(nextHour, completedArchiveTime));
  EXPECT_EQ(completedArchiveTime, MakeLocalTime(2026, 6, 17, 10, 0, 0));
}

TEST(SizeLimitPolicy, DailyRotationPolicyUsesDayPeriodStart)
{
  Logme::FileTimeRotationPolicy policy;
  const std::time_t start = MakeLocalTime(2026, 6, 17, 10, 15, 0);
  const std::time_t nextDay = MakeLocalTime(2026, 6, 18, 0, 0, 0);

  policy.Configure(Logme::TIME_ROTATION_DAILY, start);

  std::time_t completedArchiveTime = 0;
  EXPECT_FALSE(policy.ShouldRotate(nextDay - 1, completedArchiveTime));
  EXPECT_TRUE(policy.ShouldRotate(nextDay, completedArchiveTime));
  EXPECT_EQ(completedArchiveTime, MakeLocalTime(2026, 6, 17, 0, 0, 0));
}

TEST(SizeLimitPolicy, WeeklyRotationPolicyUsesMondayPeriodStart)
{
  Logme::FileTimeRotationPolicy policy;
  const std::time_t start = MakeLocalTime(2026, 6, 17, 10, 15, 0);
  const std::time_t nextWeek = MakeLocalTime(2026, 6, 22, 0, 0, 0);

  policy.Configure(Logme::TIME_ROTATION_WEEKLY, start);

  std::time_t completedArchiveTime = 0;
  EXPECT_FALSE(policy.ShouldRotate(nextWeek - 1, completedArchiveTime));
  EXPECT_TRUE(policy.ShouldRotate(nextWeek, completedArchiveTime));
  EXPECT_EQ(completedArchiveTime, MakeLocalTime(2026, 6, 15, 0, 0, 0));
}

TEST(SizeLimitPolicy, MonthlyRotationPolicyUsesFirstDayPeriodStart)
{
  Logme::FileTimeRotationPolicy policy;
  const std::time_t start = MakeLocalTime(2026, 6, 17, 10, 15, 0);
  const std::time_t nextMonth = MakeLocalTime(2026, 7, 1, 0, 0, 0);

  policy.Configure(Logme::TIME_ROTATION_MONTHLY, start);

  std::time_t completedArchiveTime = 0;
  EXPECT_FALSE(policy.ShouldRotate(nextMonth - 1, completedArchiveTime));
  EXPECT_TRUE(policy.ShouldRotate(nextMonth, completedArchiveTime));
  EXPECT_EQ(completedArchiveTime, MakeLocalTime(2026, 6, 1, 0, 0, 0));
}
