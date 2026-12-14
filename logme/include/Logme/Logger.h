#pragma once

#ifndef LOGME_DISABLE_STD_FORMAT
  #ifdef LOGME_USE_FMT_FORMAT
    #include <fmt/format.h>
    #define LOGME_VFORMAT fmt::vformat
    #define LOGME_MAKE_FORMAT_ARGS fmt::make_format_args
  #else
    #include <format>
    #define LOGME_VFORMAT std::vformat
    #define LOGME_MAKE_FORMAT_ARGS std::make_format_args
  #endif
#endif

#include <atomic>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <cstdint>

#include <Logme/Channel.h>
#include <Logme/ControlPolicy.h>
#include <Logme/CrashLog.h>
#include <Logme/Console/ConsoleManagerFactory.h>
#include <Logme/CritSection.h>
#include <Logme/Debug/DebugManagerFactory.h>
#include <Logme/WindowsEventLog/WindowsEventLogManagerFactory.h>
#include <Logme/File/CompressionManager.h>
#include <Logme/File/DirectorySizeWatchdog.h>
#include <Logme/File/FileManagerFactory.h>
#include <Logme/Obfuscate.h>
#include <Logme/LogStatistics.h>
#include <Logme/Stream.h>
#include <Logme/ThreadField.h>
#include <Logme/Utils.h>

namespace Logme
{
  struct TracePoint;
  class LogStatisticsCollector;

  typedef std::shared_ptr<std::string> StringPtr;
  typedef std::function<bool(const std::string&, std::string&)> TControlHandler;
  typedef bool (*TCondition)();
  typedef std::function<void(const std::string&, const ChannelPtr&)> TChannelCallback;
  typedef std::function<void()> TFatalHandler;

#ifndef LOGME_DISABLE_STD_FORMAT
  struct StdFormat{};
#endif
  struct ControlSslContext;
  class ControlDiscovery;
  LOGMELNK extern bool ShutdownCalled;


  struct EnvironmentControlOptions;

  class Logger : public std::enable_shared_from_this<Logger>
  {
    CS DataLock;
    CS TracePointLock;
    std::mutex LogStatisticsControlLock;

    ChannelMap Channels;
    ChannelPtr Default;
    
    std::string HomeDirectory;
    DirectorySizeWatchdog HomeDirectoryWatchDog;

    std::vector<uint64_t> BlockedSubsystems;
    std::vector<uint64_t> AllowedSubsystems;

    struct SubsystemLevel
    {
      uint64_t Subsystem;
      Level FilterLevel;
    };

    struct SubsystemLevelSnapshot
    {
      std::vector<SubsystemLevel> Levels;
    };

    static constexpr std::size_t SUBSYSTEM_LEVEL_SNAPSHOT_LIMIT = 64;

    std::vector<SubsystemLevel> SubsystemLevels;
    std::vector<std::unique_ptr<SubsystemLevelSnapshot>> SubsystemLevelSnapshots;
    std::atomic<const SubsystemLevelSnapshot*> ActiveSubsystemLevelSnapshot;
    std::atomic<bool> SubsystemLevelSnapshotReclamation;
    std::atomic<std::uint32_t> SubsystemLevelSnapshotReaders;

    const SubsystemLevelSnapshot* AcquireSubsystemLevelSnapshot(
      bool& readerAcquired
    );
    void ReleaseSubsystemLevelSnapshot();
    void PublishSubsystemLevelSnapshot();
    void ReclaimSubsystemLevelSnapshots();

#ifndef LOGME_DISABLE_STD_FORMAT
    bool ShouldSkipStdFormat(
      const Context& context
      , const ChannelPtr& ch
    )
    {
      if (
           !ch
        || context.ErrorLevel >= Level::LEVEL_ERROR
      )
      {
        return false;
      }

      if (
           HasSubsystemLevelOverrides()
        && (
             context.Subsystem.Name != 0
          || IsSubsystemDefinedForCurrentThread()
        )
      )
      {
        return false;
      }

      return ch->IsOutputActive(context) == false;
    }
#endif

    bool BlockReportedSubsystems;
    std::vector<uint64_t> Subsystems;

    int IDGenerator;

    FileManagerFactory Factory;
    CompressionManagerFactory CompressionFactory;
    ConsoleManagerFactory ConsoleFactory;
    DebugManagerFactory DebugFactory;
    WindowsEventLogManagerFactory WindowsEventLogFactory;

    std::mutex ErrorLock;
    StringPtr ErrorChannel;

    TFatalHandler FatalHandler;
    std::atomic<bool> FatalHandling;
    std::atomic<std::intptr_t> CrashFileHandle;
    std::atomic<std::uint32_t> CrashOutputMask;

    int ControlSocket;
    ControlConfig ControlCfg;
    ControlPolicy ControlServerPolicy;
    std::string ControlPassword;
    TControlHandler ControlExtension;
    ControlSslContext* ControlSsl;
    std::string ControlDiscoveryNamePrefix;
    std::unique_ptr<ControlDiscovery> ControlDiscoveryServer;
    
    typedef std::shared_ptr<std::thread> ThreadPtr;
    ThreadPtr ListenerThread;

    ChannelArray ToDelete;
    std::uint64_t LastDoAutodelete;
    int NumDeleting;

    bool EnableVTMode;

    struct ControlThread
    {
      ThreadPtr Thread;
      bool Stopped;
      bool Authorized;

      ControlThread()
        : Stopped(false)
        , Authorized(false)
      {
      }
    };

    typedef std::map<int, ControlThread> ThreadMap;
    ThreadMap ControlThreads;

    ObfKey Key;
    bool Obfuscate;

    TracePoint* TracePoints;
    std::unique_ptr<LogStatisticsCollector> LogStatistics;
    std::atomic<LogStatisticsCollector*> ActiveLogStatistics;

