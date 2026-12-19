#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <optional>
#include <stdarg.h>
#include <utility>

#include <Logme/Backend/ConsoleBackend.h>
#include <Logme/Backend/DebugBackend.h>
#include <Logme/FastFormat.h>
#include <Logme/File/exe_path.h>
#include <Logme/Logger.h>
#include <Logme/Time/datetime.h>
#include <Logme/Utils.h>

#include "Control/ControlDiscovery.h"
#include "LogStatisticsInternal.h"
#include "StringHelpers.h"


#if defined(_MSC_VER)
#pragma warning(disable : 6255)
#pragma warning(disable : 6262)
#endif

using namespace Logme;

namespace
{
  // Override of a record when its thread has none. Every field is neutral,
  // and the logging path only reads it. Defined before Instance so that it
  // is constructed first.
  Override DefaultOverride;
}

LoggerPtr Logme::Instance = std::make_shared<Logger>();
bool Logme::ShutdownCalled = false;

namespace
{
  // Set when a thread first defines the matching thread-local value, and
  // never cleared. While a flag is false no thread has such a value, so the
  // logging path skips the thread-local lookup. A thread that set a value
  // always sees its own store to the flag.
  std::atomic<bool> ThreadChannelUsed(false);
  std::atomic<bool> ThreadOverrideUsed(false);
  std::atomic<bool> ThreadSubsystemUsed(false);
  std::atomic<bool> ThreadLogConditionUsed(false);

  thread_local bool HasThreadChannel = false;
  thread_local SafeID CurrentThreadChannel;

  thread_local bool HasThreadOverride = false;
  thread_local Override CurrentThreadOverride;

  thread_local bool HasThreadSubsystem = false;
  thread_local SID CurrentThreadSubsystem;

  thread_local bool HasThreadLogCondition = false;
  thread_local bool CurrentThreadLogCondition = true;

  bool HasThreadChannelValue()
  {
    return ThreadChannelUsed.load(std::memory_order_relaxed) && HasThreadChannel;
  }

  bool HasThreadOverrideValue()
  {
    return ThreadOverrideUsed.load(std::memory_order_relaxed) && HasThreadOverride;
  }

  bool HasThreadSubsystemValue()
  {
    return ThreadSubsystemUsed.load(std::memory_order_relaxed) && HasThreadSubsystem;
  }

  bool HasThreadLogConditionValue()
  {
    return ThreadLogConditionUsed.load(std::memory_order_relaxed) && HasThreadLogCondition;
  }

  // Override for a record of the current thread: a copy of the thread
  // override, placed in storage, or the shared default when there is none.
  Override* SelectThreadOverride(std::optional<Override>& storage)
  {
    if (!HasThreadOverrideValue())
      return &DefaultOverride;

    storage.emplace(CurrentThreadOverride);
    return &*storage;
  }
}

Logger::Logger()
  : HomeDirectoryWatchDog(HomeDirectory, std::bind(&Logger::TestFileInUse, this, std::placeholders::_1))
  , ActiveSubsystemLevelSnapshot(nullptr)
  , SubsystemLevelSnapshotReclamation(false)
  , SubsystemLevelSnapshotReaders(0)
  , BlockReportedSubsystems(true)
  , IDGenerator(1)
  , CompressionFactory(std::bind(&Logger::TestFileInUse, this, std::placeholders::_1))
  , FatalHandling(false)
  , CrashFileHandle(-1)
  , CrashOutputMask(CRASH_OUTPUT_STDERR)
  , ControlSocket(-1)
  , ControlCfg{}
  , ControlServerPolicy(ControlPolicy::Full())
  , ControlSsl(nullptr)
  , LastDoAutodelete(0)
  , NumDeleting(0)
  , EnableVTMode(false)
  , Obfuscate(false)
  , TracePoints(nullptr)
  , LogStatistics(nullptr)
  , ActiveLogStatistics(nullptr)
  , Condition(&Logger::DefaultCondition)
{
  CreateDefaultChannelLayout();

  HomeDirectory = GetExecutablePath();
}

Logger::~Logger()
{
  HomeDirectoryWatchDog.Stop();
  StopLogStatistics();
  ConsoleFactory.SetStopping();
  WindowsEventLogFactory.SetStopping();
  Factory.SetStopping();
  StopControlServer();
  FreeControlSsl();
  CloseCrashLog();
  DeleteAllChannels();
  CompressionFactory.SetStopping();
}

void Logger::Shutdown()
{
  if (Instance)
  {
    Instance->HomeDirectoryWatchDog.Stop();
    Instance->StopControlServer();
    Instance->DeleteAllChannels();
    Instance->Factory.Shutdown();
  }

  ShutdownCalled = true;
}

void Logger::SetCondition(TCondition cond)
{
  Condition = cond == nullptr ? &Logger::DefaultCondition : cond;
}

bool Logger::DefaultCondition()
{
  return true;
}

void Logger::CreateDefaultChannelLayout(bool delete_all)
{
  if (ShutdownCalled)
    return;

  if (delete_all)
    DeleteAllChannels();

  if (Default == nullptr)
  {
    Default = std::make_shared<Channel>(this, nullptr, OutputFlags(), DEFAULT_LEVEL);

    Default->AddBackend(std::make_shared<ConsoleBackend>(Default));
#ifdef _DEBUG
    Default->AddBackend(std::make_shared<DebugBackend>(Default));
#endif
  }
}

