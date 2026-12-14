#include <Common/TestBackend.h>
#include <Common/TestData.h>

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 26495)
#endif

#include <gtest/gtest.h>

#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#include <Logme/Logme.h>
#include <Logme/Time/datetime.h>
#include <Logme/Utils.h>

#include <regex>

using namespace Logme;

ID CHT{ "test_channel" };
std::shared_ptr<TestBackend> Be;

TEST(OutputFlags, DefaultValue)
{
  OutputFlags expected;
  expected.Value = 0;
  expected.Timestamp = TIME_FORMAT_LOCAL;
  expected.Signature = true;
  expected.Method = true;
  expected.Eol = true;
  expected.ErrorPrefix = true;
  expected.Highlight = true;
  expected.ThreadTransition = true;

  EXPECT_EQ(OutputFlags().Value, expected.Value);
}

TEST(OutputFlags, Channel)
{
  OutputFlags flags;
  flags.Value = 0;
  flags.Signature = true;
  flags.Channel = true;
  Be->Owner->SetFlags(flags);

  Be->Clear();
  LogmeE(CHT, "%s %i", Lorem, 3);
  EXPECT_EQ(Be->Line, std::string("E {") + CHT.Name + "} " + Lorem + " 3");
}

int MyFunction(xint64_t p1, const char* p2)
{
  int rc = 8;
  LogmeP(rc, CHT, ARGS2(p1, p2));

  Logme::Sleep(100);
  return rc;
}

TEST(OutputFlags, Duration)
{
  OutputFlags flags;
  flags.Value = 0;
  flags.Duration = true;
  Be->Owner->SetFlags(flags);

  xint64_t p1 = 0x2300000000LL;
  const char* p2 = "param";
  Be->Clear();

  std::stringstream ss;
  ss << ">> MyFunction(): p1=0x" << std::hex << p1 << ", p2=" << p2 << "";
  std::string line1 = ss.str();

  auto s = GetTimeInMillisec();
  auto rc = MyFunction(p1, p2);
  auto d = GetTimeInMillisec() - s;

  EXPECT_EQ(Be->History.size(), 2);
  EXPECT_EQ(Be->History[0], line1);

  ss.str("");
  ss << "<< MyFunction(): " << rc << " ";
  std::string prefix = ss.str();
  size_t pos = Be->History[1].find(prefix);
  EXPECT_EQ(pos, 0);

  std::string duration(Be->History[1].substr(prefix.length()));
  std::regex r("\\[(\\d+) ms\\]");

  std::smatch m;
  bool f = std::regex_match(duration, m, r);
  EXPECT_EQ(f, true);

  const int MAXDIFF = 50; // 50 ms
  int t = (unsigned int)atoi(m[1].str().c_str());
  int v = std::abs(int(d) - t);
  EXPECT_LE(v, MAXDIFF);
}

TEST(OutputFlags, Eol)
{
  OutputFlags flags;
  flags.Value = 0;
  flags.Eol = true;
  flags.Channel = true;
  Be->Owner->SetFlags(flags);

  Be->Clear();
  LogmeE(CHT, Lorem);
  EXPECT_EQ(Be->Line, std::string("{") + CHT.Name + "} " + Lorem + "\n");
}

TEST(OutputFlags, ErrorPrefix)
{
  OutputFlags flags;
  flags.Value = 0;
  flags.ErrorPrefix = true;
  Be->Owner->SetFlags(flags);

  Be->Clear();
  LogmeD(CHT, "_");
  EXPECT_EQ(Be->Line, "_");

  Be->Clear();
  LogmeI(CHT, "_");
  EXPECT_EQ(Be->Line, "_");

  Be->Clear();
  LogmeW(CHT, "_");
  EXPECT_EQ(Be->Line, "_");

  Be->Clear();
  LogmeE(CHT, "_");
  EXPECT_EQ(Be->Line, "Error: _");

  Be->Clear();
  LogmeC(CHT, "_");
  EXPECT_EQ(Be->Line, "Critical: _");
}