    void DoLogWithStackBuffer(Context& context, Channel* ch, const char* format, va_list args, size_t size);
    void DoLogWithBuffer(Context& context, Channel* ch, const char* format, va_list args, char* buffer, size_t size);

  public:
    TCondition Condition;

  public:
    /// <summary>
    /// Creates logger with default channel layout and home directory set to executable path.
    /// </summary>
    LOGMELNK Logger();

    /// <summary>
    /// Stops control server, releases SSL context and deletes all channels.
    /// </summary>
    LOGMELNK virtual ~Logger();

    /// <summary>
    /// Stops global logger instance and disables further logging calls.
    /// Blocks until all queued file output has been written, so the process
    /// may be terminated right after it returns. The file manager thread is
    /// joined as well; if it cannot exit within 200 ms (on Windows, when the
    /// caller holds the loader lock, e.g. in DllMain), it is detached instead.
    /// </summary>
    LOGMELNK static void Shutdown();

    /// <summary>
    /// Sets or clears default channel for current thread.
    /// </summary>
    /// <param name="id">Channel id used by this thread, or nullptr to clear thread channel.</param>
    LOGMELNK void SetThreadChannel(const ID* id);

    /// <summary>
    /// Checks whether current thread has its own default channel.
    /// </summary>
    /// <returns>true if SetThreadChannel assigned channel for current thread.</returns>
    LOGMELNK bool IsChannelDefinedForCurrentThread();

    /// <summary>
    /// Returns current thread channel id or global default channel id.
    /// </summary>
    /// <returns>Thread-local channel id when set; otherwise global CH.</returns>
    LOGMELNK SafeID GetDefaultChannel();

    /// <summary>
    /// Returns default channel object.
    /// </summary>
    /// <returns>Default channel pointer, or nullptr after shutdown.</returns>
    LOGMELNK ChannelPtr GetDefaultChannelPtr();

    /// <summary>
    /// Sets or clears output override for current thread.
    /// </summary>
    /// <param name="ovr">Override copied into thread-local context, or nullptr to clear it.</param>
    LOGMELNK void SetThreadOverride(const Override* ovr);

    /// <summary>
    /// Returns output override assigned to current thread.
    /// </summary>
    /// <returns>Thread-local override, or default Override when none is set.</returns>
    LOGMELNK Override GetThreadOverride();

    /// <summary>
    /// Sets or clears default subsystem for current thread.
    /// </summary>
    /// <param name="sid">Subsystem id used by this thread, or nullptr to clear thread subsystem.</param>
    LOGMELNK void SetThreadSubsystem(const SID* sid);

    /// <summary>
    /// Checks whether current thread has its own default subsystem.
    /// </summary>
    /// <returns>true if SetThreadSubsystem assigned subsystem for current thread.</returns>
    LOGMELNK bool IsSubsystemDefinedForCurrentThread();

    /// <summary>
    /// Returns current thread subsystem id or global default subsystem id.
    /// </summary>
    /// <returns>Thread-local subsystem id when set; otherwise global SUBSID.</returns>
    LOGMELNK SID GetDefaultSubsystem();

    /// <summary>
    /// Sets or clears a cheap, thread-scoped override of LoggerCondition()'s
    /// default answer. Meant for code that has no per-object state of its
    /// own to cache a LoggerCondition() member override on (e.g. a
    /// stateless, shared DSL/rule tree walked on behalf of many different
    /// requests) but knows, at the point it enters a stretch of work on
    /// this thread, that every LogmeD/LogmeI/LogmeW/LogmeE call made until
    /// that stretch ends can be skipped -- e.g. because the specific
    /// subsystem all of them report under is administratively disabled, or
    /// because the request this thread is currently serving already
    /// decided its own logging is off. See LogmeThreadCondition in
    /// Logme.h.
    /// </summary>
    /// <param name="condition">Value used by this thread, or nullptr to clear it.</param>
    LOGMELNK void SetThreadLogCondition(const bool* condition);

    /// <summary>
    /// Checks whether current thread has its own log condition.
    /// </summary>
    /// <returns>true if SetThreadLogCondition assigned a condition for the current thread.</returns>
    LOGMELNK bool IsLogConditionDefinedForCurrentThread();

    /// <summary>
    /// Returns the current thread's log condition.
    /// </summary>
    /// <returns>Thread-local condition when set; true (no restriction) otherwise.</returns>
    LOGMELNK bool GetThreadLogCondition();

    /// <summary>
    /// Sets or clears structured fields for current thread.
    /// </summary>
    /// <param name="fields">Fields copied into thread-local context, or nullptr to clear them.</param>
    LOGMELNK void SetThreadFields(const ThreadFields* fields);

    /// <summary>
    /// Returns structured fields assigned to current thread.
    /// </summary>
    /// <returns>Thread-local structured fields, or an empty set when none is set.</returns>
    LOGMELNK ThreadFields GetThreadFields();

    /// <summary>
    /// Sets handler called after CRITICAL records are written and all pending output is flushed.
    /// Empty handler keeps CRITICAL records as ordinary log records.
    /// </summary>
    LOGMELNK void SetFatalHandler(TFatalHandler handler);

    /// <summary>
    /// Clears fatal handler. CRITICAL records will not trigger termination policy.
    /// </summary>
    LOGMELNK void ResetFatalHandler();

    /// <summary>
    /// Returns currently configured fatal handler. Empty handler means no fatal policy.
    /// </summary>
    LOGMELNK TFatalHandler GetFatalHandler();

    /// <summary>
    /// Flushes all existing channels and shared output managers without deleting channel topology.
    /// </summary>
    LOGMELNK void FlushAll();

    /// <summary>
    /// Opens or replaces the low-level crash log file used by crash logging macros.
    /// The method is intended to be called from normal application code before a crash.
    /// </summary>
    LOGMELNK bool OpenCrashLog(const char* file, bool append = true);