void Logger::DeleteAllChannels()
{
  // Backends keep shared_ptr to owner. We have to clear it to delete channel!
  if (Default)
    Default->RemoveBackends();

  DoAutodelete(true);

  for (auto& c : Channels)
  {
    c.second->RemoveLink();
    c.second->RemoveBackends();
  }

  Channels.clear();
  Default.reset();
}

void Logger::SetHomeDirectory(const std::string& path)
{
  HomeDirectory = path;

  if (HomeDirectory.empty() == false)
  {
    if (!HomeDirectory.ends_with(std::filesystem::path::preferred_separator))
      HomeDirectory += std::filesystem::path::preferred_separator;
  }
}

const std::string& Logger::GetHomeDirectory() const
{
  return HomeDirectory;
}

std::vector<std::string> Logger::GetHomeDirectoryLogExtensions() const
{
  return HomeDirectoryWatchDog.GetExtensions();
}

void Logger::SetEnableVTMode(bool enable)
{
  EnableVTMode = enable;
}

bool Logger::GetEnableVTMode() const
{
  return EnableVTMode;
}

void Logger::SetObfuscationKey(const ObfKey* key)
{
  if (key == nullptr)
    Obfuscate = false;
  else
  {
    Key = *key;
    Obfuscate = true;
  }
}

const ObfKey* Logger::GetObfuscationKey() const
{
  return Obfuscate ? &Key : nullptr;
}

bool Logger::TestFileInUse(const std::string& file)
{
  return Factory.TestFileInUse(file);
}

FileManagerFactory& Logger::GetFileManagerFactory()
{
  return Factory;
}

CompressionManagerFactory& Logger::GetCompressionManagerFactory()
{
  return CompressionFactory;
}

ConsoleManagerFactory& Logger::GetConsoleManagerFactory()
{
  return ConsoleFactory;
}

DebugManagerFactory& Logger::GetDebugManagerFactory()
{
  return DebugFactory;
}

WindowsEventLogManagerFactory& Logger::GetWindowsEventLogManagerFactory()
{
  return WindowsEventLogFactory;
}

void Logger::IterateChannels(const TChannelCallback& callback)
{
  if (ShutdownCalled)
    return;

  std::lock_guard guard(DataLock);

  if (Default)
    callback("", Default);

  for (const auto& [name, channel] : Channels)
    callback(name, channel);
}

StringPtr Logger::GetErrorChannel()
{
  std::lock_guard guard(ErrorLock);
  return ErrorChannel;
}

void Logger::SetErrorChannel(const char* name)
{
  std::lock_guard guard(ErrorLock);

  if (ErrorChannel == nullptr)
    ErrorChannel = std::make_shared<std::string>(name);
  else
    *ErrorChannel = name;
}

void Logger::SetErrorChannel(const std::string& name)
{
  SetErrorChannel(name.c_str());
}

void Logger::SetErrorChannel(const ID& ch)
{
  SetErrorChannel(ch.Name);
}

void Logger::SetThreadOverride(const Override* ovr)
{
  if (ovr == nullptr)
  {
    HasThreadOverride = false;
    CurrentThreadOverride = Override();
  }
  else
  {
    ThreadOverrideUsed.store(true, std::memory_order_relaxed);
    CurrentThreadOverride = *ovr;
    HasThreadOverride = true;
  }
}

Override Logger::GetThreadOverride()
{
  if (HasThreadOverrideValue())
    return CurrentThreadOverride;

  return Override();
}

void Logger::SetFatalHandler(TFatalHandler handler)
{
  std::lock_guard guard(DataLock);
  FatalHandler = std::move(handler);
}

void Logger::ResetFatalHandler()
{
  SetFatalHandler(TFatalHandler());
}

TFatalHandler Logger::GetFatalHandler()
{
  std::lock_guard guard(DataLock);
  return FatalHandler;
}

void Logger::FlushAll()
{
  ChannelArray channels;

  {
    std::lock_guard guard(DataLock);

    if (Default)
      channels.push_back(Default);

    channels.reserve(channels.size() + Channels.size() + ToDelete.size());

    for (const auto& [name, channel] : Channels)
    {
      if (channel)
        channels.push_back(channel);
    }

    for (const auto& channel : ToDelete)
    {
      if (channel)
        channels.push_back(channel);
    }
  }

  for (auto& channel : channels)
    channel->Flush();

  ConsoleFactory.Flush();
  DebugFactory.Flush();
  WindowsEventLogFactory.Flush();
}

void Logger::HandleFatal()
{
  TFatalHandler handler = GetFatalHandler();
  if (!handler)
    return;

  if (FatalHandling.exchange(true))
    return;

  struct FatalHandlingGuard
  {
    std::atomic<bool>& Flag;

    explicit FatalHandlingGuard(std::atomic<bool>& flag)
      : Flag(flag)
    {
    }

    ~FatalHandlingGuard()
    {
      Flag.store(false);
    }
  } guard(FatalHandling);

  FlushAll();
  handler();
}

void Logger::SetThreadSubsystem(const SID* sid)
{
  if (sid == nullptr || sid->Name == 0)
  {
    HasThreadSubsystem = false;
    CurrentThreadSubsystem = SID{};
  }
  else
  {
    ThreadSubsystemUsed.store(true, std::memory_order_relaxed);
    CurrentThreadSubsystem = *sid;
    HasThreadSubsystem = true;
  }
}

bool Logger::IsSubsystemDefinedForCurrentThread()
{
  return HasThreadSubsystemValue();
}

