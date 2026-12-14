#include <Logme/ReentryGuard.h>

#include <vector>

using namespace Logme;

thread_local DisplayReentryGuard::State DisplayReentryGuard::Stack{};

namespace
{
  // Only create a vector on threads that actually exceed the inline stack.
  std::vector<const Channel*>& OverflowStack()
  {
    thread_local std::vector<const Channel*> overflow;
    return overflow;
  }
}

bool DisplayReentryGuard::EnterNested(const Channel* channel)
{
  for (int i = 0; i < Stack.Depth && i < SMALL_CAPACITY; ++i)
  {
    if (Stack.SmallStack[i] == channel)
      return false;
  }

  if (Stack.Depth < SMALL_CAPACITY)
    Stack.SmallStack[Stack.Depth] = channel;
  else
  {
    auto& overflow = OverflowStack();
    for (const Channel* active : overflow)
    {
      if (active == channel)
        return false;
    }

    overflow.push_back(channel);
  }

  ++Stack.Depth;
  return true;
}

void DisplayReentryGuard::PopOverflow()
{
  OverflowStack().pop_back();
}