    /// <summary>
    /// Closes the low-level crash log file. Do not call this from a crash handler.
    /// </summary>
    LOGMELNK void CloseCrashLog();

    /// <summary>
    /// Sets low-level crash output targets. Use CrashOutput flags.
    /// </summary>
    LOGMELNK void SetCrashOutputMask(std::uint32_t mask);

    /// <summary>
    /// Returns currently configured low-level crash output targets.
    /// </summary>
    LOGMELNK std::uint32_t GetCrashOutputMask() const;

    /// <summary>
    /// Writes already prepared bytes to configured low-level crash output targets.
    /// This method does not use channels, backends, formatting, locks or heap allocations.
    /// </summary>
    LOGMELNK void CrashWrite(const char* data, size_t size) noexcept;

    /// <summary>
    /// Writes already prepared bytes to selected low-level crash output targets.
    /// This method does not use channels, backends, formatting, locks or heap allocations.
    /// </summary>
    LOGMELNK void CrashWrite(std::uint32_t mask, const char* data, size_t size) noexcept;

    /// <summary>
    /// Writes a string literal to configured low-level crash output targets.
    /// </summary>
    template <size_t N> void CrashWriteLiteral(const char (&data)[N]) noexcept
    {
      CrashWrite(data, N - 1);
    }

    /// <summary>
    /// Writes a string literal to selected low-level crash output targets.
    /// </summary>
    template <size_t N> void CrashWriteLiteral(std::uint32_t mask, const char (&data)[N]) noexcept
    {
      CrashWrite(mask, data, N - 1);
    }

    /// <summary>
    /// Formats a crash message using C printf-style formatting into a fixed stack buffer
    /// and writes it to configured low-level crash output targets.
    /// </summary>
    LOGMELNK void CrashLog(const char* format, ...) noexcept;

    /// <summary>
    /// Formats a crash message using C printf-style formatting into a fixed stack buffer
    /// and writes it to selected low-level crash output targets.
    /// </summary>
    LOGMELNK void CrashLog(std::uint32_t mask, const char* format, ...) noexcept;

    /// <summary>
    /// Sets one structured field in current thread context. Empty field name is ignored.
    /// </summary>
    LOGMELNK void SetThreadField(const char* name, const char* value);
    LOGMELNK void SetThreadField(const std::string& name, const std::string& value);

    /// <summary>
    /// Reads one structured field from current thread context.
    /// </summary>
    LOGMELNK bool GetThreadField(const char* name, std::string& value);
    LOGMELNK bool GetThreadField(const std::string& name, std::string& value);

    /// <summary>
    /// Removes one structured field from current thread context.
    /// </summary>
    LOGMELNK void RemoveThreadField(const char* name);
    LOGMELNK void RemoveThreadField(const std::string& name);

    /// <summary>
    /// Clears all structured fields from current thread context.
    /// </summary>
    LOGMELNK void ClearThreadFields();

    /// <summary>
    /// Adds subsystem id to the blocked subsystem list. Empty SID is ignored.
    /// Blocked subsystems are never logged.
    /// </summary>
    LOGMELNK void AddBlockedSubsystem(const SID& sid);

    /// <summary>
    /// Removes subsystem id from the blocked subsystem list. Empty SID is ignored.
    /// </summary>
    LOGMELNK void RemoveBlockedSubsystem(const SID& sid);

    /// <summary>
    /// Adds subsystem id to the allowed subsystem list. Empty SID is ignored.
    /// When this list is not empty, only listed subsystems are logged.
    /// </summary>
    LOGMELNK void AddAllowedSubsystem(const SID& sid);

    /// <summary>
    /// Removes subsystem id from the allowed subsystem list. Empty SID is ignored.
    /// </summary>
    LOGMELNK void RemoveAllowedSubsystem(const SID& sid);

    /// <summary>Clears the blocked subsystem list.</summary>
    LOGMELNK void ClearBlockedSubsystems();

    /// <summary>Clears the allowed subsystem list.</summary>
    LOGMELNK void ClearAllowedSubsystems();

    /// <summary>Clears both blocked and allowed subsystem lists.</summary>
    LOGMELNK void ClearSubsystemFilters();

    /// <summary>
    /// Checks the same blocked/allowed subsystem lists DoLog() consults for
    /// every record reporting under `sid`, as a standalone query. Meant for
    /// code that reports a fixed subsystem for a whole stretch of work
    /// (e.g. via LogmeThreadSubsystem) and wants to decide once, before
    /// that stretch starts, whether every log call in it will end up
    /// dropped here anyway -- so it can skip them earlier (see
    /// LogmeThreadCondition) instead of paying for channel resolution and
    /// argument preparation only to be blocked at this last-resort check.
    /// </summary>
    /// <param name="sid">Subsystem id to check; an empty SID is never blocked.</param>
    /// <returns>true if a record reporting under `sid` would be dropped by the blocked/allowed subsystem lists.</returns>
    LOGMELNK bool IsSubsystemBlocked(const SID& sid);

    /// <summary>
    /// Sets a level override for a named subsystem. Empty SID is ignored.
    /// The override replaces the level of each channel receiving the record.
    /// </summary>
    LOGMELNK void SetSubsystemLevel(const SID& sid, Level level);

    /// <summary>
    /// Returns the configured level override for a named subsystem.
    /// </summary>
    /// <returns>true when an override is configured.</returns>
    LOGMELNK bool GetSubsystemLevel(const SID& sid, Level& level);

    /// <summary>Removes the level override for a named subsystem.</summary>
    LOGMELNK void RemoveSubsystemLevel(const SID& sid);

    /// <summary>Clears all subsystem level overrides.</summary>
    LOGMELNK void ClearSubsystemLevels();

    /// <summary>Returns true when at least one subsystem level override is configured.</summary>
    LOGMELNK bool HasSubsystemLevelOverrides() const;