SID Logger::GetDefaultSubsystem()
{
  if (HasThreadSubsystemValue())
    return CurrentThreadSubsystem;

  return SID{};
}

void Logger::ApplyThreadSubsystem(Context& context)
{
  if (HasThreadSubsystemValue())
    context.Subsystem = CurrentThreadSubsystem;
}

void Logger::SetThreadLogCondition(const bool* condition)
{
  if (condition == nullptr)
  {
    HasThreadLogCondition = false;
    CurrentThreadLogCondition = true;
  }
  else
  {
    ThreadLogConditionUsed.store(true, std::memory_order_relaxed);
    CurrentThreadLogCondition = *condition;
    HasThreadLogCondition = true;
  }
}

bool Logger::IsLogConditionDefinedForCurrentThread()
{
  return HasThreadLogConditionValue();
}

bool Logger::GetThreadLogCondition()
{
  return !HasThreadLogConditionValue() || CurrentThreadLogCondition;
}

void Logger::SetThreadChannel(const ID* id)
{
  if (id == nullptr)
  {
    HasThreadChannel = false;
    CurrentThreadChannel = SafeID();
  }
  else
  {
    ThreadChannelUsed.store(true, std::memory_order_relaxed);
    CurrentThreadChannel = *id;
    HasThreadChannel = true;
  }
}

bool Logger::IsChannelDefinedForCurrentThread()
{
  return HasThreadChannelValue();
}

void Logger::ApplyThreadChannel(Context& context)
{
  if (HasThreadChannelValue())
  {
    const ID* id = &CurrentThreadChannel;
    context.ChannelStg = *(const ID*)id;
    context.Channel = &context.ChannelStg;
  }
}

SafeID Logger::GetDefaultChannel()
{
  if (HasThreadChannelValue())
    return CurrentThreadChannel;

  return ::CH;
}

ChannelPtr Logger::GetDefaultChannelPtr()
{
  return Default;
}

ChannelPtr Logger::GetExistingChannel(const ID& id)
{
  if (id.Name == nullptr || *id.Name == '\0')
    return Default;

  std::lock_guard guard(DataLock);

  auto it = Channels.find(id.Name);
  if (it != Channels.end())
    return it->second;

  return ChannelPtr();
}

ChannelPtr Logger::GetChannel(const ID& id)
{
  ChannelPtr v = GetExistingChannel(id);
  if (v)
    return v;

  std::lock_guard guard(DataLock);
  return CreateChannelInternal(id, OutputFlags());
}

void Logger::DoAutodelete(bool force)
{
  if (NumDeleting == 0 && force == false)
    return;

  static const unsigned periodicity = 100;
  
  auto n = GetTimeInMillisec64();
  if (n - LastDoAutodelete < periodicity)
    return;

  LastDoAutodelete = n;

  ChannelPtr ch;
  for (bool cont = true; cont;)
  {
    cont = false;

    if (ch)
    {
      ch->RemoveBackends();
      ch->RemoveLink();
      
      ch.reset();
    }

    std::lock_guard guard(DataLock);
    for (auto it = ToDelete.begin(); it != ToDelete.end(); ++it)
    {
      auto& p = *it;
      if (force || p->IsIdle())
      {
        ch = p;
        ToDelete.erase(it);
        NumDeleting--;

        cont = true;
        break;
      }
    }
  }
}

void Logger::Autodelete(const ID& id)
{
  std::lock_guard guard(DataLock);

  auto it = Channels.find(id.Name);
  if (it != Channels.end())
  {
    ChannelPtr ch = it->second;
    Channels.erase(it);

    ch->Freeze();
    ToDelete.push_back(ch);
    NumDeleting++;
  }
}

void Logger::DeleteChannel(const ID& id)
{
  ChannelPtr ch;

  do
  {
    std::lock_guard guard(DataLock);

    auto it = Channels.find(id.Name);
    if (it != Channels.end())
    {
      ch = it->second;
      Channels.erase(it);
    }

  } while (false);

  // Do it without acquired mutex!

  if (ch)
  {
    ch->RemoveBackends();
    ch->RemoveLink();
  }
}

ChannelPtr Logger::CreateChannel(
  const OutputFlags& flags
  , Level level
)
{
  if (ShutdownCalled)
    return ChannelPtr();

  ID id{};
  std::string name;

  std::lock_guard guard(DataLock);

  for (;;)
  {
    name = "#" + std::to_string(++IDGenerator);
    id.Name = name.c_str();

    auto it = Channels.find(id.Name);
    if (it == Channels.end())
      return CreateChannelInternal(id, flags, level);
  }
}

ChannelPtr Logger::CreateChannel(
  const ID& id
  , const OutputFlags& flags
  , Level level
)
{
  if (ShutdownCalled)
    return ChannelPtr();

  std::lock_guard guard(DataLock);

  auto it = Channels.find(id.Name);
  if (it != Channels.end())
    return it->second;

  return CreateChannelInternal(id, flags, level);
}

ChannelPtr Logger::CreateChannelInternal(
  const ID& id
  , const OutputFlags& flags
  , Level level
)
{
  if (ShutdownCalled)
    return ChannelPtr();

  auto it = Channels.find(id.Name);
  if (it != Channels.end())
    return it->second;

  ChannelPtr channel = std::make_shared<Channel>(this, id.Name, flags, level);
  Channels[id.Name] = channel;

  return channel;
}

