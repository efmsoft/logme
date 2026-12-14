#include <Common/TestBackend.h>

#include <gtest/gtest.h>

#include <Logme/Context.h>
#include <Logme/FastFormat.h>
#include <Logme/Logme.h>
#include <Logme/Utils.h>

#include <charconv>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

Logme::ID CHT{ "fast_format" };
std::shared_ptr<TestBackend> Be;

static bool TryFormat(
  Logme::ContextCache& cache
  , const char* format
  , char* buffer
  , size_t bufferSize
  , size_t* outLen
  , ...
)
{
  Logme::Context context(cache, Logme::LEVEL_INFO, &CHT, nullptr);

  va_list args;
  va_start(args, outLen);
  bool rc = Logme::TryFastFormat(
    context
    , buffer
    , bufferSize
    , format
    , args
    , outLen
  );
  va_end(args);

  return rc;
}

static void ExpectReady(const Logme::ContextCache& cache)
{
  EXPECT_EQ(
    cache.State.load(std::memory_order_acquire)
    , Logme::ContextCacheState::READY
  );
}

static bool FormatFast(
  Logme::ContextCache& cache
  , char* buffer
  , size_t bufferSize
  , const char* format
  , size_t* outputSize
  , va_list args
)
{
  Logme::Context context(cache, Logme::LEVEL_INFO, &CHT, nullptr);

  return Logme::TryFastFormat(
    context
    , buffer
    , bufferSize
    , format
    , args
    , outputSize
  );
}

static void ExpectCacheHitFitsBufferHint(
  Logme::ContextCache& cache
  , const char* format
  , const char* expected
  , ...
)
{
  char warmup[128]{};
  size_t warmupSize = 0;

  va_list args;
  va_start(args, expected);
  bool rc = FormatFast(
    cache
    , warmup
    , sizeof(warmup)
    , format
    , &warmupSize
    , args
  );
  va_end(args);

  ASSERT_TRUE(rc);
  ASSERT_STREQ(warmup, expected);
  ASSERT_EQ(warmupSize, std::strlen(expected));
  ASSERT_NE(cache.Ffe.BufferSizeHint, 0);
  ASSERT_GE(
    cache.Ffe.BufferSizeHint
    , std::strlen(expected) + 2
  );

  std::vector<char> cached(cache.Ffe.BufferSizeHint);
  size_t cachedSize = 0;

  va_start(args, expected);
  rc = FormatFast(
    cache
    , cached.data()
    , cached.size() - 1
    , format
    , &cachedSize
    , args
  );
  va_end(args);

  EXPECT_TRUE(rc);
  EXPECT_STREQ(cached.data(), expected);
  EXPECT_EQ(cachedSize, std::strlen(expected));
}

static void ExpectLoggerCacheHitOutput(
  void (*logProc)()
  , const char* expected
)
{
  Be->Clear();
  logProc();
  EXPECT_EQ(Be->Line, expected);

  Be->Clear();
  logProc();
  EXPECT_EQ(Be->Line, expected);
}

static void LogBoundedThenString(int fd, const char* file)
{
  LogmeI(CHT, "fd=%d file=%s", fd, file);
}

static void LogStringThenBounded(const char* file, int fd)
{
  LogmeI(CHT, "file=%s fd=%d", file, fd);
}

static void LogLiteralAtBufferHintBoundary()
{
  LogmeI(CHT, "Starting H1 protocol connection");
}

static void LogSignedAtBufferHintBoundary()
{
  LogmeI(
    CHT
    , "01234567890123456789%d"
    , std::numeric_limits<int>::min()
  );
}

static void LogIntegerAtBufferHintBoundary()
{
  LogmeI(
    CHT
    , "01234567890123456789%i"
    , std::numeric_limits<int>::min()
  );
}

static void LogUnsignedAtBufferHintBoundary()
{
  LogmeI(
    CHT
    , "012345678901234567890%u"
    , std::numeric_limits<unsigned int>::max()
  );
}

static void LogTwoBoundedAtBufferHintBoundary()
{
  LogmeI(
    CHT
    , "1234%d5678%u90"
    , std::numeric_limits<int>::min()
    , std::numeric_limits<unsigned int>::max()
  );
}