    /// <summary>
    /// Deprecated. Adds subsystem id to the legacy reported subsystem list.
    /// Use AddBlockedSubsystem() or AddAllowedSubsystem() instead.
    /// </summary>
    /// <param name="sid">Subsystem id to report. Empty SID is ignored.</param>
    [[deprecated("Use AddBlockedSubsystem() or AddAllowedSubsystem() instead")]]
    LOGMELNK void ReportSubsystem(const SID& sid);

    /// <summary>
    /// Deprecated. Removes subsystem id from the legacy reported subsystem list.
    /// Use RemoveBlockedSubsystem() or RemoveAllowedSubsystem() instead.
    /// </summary>
    /// <param name="sid">Subsystem id to remove. Empty SID is ignored.</param>
    [[deprecated("Use RemoveBlockedSubsystem() or RemoveAllowedSubsystem() instead")]]
    LOGMELNK void UnreportSubsystem(const SID& sid);

    /// <summary>
    /// Deprecated. Selects whether the legacy reported subsystem list is interpreted as
    /// blocked subsystems or allowed subsystems. Use explicit blocked/allowed lists instead.
    /// </summary>
    /// <param name="block">true to suppress reported subsystems; false to log only reported subsystems.</param>
    [[deprecated("Use explicit blocked and allowed subsystem lists instead")]]
    LOGMELNK void SetBlockReportedSubsystems(bool block);

    /// <summary>
    /// Loads logger configuration from UTF-16 file path.
    /// </summary>
    /// <param name="config_file">Path to configuration file.</param>
    /// <param name="section">Configuration section name; empty string selects default section.</param>
    /// <param name="error">Optional output string for error description.</param>
    /// <returns>true if configuration was loaded and applied.</returns>
    LOGMELNK bool LoadConfigurationFile(
      const std::wstring& config_file
      , const std::string& section = std::string()
      , std::string* error = nullptr
    );

    /// <summary>
    /// Loads logger configuration from file.
    /// </summary>
    /// <param name="config_file">Path to configuration file.</param>
    /// <param name="section">Configuration section name; empty string selects default section.</param>
    /// <param name="error">Optional output string for error description.</param>
    /// <returns>true if configuration was loaded and applied.</returns>
    LOGMELNK bool LoadConfigurationFile(
      const std::string& config_file
      , const std::string& section = std::string()
      , std::string* error = nullptr
    );

    /// <summary>
    /// Loads logger configuration from text buffer.
    /// </summary>
    /// <param name="config_data">Configuration text.</param>
    /// <param name="section">Configuration section name; empty string selects default section.</param>
    /// <param name="error">Optional output string for error description.</param>
    /// <returns>true if configuration was parsed and applied.</returns>
    LOGMELNK bool LoadConfiguration(
      const std::string& config_data
      , const std::string& section = std::string()
      , std::string* error = nullptr
    );

    /// <summary>
    /// Formats message and sends prepared context to target channel.
    /// </summary>
    /// <param name="context">Log context with level, source location, channel and override data.</param>
    /// <param name="format">printf-style format string. Special "%s" path uses supplied text directly.</param>
    /// <param name="args">Arguments for format.</param>
    LOGMELNK virtual void DoLog(Context& context, const char* format, va_list args);

    /// <summary>
    /// Writes a log record. Overloads accept optional channel/id, subsystem id and override
    /// in different argument orders for macro and direct API compatibility.
    /// </summary>
    /// <remarks>
    /// Stream overloads return a stream sink. Variadic overloads use printf-style formatting.
    /// format overloads are selected by passing Logme::GetStdFormat().
    /// </remarks>
    /// <param name="context">Prepared log context.</param>
    /// <param name="id">Channel id.</param>
    /// <param name="ch">Channel pointer.</param>
    /// <param name="sid">Subsystem id.</param>
    /// <param name="ovr">Per-call output override.</param>
    /// <param name="format">printf-style format string.</param>
    /// <param name="fmt">format-style format string.</param>

    LOGMELNK Stream Log(const Context& context); // @1

    LOGMELNK Stream Log(const Context& context, Override& ovr); // @2
    LOGMELNK Stream Log(const Context& context, Override& ovr, const SID& sid);
    LOGMELNK Stream Log(const Context& context, const SID& sid, Override& ovr); // @3
    LOGMELNK Stream Log(const Context& context, const ID& id); // @4
    LOGMELNK Stream Log(const Context& context, const ChannelPtr& ch); // @5
    LOGMELNK Stream Log(const Context& context, const SID& sid); // @12
    LOGMELNK Stream Log(const Context& context, const ID& id, const SID& sid); // @6
    LOGMELNK Stream Log(const Context& context, const ChannelPtr& ch, const SID& sid); // @7
    LOGMELNK Stream Log(const Context& context, Override& ovr, const ID& id);
    LOGMELNK Stream Log(const Context& context, Override& ovr, const ChannelPtr& ch);
    LOGMELNK Stream Log(const Context& context, const ID& id, Override& ovr); // @8
    LOGMELNK Stream Log(const Context& context, const ChannelPtr& ch, Override& ovr); // @9
    LOGMELNK Stream Log(const Context& context, Override& ovr, const ID& id, const SID& sid);
    LOGMELNK Stream Log(const Context& context, Override& ovr, const ChannelPtr& ch, const SID& sid);
    LOGMELNK Stream Log(const Context& context, const ID& id, const SID& sid, Override& ovr); // @10
    LOGMELNK Stream Log(const Context& context, const ChannelPtr& ch, const SID& sid, Override& ovr); // @11

#ifndef LOGME_DISABLE_STD_FORMAT
    template<typename... Args>
    void Log(const Context& context, const StdFormat*, const ID& id, const char* fmt, Args&&... args)
    {
      if (ShutdownCalled)
        return;

      std::string out = LOGME_VFORMAT(fmt, LOGME_MAKE_FORMAT_ARGS(args...));
      Log(context, id, "%s", out.c_str());
    }