static void AddSubsystemToList(
  std::vector<uint64_t>& arr
  , uint64_t id
)
{
  auto it = std::lower_bound(arr.begin(), arr.end(), id);
  if (it == arr.end() || *it != id)
    arr.insert(it, id);
}

static void RemoveSubsystemFromList(
  std::vector<uint64_t>& arr
  , uint64_t id
)
{
  auto it = std::lower_bound(arr.begin(), arr.end(), id);
  if (it != arr.end() && *it == id)
    arr.erase(it);
}

void Logger::AddBlockedSubsystem(const SID& sid)
{
  if (ShutdownCalled)
    return;

  if (sid.Name == 0)
    return;

  std::lock_guard guard(DataLock);
  AddSubsystemToList(BlockedSubsystems, sid.Name);
}

void Logger::RemoveBlockedSubsystem(const SID& sid)
{
  if (sid.Name == 0)
    return;

  std::lock_guard guard(DataLock);
  RemoveSubsystemFromList(BlockedSubsystems, sid.Name);
}

void Logger::AddAllowedSubsystem(const SID& sid)
{
  if (ShutdownCalled)
    return;

  if (sid.Name == 0)
    return;

  std::lock_guard guard(DataLock);
  AddSubsystemToList(AllowedSubsystems, sid.Name);
}

void Logger::RemoveAllowedSubsystem(const SID& sid)
{
  if (sid.Name == 0)
    return;

  std::lock_guard guard(DataLock);
  RemoveSubsystemFromList(AllowedSubsystems, sid.Name);
}

void Logger::ClearBlockedSubsystems()
{
  std::lock_guard guard(DataLock);
  BlockedSubsystems.clear();
}

void Logger::ClearAllowedSubsystems()
{
  std::lock_guard guard(DataLock);
  AllowedSubsystems.clear();
}

void Logger::ClearSubsystemFilters()
{
  std::lock_guard guard(DataLock);
  BlockedSubsystems.clear();
  AllowedSubsystems.clear();
  Subsystems.clear();
}

bool Logger::IsSubsystemBlocked(const SID& sid)
{
  if (sid.Name == 0)
    return false;

  std::lock_guard guard(DataLock);

  if (std::binary_search(BlockedSubsystems.begin(), BlockedSubsystems.end(), sid.Name))
    return true;

  if (!AllowedSubsystems.empty()
    && !std::binary_search(AllowedSubsystems.begin(), AllowedSubsystems.end(), sid.Name))
  {
    return true;
  }

  return false;
}

const Logger::SubsystemLevelSnapshot* Logger::AcquireSubsystemLevelSnapshot(
  bool& readerAcquired
)
{
  readerAcquired = false;

  if (
    ActiveSubsystemLevelSnapshot.load(std::memory_order_acquire) == nullptr
  )
  {
    return nullptr;
  }

  for (;;)
  {
    while (SubsystemLevelSnapshotReclamation.load())
      std::this_thread::yield();

    SubsystemLevelSnapshotReaders.fetch_add(1);

    if (SubsystemLevelSnapshotReclamation.load() == false)
    {
      readerAcquired = true;
      return ActiveSubsystemLevelSnapshot.load(std::memory_order_acquire);
    }

    SubsystemLevelSnapshotReaders.fetch_sub(1);
  }
}

void Logger::ReleaseSubsystemLevelSnapshot()
{
  SubsystemLevelSnapshotReaders.fetch_sub(1);
}

void Logger::PublishSubsystemLevelSnapshot()
{
  if (SubsystemLevels.empty())
  {
    ActiveSubsystemLevelSnapshot.store(nullptr, std::memory_order_release);
  }
  else
  {
    auto snapshot = std::make_unique<SubsystemLevelSnapshot>();
    snapshot->Levels = SubsystemLevels;

    const auto* active = snapshot.get();
    SubsystemLevelSnapshots.push_back(std::move(snapshot));
    ActiveSubsystemLevelSnapshot.store(active, std::memory_order_release);
  }

  ReclaimSubsystemLevelSnapshots();
}

void Logger::ReclaimSubsystemLevelSnapshots()
{
  if (
    SubsystemLevelSnapshots.size()
    <= SUBSYSTEM_LEVEL_SNAPSHOT_LIMIT
  )
  {
    return;
  }

  SubsystemLevelSnapshotReclamation.store(true);

  while (SubsystemLevelSnapshotReaders.load() != 0)
  {
    std::this_thread::yield();
  }

  const auto* active =
    ActiveSubsystemLevelSnapshot.load(std::memory_order_acquire);

  if (active == nullptr)
  {
    SubsystemLevelSnapshots.clear();
  }
  else
  {
    auto activeSnapshot = std::move(SubsystemLevelSnapshots.back());
    SubsystemLevelSnapshots.clear();
    SubsystemLevelSnapshots.push_back(std::move(activeSnapshot));
  }

  SubsystemLevelSnapshotReclamation.store(false);
}

void Logger::SetSubsystemLevel(const SID& sid, Level level)
{
  if (ShutdownCalled || sid.Name == 0)
    return;

  std::lock_guard guard(DataLock);

  auto it = std::lower_bound(
    SubsystemLevels.begin()
    , SubsystemLevels.end()
    , sid.Name
    , [](const SubsystemLevel& item, uint64_t subsystem)
      {
        return item.Subsystem < subsystem;
      }
  );

  if (it != SubsystemLevels.end() && it->Subsystem == sid.Name)
    it->FilterLevel = level;
  else
    SubsystemLevels.insert(it, SubsystemLevel{sid.Name, level});

  PublishSubsystemLevelSnapshot();
}