TEST(OutputFlags, Location)
{
  Module mod(__FILE__);

  OutputFlags flags;
  flags.Value = 0;
  Be->Owner->SetFlags(flags);

  Be->Clear();
  LogmeE(CHT, "_");
  EXPECT_EQ(Be->Line, "_");

  flags.Location = DETALITY_SHORT;
  Be->Owner->SetFlags(flags);
  auto line = __LINE__; LogmeE(CHT, "_");
  EXPECT_EQ(Be->Line, std::string(mod.GetShortName()) + "(" + std::to_string(line) + "): _");

  flags.Location = DETALITY_FULL;
  Be->Owner->SetFlags(flags);
  line = __LINE__; LogmeE(CHT, "_");
  EXPECT_EQ(Be->Line, std::string(mod.FullName) + "(" + std::to_string(line) + "): _");
}

void TestProc()
{
  LogmeI(CHT, "_");
}

TEST(OutputFlags, Method)
{
  OutputFlags flags;
  flags.Value = 0;
  flags.Method = true;
  Be->Owner->SetFlags(flags);

  Be->Clear();
  TestProc();
  EXPECT_EQ(Be->Line, std::string("TestProc(): _"));
}

TEST(OutputFlags, ProcessID)
{
  OutputFlags flags;
  flags.Value = 0;
  flags.ProcessID = true;
  Be->Owner->SetFlags(flags);

  const char* text = "noting";
  
  std::stringstream ss;
  ss << "[" << std::uppercase << std::hex << GetCurrentProcessId() << "] ";
  auto str = ss.str() + text;

  Be->Clear();
  LogmeI(CHT, "%s", text);
  EXPECT_EQ(Be->Line, str);
}

TEST(OutputFlags, ProcessAndThreadID)
{
  OutputFlags flags;
  flags.Value = 0;
  flags.ProcessID = true;
  flags.ThreadID = true;
  Be->Owner->SetFlags(flags);

  const char* text = "noting";

  std::stringstream ss;
  ss << "[" << std::uppercase << std::hex << GetCurrentProcessId() << ":" << GetCurrentThreadId() << "] ";
  auto str = ss.str() + text;

  Be->Clear();
  LogmeI(CHT, "%s", text);
  EXPECT_EQ(Be->Line, str);
}

TEST(OutputFlags, Signature)
{
  OutputFlags flags;
  flags.Value = 0;
  flags.Signature = true;
  Be->Owner->SetFlags(flags);

  const char* text = "something";

  Be->Clear();
  LogmeD(CHT, text);
  EXPECT_EQ(Be->Line, std::string("D ") + text);

  Be->Clear();
  LogmeI(CHT, text);
  EXPECT_EQ(Be->Line, std::string("  ") + text);

  Be->Clear();
  LogmeW(CHT, text);
  EXPECT_EQ(Be->Line, std::string("W ") + text);

  Be->Clear();
  LogmeE(CHT, text);
  EXPECT_EQ(Be->Line, std::string("E ") + text);

  Be->Clear();
  LogmeC(CHT, text);
  EXPECT_EQ(Be->Line, std::string("C ") + text);
}

TEST(OutputFlags, ThreadID)
{
  OutputFlags flags;
  flags.Value = 0;
  flags.ThreadID = true;
  Be->Owner->SetFlags(flags);

  const char* text = "bbb";

  std::stringstream ss;
  ss << "[:" << std::uppercase << std::hex << GetCurrentThreadId() << "] ";
  auto str = ss.str() + text;

  Be->Clear();
  LogmeI(CHT, "%s", text);
  EXPECT_EQ(Be->Line, str);
}

void SetTestThreadName(const char* name)
{
  Be->Owner->SetThreadName(GetCurrentThreadId(), name, false);
}

void SetThreadNameOutputFlags(
  bool processID
  , bool threadID
  , bool threadTransition
  , OutputFormat format = OUTPUT_TEXT
)
{
  OutputFlags flags;
  flags.Value = 0;
  flags.ProcessID = processID;
  flags.ThreadID = threadID;
  flags.ThreadTransition = threadTransition;
  flags.Format = format;
  Be->Owner->SetFlags(flags);
}

void WriteTestThreadNameMessage(
  Override* ovr = nullptr
  , const char* text = "message"
)
{
  ContextCache cache;
  Context context = LOGME_CONTEXT(cache, Level::LEVEL_INFO, &CHT, &SUBSID);
  context.Ovr = ovr;
  context.SetText(text);
  Be->Owner->Display(context);
}