    template<typename... Args>
    void Log(const Context& context, const StdFormat*, const ChannelPtr& ch, const char* fmt, Args&&... args)
    {
      if (ShutdownCalled)
        return;

      if (ShouldSkipStdFormat(context, ch))
        return;

      std::string out = LOGME_VFORMAT(fmt, LOGME_MAKE_FORMAT_ARGS(args...));
      Log(context, ch, "%s", out.c_str());
    }

    template<typename... Args>
    void Log(
      const Context& context
      , const StdFormat*
      , const ID& id
      , const SID& sid
      , const char* fmt
      , Args&&... args
    )
    {
      if (ShutdownCalled)
        return;

      std::string out = LOGME_VFORMAT(fmt, LOGME_MAKE_FORMAT_ARGS(args...));
      Log(context, id, sid, "%s", out.c_str());
    }

    template<typename... Args>
    void Log(
      const Context& context
      , const StdFormat*
      , const ChannelPtr& ch
      , const SID& sid
      , const char* fmt
      , Args&&... args
    )
    {
      if (ShutdownCalled)
        return;

      std::string out = LOGME_VFORMAT(fmt, LOGME_MAKE_FORMAT_ARGS(args...));
      Log(context, ch, sid, "%s", out.c_str());
    }

    template<typename... Args>
    void Log(const Context& context, const StdFormat*, const SID& sid, const char* fmt, Args&&... args)
    {
      if (ShutdownCalled)
        return;

      std::string out = LOGME_VFORMAT(fmt, LOGME_MAKE_FORMAT_ARGS(args...));
      Log(context, sid, "%s", out.c_str());
    }
#endif
    LOGMELNK void Log(const Context& context, const ID& id, const char* format, ...);
    LOGMELNK void Log(const Context& context, const ChannelPtr& ch, const char* format, ...);

    LOGMELNK void Log(const Context& context, const ID& id,  const SID& sid, const char* format, ...);
    LOGMELNK void Log(const Context& context, const ChannelPtr& ch, const SID& sid, const char* format, ...);
    LOGMELNK void Log(const Context& context, const SID& sid, const char* format, ...);

#ifndef LOGME_DISABLE_STD_FORMAT
    template<typename... Args>
    void Log(const Context& context, const StdFormat*, Override& ovr, const char* fmt, Args&&... args)
    {
      std::string out = LOGME_VFORMAT(fmt, LOGME_MAKE_FORMAT_ARGS(args...));
      Log(context, ovr, "%s", out.c_str());
    }

    template<typename... Args>
    void Log(const Context& context, const StdFormat*, Override& ovr, const SID& sid, const char* fmt, Args&&... args)
    {
      if (ShutdownCalled)
        return;

      std::string out = LOGME_VFORMAT(fmt, LOGME_MAKE_FORMAT_ARGS(args...));
      Log(context, ovr, sid, "%s", out.c_str());
    }
#endif
    LOGMELNK void Log(const Context& context, Override& ovr, const char* format, ...);
    LOGMELNK void Log(const Context& context, Override& ovr, const SID& sid, const char* format, ...);

#ifndef LOGME_DISABLE_STD_FORMAT
    template<typename... Args>
    void Log(const Context& context, const StdFormat*, Override& ovr, const ID& id, const char* fmt, Args&&... args)
    {
      if (ShutdownCalled)
        return;

      std::string out = LOGME_VFORMAT(fmt, LOGME_MAKE_FORMAT_ARGS(args...));
      Log(context, ovr, id, "%s", out.c_str());
    }

    template<typename... Args>
    void Log(const Context& context, const StdFormat*, Override& ovr, const ChannelPtr& ch, const char* fmt, Args&&... args)
    {
      if (ShutdownCalled)
        return;

      if (ShouldSkipStdFormat(context, ch))
        return;

      std::string out = LOGME_VFORMAT(fmt, LOGME_MAKE_FORMAT_ARGS(args...));
      Log(context, ovr, ch, "%s", out.c_str());
    }

    template<typename... Args>
    void Log(const Context& context, const StdFormat*, Override& ovr, const ID& id, const SID& sid, const char* fmt, Args&&... args)
    {
      if (ShutdownCalled)
        return;

      std::string out = LOGME_VFORMAT(fmt, LOGME_MAKE_FORMAT_ARGS(args...));
      Log(context, ovr, id, sid, "%s", out.c_str());
    }

    template<typename... Args>
    void Log(const Context& context, const StdFormat*, const ID& id, const SID& sid, Override& ovr, const char* fmt, Args&&... args)
    {
      if (ShutdownCalled)
        return;

      std::string out = LOGME_VFORMAT(fmt, LOGME_MAKE_FORMAT_ARGS(args...));
      Log(context, id, sid, ovr, "%s", out.c_str());
    }

    template<typename... Args>
    void Log(const Context& context, const StdFormat*, Override& ovr, const ChannelPtr& ch, const SID& sid, const char* fmt, Args&&... args)
    {
      if (ShutdownCalled)
        return;

      std::string out = LOGME_VFORMAT(fmt, LOGME_MAKE_FORMAT_ARGS(args...));
      Log(context, ovr, ch, sid, "%s", out.c_str());
    }

    template<typename... Args>
    void Log(const Context& context, const StdFormat*, const ID& id, Override& ovr, const char* fmt, Args&&... args)
    {
      if (ShutdownCalled)
        return;

      std::string out = LOGME_VFORMAT(fmt, LOGME_MAKE_FORMAT_ARGS(args...));
      Log(context, id, ovr, "%s", out.c_str());
    }