bool Logger::GetSubsystemLevel(const SID& sid, Level& level)
{
  if (sid.Name == 0)
    return false;

  bool readerAcquired = false;
  const auto* snapshot = AcquireSubsystemLevelSnapshot(readerAcquired);
  bool found = false;

  if (snapshot != nullptr)
  {
    auto it = std::lower_bound(
      snapshot->Levels.begin()
      , snapshot->Levels.end()
      , sid.Name
      , [](const SubsystemLevel& item, uint64_t subsystem)
        {
          return item.Subsystem < subsystem;
        }
    );

    if (it != snapshot->Levels.end() && it->Subsystem == sid.Name)
    {
      level = it->FilterLevel;
      found = true;
    }
  }

  if (readerAcquired)
    ReleaseSubsystemLevelSnapshot();

  return found;
}

void Logger::RemoveSubsystemLevel(const SID& sid)
{
  if (sid.Name == 0)
    return;

  std::lock_guard guard(DataLock);

  auto it = std::lower_bound(
    SubsystemLevels.begin()
    , SubsystemLevels.end()
    , sid.Name
    , [](const SubsystemLevel& item, uint64_t subsystem)
      {
        return item.Subsystem < subsystem;
      }
  );

  if (it == SubsystemLevels.end() || it->Subsystem != sid.Name)
    return;

  SubsystemLevels.erase(it);
  PublishSubsystemLevelSnapshot();
}

void Logger::ClearSubsystemLevels()
{
  std::lock_guard guard(DataLock);
  SubsystemLevels.clear();
  PublishSubsystemLevelSnapshot();
}

bool Logger::HasSubsystemLevelOverrides() const
{
  return ActiveSubsystemLevelSnapshot.load(std::memory_order_acquire) != nullptr;
}

void Logger::SetBlockReportedSubsystems(bool block)
{
  if (ShutdownCalled)
    return;

  std::lock_guard guard(DataLock);
  BlockReportedSubsystems = block;
  BlockedSubsystems.clear();
  AllowedSubsystems.clear();

  for (auto id : Subsystems)
  {
    if (BlockReportedSubsystems)
      AddSubsystemToList(BlockedSubsystems, id);
    else
      AddSubsystemToList(AllowedSubsystems, id);
  }
}

void Logger::ReportSubsystem(const SID& sid)
{
  if (ShutdownCalled)
    return;

  if (sid.Name == 0)
    return;

  std::lock_guard guard(DataLock);
  AddSubsystemToList(Subsystems, sid.Name);

  if (BlockReportedSubsystems)
    AddSubsystemToList(BlockedSubsystems, sid.Name);
  else
    AddSubsystemToList(AllowedSubsystems, sid.Name);
}

void Logger::UnreportSubsystem(const SID& sid)
{
  if (sid.Name == 0)
    return;

  std::lock_guard guard(DataLock);
  RemoveSubsystemFromList(Subsystems, sid.Name);

  if (BlockReportedSubsystems)
    RemoveSubsystemFromList(BlockedSubsystems, sid.Name);
  else
    RemoveSubsystemFromList(AllowedSubsystems, sid.Name);
}

Stream Logger::Log(const Context& context) // @1
{
  Context& context2 = *(Context*)&context;

  OverridePtr ovr = std::make_shared<Override>(GetThreadOverride());
  context2.Ovr = ovr.get();

  ApplyThreadChannel(context2);
  ApplyThreadSubsystem(context2);

  return Stream(shared_from_this(), context2, ovr);
}

Stream Logger::Log(const Context& context, Override& ovr) // @2
{
  Context& context2 = *(Context*)&context;
  context2.Ovr = &ovr;

  ApplyThreadChannel(context2);
  ApplyThreadSubsystem(context2);

  return Stream(shared_from_this(), context2);
}

Stream Logger::Log(const Context& context, Override& ovr, const SID& sid)
{
  return Log(context, sid, ovr);
}

Stream Logger::Log(const Context& context, const SID& sid, Override& ovr) // @3
{
  Context& context2 = *(Context*)&context;
  context2.Ovr = &ovr;
  context2.Subsystem = sid;

  ApplyThreadChannel(context2);

  return Stream(shared_from_this(), context2);
}

Stream Logger::Log(const Context& context, const ID& id) // @4
{
  Context& context2 = *(Context*)&context;
  context2.Channel = &id;

  OverridePtr ovr = std::make_shared<Override>(GetThreadOverride());
  context2.Ovr = ovr.get();
  ApplyThreadSubsystem(context2);

  return Stream(shared_from_this(), context2, ovr);
}

Stream Logger::Log(const Context& context, const ChannelPtr& ch) // @5
{
  Context& context2 = *(Context*)&context;
  context2.ChRef = ch;
  context2.Ch = context2.ChRef.get();

  OverridePtr ovr = std::make_shared<Override>(GetThreadOverride());
  context2.Ovr = ovr.get();
  ApplyThreadSubsystem(context2);

  return Stream(shared_from_this(), context2, ovr);
}

Stream Logger::Log(const Context& context, const SID& sid) // @12
{
  Context& context2 = *(Context*)&context;
  context2.Subsystem = sid;

  OverridePtr ovr = std::make_shared<Override>(GetThreadOverride());
  context2.Ovr = ovr.get();
  ApplyThreadChannel(context2);

  return Stream(shared_from_this(), context2, ovr);
}