void ExpectThreadNameMessage(const std::string& name, size_t index)
{
  ASSERT_LT(index, Be->History.size());
  EXPECT_NE(Be->History[index].find(name + "] message"), std::string::npos)
    << Be->History[index];
  EXPECT_EQ(Be->History[index].find(" -> "), std::string::npos)
    << Be->History[index];
}

TEST(OutputFlags, ThreadNameDoesNotPrintReturnWithoutForwardTransition)
{
  SetThreadNameOutputFlags(false, true, true);

  SetTestThreadName("Name1");
  Be->Clear();

  {
    ThreadName threadName(Be->Owner, "Name2");
  }

  EXPECT_TRUE(Be->History.empty());

  WriteTestThreadNameMessage();
  ASSERT_EQ(Be->History.size(), 1);
  ExpectThreadNameMessage("Name1", 0);
  SetTestThreadName(nullptr);
}

TEST(OutputFlags, ThreadNamePrintsReturnAfterForwardTransition)
{
  SetThreadNameOutputFlags(false, true, true);

  SetTestThreadName("Name1");
  Be->Clear();

  {
    ThreadName threadName(Be->Owner, "Name2");
    WriteTestThreadNameMessage();
  }

  ASSERT_EQ(Be->History.size(), 2);
  EXPECT_NE(Be->History[0].find("Name1 -> Name2] message"), std::string::npos);
  EXPECT_NE(Be->History[1].find("Name2 -> Name1] ."), std::string::npos);
  SetTestThreadName(nullptr);
}

TEST(OutputFlags, ThreadNamePrintsReturnForUnnamedThread)
{
  SetThreadNameOutputFlags(false, true, true);

  SetTestThreadName(nullptr);
  Be->Clear();

  {
    ThreadName threadName(Be->Owner, "Name2");
    WriteTestThreadNameMessage();
  }

  ASSERT_EQ(Be->History.size(), 2);
  EXPECT_NE(Be->History[0].find(" -> Name2] message"), std::string::npos)
    << Be->History[0];
  EXPECT_NE(Be->History[1].find("Name2 -> "), std::string::npos)
    << Be->History[1];
  EXPECT_NE(Be->History[1].find("] ."), std::string::npos)
    << Be->History[1];
}

TEST(OutputFlags, ThreadNameDoesNotPrintReturnWhenTransitionsAreDisabled)
{
  SetThreadNameOutputFlags(false, true, false);

  SetTestThreadName("Name1");
  Be->Clear();

  {
    ThreadName threadName(Be->Owner, "Name2");
    WriteTestThreadNameMessage();
  }

  ASSERT_EQ(Be->History.size(), 1);
  ExpectThreadNameMessage("Name2", 0);

  SetThreadNameOutputFlags(false, true, true);
  WriteTestThreadNameMessage();
  ASSERT_EQ(Be->History.size(), 2);
  ExpectThreadNameMessage("Name1", 1);
  SetTestThreadName(nullptr);
}

TEST(OutputFlags, ThreadNameDoesNotPrintReturnWhenTransitionsBecomeEnabledAfterSuppressedForwardTransition)
{
  SetThreadNameOutputFlags(false, true, false);

  SetTestThreadName("Name1");
  Be->Clear();

  {
    ThreadName threadName(Be->Owner, "Name2");
    WriteTestThreadNameMessage();
    SetThreadNameOutputFlags(false, true, true);
  }

  ASSERT_EQ(Be->History.size(), 1);
  ExpectThreadNameMessage("Name2", 0);

  WriteTestThreadNameMessage();
  ASSERT_EQ(Be->History.size(), 2);
  ExpectThreadNameMessage("Name1", 1);
  SetTestThreadName(nullptr);
}

TEST(OutputFlags, ThreadNameDoesNotPrintReturnWhenChannelDoesNotOutputForwardContext)
{
  SetThreadNameOutputFlags(false, true, true);

  SetTestThreadName("Name1");
  Be->Clear();
  Be->Owner->SetEnabled(false);

  {
    ThreadName threadName(Be->Owner, "Name2");
    WriteTestThreadNameMessage();
  }

  EXPECT_TRUE(Be->History.empty());
  Be->Owner->SetEnabled(true);

  WriteTestThreadNameMessage();
  ASSERT_EQ(Be->History.size(), 1);
  ExpectThreadNameMessage("Name1", 0);
  SetTestThreadName(nullptr);
}