    template<typename... Args>
    void Log(const Context& context, const StdFormat*, const ChannelPtr& ch, Override& ovr, const char* fmt, Args&&... args)
    {
      if (ShutdownCalled)
        return;

      if (ShouldSkipStdFormat(context, ch))
        return;

      std::string out = LOGME_VFORMAT(fmt, LOGME_MAKE_FORMAT_ARGS(args...));
      Log(context, ch, ovr, "%s", out.c_str());
    }
#endif
    LOGMELNK void Log(const Context& context, Override& ovr, const ID& id, const char* format, ...);
    LOGMELNK void Log(const Context& context, Override& ovr, const ChannelPtr& ch, const char* format, ...);
    LOGMELNK void Log(const Context& context, const ID& id, Override& ovr, const char* format, ...);
    LOGMELNK void Log(const Context& context, Override& ovr, const ID& id, const SID& sid, const char* format, ...);
    LOGMELNK void Log(const Context& context, const ID& id, const SID& sid, Override& ovr, const char* format, ...);
    LOGMELNK void Log(const Context& context, Override& ovr, const ChannelPtr& ch, const SID& sid, const char* format, ...);
    LOGMELNK void Log(const Context& context, const ChannelPtr& ch, Override& ovr, const char* format, ...);

#ifndef LOGME_DISABLE_STD_FORMAT
    template<typename... Args>
    void Log(const Context& context, const StdFormat*, const char* fmt, Args&&... args)
    {
      if (ShutdownCalled)
        return;

      std::string out = LOGME_VFORMAT(fmt, LOGME_MAKE_FORMAT_ARGS(args...));
      Log(context, "%s", out.c_str());
    }
#endif
    LOGMELNK void Log(const Context& context, const char* format, ...);

    /// <summary>
    /// Returns existing channel or creates one when it does not exist.
    /// </summary>
    /// <param name="id">Channel id. Empty id selects default channel.</param>
    /// <returns>Channel pointer, or nullptr after shutdown.</returns>
    LOGMELNK ChannelPtr GetChannel(const ID& id);

    /// <summary>
    /// Returns channel only if it already exists.
    /// </summary>
    /// <param name="id">Channel id. Empty id selects default channel.</param>
    /// <returns>Existing channel pointer, or nullptr when named channel is not found.</returns>
    LOGMELNK ChannelPtr GetExistingChannel(const ID& id);

    /// <summary>
    /// Creates named channel or returns existing channel with same id.
    /// </summary>
    /// <param name="id">Channel id used as channel name.</param>
    /// <param name="flags">Initial output flags for new channel.</param>
    /// <param name="level">Initial minimum level accepted by new channel.</param>
    /// <returns>Channel pointer, or nullptr after shutdown.</returns>
    LOGMELNK ChannelPtr CreateChannel(
      const ID& id
      , const OutputFlags& flags = OutputFlags()
      , Level level = DEFAULT_LEVEL
    );

    /// <summary>
    /// Creates channel with automatically generated name.
    /// </summary>
    /// <param name="flags">Initial output flags for new channel.</param>
    /// <param name="level">Initial minimum level accepted by new channel.</param>
    /// <returns>Channel pointer, or nullptr after shutdown.</returns>
    LOGMELNK ChannelPtr CreateChannel(
      const OutputFlags& flags = OutputFlags()
      , Level level = DEFAULT_LEVEL
    );

    /// <summary>
    /// Deletes named channel immediately and removes its backends and link.
    /// </summary>
    /// <param name="id">Channel id to delete.</param>
    LOGMELNK void DeleteChannel(const ID& id);

    /// <summary>
    /// Schedules channel deletion after its backends become idle.
    /// </summary>
    /// <param name="id">Channel id to delete later.</param>
    LOGMELNK void Autodelete(const ID& id);

    /// <summary>
    /// Ensures default channel exists and optionally removes all current channels first.
    /// </summary>
    /// <param name="delete_all">true to delete all channels before creating default layout.</param>
    LOGMELNK void CreateDefaultChannelLayout(bool delete_all = true);

    /// <summary>
    /// Sets home directory used by file-based backends and file manager factory.
    /// </summary>
    /// <param name="path">Directory path. Non-empty path is normalized to end with directory separator.</param>
    LOGMELNK void SetHomeDirectory(const std::string& path);

    LOGMELNK const std::string& GetHomeDirectory() const;

    LOGMELNK std::vector<std::string> GetHomeDirectoryLogExtensions() const;

    LOGMELNK FileManagerFactory& GetFileManagerFactory();
    LOGMELNK ConsoleManagerFactory& GetConsoleManagerFactory();
    LOGMELNK DebugManagerFactory& GetDebugManagerFactory();
    LOGMELNK WindowsEventLogManagerFactory& GetWindowsEventLogManagerFactory();

    /// <summary>
    /// Returns channel name used to duplicate error-level records.
    /// </summary>
    /// <returns>Shared error channel name, or nullptr when error channel is not set.</returns>
    LOGMELNK StringPtr GetErrorChannel();

    /// <summary>
    /// Sets channel name used to duplicate error-level records.
    /// </summary>
    /// <param name="name">Name of existing channel that should also receive error records.</param>
    LOGMELNK void SetErrorChannel(const std::string& name);

    /// <summary>
    /// Sets channel name used to duplicate error-level records.
    /// </summary>
    /// <param name="name">Name of existing channel that should also receive error records.</param>
    LOGMELNK void SetErrorChannel(const char* name);

    /// <summary>
    /// Sets channel used to duplicate error-level records.
    /// </summary>
    /// <param name="ch">Channel id of existing channel that should also receive error records.</param>
    LOGMELNK void SetErrorChannel(const ID& ch);

    /// <summary>
    /// Registers a trace point in the logger-owned trace point list.
    /// </summary>
    /// <param name="point">Static trace point descriptor owned by a call site.</param>
    LOGMELNK void RegisterTracePoint(TracePoint& point);