Stream Logger::Log(const Context& context, const ID& id, const SID& sid) // @6
{
  Context& context2 = *(Context*)&context;
  context2.Channel = &id;
  context2.Subsystem = sid;

  OverridePtr ovr = std::make_shared<Override>(GetThreadOverride());
  context2.Ovr = ovr.get();

  return Stream(shared_from_this(), context2, ovr);
}

Stream Logger::Log(const Context& context, const ChannelPtr& ch, const SID& sid) // @7
{
  Context& context2 = *(Context*)&context;
  context2.ChRef = ch;
  context2.Ch = context2.ChRef.get();
  context2.Subsystem = sid;

  OverridePtr ovr = std::make_shared<Override>(GetThreadOverride());
  context2.Ovr = ovr.get();

  return Stream(shared_from_this(), context2, ovr);
}

Stream Logger::Log(const Context& context, Override& ovr, const ID& id)
{
  return Log(context, id, ovr);
}

Stream Logger::Log(const Context& context, Override& ovr, const ChannelPtr& ch)
{
  return Log(context, ch, ovr);
}

Stream Logger::Log(const Context& context, const ID& id, Override& ovr) // @8
{
  Context& context2 = *(Context*)&context;
  context2.Channel = &id;
  context2.Ovr = &ovr;
  ApplyThreadSubsystem(context2);

  return Stream(shared_from_this(), context2);
}

Stream Logger::Log(const Context& context, const ChannelPtr& ch, Override& ovr) // @9
{
  Context& context2 = *(Context*)&context;
  context2.ChRef = ch;
  context2.Ch = context2.ChRef.get();
  context2.Ovr = &ovr;
  ApplyThreadSubsystem(context2);

  return Stream(shared_from_this(), context2);
}

Stream Logger::Log(const Context& context, Override& ovr, const ID& id, const SID& sid)
{
  return Log(context, id, sid, ovr);
}

Stream Logger::Log(const Context& context, Override& ovr, const ChannelPtr& ch, const SID& sid)
{
  return Log(context, ch, sid, ovr);
}

Stream Logger::Log(const Context& context, const ID& id, const SID& sid, Override& ovr) // @10
{
  Context& context2 = *(Context*)&context;
  context2.Channel = &id;
  context2.Subsystem = sid;
  context2.Ovr = &ovr;

  return Stream(shared_from_this(), context2);
}

Stream Logger::Log(const Context& context, const ChannelPtr& ch, const SID& sid, Override& ovr) // @11
{
  Context& context2 = *(Context*)&context;
  context2.ChRef = ch;
  context2.Ch = context2.ChRef.get();
  context2.Subsystem = sid;
  context2.Ovr = &ovr;

  return Stream(shared_from_this(), context2);
}

void Logger::Log(
  const Context& context
  , Override& ovr
  , const ID& id
  , const char* format
  , ...
)
{
  if (ShutdownCalled)
    return;

  Context& context2 = *(Context*)&context;
  context2.Channel = &id;
  context2.Ovr = &ovr;
  ApplyThreadSubsystem(context2);

  va_list args;
  va_start(args, format);

  DoLog(context2, format, args);

  va_end(args);
}

void Logger::Log(
  const Context& context
  , Override& ovr
  , const ChannelPtr& ch
  , const char* format
  , ...
)
{
  if (ShutdownCalled)
    return;

  bool outputActive = false;
  if (
       ch
    && context.ErrorLevel < Level::LEVEL_ERROR
    && !(
         HasSubsystemLevelOverrides()
      && (context.Subsystem.Name != 0 || IsSubsystemDefinedForCurrentThread())
    )
  )
  {
    if (ch->IsOutputActive(context) == false)
      return;

    outputActive = true;
  }

  Context& context2 = *(Context*)&context;
  context2.Ch = ch.get();
  context2.OutputActiveChecked = outputActive;
  context2.Ovr = &ovr;
  ApplyThreadSubsystem(context2);

  va_list args;
  va_start(args, format);

  DoLog(context2, format, args);

  va_end(args);
}

void Logger::Log(
  const Context& context
  , Override& ovr
  , const ID& id
  , const SID& sid
  , const char* format
  , ...
)
{
  if (ShutdownCalled)
    return;

  Context& context2 = *(Context*)&context;
  context2.Channel = &id;
  context2.Subsystem = sid;
  context2.Ovr = &ovr;

  va_list args;
  va_start(args, format);

  DoLog(context2, format, args);

  va_end(args);
}

void Logger::Log(
  const Context& context
  , const ID& id
  , const SID& sid
  , Override& ovr
  , const char* format
  , ...
)
{
  if (ShutdownCalled)
    return;

  Context& context2 = *(Context*)&context;
  context2.Channel = &id;
  context2.Subsystem = sid;
  context2.Ovr = &ovr;

  va_list args;
  va_start(args, format);

  DoLog(context2, format, args);

  va_end(args);
}

void Logger::Log(
  const Context& context
  , Override& ovr
  , const ChannelPtr& ch
  , const SID& sid
  , const char* format
  , ...
)
{
  if (ShutdownCalled)
    return;

  Context& context2 = *(Context*)&context;
  context2.Ch = ch.get();
  context2.Subsystem = sid;
  context2.Ovr = &ovr;

  va_list args;
  va_start(args, format);

  DoLog(context2, format, args);

  va_end(args);
}