TEST(OutputFlags, ThreadNameDoesNotPrintReturnWhenThreadIDIsDisabled)
{
  SetThreadNameOutputFlags(false, false, true);

  SetTestThreadName("Name1");
  Be->Clear();

  {
    ThreadName threadName(Be->Owner, "Name2");
    WriteTestThreadNameMessage();
  }

  ASSERT_EQ(Be->History.size(), 1);
  EXPECT_EQ(Be->History[0], "message");

  SetThreadNameOutputFlags(false, true, true);
  WriteTestThreadNameMessage();
  ASSERT_EQ(Be->History.size(), 2);
  ExpectThreadNameMessage("Name1", 1);
  SetTestThreadName(nullptr);
}

TEST(OutputFlags, ThreadNameDoesNotPrintReturnWhenOnlyProcessIDIsEnabled)
{
  SetThreadNameOutputFlags(true, false, true);

  SetTestThreadName("Name1");
  Be->Clear();

  {
    ThreadName threadName(Be->Owner, "Name2");
    WriteTestThreadNameMessage();
  }

  ASSERT_EQ(Be->History.size(), 1);
  EXPECT_NE(Be->History[0].find("] message"), std::string::npos)
    << Be->History[0];
  EXPECT_EQ(Be->History[0].find("Name1"), std::string::npos)
    << Be->History[0];
  EXPECT_EQ(Be->History[0].find("Name2"), std::string::npos)
    << Be->History[0];

  SetThreadNameOutputFlags(false, true, true);
  WriteTestThreadNameMessage();
  ASSERT_EQ(Be->History.size(), 2);
  ExpectThreadNameMessage("Name1", 1);
  SetTestThreadName(nullptr);
}

TEST(OutputFlags, ThreadNameDoesNotPrintReturnWithJsonOutput)
{
  SetThreadNameOutputFlags(false, true, true, OUTPUT_JSON);

  SetTestThreadName("Name1");
  Be->Clear();

  {
    ThreadName threadName(Be->Owner, "Name2");
    WriteTestThreadNameMessage();
  }

  ASSERT_EQ(Be->History.size(), 1);
  EXPECT_NE(Be->History[0].find("\"message\":\"message\""), std::string::npos)
    << Be->History[0];
  EXPECT_EQ(Be->History[0].find("Name1"), std::string::npos)
    << Be->History[0];
  EXPECT_EQ(Be->History[0].find("Name2"), std::string::npos)
    << Be->History[0];

  SetThreadNameOutputFlags(false, true, true);
  WriteTestThreadNameMessage();
  ASSERT_EQ(Be->History.size(), 2);
  ExpectThreadNameMessage("Name1", 1);
  SetTestThreadName(nullptr);
}

TEST(OutputFlags, ThreadNameDoesNotPrintReturnWithXmlOutput)
{
  SetThreadNameOutputFlags(false, true, true, OUTPUT_XML);

  SetTestThreadName("Name1");
  Be->Clear();

  {
    ThreadName threadName(Be->Owner, "Name2");
    WriteTestThreadNameMessage();
  }

  ASSERT_EQ(Be->History.size(), 1);
  EXPECT_NE(Be->History[0].find("<message>message</message>"), std::string::npos)
    << Be->History[0];
  EXPECT_EQ(Be->History[0].find("Name1"), std::string::npos)
    << Be->History[0];
  EXPECT_EQ(Be->History[0].find("Name2"), std::string::npos)
    << Be->History[0];

  SetThreadNameOutputFlags(false, true, true);
  WriteTestThreadNameMessage();
  ASSERT_EQ(Be->History.size(), 2);
  ExpectThreadNameMessage("Name1", 1);
  SetTestThreadName(nullptr);
}