TEST(FastFormat, LiteralUsesFastPathAndBufferSizeHint)
{
  Logme::ContextCache cache;
  char buffer[128]{};
  size_t outLen = 0;

  bool rc = TryFormat(
    cache
    , "literal text"
    , buffer
    , sizeof(buffer)
    , &outLen
  );

  EXPECT_TRUE(rc);
  EXPECT_STREQ(buffer, "literal text");
  EXPECT_EQ(outLen, std::strlen("literal text"));
  ExpectReady(cache);
  EXPECT_EQ(cache.Ffe.Kind1, Logme::FastFormatKind::LITERAL);
  EXPECT_EQ(cache.Ffe.SpecCount, 0);
  EXPECT_GT(cache.Ffe.BufferSizeHint, 0);
}

TEST(FastFormat, BoundedOneSpecifierUsesFastPathAndBufferSizeHint)
{
  Logme::ContextCache cache;
  char buffer[128]{};
  size_t outLen = 0;

  bool rc = TryFormat(
    cache
    , "value=%d"
    , buffer
    , sizeof(buffer)
    , &outLen
    , 42
  );

  EXPECT_TRUE(rc);
  EXPECT_STREQ(buffer, "value=42");
  EXPECT_EQ(outLen, std::strlen("value=42"));
  ExpectReady(cache);
  EXPECT_EQ(cache.Ffe.Kind1, Logme::FastFormatKind::FORMAT_D);
  EXPECT_EQ(cache.Ffe.SpecCount, 1);
  EXPECT_GT(cache.Ffe.BufferSizeHint, 0);
}

TEST(FastFormat, BoundedTwoSpecifiersUseFastPathAndBufferSizeHint)
{
  Logme::ContextCache cache;
  char buffer[128]{};
  size_t outLen = 0;

  bool rc = TryFormat(
    cache
    , "a=%d b=%u"
    , buffer
    , sizeof(buffer)
    , &outLen
    , -7
    , 77u
  );

  EXPECT_TRUE(rc);
  EXPECT_STREQ(buffer, "a=-7 b=77");
  EXPECT_EQ(outLen, std::strlen("a=-7 b=77"));
  ExpectReady(cache);
  EXPECT_EQ(cache.Ffe.Kind1, Logme::FastFormatKind::FORMAT_D);
  EXPECT_EQ(cache.Ffe.Kind2, Logme::FastFormatKind::FORMAT_U);
  EXPECT_EQ(cache.Ffe.SpecCount, 2);
  EXPECT_GT(cache.Ffe.BufferSizeHint, 0);
}

TEST(FastFormat, StringOneSpecifierUsesFastPathWithoutBufferSizeHint)
{
  Logme::ContextCache cache;
  char buffer[128]{};
  size_t outLen = 0;

  bool rc = TryFormat(
    cache
    , "file=%s"
    , buffer
    , sizeof(buffer)
    , &outLen
    , "test.log"
  );

  EXPECT_TRUE(rc);
  EXPECT_STREQ(buffer, "file=test.log");
  EXPECT_EQ(outLen, std::strlen("file=test.log"));
  ExpectReady(cache);
  EXPECT_EQ(cache.Ffe.Kind1, Logme::FastFormatKind::FORMAT_S);
  EXPECT_EQ(cache.Ffe.SpecCount, 1);
  EXPECT_EQ(cache.Ffe.BufferSizeHint, 0);
}

TEST(FastFormat, BoundedThenStringUsesFastPathWithoutBufferSizeHint)
{
  Logme::ContextCache cache;
  char buffer[128]{};
  size_t outLen = 0;

  bool rc = TryFormat(
    cache
    , "fd=%d file=%s"
    , buffer
    , sizeof(buffer)
    , &outLen
    , 3
    , "test.log"
  );

  EXPECT_TRUE(rc);
  EXPECT_STREQ(buffer, "fd=3 file=test.log");
  EXPECT_EQ(outLen, std::strlen("fd=3 file=test.log"));
  ExpectReady(cache);
  EXPECT_EQ(cache.Ffe.Kind1, Logme::FastFormatKind::FORMAT_D);
  EXPECT_EQ(cache.Ffe.Kind2, Logme::FastFormatKind::FORMAT_S);
  EXPECT_EQ(cache.Ffe.SpecCount, 2);
  EXPECT_EQ(cache.Ffe.BufferSizeHint, 0);
}