void Logger::Log(
  const Context& context
  , const ID& id
  , const char* format
  , ...
)
{
  if (ShutdownCalled)
    return;

  Context& context2 = *(Context*)&context;
  context2.Channel = &id;

  std::optional<Override> ovr;
  context2.Ovr = SelectThreadOverride(ovr);
  ApplyThreadSubsystem(context2);

  va_list args;
  va_start(args, format);

  DoLog(context2, format, args);

  va_end(args);
}

void Logger::Log(
  const Context& context
  , const ChannelPtr& ch
  , const char* format
  , ...
)
{
  if (ShutdownCalled)
    return;

  bool outputActive = false;
  if (
       ch
    && context.ErrorLevel < Level::LEVEL_ERROR
    && !(
         HasSubsystemLevelOverrides()
      && (context.Subsystem.Name != 0 || IsSubsystemDefinedForCurrentThread())
    )
  )
  {
    if (ch->IsOutputActive(context) == false)
      return;

    outputActive = true;
  }

  Context& context2 = *(Context*)&context;
  context2.Ch = ch.get();
  context2.OutputActiveChecked = outputActive;

  std::optional<Override> ovr;
  context2.Ovr = SelectThreadOverride(ovr);
  ApplyThreadSubsystem(context2);

  va_list args;
  va_start(args, format);

  DoLog(context2, format, args);

  va_end(args);
}

void Logger::Log(const Context& context, const ID& id, const SID& sid, const char* format, ...)
{
  if (ShutdownCalled)
    return;

  Context& context2 = *(Context*)&context;
  context2.Channel = &id;
  context2.Subsystem = sid;

  std::optional<Override> ovr;
  context2.Ovr = SelectThreadOverride(ovr);

  va_list args;
  va_start(args, format);

  DoLog(context2, format, args);

  va_end(args);
}

void Logger::Log(const Context& context, const ChannelPtr& ch, const SID& sid, const char* format, ...)
{
  if (ShutdownCalled)
    return;

  Context& context2 = *(Context*)&context;
  context2.Ch = ch.get();
  context2.Subsystem = sid;

  std::optional<Override> ovr;
  context2.Ovr = SelectThreadOverride(ovr);

  va_list args;
  va_start(args, format);

  DoLog(context2, format, args);

  va_end(args);
}

void Logger::Log(const Context& context, const SID& sid, const char* format, ...)
{
  if (ShutdownCalled)
    return;

  Context& context2 = *(Context*)&context;
  context2.Subsystem = sid;

  std::optional<Override> ovr;
  context2.Ovr = SelectThreadOverride(ovr);
  ApplyThreadChannel(context2);

  va_list args;
  va_start(args, format);

  DoLog(context2, format, args);

  va_end(args);
}

void Logger::Log(
  const Context& context
  , const ID& id
  , Override& ovr
  , const char* format
  , ...
)
{
  if (ShutdownCalled)
    return;

  Context& context2 = *(Context*)&context;
  context2.Channel = &id;
  context2.Ovr = &ovr;
  ApplyThreadSubsystem(context2);

  va_list args;
  va_start(args, format);

  DoLog(context2, format, args);

  va_end(args);
}

void Logger::Log(
  const Context& context
  , const ChannelPtr& ch
  , Override& ovr
  , const char* format
  , ...
)
{
  if (ShutdownCalled)
    return;

  bool outputActive = false;
  if (
       ch
    && context.ErrorLevel < Level::LEVEL_ERROR
    && !(
         HasSubsystemLevelOverrides()
      && (context.Subsystem.Name != 0 || IsSubsystemDefinedForCurrentThread())
    )
  )
  {
    if (ch->IsOutputActive(context) == false)
      return;

    outputActive = true;
  }

  Context& context2 = *(Context*)&context;
  context2.Ch = ch.get();
  context2.OutputActiveChecked = outputActive;
  context2.Ovr = &ovr;
  ApplyThreadSubsystem(context2);

  va_list args;
  va_start(args, format);

  DoLog(context2, format, args);

  va_end(args);
}

void Logger::Log(
  const Context& context
  , Override& ovr
  , const char* format
  , ...
)
{
  if (ShutdownCalled)
    return;

  Context& context2 = *(Context*)&context;
  context2.Ovr = &ovr;
  ApplyThreadChannel(context2);
  ApplyThreadSubsystem(context2);

  va_list args;
  va_start(args, format);

  DoLog(context2, format, args);

  va_end(args);
}

void Logger::Log(
  const Context& context
  , Override& ovr
  , const SID& sid
  , const char* format
  , ...
)
{
  if (ShutdownCalled)
    return;

  Context& context2 = *(Context*)&context;
  context2.Subsystem = sid;
  context2.Ovr = &ovr;
  ApplyThreadChannel(context2);

  va_list args;
  va_start(args, format);

  DoLog(context2, format, args);

  va_end(args);
}

void Logger::Log(const Context& context, const char* format, ...)
{
  if (ShutdownCalled)
    return;

  Context& context2 = *(Context*)&context;

  std::optional<Override> ovr;
  context2.Ovr = SelectThreadOverride(ovr);

  ApplyThreadChannel(context2);
  ApplyThreadSubsystem(context2);

  va_list args;
  va_start(args, format);

  DoLog(context2, format, args);

  va_end(args);
}