TEST(OutputFlags, ThreadNameDoesNotPrintReturnWhenOverrideRemovesTransition)
{
  SetThreadNameOutputFlags(false, true, true);

  SetTestThreadName("Name1");
  Be->Clear();

  {
    ThreadName threadName(Be->Owner, "Name2");
    Override ovr;
    ovr.Remove.ThreadTransition = true;
    WriteTestThreadNameMessage(&ovr);
  }

  ASSERT_EQ(Be->History.size(), 1);
  ExpectThreadNameMessage("Name2", 0);

  WriteTestThreadNameMessage();
  ASSERT_EQ(Be->History.size(), 2);
  ExpectThreadNameMessage("Name1", 1);
  SetTestThreadName(nullptr);
}

TEST(OutputFlags, ThreadNameDoesNotPrintReturnWhenTransitionLoggingIsDisabled)
{
  SetThreadNameOutputFlags(false, true, true);

  SetTestThreadName("Name1");
  Be->Clear();

  {
    ThreadName threadName(Be->Owner, "Name2", false);
    WriteTestThreadNameMessage();
  }

  ASSERT_EQ(Be->History.size(), 1);
  ExpectThreadNameMessage("Name2", 0);

  WriteTestThreadNameMessage();
  ASSERT_EQ(Be->History.size(), 2);
  ExpectThreadNameMessage("Name1", 1);
  SetTestThreadName(nullptr);
}

TEST(OutputFlags, ThreadNameTracksForwardTransitionsPerScope)
{
  SetThreadNameOutputFlags(false, true, true);

  SetTestThreadName("Name1");
  Be->Clear();

  {
    ThreadName outer(Be->Owner, "Name2");

    {
      ThreadName inner(Be->Owner, "Name3");
      WriteTestThreadNameMessage();
    }
  }

  ASSERT_EQ(Be->History.size(), 2);
  EXPECT_NE(Be->History[0].find("Name2 -> Name3] message"), std::string::npos);
  EXPECT_NE(Be->History[1].find("Name3 -> Name2] ."), std::string::npos);

  WriteTestThreadNameMessage();
  ASSERT_EQ(Be->History.size(), 3);
  ExpectThreadNameMessage("Name1", 2);
  SetTestThreadName(nullptr);
}

TEST(OutputFlags, All)
{
  OutputFlags flags;
  flags.Value = 0x0FFFFFFF;
  Be->Owner->SetFlags(flags);

  LOGME_SUBSYSTEM(sid, "subs1");

  Be->Clear();
  LogmeE(CHT, sid, "test");

  printf("%s\n", Be->Line.c_str());
}

TEST(OutputFlags, Subsystem)
{
  OutputFlags flags;
  flags.Value = 0;
  flags.Subsystem = true;
  Be->Owner->SetFlags(flags);

  Be->Clear();
  LogmeE(CHT, "test");
  EXPECT_EQ(Be->Line.starts_with("test"), true);

  LOGME_SUBSYSTEM(SUBSID, "sb");

  Be->Clear();
  LOGME_SUBSYSTEM(sid, "subsystem1");
  LogmeE(CHT, sid, "test");
  EXPECT_EQ(Be->Line.starts_with("#subsyste"), true);

  Be->Clear();
  LogmeE(CHT, "test");
  EXPECT_EQ(Be->Line.starts_with("#sb"), true);
}


TEST(OutputFlags, Json)
{
  ResetOutputFieldNames();

  OutputFlags flags;
  flags.Value = 0;
  flags.Format = OUTPUT_JSON;
  flags.Signature = true;
  flags.Channel = true;
  flags.Method = true;
  Be->Owner->SetFlags(flags);

  Be->Clear();
  LogmeE(CHT, "hello \"world\"");
  const std::string shortMethod =
    std::string("{\"level\":\"error\",\"channel\":\"")
    + CHT.Name
    + "\",\"method\":\"TestBody\",\"message\":\"hello \\\"world\\\"\"}";
  const std::string fullMethod =
    std::string("{\"level\":\"error\",\"channel\":\"")
    + CHT.Name
    + "\",\"method\":\"OutputFlags_Json_Test::TestBody\",\"message\":\"hello \\\"world\\\"\"}";
  EXPECT_TRUE(Be->Line == shortMethod || Be->Line == fullMethod)
    << Be->Line;
}