    /// <summary>
    /// Enables or disables registered trace points matched by module:function:line wildcard pattern.
    /// </summary>
    /// <param name="pattern">Wildcard pattern. Empty pattern matches all trace points.</param>
    /// <param name="enabled">true to enable log output for matching trace points.</param>
    /// <returns>Number of matching trace points.</returns>
    LOGMELNK size_t SetTracePointsEnabled(
      const std::string& pattern
      , bool enabled
    );

    /// <summary>
    /// Resets call counters for registered trace points matched by module:function:line wildcard pattern.
    /// </summary>
    /// <param name="pattern">Wildcard pattern. Empty pattern matches all trace points.</param>
    /// <returns>Number of matching trace points.</returns>
    LOGMELNK size_t ResetTracePointCounters(const std::string& pattern);

    /// <summary>
    /// Returns textual trace point list with enabled state and call counters.
    /// </summary>
    /// <param name="pattern">Wildcard pattern. Empty pattern matches all trace points.</param>
    LOGMELNK std::string DumpTracePoints(const std::string& pattern);

    /// <summary>
    /// Starts a new on-demand log-site statistics collection session.
    /// Existing counters are reset before the session becomes active.
    /// </summary>
    LOGMELNK void StartLogStatistics();

    /// <summary>
    /// Stops log-site statistics collection while preserving the last snapshot.
    /// </summary>
    LOGMELNK void StopLogStatistics();

    /// <summary>
    /// Resets collected log-site statistics. Active collection remains active.
    /// </summary>
    LOGMELNK void ResetLogStatistics();

    /// <summary>
    /// Returns true while log-site statistics collection is enabled.
    /// </summary>
    LOGMELNK bool IsLogStatisticsActive() const;

    LogStatisticsCollector* GetActiveLogStatisticsFast() const
    {
      return ActiveLogStatistics.load(std::memory_order_relaxed);
    }

    LOGMELNK void RecordLogBackendOutput(
      Context& context
      , Channel* channel
      , Backend* backend
      , size_t outputBytes
    );

    LOGMELNK void RecordFileBackendQueueDrop(
      Channel* channel
      , Backend* backend
      , size_t outputBytes
    );

    LOGMELNK void RecordFileBackendWrite(
      Channel* channel
      , Backend* backend
      , size_t batchBuffers
      , size_t batchBytes
      , size_t writeOperations
      , size_t writtenBuffers
      , size_t writtenBytes
      , size_t failedWriteOperations
      , size_t failedBuffers
      , size_t failedBytes
    );

    /// <summary>
    /// Returns current log-site statistics session status.
    /// </summary>
    LOGMELNK std::string DumpLogStatisticsStatus();

    /// <summary>
    /// Returns top log sites sorted by message bytes or record count.
    /// </summary>
    LOGMELNK std::string DumpLogStatisticsTop(
      LogStatisticsSort sort
      , size_t limit
    );

    /// <summary>
    /// Returns aggregated channel statistics for the current session.
    /// </summary>
    LOGMELNK std::string DumpLogStatisticsChannels(
      LogStatisticsSort sort
      , size_t limit
    );

    /// <summary>
    /// Returns top log sites split by destination channel and backend.
    /// </summary>
    LOGMELNK std::string DumpLogStatisticsOutputs(
      LogStatisticsSort sort
      , size_t limit
      , const std::string& backendType = std::string()
    );

    /// <summary>
    /// Returns aggregated destination channel/backend statistics.
    /// </summary>
    LOGMELNK std::string DumpLogStatisticsBackends(
      LogStatisticsSort sort
      , size_t limit
      , const std::string& backendType = std::string()
    );

    /// <summary>
    /// Returns asynchronous FileBackend queue and worker statistics.
    /// </summary>
    LOGMELNK std::string DumpLogStatisticsFileBackends(
      LogFileStatisticsSort sort
      , size_t limit
    );

    LOGMELNK void DeleteAllChannels();

    /// <summary>
    /// Starts runtime control server.
    /// </summary>
    /// <param name="c">Control server configuration.</param>
    /// <returns>true if server was started.</returns>
    LOGMELNK bool StartControlServer(const ControlConfig& c);

    /// <summary>
    /// Starts runtime control server using the specified command policy.
    /// </summary>
    /// <param name="c">Control server configuration.</param>
    /// <param name="policy">Policy limiting allowed control commands.</param>
    /// <returns>true if server was started.</returns>
    LOGMELNK bool StartControlServer(
      const ControlConfig& c
      , const ControlPolicy& policy
    );

    /// <summary>
    /// Changes command policy used by runtime control server.
    /// </summary>
    /// <param name="policy">Policy limiting allowed control commands.</param>
    LOGMELNK void SetControlServerPolicy(const ControlPolicy& policy);

    LOGMELNK void StopControlServer();

    /// <summary>
    /// Sets SSL certificate and private key for control server.
    /// </summary>
    /// <param name="cert">X509 certificate object. Ownership is not transferred.</param>
    /// <param name="key">Private key object. Ownership is not transferred.</param>
    /// <returns>Operation result.</returns>
    LOGMELNK Result SetControlCertificate(
      X509* cert
      , EVP_PKEY* key
    );

    /// <summary>
    /// Executes runtime control command and returns textual response.
    /// </summary>
    /// <param name="command">Control command text.</param>
    /// <returns>Command response text.</returns>
    LOGMELNK std::string Control(const std::string& command);

    /// <summary>
    /// Executes runtime control command under the specified command policy.
    /// </summary>
    /// <param name="command">Control command text.</param>
    /// <param name="policy">Policy limiting allowed command operations.</param>
    /// <returns>Command response text.</returns>
    LOGMELNK std::string Control(
      const std::string& command
      , const ControlPolicy& policy
    );