TEST(FastFormat, StringThenBoundedUsesFastPathWithoutBufferSizeHint)
{
  Logme::ContextCache cache;
  char buffer[128]{};
  size_t outLen = 0;

  bool rc = TryFormat(
    cache
    , "file=%s fd=%d"
    , buffer
    , sizeof(buffer)
    , &outLen
    , "test.log"
    , 3
  );

  EXPECT_TRUE(rc);
  EXPECT_STREQ(buffer, "file=test.log fd=3");
  EXPECT_EQ(outLen, std::strlen("file=test.log fd=3"));
  ExpectReady(cache);
  EXPECT_EQ(cache.Ffe.Kind1, Logme::FastFormatKind::FORMAT_S);
  EXPECT_EQ(cache.Ffe.Kind2, Logme::FastFormatKind::FORMAT_D);
  EXPECT_EQ(cache.Ffe.SpecCount, 2);
  EXPECT_EQ(cache.Ffe.BufferSizeHint, 0);
}

TEST(FastFormat, MoreThanTwoSpecifiersDisableFastPath)
{
  Logme::ContextCache cache;
  char buffer[128]{};
  size_t outLen = 0;

  bool rc = TryFormat(
    cache
    , "a=%d b=%d c=%d"
    , buffer
    , sizeof(buffer)
    , &outLen
    , 1
    , 2
    , 3
  );

  EXPECT_FALSE(rc);
  EXPECT_STREQ(buffer, "");
  EXPECT_EQ(outLen, 0u);
  ExpectReady(cache);
  EXPECT_EQ(cache.Ffe.Kind1, Logme::FastFormatKind::NONE);
  EXPECT_EQ(cache.Ffe.SpecCount, 0);
  EXPECT_EQ(cache.Ffe.BufferSizeHint, 0);
}

TEST(FastFormat, UnsupportedSpecifierDisablesFastPath)
{
  Logme::ContextCache cache;
  char buffer[128]{};
  size_t outLen = 0;

  bool rc = TryFormat(
    cache
    , "value=%lld"
    , buffer
    , sizeof(buffer)
    , &outLen
    , 42LL
  );

  EXPECT_FALSE(rc);
  EXPECT_STREQ(buffer, "");
  EXPECT_EQ(outLen, 0u);
  ExpectReady(cache);
  EXPECT_EQ(cache.Ffe.Kind1, Logme::FastFormatKind::NONE);
  EXPECT_EQ(cache.Ffe.SpecCount, 0);
  EXPECT_EQ(cache.Ffe.BufferSizeHint, 0);
}

TEST(FastFormat, LongFormatDisablesFastPath)
{
  Logme::ContextCache cache;
  char buffer[128]{};
  size_t outLen = 0;

  bool rc = TryFormat(
    cache
    , "012345678901234567890123456789012345678901234567"
    , buffer
    , sizeof(buffer)
    , &outLen
  );

  EXPECT_FALSE(rc);
  EXPECT_STREQ(buffer, "");
  EXPECT_EQ(outLen, 0u);
  ExpectReady(cache);
  EXPECT_EQ(cache.Ffe.Kind1, Logme::FastFormatKind::NONE);
  EXPECT_EQ(cache.Ffe.SpecCount, 0);
  EXPECT_EQ(cache.Ffe.BufferSizeHint, 0);
}

TEST(FastFormat, LoggerCacheHitDoesNotTruncateBoundedThenString)
{
  Logme::OutputFlags flags;
  flags.Value = 0;
  Be->Owner->SetFlags(flags);

  const char* file = "/opt/nfs/var/log/nfs_2026_05_10_19_50_23.log";

  Be->Clear();
  LogBoundedThenString(3, file);
  EXPECT_EQ(Be->Line, std::string("fd=3 file=") + file);

  Be->Clear();
  LogBoundedThenString(4, file);
  EXPECT_EQ(Be->Line, std::string("fd=4 file=") + file);
}

TEST(FastFormat, CacheHitBufferHintReservesLoggerAndTerminatorForLiteral)
{
  Logme::ContextCache cache;

  ExpectCacheHitFitsBufferHint(
    cache
    , "1234567890123456789012345678901"
    , "1234567890123456789012345678901"
  );
}

TEST(FastFormat, CacheHitBufferHintReservesLoggerAndTerminatorForSignedDecimal)
{
  Logme::ContextCache cache;

  ExpectCacheHitFitsBufferHint(
    cache
    , "01234567890123456789%d"
    , "01234567890123456789-2147483648"
    , std::numeric_limits<int>::min()
  );
}

