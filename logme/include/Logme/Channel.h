#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <Logme/Backend/Backend.h>
#include <Logme/Context.h>
#include <Logme/CritSection.h>
#include <Logme/OutputFlags.h>
#include <Logme/Override.h>
#include <Logme/SafeID.h>
#include <Logme/Types.h>

namespace Logme
{
  typedef std::shared_ptr<class Channel> ChannelPtr;

  struct ChannelConfig
  {
    bool Enabled;
    std::string Name;
    OutputFlags Flags;
    Level Filter;
    BackendConfigArray Backend;
    std::optional<std::string> Link;

    ChannelPtr Object;

    LOGMELNK ChannelConfig() 
      : Enabled(true)
      , Filter(DEFAULT_LEVEL) 
    {
    }
  };

  typedef std::vector<ChannelConfig> ChannelConfigArray;
  typedef std::function<bool(Context&, const char*)> TDisplayFilter;

  class ThreadName;

  class Channel : public std::enable_shared_from_this<Channel>
  {
    friend class ThreadName;

    mutable CS DataLock;

    class Logger* Owner;
    std::string Name;
    SafeID ChannelID;
    OutputFlags Flags;
    std::atomic<Level> LevelFilter;
    bool Enabled;
    std::atomic<bool> Linked;
    std::atomic<size_t> BackendCount;
    std::atomic<bool> Active;

    void UpdateActive();

    void SetThreadName(
      uint64_t id
      , const char* name
      , bool log
      , bool* forwardTransitionPrinted
    );

    BackendArray Backends;
    uint64_t AccessCount;
    std::atomic<uint64_t> LoggedBytes;

    IDPtr Link;
    ChannelPtr LinkTo;

    CS ShortenerLock;
    const ShortenerPair* ShortenerList;
    std::map<std::string, std::string> ShortenerMap;
    std::atomic<bool> ShortenerActive;

    struct ThreadNameRecord
    {
      std::optional<std::string> Name;
      std::optional<std::string> Prev;
      bool* ForwardTransitionPrinted;
    };
    std::unordered_map<uint64_t, ThreadNameRecord> ThreadName;

    TDisplayFilter DisplayFilter;

  public:
    /// <summary>
    /// Creates channel with initial output flags and level filter.
    /// </summary>
    /// <param name="owner">Logger that owns this channel.</param>
    /// <param name="name">Channel name. nullptr creates default unnamed channel.</param>
    /// <param name="flags">Initial output flags applied before per-record override.</param>
    /// <param name="level">Minimum level accepted by channel.</param>
    LOGMELNK Channel(
      Logger* owner
      , const char* name
      , const OutputFlags& flags
      , Level level
    );

    LOGMELNK ~Channel();

    /// <summary>
    /// Compares channel name with specified text.
    /// </summary>
    /// <param name="name">Channel name to compare. Must not be nullptr.</param>
    /// <returns>true if channel name matches.</returns>
    LOGMELNK bool operator==(const char* name) const;

    /// <summary>
    /// Sends prepared log context to this channel backends and linked channel.
    /// </summary>
    /// <param name="context">Prepared log context. Display filter and output flags may use and modify it.</param>
    LOGMELNK void Display(Context& context);

    /// <summary>
    /// Sets optional filter called before channel writes a record.
    /// </summary>
    /// <param name="filter">Filter callback; empty callback disables filtering.</param>
    LOGMELNK void SetDisplayFilter(TDisplayFilter filter = TDisplayFilter());

    LOGMELNK const OutputFlags& GetFlags() const;

    LOGMELNK void SetFlags(const OutputFlags& flags);

    /// <summary>
    /// Enables or disables channel output.
    /// </summary>
    /// <param name="enable">false prevents writing to channel backends.</param>
    LOGMELNK void SetEnabled(bool enable);

    LOGMELNK bool GetEnabled() const;

    LOGMELNK Level GetFilterLevel() const;

    LOGMELNK void SetFilterLevel(Level level);