    /// <summary>
    /// Reads startup control commands from process environment and applies them.
    /// </summary>
    /// <param name="options">Environment control options and command policy.</param>
    /// <returns>true if all selected commands were accepted and executed successfully.</returns>
    LOGMELNK bool ApplyEnvironmentControl(const EnvironmentControlOptions& options);

    /// <summary>
    /// Sets custom handler for runtime control commands not handled by logger.
    /// </summary>
    /// <param name="handler">Handler that receives command text and writes response text.</param>
    LOGMELNK void SetControlExtension(TControlHandler handler);

    /// <summary>
    /// Sets global predicate checked by logging macros before writing records.
    /// </summary>
    /// <param name="cond">Condition callback, or nullptr to restore default always-true condition.</param>
    LOGMELNK void SetCondition(TCondition cond);

    LOGMELNK static bool DefaultCondition();

    /// <summary>
    /// Calls callback for default channel and all named channels.
    /// </summary>
    /// <param name="callback">Function called with channel name and channel pointer.</param>
    LOGMELNK void IterateChannels(const TChannelCallback& callback);

    /// <summary>
    /// Checks whether file is currently used by file manager factory.
    /// </summary>
    /// <param name="file">Path to file to test.</param>
    /// <returns>true if file is in use by logger file manager.</returns>
    LOGMELNK bool TestFileInUse(const std::string& file);

    /// <summary>
    /// Returns lazy manager factory used by file backends to compress completed files.
    /// </summary>
    LOGMELNK CompressionManagerFactory& GetCompressionManagerFactory();

    /// <summary>
    /// Enables or disables virtual terminal mode support.
    /// </summary>
    /// <param name="enable">true to enable VT mode support.</param>
    LOGMELNK void SetEnableVTMode(bool enable);

    LOGMELNK bool GetEnableVTMode() const;

    /// <summary>
    /// Sets or clears key used for deobfuscating records.
    /// </summary>
    /// <param name="key">Obfuscation key copied by logger, or nullptr to disable deobfuscation.</param>
    LOGMELNK void SetObfuscationKey(const ObfKey* key);

    LOGMELNK const ObfKey* GetObfuscationKey() const;

    /// <summary>
    /// Deobfuscates binary record to readable log line.
    /// </summary>
    /// <param name="r">Pointer to obfuscated record data.</param>
    /// <param name="len">Record size in bytes.</param>
    /// <param name="line">Output string receiving deobfuscated line.</param>
    /// <returns>true if record was decoded.</returns>
    LOGMELNK bool DeobfuscateRecord(const uint8_t* r, size_t len, std::string& line) const;

  protected:
    ChannelPtr CreateChannelInternal(
      const ID& id
      , const OutputFlags& flags
      , Level level = DEFAULT_LEVEL
    );

    void ApplyThreadChannel(Context& context);
    void ApplyThreadSubsystem(Context& context);
    bool CreateChannels(ChannelConfigArray& arr);
    void ReplaceChannels(ChannelConfigArray& arr);

    void ControlListener(int listenSocket);
    void ControlHandler(int socket);

    void DoAutodelete(bool force);
    void HandleFatal();
    void FreeControlSsl();

  public:
    static bool CommandHelp(StringArray& arr, std::string& response);

    static bool CommandVersion(StringArray& arr, std::string& response);

    static bool CommandList(StringArray& arr, std::string& response);

    static bool CommandChannel(StringArray& arr, std::string& response);

    static bool CommandSubsystem(StringArray& arr, std::string& response);

    static bool CommandBackend(StringArray& arr, std::string& response);

    static bool CommandFlags(StringArray& arr, std::string& response);

    static bool CommandLevel(StringArray& arr, std::string& response);

    static bool CommandTrace(StringArray& arr, std::string& response);

    static bool CommandLogStatistics(StringArray& arr, std::string& response);

    static bool CommandOverview(StringArray& arr, std::string& response);

    static bool CommandLogs(StringArray& arr, std::string& response);
  };

  typedef std::shared_ptr<Logger> LoggerPtr;
  LOGMELNK extern LoggerPtr Instance;

  inline ChannelPtr PCH()
  {
    return Instance ? Instance->GetDefaultChannelPtr() : nullptr;
  }

#ifndef LOGME_DISABLE_STD_FORMAT
  inline StdFormat* GetStdFormat()
  {
    return nullptr;
  }
#endif
}

// Default gate every log macro consults before doing any argument
// preparation/formatting -- equivalent to calling Logme::Instance->Condition()
// directly, which is what every macro did before this existed. Deliberately
// declared OUTSIDE namespace Logme and called unqualified by the macros
// (never as Logme::LoggerCondition()): a qualified call can never be
// shadowed by a class member, since qualified name lookup only ever
// considers the named namespace, not the caller's enclosing scope. A class
// that declares its own non-static member named LoggerCondition hides this
// global one via ordinary C++ member lookup (checked before any enclosing
// scope) for any log macro invoked from that class's own methods, with no
// change for callers that don't opt in -- the same mechanism this codebase
// already uses to let CH/SUBSID resolve to a class member instead of the
// global default (see Logme/ID.h, Logme/SID.h). See
// tests/LoggerConditionOverride and examples/LoggerConditionOverride.
//
// Also consults GetThreadLogCondition() (see LogmeThreadCondition in
// Logme.h): a member override handles code with per-object state to cache
// its own answer on, but a stateless/shared tree (e.g. parsed DSL rules
// walked on behalf of many different requests) has no such object -- it
// can only communicate "skip logging for this stretch" the same way
// LogmeThreadSubsystem communicates a subsystem, as a thread-local, right
// before entering that stretch. Short-circuits via && either way, so a
// class that does override LoggerCondition() never pays for this thread
// check at all -- its own answer already fully replaces the global one.
// See tests/ThreadLogCondition and examples/ThreadLogCondition.
inline bool LoggerCondition()
{
  return Logme::Instance->Condition() && Logme::Instance->GetThreadLogCondition();
}