TEST(FastFormat, CacheHitBufferHintReservesLoggerAndTerminatorForInteger)
{
  Logme::ContextCache cache;

  ExpectCacheHitFitsBufferHint(
    cache
    , "01234567890123456789%i"
    , "01234567890123456789-2147483648"
    , std::numeric_limits<int>::min()
  );
}

TEST(FastFormat, CacheHitBufferHintReservesLoggerAndTerminatorForUnsigned)
{
  Logme::ContextCache cache;

  ExpectCacheHitFitsBufferHint(
    cache
    , "012345678901234567890%u"
    , "0123456789012345678904294967295"
    , std::numeric_limits<unsigned int>::max()
  );
}

TEST(FastFormat, CacheHitBufferHintReservesLoggerAndTerminatorForPointer)
{
  const size_t pointerSize = 2 + sizeof(uintptr_t) * 2;
  ASSERT_LE(pointerSize, 31u);

  const std::string prefix(31 - pointerSize, 'p');
  const std::string format = prefix + "%p";
  const std::string expected =
    prefix + "0x" + std::string(sizeof(uintptr_t) * 2, 'f');

  Logme::ContextCache cache;
  void* pointer = reinterpret_cast<void*>(
    std::numeric_limits<uintptr_t>::max()
  );

  ExpectCacheHitFitsBufferHint(
    cache
    , format.c_str()
    , expected.c_str()
    , pointer
  );
}

TEST(FastFormat, CacheHitBufferHintReservesLoggerAndTerminatorForTwoBoundedSpecifiers)
{
  Logme::ContextCache cache;

  ExpectCacheHitFitsBufferHint(
    cache
    , "1234%d5678%u90"
    , "1234-21474836485678429496729590"
    , std::numeric_limits<int>::min()
    , std::numeric_limits<unsigned int>::max()
  );
}

TEST(FastFormat, LoggerCacheHitDoesNotTruncateBoundedFormatsAtBufferHintBoundary)
{
  Logme::OutputFlags flags;
  flags.Value = 0;
  Be->Owner->SetFlags(flags);

  ExpectLoggerCacheHitOutput(
    LogLiteralAtBufferHintBoundary
    , "Starting H1 protocol connection"
  );
  ExpectLoggerCacheHitOutput(
    LogSignedAtBufferHintBoundary
    , "01234567890123456789-2147483648"
  );
  ExpectLoggerCacheHitOutput(
    LogIntegerAtBufferHintBoundary
    , "01234567890123456789-2147483648"
  );
  ExpectLoggerCacheHitOutput(
    LogUnsignedAtBufferHintBoundary
    , "0123456789012345678904294967295"
  );
  ExpectLoggerCacheHitOutput(
    LogTwoBoundedAtBufferHintBoundary
    , "1234-21474836485678429496729590"
  );
}

TEST(FastFormat, LoggerCacheHitDoesNotTruncateStringThenBounded)
{
  Logme::OutputFlags flags;
  flags.Value = 0;
  Be->Owner->SetFlags(flags);

  const char* file = "/opt/nfs/var/log/rdsman_2026_05_10_19_50_23.log";

  Be->Clear();
  LogStringThenBounded(file, 3);
  EXPECT_EQ(Be->Line, std::string("file=") + file + " fd=3");

  Be->Clear();
  LogStringThenBounded(file, 4);
  EXPECT_EQ(Be->Line, std::string("file=") + file + " fd=4");
}

static std::vector<int> IntSamples()
{
  std::vector<int> values;

  for (int v = -100000; v <= 100000; v++)
    values.push_back(v);

  int64_t power = 1;
  for (int i = 0; i <= 9; i++, power *= 10)
  {
    for (int64_t delta = -1; delta <= 1; delta++)
    {
      int64_t v = power + delta;
      if (v <= std::numeric_limits<int>::max())
      {
        values.push_back((int)v);
        values.push_back((int)-v);
      }
    }
  }

  values.push_back(std::numeric_limits<int>::max());
  values.push_back(std::numeric_limits<int>::max() - 1);
  values.push_back(std::numeric_limits<int>::min());
  values.push_back(std::numeric_limits<int>::min() + 1);

  uint32_t x = 12345;
  for (int i = 0; i < 1000000; i++)
  {
    x = x * 1664525u + 1013904223u;
    values.push_back((int)x);
  }

  return values;
}