    /// <summary>
    /// Checks whether channel can currently receive output or forward it through link.
    /// </summary>
    /// <returns>true when channel is linked or has enabled output with at least one backend.</returns>
    LOGMELNK bool GetActive() const;

    /// <summary>
    /// Adds backend to channel if it is not already present.
    /// </summary>
    /// <param name="backend">Backend object to add. Must not be nullptr.</param>
    LOGMELNK void AddBackend(BackendPtr backend);

    /// <summary>
    /// Removes backend from channel and freezes it.
    /// </summary>
    /// <param name="backend">Backend object to remove.</param>
    /// <returns>true if backend was found and removed.</returns>
    LOGMELNK bool RemoveBackend(BackendPtr backend);

    /// <summary>
    /// Freezes and removes all backends from channel.
    /// </summary>
    LOGMELNK void RemoveBackends();

    /// <summary>
    /// Returns backend by index.
    /// </summary>
    /// <param name="index">Zero-based backend index.</param>
    /// <returns>Backend pointer, or nullptr when index is out of range.</returns>
    LOGMELNK BackendPtr GetBackend(size_t index);

    /// <summary>
    /// Returns number of backends currently attached to channel.
    /// </summary>
    /// <returns>Backend count.</returns>
    LOGMELNK size_t NumberOfBackends() const;

    /// <summary>
    /// Starts search for backend by type.
    /// </summary>
    /// <param name="type">Backend type id to find.</param>
    /// <param name="context">Search position storage initialized by this call.</param>
    /// <returns>First backend with matching type, or nullptr when not found.</returns>
    LOGMELNK BackendPtr FindFirstBackend(const char* type, int& context);

    /// <summary>
    /// Continues search for backend by type.
    /// </summary>
    /// <param name="type">Backend type id to find.</param>
    /// <param name="context">Search position returned by previous FindFirstBackend or FindNextBackend call.</param>
    /// <returns>Next backend with matching type, or nullptr when not found.</returns>
    LOGMELNK BackendPtr FindNextBackend(const char* type, int& context);

    /// <summary>
    /// Returns logger that owns this channel.
    /// </summary>
    /// <returns>Owner logger pointer.</returns>
    LOGMELNK Logger* GetOwner() const;

    /// <summary>
    /// Returns channel name.
    /// </summary>
    /// <returns>Channel name. Default channel name is empty string.</returns>
    LOGMELNK std::string GetName();

    /// <summary>
    /// Returns the number of Display calls that have acquired the channel lock.
    /// </summary>
    /// <returns>Access counter value.</returns>
    LOGMELNK uint64_t GetAccessCount() const;

    /// <summary>
    /// Adds formatted output byte count to channel statistics.
    /// </summary>
    /// <param name="bytes">Number of bytes produced for one log record.</param>
    LOGMELNK void AddLoggedBytes(uint64_t bytes);

    /// <summary>
    /// Returns total number of formatted bytes produced by this channel.
    /// </summary>
    /// <returns>Formatted byte counter value.</returns>
    LOGMELNK uint64_t GetLoggedBytes() const;

    /// <summary>
    /// Links this channel to channel id.
    /// </summary>
    /// <param name="to">Destination channel id. Destination is resolved when record is displayed.</param>
    LOGMELNK void AddLink(const ID& to);

    /// <summary>
    /// Links this channel to channel object.
    /// </summary>
    /// <param name="to">Destination channel pointer.</param>
    LOGMELNK void AddLink(const ChannelPtr& to);

    LOGMELNK void RemoveLink();

    LOGMELNK bool IsLinked() const;

    /// <summary>
    /// Checks whether channel would accept record with specified context.
    /// </summary>
    /// <param name="context">Log context with level used for level filter check.</param>
    /// <returns>true if context level passes filter and channel is active.</returns>
    LOGMELNK bool IsOutputActive(const Context& context) const;

    /// <summary>
    /// Returns object link target when link was set by ChannelPtr.
    /// </summary>
    /// <returns>Linked channel pointer, or nullptr.</returns>
    LOGMELNK ChannelPtr GetLinkPtr();

    LOGMELNK const ID& GetID() const;

