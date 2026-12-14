#pragma once

namespace Logme
{
  class Channel;

  class DisplayReentryGuard
  {
    bool EnteredValue;

    static constexpr int SMALL_CAPACITY = 8;

    struct State
    {
      int Depth;
      const Channel* SmallStack[SMALL_CAPACITY];
    };

    static thread_local State Stack;
    static bool EnterNested(const Channel* channel);
    static void PopOverflow();

  public:
    explicit DisplayReentryGuard(const Channel* channel)
    {
      if (Stack.Depth == 0)
      {
        Stack.SmallStack[0] = channel;
        Stack.Depth = 1;
        EnteredValue = true;
      }
      else
        EnteredValue = EnterNested(channel);
    }

    ~DisplayReentryGuard()
    {
      if (!EnteredValue)
        return;

      if (Stack.Depth > SMALL_CAPACITY)
        PopOverflow();

      --Stack.Depth;
    }

    bool IsActive() const
    {
      return EnteredValue;
    }
  };
}