void Logger::DoLog(Context& context, const char* format, va_list args)
{
  // Set by Log() when it has already found the channel output active.
  const bool outputActiveChecked = context.OutputActiveChecked;
  context.OutputActiveChecked = false;

  if (NumDeleting)
    DoAutodelete(false);

  if (ShutdownCalled)
    return;

  if (context.Ovr && context.Ovr->MaxFrequency)
  {
    auto ticks = GetTimeInMillisec64();

    std::lock_guard guard(DataLock);
    if (context.Ovr->LastTime && ticks - context.Ovr->LastTime < context.Ovr->MaxFrequency)
      return;

    context.Ovr->LastTime = ticks;
  }

  if (context.Ovr && context.Ovr->MaxRepetitions != -1)
  {
    std::lock_guard guard(DataLock);
    if (context.Ovr->Repetitions >= context.Ovr->MaxRepetitions)
      return;

    context.Ovr->Repetitions++;
  }

  if (context.Subsystem.Name)
  {
    std::lock_guard guard(DataLock);

    if (std::binary_search(BlockedSubsystems.begin(), BlockedSubsystems.end(), context.Subsystem.Name))
      return;

    if (AllowedSubsystems.empty() == false
        && std::binary_search(AllowedSubsystems.begin(), AllowedSubsystems.end(), context.Subsystem.Name) == false)
      return;
  }

  Channel* ch = context.Ch ? context.Ch : GetChannel(*context.Channel).get();
  if (ch == nullptr)
    return;

  if (!outputActiveChecked && ch->IsOutputActive(context) == false)
  {
    if (context.ErrorLevel < Level::LEVEL_ERROR)
      return;

    StringPtr errorChannel = GetErrorChannel();
    if (errorChannel == nullptr || ch->GetName() == *errorChannel)
      return;
  }

  if (format == nullptr)
    return;

  if (format[0] == '%' && format[1] == 's' && format[2] == '\0')
    return DoLogWithBuffer(context, ch, format, args, nullptr, 0);

  alignas(64) static char buffer[16384];
  static std::atomic_flag busy = ATOMIC_FLAG_INIT;

  size_t size = sizeof(buffer);
  if (
       context.Cache.State.load(std::memory_order_acquire) == ContextCacheState::READY
    && context.Cache.Ffe.Format == format
    && context.Cache.Ffe.BufferSizeHint
  )
  {
    size = context.Cache.Ffe.BufferSizeHint;
  }

  char small[96];
  if (size <= sizeof(small))
    return DoLogWithBuffer(context, ch, format, args, small, size);
  if (size > sizeof(buffer) || busy.test_and_set(std::memory_order_acquire))
    return DoLogWithStackBuffer(context, ch, format, args, size);

  struct ReleaseBuffer
  {
    ~ReleaseBuffer() { busy.clear(std::memory_order_release); }
  } releaseBuffer;

  DoLogWithBuffer(context, ch, format, args, buffer, size);
}

#if defined(_MSC_VER)
__declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
void Logger::DoLogWithStackBuffer(
  Context& context
  , Channel* ch
  , const char* format
  , va_list args
  , size_t size
)
{
  char* buffer = (char*)alloca(size);
  DoLogWithBuffer(context, ch, format, args, buffer, size);
}

void Logger::DoLogWithBuffer(
  Context& context
  , Channel* ch
  , const char* format
  , va_list args
  , char* buffer
  , size_t size
)
{
  if (buffer == nullptr)
  {
    buffer = va_arg(args, char*);
    context.SetText(buffer);
  }
  else
  {
    size_t bufferLen = 0;
    buffer[0] = '\0';
    buffer[size - 1] = '\0';

    if (TryFastFormat(context, buffer, size - 1, format, args, &bufferLen) == false)
    {
      int rc = vsnprintf(buffer, size - 1, format, args);
      if (rc == -1)
      {
        strcpy_s(buffer, size - 1, "[format error]");
        bufferLen = strlen(buffer);
      }
      else
      {
        bufferLen = (size_t)rc;
        if (bufferLen > size - 1)
          bufferLen = size - 1;
      }
    }

    context.SetBuffer(buffer, bufferLen, size);
  }

  if (context.CollapseCache)
  {
    if (context.ApplyCollapse() == false)
      return;
  }

  LogStatisticsCollector* statistics = ActiveLogStatistics.load(
    std::memory_order_relaxed
  );

  if (statistics != nullptr)
  {
    std::atomic_thread_fence(std::memory_order_acquire);
    statistics->Enter();

    if (ActiveLogStatistics.load(std::memory_order_acquire) == statistics)
    {
      statistics->Record(
        context
        , ch
        , format
        , context.TempBufferSize
      );
    }

    statistics->Leave();
  }

  ch->Display(context);

  if (context.ErrorLevel >= Level::LEVEL_ERROR)
  {
    StringPtr errorChannel = GetErrorChannel();
    if (errorChannel != nullptr)
    {
      if (ch->GetName() != *errorChannel)
      {
        ID id{ errorChannel->c_str() };
        ChannelPtr chError = GetExistingChannel(id);

        if (chError != nullptr)
        {
          Override ovr;
          if (context.Ovr)
            ovr = *context.Ovr;

          ovr.Add.DisableLink = true;

          Override* ovrbk = context.Ovr;
          context.Ovr = &ovr;

          chError->Display(context);

          context.Ovr = ovrbk;
        }
      }
    }
  }

  if (context.Output)
    *context.Output = buffer;

  if (context.ErrorLevel >= Level::LEVEL_CRITICAL)
    HandleFatal();
}