    /// <summary>
    /// Freezes all channel backends so they stop receiving new records.
    /// </summary>
    LOGMELNK void Freeze();

    /// <summary>
    /// Checks whether all backends are idle.
    /// </summary>
    /// <returns>true if every backend reports idle state.</returns>
    LOGMELNK bool IsIdle();

    LOGMELNK void Flush();

    /// <summary>
    /// Locks channel output until the returned guard is destroyed.
    /// </summary>
    /// <returns>Guard that holds the channel data lock.</returns>
    LOGMELNK const CS::AutoLock LockOutput();

    /// <summary>
    /// Returns channel data lock.
    /// </summary>
    /// <returns>Internal channel lock used by advanced integration code.</returns>
    LOGMELNK CS& GetDataLock();

    /// <summary>
    /// Adds, replaces or removes prefix shortener rule.
    /// </summary>
    /// <param name="what">Prefix to search at beginning of value.</param>
    /// <param name="replace_on">Replacement prefix, or nullptr to remove rule.</param>
    LOGMELNK void ShortenerAdd(const char* what, const char* replace_on);

    /// <summary>
    /// Sets static prefix shortener table.
    /// </summary>
    /// <param name="pair">Null-terminated shortener pair table, or nullptr to disable table.</param>
    LOGMELNK void SetShortenerPair(const ShortenerPair* pair);

    /// <summary>
    /// Applies channel shortener rules to value.
    /// </summary>
    /// <param name="value">Input text. Must remain valid while returned pointer is used.</param>
    /// <param name="context">Scratch storage used when shortened value cannot point into input.</param>
    /// <returns>Original value, pointer inside original value, or pointer to context storage.</returns>
    LOGMELNK const char* ShortenerRun(const char* value, ShortenerContext& context);

    /// <summary>
    /// Applies override shortener rules to value.
    /// </summary>
    /// <param name="value">Input text. Must remain valid while returned pointer is used.</param>
    /// <param name="context">Scratch storage used when shortened value cannot point into input.</param>
    /// <param name="ovr">Override containing shortener table.</param>
    /// <returns>Original value, pointer inside original value, or pointer to context storage.</returns>
    LOGMELNK const char* ShortenerRun(const char* value, ShortenerContext& context, Override& ovr);

    /// <summary>
    /// Applies specified shortener pair table to value.
    /// </summary>
    /// <param name="value">Input text. Must remain valid while returned pointer is used.</param>
    /// <param name="context">Scratch storage used when shortened value cannot point into input.</param>
    /// <param name="pair">Null-terminated shortener pair table.</param>
    /// <returns>Original value, pointer inside original value, or pointer to context storage.</returns>
    LOGMELNK const char* ShortenerPairRun(const char* value, ShortenerContext& context, const ShortenerPair* pair);

    /// <summary>
    /// Sets, clears or updates display name for thread id.
    /// </summary>
    /// <param name="id">Thread id.</param>
    /// <param name="name">Thread display name, or nullptr to clear name.</param>
    /// <param name="log">true to remember previous name for transition output.</param>
    LOGMELNK void SetThreadName(uint64_t id, const char* name, bool log = true);

    struct ThreadNameInfo
    {
      std::string Name;
      char Buffer[32]{};
      bool* ForwardTransitionPrinted;
    };

    /// <summary>
    /// Returns display name for thread id.
    /// </summary>
    /// <param name="id">Thread id.</param>
    /// <param name="info">Storage used when name must be copied before returning.</param>
    /// <param name="transition">Optional output receiving previous thread name.</param>
    /// <param name="clear">true to clear stored transition after reading it.</param>
    /// <returns>Thread display name, or nullptr when no name is available.</returns>
    LOGMELNK const char* GetThreadName(
      uint64_t id
      , ThreadNameInfo& info
      , std::optional<std::string>* transition = nullptr
      , bool clear = true
    );
  };

  typedef std::vector<ChannelPtr> ChannelArray;
  typedef std::unordered_map<std::string, ChannelPtr> ChannelMap;
}