TEST(OutputFlags, JsonCustomFieldNames)
{
  ResetOutputFieldNames();
  SetOutputFieldName(OUTPUT_FIELD_MESSAGE, "msg");
  SetOutputFieldName(OUTPUT_FIELD_LEVEL, "lvl");

  OutputFlags flags;
  flags.Value = 0;
  flags.Format = OUTPUT_JSON;
  flags.Signature = true;
  Be->Owner->SetFlags(flags);

  Be->Clear();
  LogmeW(CHT, "custom");
  EXPECT_EQ(Be->Line, "{\"lvl\":\"warn\",\"msg\":\"custom\"}");

  ResetOutputFieldNames();
}

TEST(OutputFlags, Xml)
{
  ResetOutputFieldNames();

  OutputFlags flags;
  flags.Value = 0;
  flags.Format = OUTPUT_XML;
  flags.Signature = true;
  flags.Channel = true;
  flags.Method = true;
  Be->Owner->SetFlags(flags);

  Be->Clear();
  LogmeE(CHT, "a < b && c > d");
  const std::string shortMethod =
    std::string("<event><level>error</level><channel>")
    + CHT.Name
    + "</channel><method>TestBody</method><message>a &lt; b &amp;&amp; c &gt; d</message></event>";
  const std::string fullMethod =
    std::string("<event><level>error</level><channel>")
    + CHT.Name
    + "</channel><method>OutputFlags_Xml_Test::TestBody</method><message>a &lt; b &amp;&amp; c &gt; d</message></event>";
  EXPECT_TRUE(Be->Line == shortMethod || Be->Line == fullMethod)
    << Be->Line;
}

TEST(OutputFlags, Timestamp)
{
  OutputFlags flags;
  flags.Value = 0;
  Be->Owner->SetFlags(flags);

  Be->Clear();
  LogmeE(CHT, Lorem);
  EXPECT_EQ(Be->Line, Lorem);

  flags.Timestamp = TIME_FORMAT_LOCAL;
  Be->Owner->SetFlags(flags);
  LogmeE(CHT, "_");

  std::regex r("(\\d{4})-(\\d{2})-(\\d{2})\\s(\\d{2}):(\\d{2}):(\\d{2}):(\\d{3})\\s_");
  
  std::smatch m;
  bool f = std::regex_match(Be->Line, m, r);
  EXPECT_EQ(f, true);

  DateTime dt(
    DTK_LOCAL
    , atoi(m[1].str().c_str())
    , atoi(m[2].str().c_str())
    , atoi(m[3].str().c_str())
    , atoi(m[4].str().c_str())
    , atoi(m[5].str().c_str())
    , atoi(m[6].str().c_str())
    , atoi(m[7].str().c_str())
  );
  auto t = DateTime::Now();
  auto d = t - dt;
  const TicksType MAXDIFF = 100; // 100 ms
  EXPECT_LE(d, MAXDIFF);

  flags.Timestamp = TIME_FORMAT_TZ;
  Be->Owner->SetFlags(flags);
  LogmeE(CHT, "_");

  std::regex rtz("(\\d{4})-(\\d{2})-(\\d{2})T(\\d{2}):(\\d{2}):(\\d{2})(\\+|\\-)(\\d{2}):(\\d{2})\\s_");
  f = std::regex_match(Be->Line, m, rtz);
  EXPECT_EQ(f, true);

  flags.Timestamp = TIME_FORMAT_UTC;
  Be->Owner->SetFlags(flags);
  LogmeE(CHT, "_");

  f = std::regex_match(Be->Line, m, r);
  EXPECT_EQ(f, true);

  DateTime dtu(
    DTK_UTC
    , atoi(m[1].str().c_str())
    , atoi(m[2].str().c_str())
    , atoi(m[3].str().c_str())
    , atoi(m[4].str().c_str())
    , atoi(m[5].str().c_str())
    , atoi(m[6].str().c_str())
    , 0
  );
  t = DateTime::NowUtc();
  d = t - dtu;
  const TicksType MAXDIFFUTC = 2000; // 2 sec
  EXPECT_LE(d, MAXDIFFUTC);
}

int main(int argc, char* argv[])
{
  ::testing::InitGoogleTest(&argc, argv);

  auto ch = Instance->CreateChannel(CHT);
  Be = std::make_shared<TestBackend>(ch);
  ch->SetFilterLevel(LEVEL_DEBUG);
  ch->AddBackend(Be);

  return RUN_ALL_TESTS();
}