TEST(FastFormat, PrintIntJeaiiiMatchesToChars)
{
  for (int v : IntSamples())
  {
    char expected[16];
    auto rc = std::to_chars(expected, expected + sizeof(expected), v);
    ASSERT_EQ(rc.ec, std::errc());
    *rc.ptr = '\0';
    const int expectedLen = (int)(rc.ptr - expected);

    char buffer[16];
    std::memset(buffer, 'x', sizeof(buffer));
    const int len = Logme::PrintIntJeaiii(buffer, 12, v);

    ASSERT_EQ(len, expectedLen) << v;
    ASSERT_STREQ(buffer, expected) << v;
  }
}

TEST(FastFormat, PrintIntJeaiiiRespectsBufferSize)
{
  const int values[] = {
    0, 7, -7, 42, -42, 999, 1000, -12345, 999999, 10000000
    , 123456789, -987654321, 2147483647, (int)0x80000000
  };

  for (int v : values)
  {
    char expected[16];
    auto rc = std::to_chars(expected, expected + sizeof(expected), v);
    ASSERT_EQ(rc.ec, std::errc());
    *rc.ptr = '\0';
    const size_t expectedLen = (size_t)(rc.ptr - expected);

    for (size_t size = 0; size <= 13; size++)
    {
      char buffer[16];
      std::memset(buffer, 'x', sizeof(buffer));
      const int len = Logme::PrintIntJeaiii(buffer, size, v);

      if (size > expectedLen)
      {
        EXPECT_EQ(len, (int)expectedLen) << v << " size=" << size;
        EXPECT_STREQ(buffer, expected) << v << " size=" << size;
      }
      else
      {
        EXPECT_EQ(len, -1) << v << " size=" << size;
      }

      for (size_t i = size; i < sizeof(buffer); i++)
        EXPECT_EQ(buffer[i], 'x') << v << " size=" << size << " i=" << i;
    }
  }

  EXPECT_EQ(Logme::PrintIntJeaiii(nullptr, 16, 1), -1);
}

TEST(FastFormat, UnsignedMatchesSnprintf)
{
  std::vector<unsigned> values;

  for (unsigned v = 0; v <= 100000; v++)
    values.push_back(v);

  uint64_t power = 1;
  for (int i = 0; i <= 9; i++, power *= 10)
  {
    values.push_back((unsigned)(power - 1));
    values.push_back((unsigned)power);
    values.push_back((unsigned)(power + 1));
  }

  values.push_back(std::numeric_limits<unsigned>::max());
  values.push_back(std::numeric_limits<unsigned>::max() - 1);

  uint32_t x = 54321;
  for (int i = 0; i < 1000000; i++)
  {
    x = x * 1664525u + 1013904223u;
    values.push_back(x);
  }

  Logme::ContextCache cache;
  for (unsigned v : values)
  {
    char expected[64];
    std::snprintf(expected, sizeof(expected), "value=%u!", v);

    char buffer[64];
    size_t outLen = 0;
    ASSERT_TRUE(TryFormat(cache, "value=%u!", buffer, sizeof(buffer), &outLen, v)) << v;
    ASSERT_STREQ(buffer, expected) << v;
    ASSERT_EQ(outLen, std::strlen(expected)) << v;
  }

  const unsigned truncated[] = {0, 7, 42, 1000, 123456789, 4294967295u};
  for (unsigned v : truncated)
  {
    for (size_t size = 1; size <= 24; size++)
    {
      char expected[64];
      std::snprintf(expected, size, "value=%u!", v);

      Logme::ContextCache localCache;
      char buffer[64];
      std::memset(buffer, 'x', sizeof(buffer));
      size_t outLen = 0;
      EXPECT_TRUE(TryFormat(localCache, "value=%u!", buffer, size, &outLen, v));
      EXPECT_STREQ(buffer, expected) << v << " size=" << size;
      EXPECT_EQ(outLen, std::strlen(expected)) << v << " size=" << size;

      for (size_t i = size; i < sizeof(buffer); i++)
        EXPECT_EQ(buffer[i], 'x') << v << " size=" << size << " i=" << i;
    }
  }
}

int main(int argc, char* argv[])
{
  ::testing::InitGoogleTest(&argc, argv);

  auto ch = Logme::Instance->CreateChannel(CHT);
  ch->RemoveBackends();
  Be = std::make_shared<TestBackend>(ch);
  ch->AddBackend(Be);

  Logme::OutputFlags flags;
  flags.Value = 0;
  ch->SetFlags(flags);
  ch->SetFilterLevel(Logme::LEVEL_DEBUG);

  return RUN_ALL_TESTS();
}
